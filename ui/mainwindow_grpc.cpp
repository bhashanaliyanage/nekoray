#include "./ui_mainwindow.h"
#include "mainwindow.h"

#include "db/Database.hpp"
#include "db/ConfigBuilder.hpp"
#include "fmt/includes.h"
#include "db/traffic/TrafficLooper.hpp"
#include "rpc/gRPC.h"
#include "ui/widget/MessageBoxTimer.h"

#include <QTimer>
#include <QThread>
#include <QInputDialog>
#include <QPushButton>
#include <QDesktopServices>
#include <QMessageBox>
#include <QDialogButtonBox>
#include <QHostInfo>
#include <QSet>
#include <QPointer>

// ext core

std::list<std::shared_ptr<NekoGui_sys::ExternalProcess>> CreateExtCFromExtR(const std::list<std::shared_ptr<NekoGui_fmt::ExternalBuildResult>> &extRs, bool start) {
    // plz run and start in same thread
    std::list<std::shared_ptr<NekoGui_sys::ExternalProcess>> l;
    for (const auto &extR: extRs) {
        std::shared_ptr<NekoGui_sys::ExternalProcess> extC(new NekoGui_sys::ExternalProcess());
        extC->tag = extR->tag;
        extC->program = extR->program;
        extC->arguments = extR->arguments;
        extC->env = extR->env;
        l.emplace_back(extC);
        //
        if (start) extC->Start();
    }
    return l;
}

// grpc

#ifndef NKR_NO_GRPC
using namespace NekoGui_rpc;
#endif

void MainWindow::setup_grpc() {
#ifndef NKR_NO_GRPC
    // Setup Connection
    defaultClient = new Client(
        [=](const QString &errStr) {
            MW_show_log("[Error] gRPC: " + errStr);
        },
        "127.0.0.1:" + Int2String(NekoGui::dataStore->core_port), NekoGui::dataStore->core_token);

    // Looper
    runOnNewThread([=] { NekoGui_traffic::trafficLooper->Loop(); });
#endif
}

// 测速

inline bool speedtesting = false;
inline QList<QThread *> speedtesting_threads = {};

