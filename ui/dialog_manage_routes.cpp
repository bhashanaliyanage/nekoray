#include "dialog_manage_routes.h"
#include "ui_dialog_manage_routes.h"

#include "3rdparty/qv2ray/v2/ui/widgets/editors/w_JsonEditor.hpp"
#include "3rdparty/qv2ray/v3/components/GeositeReader/GeositeReader.hpp"
#include "main/GuiUtils.hpp"
#include "fmt/Preset.hpp"

#include <QFile>
#include <QSaveFile>
#include <QMessageBox>
#include <QListWidget>
#include <QLineEdit>

#define REFRESH_ACTIVE_ROUTING(name, obj)           \
    this->active_routing = name;                    \
    setWindowTitle(title_base + " [" + name + "]"); \
    UpdateDisplayRouting(obj, false);

DialogManageRoutes::DialogManageRoutes(QWidget *parent) : QDialog(parent), ui(new Ui::DialogManageRoutes) {
    ui->setupUi(this);
    title_base = windowTitle();

    QStringList qsValue = {""};
    QString dnsHelpDocumentUrl;
    //
    ui->outbound_domain_strategy->addItems(Preset::SingBox::DomainStrategy);
    ui->domainStrategyCombo->addItems(Preset::SingBox::DomainStrategy);
    qsValue += QStringLiteral("prefer_ipv4 prefer_ipv6 ipv4_only ipv6_only").split(" ");
    ui->dns_object->setPlaceholderText(DecodeB64IfValid("ewogICJzZXJ2ZXJzIjogW10sCiAgInJ1bGVzIjogW10sCiAgImZpbmFsIjogIiIsCiAgInN0cmF0ZWd5IjogIiIsCiAgImRpc2FibGVfY2FjaGUiOiBmYWxzZSwKICAiZGlzYWJsZV9leHBpcmUiOiBmYWxzZSwKICAiaW5kZXBlbmRlbnRfY2FjaGUiOiBmYWxzZSwKICAicmV2ZXJzZV9tYXBwaW5nIjogZmFsc2UsCiAgImZha2VpcCI6IHt9Cn0="));
    dnsHelpDocumentUrl = "https://sing-box.sagernet.org/configuration/dns/";
    //
    ui->direct_dns_strategy->addItems(qsValue);
    ui->remote_dns_strategy->addItems(qsValue);
    //
    D_C_LOAD_STRING(custom_route_global)
    //
    connect(ui->use_dns_object, &QCheckBox::stateChanged, this, [=](int state) {
        auto useDNSObject = state == Qt::Checked;
        ui->simple_dns_box->setDisabled(useDNSObject);
        ui->dns_object->setDisabled(!useDNSObject);
    });
    ui->use_dns_object->stateChanged(Qt::Unchecked); // uncheck to uncheck
    connect(ui->dns_document, &QPushButton::clicked, this, [=] {
        MessageBoxInfo("DNS", dnsHelpDocumentUrl);
    });
    connect(ui->format_dns_object, &QPushButton::clicked, this, [=] {
        auto obj = QString2QJsonObject(ui->dns_object->toPlainText());
        if (obj.isEmpty()) {
            MessageBoxInfo("DNS", "invaild json");
        } else {
            ui->dns_object->setPlainText(QJsonObject2QString(obj, false));
        }
    });
    //
    connect(ui->custom_route_edit, &QPushButton::clicked, this, [=] {
        C_EDIT_JSON_ALLOW_EMPTY(custom_route, ui->custom_route_edit->window())
    });
    connect(ui->custom_route_global_edit, &QPushButton::clicked, this, [=] {
        C_EDIT_JSON_ALLOW_EMPTY(custom_route_global, ui->custom_route_global_edit->window())
    });
    //
    builtInSchemesMenu = new QMenu(this);
    builtInSchemesMenu->addActions(this->getBuiltInSchemes());
    ui->preset->setMenu(builtInSchemesMenu);

    QString geoipFn = NekoGui::FindCoreAsset("geoip.dat");
    QString geositeFn = NekoGui::FindCoreAsset("geosite.dat");
    //
    const auto sourceStringsDomain = Qv2ray::components::GeositeReader::ReadGeoSiteFromFile(geositeFn);
    directDomainTxt = new AutoCompleteTextEdit("geosite", sourceStringsDomain, this);
    proxyDomainTxt = new AutoCompleteTextEdit("geosite", sourceStringsDomain, this);
    blockDomainTxt = new AutoCompleteTextEdit("geosite", sourceStringsDomain, this);
    //
    const auto sourceStringsIP = Qv2ray::components::GeositeReader::ReadGeoSiteFromFile(geoipFn);
    directIPTxt = new AutoCompleteTextEdit("geoip", sourceStringsIP, this);
    proxyIPTxt = new AutoCompleteTextEdit("geoip", sourceStringsIP, this);
    blockIPTxt = new AutoCompleteTextEdit("geoip", sourceStringsIP, this);
    //
    ui->directTxtLayout->addWidget(directDomainTxt, 0, 0);
    ui->proxyTxtLayout->addWidget(proxyDomainTxt, 0, 0);
    ui->blockTxtLayout->addWidget(blockDomainTxt, 0, 0);
    //
    ui->directIPLayout->addWidget(directIPTxt, 0, 0);
    ui->proxyIPLayout->addWidget(proxyIPTxt, 0, 0);
    ui->blockIPLayout->addWidget(blockIPTxt, 0, 0);
    //
    REFRESH_ACTIVE_ROUTING(NekoGui::dataStore->active_routing, NekoGui::dataStore->routing.get())

    ADD_ASTERISK(this)
}