void MainWindow::speedtest_current_group(int mode, bool test_group, int startedProfileId) {
    if (speedtesting) {
        if (startedProfileId >= 0) {
            pendingStartupUrlTest = startedProfileId;
            return;
        }
        MessageBoxWarning(software_name, QObject::tr("The last speed test did not exit completely, please wait. If it persists, please restart the program."));
        return;
    }

    QList<std::shared_ptr<NekoGui::ProxyEntity>> profiles;
    if (startedProfileId >= 0) {
        if (NekoGui::dataStore->prepare_exit || NekoGui::dataStore->started_id != startedProfileId) return;
        auto profile = NekoGui::profileManager->GetProfile(startedProfileId);
        if (profile) profiles.append(profile);
    } else {
        auto group = NekoGui::profileManager->CurrentGroup();
        if (!group || group->archive) return;
        profiles = test_group ? group->ProfilesWithOrder() : get_selected_or_group();
    }
    if (profiles.isEmpty()) return;

    // menu_stop_testing
    if (mode == 114514) {
        while (!speedtesting_threads.isEmpty()) {
            auto t = speedtesting_threads.takeFirst();
            if (t != nullptr) t->exit();
        }
        speedtesting = false;
        return;
    }

#ifndef NKR_NO_GRPC
    QStringList full_test_flags;
    if (mode == libcore::FullTest) {
        auto w = new QDialog(this);
        auto layout = new QVBoxLayout(w);
        w->setWindowTitle(tr("Test Options"));
        //
        auto l1 = new QCheckBox(tr("Latency"));
        auto l2 = new QCheckBox(tr("UDP latency"));
        auto l3 = new QCheckBox(tr("Download speed"));
        auto l4 = new QCheckBox(tr("In and Out IP"));
        //
        auto box = new QDialogButtonBox;
        box->setOrientation(Qt::Horizontal);
        box->setStandardButtons(QDialogButtonBox::Cancel | QDialogButtonBox::Ok);
        connect(box, &QDialogButtonBox::accepted, w, &QDialog::accept);
        connect(box, &QDialogButtonBox::rejected, w, &QDialog::reject);
        //
        layout->addWidget(l1);
        layout->addWidget(l2);
        layout->addWidget(l3);
        layout->addWidget(l4);
        layout->addWidget(box);
        if (w->exec() != QDialog::Accepted) {
            w->deleteLater();
            return;
        }
        //
        if (l1->isChecked()) full_test_flags << "1";
        if (l2->isChecked()) full_test_flags << "2";
        if (l3->isChecked()) full_test_flags << "3";
        if (l4->isChecked()) full_test_flags << "4";
        //
        w->deleteLater();
        if (full_test_flags.isEmpty()) return;
    }
    speedtesting = true;

    runOnNewThread([this, profiles, mode, full_test_flags]() {
        QMutex lock_write;
        QMutex lock_return;
        int threadN = NekoGui::dataStore->test_concurrent;
        int threadN_finished = 0;
        auto profiles_test = profiles; // copy

        // Threads
        lock_return.lock();
        for (int i = 0; i < threadN; i++) {
            runOnNewThread([&] {
                speedtesting_threads << QObject::thread();

                forever {
                    //
                    lock_write.lock();
                    if (profiles_test.isEmpty()) {
                        threadN_finished++;
                        if (threadN == threadN_finished) {
                            // quit control thread
                            lock_return.unlock();
                        }
                        lock_write.unlock();
                        // quit of this thread
                        speedtesting_threads.removeAll(QObject::thread());
                        return;
                    }
                    auto profile = profiles_test.takeFirst();
                    lock_write.unlock();

                    //
                    libcore::TestReq req;
                    req.set_mode((libcore::TestMode) mode);
                    req.set_timeout(10 * 1000);
                    req.set_url(NekoGui::dataStore->test_latency_url.toStdString());

                    //
                    std::list<std::shared_ptr<NekoGui_sys::ExternalProcess>> extCs;
                    QSemaphore extSem;

                    if (mode == libcore::TestMode::UrlTest || mode == libcore::FullTest) {
                        auto c = BuildConfig(profile, true, false);
                        if (!c->error.isEmpty()) {
                            profile->full_test_report = c->error;
                            profile->Save();
                            auto profileId = profile->id;
                            runOnUiThread([this, profileId] {
                                refresh_proxy_list(profileId);
                            });
                            continue;
                        }
                        //
                        if (!c->extRs.empty()) {
                            runOnUiThread(
                                [&] {
                                    extCs = CreateExtCFromExtR(c->extRs, true);
                                    QThread::msleep(500);
                                    extSem.release();
                                },
                                DS_cores);
                            extSem.acquire();
                        }
                        //
                        auto config = new libcore::LoadConfigReq;
                        config->set_core_config(QJsonObject2QString(c->coreConfig, false).toStdString());
                        req.set_allocated_config(config);
                        req.set_in_address(profile->bean->serverAddress.toStdString());

                        req.set_full_latency(full_test_flags.contains("1"));
                        req.set_full_udp_latency(full_test_flags.contains("2"));
                        req.set_full_speed(full_test_flags.contains("3"));
                        req.set_full_in_out(full_test_flags.contains("4"));

                        req.set_full_speed_url(NekoGui::dataStore->test_download_url.toStdString());
                        req.set_full_speed_timeout(NekoGui::dataStore->test_download_timeout);
                    } else if (mode == libcore::TcpPing) {
                        req.set_address(profile->bean->DisplayAddress().toStdString());
                    }

                    bool rpcOK;
                    auto result = defaultClient->Test(&rpcOK, req);
                    //
                    if (!extCs.empty()) {
                        runOnUiThread(
                            [&] {
                                for (const auto &extC: extCs) {
                                    extC->Kill();
                                }
                                extSem.release();
                            },
                            DS_cores);
                        extSem.acquire();
                    }
                    //
                    if (!rpcOK) continue;

                    if (result.error().empty()) {
                        profile->latency = result.ms();
                        if (profile->latency == 0) profile->latency = 1; // nekoray use 0 to represents not tested
                    } else {
                        profile->latency = -1;
                    }
                    profile->full_test_report = result.full_report().c_str(); // higher priority
                    profile->Save();

                    if (!result.error().empty()) {
                        MW_show_log(tr("[%1] test error: %2").arg(profile->bean->DisplayTypeAndName(), result.error().c_str()));
                    }

                    auto profileId = profile->id;
                    runOnUiThread([this, profileId] {
                        refresh_proxy_list(profileId);
                    });
                }
            });
        }

        // Control
        lock_return.lock();
        lock_return.unlock();
        runOnUiThread([this] {
            speedtesting = false;
            MW_show_log(tr("Speedtest finished."));
            const int profileId = pendingStartupUrlTest;
            pendingStartupUrlTest = -1;
            if (profileId >= 0) speedtest_current_group(libcore::UrlTest, false, profileId);
        });
    });
#endif
}

void MainWindow::speedtest_current() {
#ifndef NKR_NO_GRPC
    last_test_time = QTime::currentTime();
    ui->label_running->setText(tr("Testing"));

    runOnNewThread([=] {
        libcore::TestReq req;
        req.set_mode(libcore::UrlTest);
        req.set_timeout(10 * 1000);
        req.set_url(NekoGui::dataStore->test_latency_url.toStdString());

        bool rpcOK;
        auto result = defaultClient->Test(&rpcOK, req);
        if (!rpcOK) return;

        auto latency = result.ms();
        last_test_time = QTime::currentTime();

        runOnUiThread([=] {
            if (!result.error().empty()) {
                MW_show_log(QStringLiteral("UrlTest error: %1").arg(result.error().c_str()));
            }
            if (latency <= 0) {
                ui->label_running->setText(tr("Test Result") + ": " + tr("Unavailable"));
            } else if (latency > 0) {
                ui->label_running->setText(tr("Test Result") + ": " + QStringLiteral("%1 ms").arg(latency));
            }
        });
    });
#endif
}

void MainWindow::stop_core_daemon() {
#ifndef NKR_NO_GRPC
    NekoGui_rpc::defaultClient->Exit();
#endif
}

void MainWindow::neko_start(int _id) {
    if (NekoGui::dataStore->prepare_exit) return;

    auto ents = get_now_selected_list();
    auto ent = (_id < 0 && !ents.isEmpty()) ? ents.first() : NekoGui::profileManager->GetProfile(_id);
    if (ent == nullptr) return;

    if (select_mode) {
        emit profile_selected(ent->id);
        select_mode = false;
        refresh_status();
        return;
    }

    auto group = NekoGui::profileManager->GetGroup(ent->gid);
    if (group == nullptr || group->archive) return;

    QHash<int, QString> resolvedAddresses;
    if (pendingResolutionProfileId == ent->id) {
        resolvedAddresses = pendingResolvedAddresses;
        pendingResolvedAddresses.clear();
        pendingResolutionProfileId = -1;
    } else {
        if (resolvingProfileAddresses) return;

        // Follow the same chain/front-proxy expansion as the config builder and
        // resolve every endpoint asynchronously without editing the profiles.
        QList<std::shared_ptr<NekoGui::ProxyEntity>> endpoints;
        auto appendEndpoint = [&](const std::shared_ptr<NekoGui::ProxyEntity> &candidate) {
            if (candidate == nullptr) return;
            if (candidate->type == "chain") {
                auto ids = candidate->ChainBean()->list;
                std::reverse(ids.begin(), ids.end());
                for (const auto id : ids) endpoints += NekoGui::profileManager->GetProfile(id);
            } else {
                endpoints += candidate;
            }
        };
        appendEndpoint(ent);
        if (group->front_proxy_id >= 0) appendEndpoint(NekoGui::profileManager->GetProfile(group->front_proxy_id));

        struct HostLookup { int profileId; QString host; };
        auto lookups = std::make_shared<QList<HostLookup>>();
        QSet<int> seenProfiles;
        for (const auto &endpoint : endpoints) {
            if (endpoint == nullptr || endpoint->bean == nullptr) continue;
            if (seenProfiles.contains(endpoint->id)) continue;
            seenProfiles.insert(endpoint->id);
            auto host = endpoint->bean->serverAddress;
            auto customBean = dynamic_cast<NekoGui_fmt::CustomBean *>(endpoint->bean.get());
            if (customBean != nullptr && customBean->core == "internal") {
                const auto configHost = QString2QJsonObject(customBean->config_simple)["server"].toString();
                if (!configHost.isEmpty()) host = configHost;
            }
            if (!host.isEmpty() && !IsIpAddress(host)) lookups->append({endpoint->id, host});
        }

        if (!lookups->isEmpty()) {
            resolvingProfileAddresses = true;
            auto addresses = std::make_shared<QHash<int, QString>>();
            auto remaining = std::make_shared<int>(lookups->size());
            auto failed = std::make_shared<QString>();
            for (const auto &lookup : *lookups) {
                QHostInfo::lookupHost(lookup.host, this, [=](const QHostInfo &info) {
                    if (info.error() != QHostInfo::NoError || info.addresses().isEmpty()) {
                        if (failed->isEmpty()) {
                            *failed = tr("Could not resolve server address '%1': %2\n\nCheck your system DNS connection and the hostname, then try again.")
                                         .arg(lookup.host, info.errorString());
                        }
                    } else {
                        addresses->insert(lookup.profileId, info.addresses().first().toString());
                    }
                    if (--(*remaining) != 0) return;
                    resolvingProfileAddresses = false;
                    if (!failed->isEmpty()) {
                        MessageBoxWarning(tr("Server address lookup failed"), *failed);
                        return;
                    }
                    pendingResolvedAddresses = *addresses;
                    pendingResolutionProfileId = ent->id;
                    neko_start(ent->id);
                });
            }
            return;
        }
        pendingResolvedAddresses.clear();
        pendingResolutionProfileId = ent->id;
        neko_start(ent->id);
        return;
    }

    auto result = BuildConfig(ent, false, false, resolvedAddresses);
    if (!result->error.isEmpty()) {
        MessageBoxWarning("BuildConfig return error", result->error);
        return;
    }

    auto neko_start_stage2 = [=] {
#ifndef NKR_NO_GRPC
        libcore::LoadConfigReq req;
        req.set_core_config(QJsonObject2QString(result->coreConfig, false).toStdString());
        req.set_enable_nekoray_connections(NekoGui::dataStore->connection_statistics);
        if (NekoGui::dataStore->traffic_loop_interval > 0) {
            req.add_stats_outbounds("proxy");
            req.add_stats_outbounds("bypass");
        }
        //
        bool rpcOK;
        QString error = defaultClient->Start(&rpcOK, req);
        if (rpcOK && !error.isEmpty()) {
            runOnUiThread([=] { MessageBoxWarning("LoadConfig return error", error); });
            return false;
        } else if (!rpcOK) {
            return false;
        }
        //
        {
            auto looper = NekoGui_traffic::trafficLooper;
            QMutexLocker locker(&looper->loop_mutex);
            looper->ResetSessionTraffic();
            NekoGui_traffic::trafficLooper->proxy = result->outboundStat.get();
            NekoGui_traffic::trafficLooper->items = result->outboundStats;
            NekoGui::dataStore->ignoreConnTag = result->ignoreConnTag;
            NekoGui_traffic::trafficLooper->loop_enabled = true;
        }
#endif

        runOnUiThread(
            [=] {
                auto extCs = CreateExtCFromExtR(result->extRs, true);
                NekoGui_sys::running_ext.splice(NekoGui_sys::running_ext.end(), extCs);
            },
            DS_cores);

        NekoGui::dataStore->UpdateStartedId(ent->id);
        running = ent;

        runOnUiThread([=] {
            refresh_status();
            refresh_proxy_list(ent->id);
#ifndef NKR_NO_GRPC
            speedtest_current_group(libcore::UrlTest, false, ent->id);
#endif
        });

        return true;
    };

    if (!mu_starting.tryLock()) {
        MessageBoxWarning(software_name, "Another profile is starting...");
        return;
    }
    if (!mu_stopping.tryLock()) {
        MessageBoxWarning(software_name, "Another profile is stopping...");
        mu_starting.unlock();
        return;
    }
    mu_stopping.unlock();

    // check core state
    if (!NekoGui::dataStore->core_running) {
        runOnUiThread(
            [=] {
                MW_show_log("Try to start the config, but the core has not listened to the grpc port, so restart it...");
                core_process->start_profile_when_core_is_up = ent->id;
                core_process->Restart();
            },
            DS_cores);
        mu_starting.unlock();
        return; // let CoreProcess call neko_start when core is up
    }

    // timeout message
    auto restartMsgbox = new QMessageBox(QMessageBox::Question, software_name, tr("If there is no response for a long time, it is recommended to restart the software."),
                                         QMessageBox::Yes | QMessageBox::No, this);
    connect(restartMsgbox, &QMessageBox::accepted, this, [=] { MW_dialog_message("", "RestartProgram"); });
    auto restartMsgboxTimer = new MessageBoxTimer(this, restartMsgbox, 5000);

    runOnNewThread([=] {
        // stop current running
        if (NekoGui::dataStore->started_id >= 0) {
            runOnUiThread([=] { neko_stop(false, true); });
            sem_stopped.acquire();
        }
        // do start
        MW_show_log(">>>>>>>> " + tr("Starting profile %1").arg(ent->bean->DisplayTypeAndName()));
        if (!neko_start_stage2()) {
            MW_show_log("<<<<<<<< " + tr("Failed to start profile %1").arg(ent->bean->DisplayTypeAndName()));
        }
        mu_starting.unlock();
        // cancel timeout
        runOnUiThread([=] {
            restartMsgboxTimer->cancel();
            restartMsgboxTimer->deleteLater();
            restartMsgbox->deleteLater();
#ifdef Q_OS_LINUX
            // Check systemd-resolved
            if (NekoGui::dataStore->spmode_vpn && NekoGui::dataStore->routing->direct_dns.startsWith("local") && ReadFileText("/etc/resolv.conf").contains("systemd-resolved")) {
                MW_show_log("[Warning] The default Direct DNS may not works with systemd-resolved, you may consider change your DNS settings.");
            }
#endif
        });
    });
}