DialogManageRoutes::~DialogManageRoutes() {
    delete ui;
}

void DialogManageRoutes::accept() {
    const auto changes = saveSettings();
    if (changes.isEmpty()) return;
    MW_dialog_message(Dialog_DialogManageRoutes, changes.join(","));
    QDialog::accept();
}

QStringList DialogManageRoutes::saveSettings() {
    auto store = NekoGui::dataStore;
    auto active = std::make_shared<NekoGui::Routing>();
    SaveDisplayRouting(active.get());
    active->fn = ROUTES_PREFIX + active_routing;
    const bool routeChanged = store->active_routing != active_routing ||
                              store->routing->ToJson() != active->ToJson();
    auto writes = pendingRoutes;
    if (routeChanged || writes.contains(active_routing)) writes.insert(active_routing, active);
    for (auto route = writes.cbegin(); route != writes.cend(); ++route) {
        QSaveFile file(route.value()->fn);
        const auto data = route.value()->ToJsonBytes();
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
            QMessageBox::warning(ui->buttonBox->window(), tr("Routing settings"), tr("Could not save routing profile %1.").arg(route.key()));
            return {};
        }
    }

    if (routeChanged) {
        store->routing->FromJson(active->ToJson());
        store->routing->fn = active->fn;
        store->routing->last_save_content = active->ToJsonBytes();
        store->active_routing = active_routing;
    }
    D_C_SAVE_STRING(custom_route_global)
    for (const auto &name: removedRoutes) {
        if (QFile::exists(ROUTES_PREFIX + name) && !QFile::remove(ROUTES_PREFIX + name)) {
            QMessageBox::warning(ui->buttonBox->window(), tr("Routing settings"), tr("Could not remove routing profile %1.").arg(name));
        }
    }
    QStringList changes{"UpdateDataStore"};
    if (routeChanged) changes << "RouteChanged";
    return changes;
}

// built in settings

QList<QAction *> DialogManageRoutes::getBuiltInSchemes() {
    QList<QAction *> list;
    list.append(this->schemeToAction(tr("Bypass LAN and China"), routing_cn_lan));
    list.append(this->schemeToAction(tr("Global"), routing_global));
    return list;
}

QAction *DialogManageRoutes::schemeToAction(const QString &name, const NekoGui::Routing &scheme) {
    auto *action = new QAction(name, this);
    connect(action, &QAction::triggered, [this, &scheme] { this->UpdateDisplayRouting((NekoGui::Routing *) &scheme, true); });
    return action;
}

void DialogManageRoutes::UpdateDisplayRouting(NekoGui::Routing *conf, bool qv) {
    //
    directDomainTxt->setPlainText(conf->direct_domain);
    proxyDomainTxt->setPlainText(conf->proxy_domain);
    blockDomainTxt->setPlainText(conf->block_domain);
    //
    blockIPTxt->setPlainText(conf->block_ip);
    directIPTxt->setPlainText(conf->direct_ip);
    proxyIPTxt->setPlainText(conf->proxy_ip);
    //
    CACHE.custom_route = conf->custom;
    ui->def_outbound->setCurrentText(conf->def_outbound);
    //
    if (qv) return;
    //
    ui->sniffing_mode->setCurrentIndex(conf->sniffing_mode);
    ui->outbound_domain_strategy->setCurrentText(conf->outbound_domain_strategy);
    ui->domainStrategyCombo->setCurrentText(conf->domain_strategy);
    ui->use_dns_object->setChecked(conf->use_dns_object);
    ui->dns_object->setPlainText(conf->dns_object);
    ui->dns_routing->setChecked(conf->dns_routing);
    ui->remote_dns->setCurrentText(conf->remote_dns);
    ui->remote_dns_strategy->setCurrentText(conf->remote_dns_strategy);
    ui->direct_dns->setCurrentText(conf->direct_dns);
    ui->direct_dns_strategy->setCurrentText(conf->direct_dns_strategy);
    ui->dns_final_out->setCurrentText(conf->dns_final_out);
}