void MainWindow::neko_stop(bool crash, bool sem) {
    auto id = NekoGui::dataStore->started_id;
    if (id < 0) {
        if (sem) sem_stopped.release();
        return;
    }

    auto neko_stop_stage2 = [=] {
        runOnUiThread(
            [=] {
                while (!NekoGui_sys::running_ext.empty()) {
                    auto extC = NekoGui_sys::running_ext.front();
                    extC->Kill();
                    NekoGui_sys::running_ext.pop_front();
                }
            },
            DS_cores);

#ifndef NKR_NO_GRPC
        NekoGui_traffic::trafficLooper->loop_mutex.lock();
        NekoGui_traffic::trafficLooper->loop_enabled = false;
        if (NekoGui::dataStore->traffic_loop_interval != 0) {
            NekoGui_traffic::trafficLooper->UpdateAll();
            for (const auto &item: NekoGui_traffic::trafficLooper->items) {
                NekoGui::profileManager->GetProfile(item->id)->Save();
                runOnUiThread([=] { refresh_proxy_list(item->id); });
            }
        }
        NekoGui_traffic::trafficLooper->loop_mutex.unlock();

        if (!crash) {
            bool rpcOK;
            QString error = defaultClient->Stop(&rpcOK);
            if (rpcOK && !error.isEmpty()) {
                runOnUiThread([=] { MessageBoxWarning("Stop return error", error); });
                return false;
            } else if (!rpcOK) {
                return false;
            }
        }
#endif

        NekoGui::dataStore->UpdateStartedId(-1919);
        NekoGui::dataStore->need_keep_vpn_off = false;
        running = nullptr;

        runOnUiThread([=] {
            refresh_status("STOP");
            refresh_proxy_list(id);
        });

        return true;
    };

    if (!mu_stopping.tryLock()) {
        if (sem) sem_stopped.release();
        return;
    }

    // timeout message
    auto restartMsgbox = new QMessageBox(QMessageBox::Question, software_name, tr("If there is no response for a long time, it is recommended to restart the software."),
                                         QMessageBox::Yes | QMessageBox::No, this);
    connect(restartMsgbox, &QMessageBox::accepted, this, [=] { MW_dialog_message("", "RestartProgram"); });
    auto restartMsgboxTimer = new MessageBoxTimer(this, restartMsgbox, 5000);

    runOnNewThread([=] {
        // do stop
        MW_show_log(">>>>>>>> " + tr("Stopping profile %1").arg(running->bean->DisplayTypeAndName()));
        if (!neko_stop_stage2()) {
            MW_show_log("<<<<<<<< " + tr("Failed to stop, please restart the program."));
        }
        mu_stopping.unlock();
        if (sem) sem_stopped.release();
        // cancel timeout
        runOnUiThread([=] {
            restartMsgboxTimer->cancel();
            restartMsgboxTimer->deleteLater();
            restartMsgbox->deleteLater();
        });
    });
}

void MainWindow::CheckUpdate(bool automatic) {
#ifndef NKR_NO_GRPC
    // Called on the UI thread. Keep ownership through the dialog and download.
    if (update_in_progress) return;
    update_in_progress = true;
    const bool includePrerelease = NekoGui::dataStore->check_include_pre;
    const QPointer<MainWindow> window(this);
    runOnNewThread([window, automatic, includePrerelease] {
        bool ok = false;
        libcore::UpdateReq request;
        request.set_action(libcore::UpdateAction::Check);
        request.set_check_pre_release(includePrerelease);
        const auto response = NekoGui_rpc::defaultClient->Update(&ok, request);
        if (!window) return;
        QMetaObject::invokeMethod(window.data(), [window, automatic, ok, response] {
            if (!window) return;
            if (!ok || !response.error().empty()) {
                window->update_in_progress = false;
                if (!automatic) {
                    MessageBoxWarning(QObject::tr("Update"), ok ? response.error().c_str() : QObject::tr("Could not check for updates."));
                }
                return;
            }
            if (response.download_url().empty()) {
                window->update_in_progress = false;
                if (!automatic) MessageBoxInfo(QObject::tr("Update"), QObject::tr("No update"));
                return;
            }
            const auto releaseUrl = QString::fromStdString(response.release_url());
            if (automatic && window->automatic_update_release == releaseUrl) {
                window->update_in_progress = false;
                return;
            }
            window->automatic_update_release = releaseUrl;
            const bool allowUpdater = !NekoGui::dataStore->flag_use_appdata;
            const auto notePrerelease = response.is_pre_release() ? " (Pre-release)" : "";
            QMessageBox box(QMessageBox::Question, QObject::tr("Update") + notePrerelease,
                            QObject::tr("Update found: %1\nRelease note:\n%2")
                                .arg(response.assets_name().c_str(), response.release_note().c_str()),
                            QMessageBox::NoButton, window.data());
            QAbstractButton *updateButton = nullptr;
            if (allowUpdater) updateButton = box.addButton(QObject::tr("Update"), QMessageBox::AcceptRole);
            auto browserButton = box.addButton(QObject::tr("Open in browser"), QMessageBox::AcceptRole);
            box.addButton(QObject::tr("Close"), QMessageBox::RejectRole);
            box.exec();
            if (!window) return;
            if (allowUpdater && box.clickedButton() == updateButton) {
                runOnNewThread([window] {
                    bool downloadOk = false;
                    libcore::UpdateReq request;
                    request.set_action(libcore::UpdateAction::Download);
                    const auto response = NekoGui_rpc::defaultClient->Update(&downloadOk, request);
                    if (!window) return;
                    QMetaObject::invokeMethod(window.data(), [window, downloadOk, response] {
                        if (!window) return;
                        window->update_in_progress = false;
                        if (!downloadOk || !response.error().empty()) {
                            MessageBoxWarning(QObject::tr("Update"), downloadOk ? response.error().c_str() : QObject::tr("Could not download the update."));
                            return;
                        }
                        const auto answer = QMessageBox::question(window.data(), QObject::tr("Update"),
                                                                 QObject::tr("Update is ready, restart to install?"));
                        if (window && answer == QMessageBox::Yes) {
                            window->exit_reason = 1;
                            window->on_menu_exit_triggered();
                        }
                    }, Qt::QueuedConnection);
                });
            } else {
                window->update_in_progress = false;
                if (box.clickedButton() == browserButton) QDesktopServices::openUrl(QUrl(releaseUrl));
            }
        }, Qt::QueuedConnection);
    });
#endif
}