void DialogManageRoutes::SaveDisplayRouting(NekoGui::Routing *conf) {
    conf->direct_ip = directIPTxt->toPlainText();
    conf->direct_domain = directDomainTxt->toPlainText();
    conf->proxy_ip = proxyIPTxt->toPlainText();
    conf->proxy_domain = proxyDomainTxt->toPlainText();
    conf->block_ip = blockIPTxt->toPlainText();
    conf->block_domain = blockDomainTxt->toPlainText();
    conf->def_outbound = ui->def_outbound->currentText();
    conf->custom = CACHE.custom_route;
    //
    conf->sniffing_mode = ui->sniffing_mode->currentIndex();
    conf->domain_strategy = ui->domainStrategyCombo->currentText();
    conf->outbound_domain_strategy = ui->outbound_domain_strategy->currentText();
    conf->use_dns_object = ui->use_dns_object->isChecked();
    conf->dns_object = ui->dns_object->toPlainText();
    conf->dns_routing = ui->dns_routing->isChecked();
    conf->remote_dns = ui->remote_dns->currentText();
    conf->remote_dns_strategy = ui->remote_dns_strategy->currentText();
    conf->direct_dns = ui->direct_dns->currentText();
    conf->direct_dns_strategy = ui->direct_dns_strategy->currentText();
    conf->dns_final_out = ui->dns_final_out->currentText();
}

QStringList DialogManageRoutes::availableRoutes() const {
    auto names = NekoGui::Routing::List();
    for (const auto &name: pendingRoutes.keys()) {
        if (!names.contains(name)) names.append(name);
    }
    for (const auto &name: removedRoutes) names.removeAll(name);
    return names;
}

std::shared_ptr<NekoGui::Routing> DialogManageRoutes::readRoute(const QString &name) const {
    if (removedRoutes.contains(name)) return {};
    if (auto pending = pendingRoutes.value(name)) return pending;
    auto route = std::make_shared<NekoGui::Routing>();
    route->load_control_must = true;
    route->fn = ROUTES_PREFIX + name;
    return route->Load() ? route : nullptr;
}

void DialogManageRoutes::on_load_save_clicked() {
    auto w = new QDialog(ui->load_save->window());
    w->setWindowTitle(tr("Routing profiles"));
    auto layout = new QVBoxLayout;
    w->setLayout(layout);
    auto lineEdit = new QLineEdit;
    layout->addWidget(lineEdit);
    auto list = new QListWidget;
    layout->addWidget(list);
    for (const auto &name: availableRoutes()) {
        list->addItem(name);
    }
    connect(list, &QListWidget::currentTextChanged, lineEdit, &QLineEdit::setText);
    auto bottom = new QHBoxLayout;
    layout->addLayout(bottom);
    auto load = new QPushButton;
    load->setText(tr("Load"));
    bottom->addWidget(load);
    auto save = new QPushButton;
    save->setText(tr("Save"));
    bottom->addWidget(save);
    auto remove = new QPushButton;
    remove->setText(tr("Remove"));
    bottom->addWidget(remove);
    auto cancel = new QPushButton;
    cancel->setText(tr("Cancel"));
    bottom->addWidget(cancel);
    connect(load, &QPushButton::clicked, w, [=] {
        const auto name = lineEdit->text();
        if (!availableRoutes().contains(name)) return;
        auto route = readRoute(name);
        if (route && QMessageBox::question(w, software_name, tr("Load routing: %1").arg(name) + "\n" +
                                                                 route->DisplayRouting()) == QMessageBox::Yes) {
            REFRESH_ACTIVE_ROUTING(name, route.get())
            w->accept();
        }
    });
    connect(save, &QPushButton::clicked, w, [=] {
        const auto name = lineEdit->text().trimmed();
        if (name.isEmpty() || name == "." || name == ".." || name.contains('/') || name.contains('\\')) {
            QMessageBox::warning(w, software_name, tr("Enter a routing profile name without path separators."));
            return;
        }
        auto route = std::make_shared<NekoGui::Routing>();
        SaveDisplayRouting(route.get());
        route->fn = ROUTES_PREFIX + name;
        if (QMessageBox::question(w, software_name, tr("Save routing: %1").arg(name) + "\n" +
                                                    route->DisplayRouting()) == QMessageBox::Yes) {
            removedRoutes.remove(name);
            pendingRoutes.insert(name, route);
            REFRESH_ACTIVE_ROUTING(name, route.get())
            w->accept();
        }
    });
    connect(remove, &QPushButton::clicked, w, [=] {
        const auto name = lineEdit->text();
        auto names = availableRoutes();
        if (!names.removeOne(name) || names.isEmpty()) return;
        if (QMessageBox::question(w, software_name, tr("Remove routing: %1").arg(name)) != QMessageBox::Yes) return;
        if (active_routing == name) {
            for (const auto &replacement: names) {
                auto route = readRoute(replacement);
                if (route) {
                    REFRESH_ACTIVE_ROUTING(replacement, route.get())
                    break;
                }
            }
            if (active_routing == name) {
                QMessageBox::warning(w, software_name, tr("Could not load a replacement routing profile."));
                return;
            }
        }
        pendingRoutes.remove(name);
        removedRoutes.insert(name);
        w->accept();
    });
    connect(cancel, &QPushButton::clicked, w, &QDialog::accept);
    connect(list, &QListWidget::itemDoubleClicked, this, [=](QListWidgetItem *item) {
        lineEdit->setText(item->text());
        emit load->clicked();
    });
    w->exec();
    w->deleteLater();
}
