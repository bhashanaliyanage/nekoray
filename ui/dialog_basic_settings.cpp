#include "dialog_basic_settings.h"
#include "ui_dialog_basic_settings.h"

#include "3rdparty/qv2ray/v2/ui/widgets/editors/w_JsonEditor.hpp"
#include "fmt/Preset.hpp"
#include "ui/ThemeManager.hpp"
#include "main/GuiUtils.hpp"
#include "main/NekoGui.hpp"

#include <QStyleFactory>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QTimer>
#include <QSaveFile>
#include <QFormLayout>

class ExtraCoreWidget : public QWidget {
public:
    QString coreName;

    QLabel *label_name;
    MyLineEdit *lineEdit_path;
    QPushButton *pushButton_pick;

    explicit ExtraCoreWidget(QJsonObject *extraCore, const QString &coreName_,
                             QWidget *parent = nullptr)
        : QWidget(parent) {
        coreName = coreName_;
        label_name = new QLabel;
        label_name->setText(coreName);
        lineEdit_path = new MyLineEdit;
        lineEdit_path->setText(extraCore->value(coreName).toString());
        pushButton_pick = new QPushButton;
        pushButton_pick->setText(QObject::tr("Select"));
        auto layout = new QHBoxLayout;
        layout->addWidget(label_name);
        layout->addWidget(lineEdit_path);
        layout->addWidget(pushButton_pick);
        setLayout(layout);
        setContentsMargins(0, 0, 0, 0);
        //
        connect(pushButton_pick, &QPushButton::clicked, this, [=] {
            auto fn = QFileDialog::getOpenFileName(this, QObject::tr("Select"), QDir::currentPath(),
                                                   "", nullptr, QFileDialog::Option::ReadOnly);
            if (!fn.isEmpty()) {
                lineEdit_path->setText(fn);
            }
        });
        connect(lineEdit_path, &QLineEdit::textChanged, this, [=](const QString &newTxt) {
            extraCore->insert(coreName, newTxt);
        });
    }
};

DialogBasicSettings::DialogBasicSettings(QWidget *parent)
    : QDialog(parent), ui(new Ui::DialogBasicSettings) {
    ui->setupUi(this);
    ADD_ASTERISK(this);
    ui->label_15->setBuddy(ui->language);
    ui->label->setBuddy(ui->inbound_address);
    ui->inbound_socks_port_l->setBuddy(ui->inbound_socks_port);

    // Common

    ui->log_level->addItems(QStringLiteral("trace debug info warn error fatal panic").split(" "));
    ui->mux_protocol->addItems({"h2mux", "smux", "yamux"});

    auto options = new QWidget(ui->tabWidget);
    options->setObjectName("connection_options");
    auto form = new QFormLayout(options);
    inboundUsername = new MyLineEdit(options);
    inboundPassword = new MyLineEdit(options);
    inboundPassword->setEchoMode(QLineEdit::Password);
    inboundUsername->setText(NekoGui::dataStore->inbound_auth->username);
    inboundPassword->setText(NekoGui::dataStore->inbound_auth->password);
    form->addRow(tr("Inbound username"), inboundUsername);
    form->addRow(tr("Inbound password"), inboundPassword);
    underlyingDns = new MyLineEdit(options);
    underlyingDns->setText(NekoGui::dataStore->core_box_underlying_dns);
    form->addRow(tr("Override underlying DNS"), underlyingDns);
    enableClashApi = new QCheckBox(tr("Enable Clash API"), options);
    enableClashApi->setChecked(NekoGui::dataStore->core_box_clash_api > 0);
    form->addRow(enableClashApi);
    clashPort = new MyLineEdit(options);
    clashPort->setText(Int2String(std::abs(NekoGui::dataStore->core_box_clash_api)));
    form->addRow(tr("Clash API Listen Port"), clashPort);
    clashSecret = new MyLineEdit(options);
    clashSecret->setEchoMode(QLineEdit::Password);
    clashSecret->setText(NekoGui::dataStore->core_box_clash_api_secret);
    form->addRow(tr("Clash API Secret"), clashSecret);
#ifdef Q_OS_WIN
    proxyFormat = new QComboBox(options);
    proxyFormat->addItems(Preset::Windows::system_proxy_format);
    proxyFormat->setCurrentIndex(proxyFormat->findText(NekoGui::dataStore->system_proxy_format));
    form->addRow(tr("System proxy format"), proxyFormat);
#endif
    ui->tabWidget->addTab(options, tr("Connection options"));

    D_LOAD_STRING(inbound_address)
    D_LOAD_COMBO_STRING(log_level)
    CACHE.custom_inbound = NekoGui::dataStore->custom_inbound;
    D_LOAD_INT(inbound_socks_port)
    D_LOAD_INT(test_concurrent)
    D_LOAD_INT(test_download_timeout)
    D_LOAD_STRING(test_latency_url)
    D_LOAD_STRING(test_download_url)
    D_LOAD_BOOL(old_share_link_format)

    connect(ui->custom_inbound_edit, &QPushButton::clicked, this, [=] {
        C_EDIT_JSON_ALLOW_EMPTY(custom_inbound, ui->custom_inbound_edit->window())
    });

    // Style
    ui->connection_statistics_box->setDisabled(true);
    //
    D_LOAD_BOOL(check_include_pre)
    D_LOAD_BOOL(connection_statistics)
    D_LOAD_BOOL(start_minimal)
    D_LOAD_INT(max_log_line)
    //
    if (NekoGui::dataStore->traffic_loop_interval == 500) {
        ui->rfsh_r->setCurrentIndex(0);
    } else if (NekoGui::dataStore->traffic_loop_interval == 1000) {
        ui->rfsh_r->setCurrentIndex(1);
    } else if (NekoGui::dataStore->traffic_loop_interval == 2000) {
        ui->rfsh_r->setCurrentIndex(2);
    } else if (NekoGui::dataStore->traffic_loop_interval == 3000) {
        ui->rfsh_r->setCurrentIndex(3);
    } else if (NekoGui::dataStore->traffic_loop_interval == 5000) {
        ui->rfsh_r->setCurrentIndex(4);
    } else {
        ui->rfsh_r->setCurrentIndex(5);
    }
    //
    ui->language->setCurrentIndex(NekoGui::dataStore->language);
    CACHE.builtInThemes = ui->theme->count();
    ui->theme->addItems(QStyleFactory::keys());
    //
    bool ok;
    auto themeId = NekoGui::dataStore->theme.toInt(&ok);
    if (ok) {
        ui->theme->setCurrentIndex(themeId);
    } else {
        ui->theme->setCurrentText(NekoGui::dataStore->theme);
    }
    //
    // Subscription

    ui->user_agent->setText(NekoGui::dataStore->user_agent);
    ui->user_agent->setPlaceholderText(NekoGui::dataStore->GetUserAgent(true));
    D_LOAD_BOOL(sub_use_proxy)
    D_LOAD_BOOL(sub_clear)
    D_LOAD_BOOL(sub_insecure)
    D_LOAD_INT_ENABLE(sub_auto_update, sub_auto_update_enable)

    // Core

    ui->groupBox_core->setTitle(software_core_name);
    //
    CACHE.extraCore = QString2QJsonObject(NekoGui::dataStore->extraCore->core_map);
    if (!CACHE.extraCore.contains("naive")) CACHE.extraCore.insert("naive", "");
    if (!CACHE.extraCore.contains("hysteria2")) CACHE.extraCore.insert("hysteria2", "");
    if (!CACHE.extraCore.contains("tuic")) CACHE.extraCore.insert("tuic", "");
    //
    auto extra_core_layout = ui->extra_core_box_scrollAreaWidgetContents->layout();
    for (const auto &s: CACHE.extraCore.keys()) {
        extra_core_layout->addWidget(new ExtraCoreWidget(&CACHE.extraCore, s));
    }
    //
    connect(ui->extra_core_add, &QPushButton::clicked, this, [=] {
        bool ok;
        auto s = QInputDialog::getText(ui->extra_core_add->window(), tr("Add"),
                                       tr("Please input the core name."),
                                       QLineEdit::Normal, "", &ok)
                     .trimmed();
        if (s.isEmpty() || !ok) return;
        if (CACHE.extraCore.contains(s)) return;
        extra_core_layout->addWidget(new ExtraCoreWidget(&CACHE.extraCore, s));
        CACHE.extraCore.insert(s, "");
    });
    connect(ui->extra_core_del, &QPushButton::clicked, this, [=] {
        bool ok;
        auto s = QInputDialog::getItem(ui->extra_core_del->window(), tr("Delete"),
                                       tr("Please select the core name."),
                                       CACHE.extraCore.keys(), 0, false, &ok);
        if (s.isEmpty() || !ok) return;
        for (int i = 0; i < extra_core_layout->count(); i++) {
            auto item = extra_core_layout->itemAt(i);
            auto ecw = dynamic_cast<ExtraCoreWidget *>(item->widget());
            if (ecw != nullptr && ecw->coreName == s) {
                ecw->deleteLater();
                CACHE.extraCore.remove(s);
                return;
            }
        }
    });

    // Mux
    D_LOAD_INT(mux_concurrency)
    D_LOAD_COMBO_STRING(mux_protocol)
    D_LOAD_BOOL(mux_padding)
    D_LOAD_BOOL(mux_default_on)

    // Security

    ui->utlsFingerprint->addItems(Preset::SingBox::UtlsFingerPrint);

    D_LOAD_BOOL(skip_cert)
    ui->utlsFingerprint->setCurrentText(NekoGui::dataStore->utlsFingerprint);
}

DialogBasicSettings::~DialogBasicSettings() {
    delete ui;
}

QWidget *DialogBasicSettings::takePage(const QString &name) {
    auto page = ui->tabWidget->findChild<QWidget *>(name);
    ui->tabWidget->removeTab(ui->tabWidget->indexOf(page));
    return page;
}

bool DialogBasicSettings::validateSettings() {
    if (!enableClashApi->isChecked() || IsValidPort(clashPort->text().toInt())) return true;
    QMessageBox::warning(clashPort->window(), tr("Settings"), tr("Enter a Clash API port between 1 and 65535."));
    return false;
}

void DialogBasicSettings::accept() {
    if (!validateSettings()) return;
    MW_dialog_message(Dialog_DialogBasicSettings, saveSettings().join(","));
    QDialog::accept();
}

QStringList DialogBasicSettings::saveSettings() {
    QStringList changes{"UpdateDataStore"};
    if (NekoGui::dataStore->language != ui->language->currentIndex()) changes << "NeedRestart";
    NekoGui::dataStore->inbound_auth->username = inboundUsername->text();
    NekoGui::dataStore->inbound_auth->password = inboundPassword->text();
    NekoGui::dataStore->core_box_underlying_dns = underlyingDns->text();
    NekoGui::dataStore->core_box_clash_api = clashPort->text().toInt() * (enableClashApi->isChecked() ? 1 : -1);
    NekoGui::dataStore->core_box_clash_api_secret = clashSecret->text();
#ifdef Q_OS_WIN
    if (proxyFormat->currentIndex() >= 0) NekoGui::dataStore->system_proxy_format = proxyFormat->currentText();
#endif
    const int themeIndex = ui->theme->currentIndex();
    const auto theme = themeIndex >= 0 && themeIndex < CACHE.builtInThemes
                           ? Int2String(themeIndex) : ui->theme->currentText();
    if (themeIndex >= 0 && theme != NekoGui::dataStore->theme) {
        themeManager->ApplyTheme(theme);
        NekoGui::dataStore->theme = theme;
    }
    if (CACHE.iconChanged) {
        const auto iconPath = "./" + software_name.toLower() + ".png";
        bool saved;
        if (CACHE.iconFile.isEmpty()) {
            saved = !QFile::exists(iconPath) || QFile::remove(iconPath);
        } else {
            QSaveFile file(iconPath);
            saved = file.open(QIODevice::WriteOnly) && QImage(CACHE.iconFile).save(&file, "PNG") && file.commit();
        }
        if (saved) changes << "UpdateIcon";
        else MessageBoxWarning(tr("Custom icon"), tr("Could not save the icon."));
    }
    // Common

    D_SAVE_STRING(inbound_address)
    D_SAVE_COMBO_STRING(log_level)
    NekoGui::dataStore->custom_inbound = CACHE.custom_inbound;
    D_SAVE_INT(inbound_socks_port)
    D_SAVE_INT(test_concurrent)
    D_SAVE_INT(test_download_timeout)
    D_SAVE_STRING(test_latency_url)
    D_SAVE_STRING(test_download_url)
    D_SAVE_BOOL(old_share_link_format)

    // Style

    NekoGui::dataStore->language = ui->language->currentIndex();
    D_SAVE_BOOL(connection_statistics)
    D_SAVE_BOOL(check_include_pre)
    D_SAVE_BOOL(start_minimal)
    D_SAVE_INT(max_log_line)

    if (NekoGui::dataStore->max_log_line <= 0) {
        NekoGui::dataStore->max_log_line = 200;
    }

    if (ui->rfsh_r->currentIndex() == 0) {
        NekoGui::dataStore->traffic_loop_interval = 500;
    } else if (ui->rfsh_r->currentIndex() == 1) {
        NekoGui::dataStore->traffic_loop_interval = 1000;
    } else if (ui->rfsh_r->currentIndex() == 2) {
        NekoGui::dataStore->traffic_loop_interval = 2000;
    } else if (ui->rfsh_r->currentIndex() == 3) {
        NekoGui::dataStore->traffic_loop_interval = 3000;
    } else if (ui->rfsh_r->currentIndex() == 4) {
        NekoGui::dataStore->traffic_loop_interval = 5000;
    } else {
        NekoGui::dataStore->traffic_loop_interval = 0;
    }

    // Subscription

    if (ui->sub_auto_update_enable->isChecked()) {
        TM_auto_update_subsctiption_Reset_Minute(ui->sub_auto_update->text().toInt());
    } else {
        TM_auto_update_subsctiption_Reset_Minute(0);
    }

    NekoGui::dataStore->user_agent = ui->user_agent->text();
    D_SAVE_BOOL(sub_use_proxy)
    D_SAVE_BOOL(sub_clear)
    D_SAVE_BOOL(sub_insecure)
    D_SAVE_INT_ENABLE(sub_auto_update, sub_auto_update_enable)

    // Core

    NekoGui::dataStore->extraCore->core_map = QJsonObject2QString(CACHE.extraCore, true);

    // Mux
    D_SAVE_INT(mux_concurrency)
    D_SAVE_COMBO_STRING(mux_protocol)
    D_SAVE_BOOL(mux_padding)
    D_SAVE_BOOL(mux_default_on)

    // Security

    D_SAVE_BOOL(skip_cert)
    NekoGui::dataStore->utlsFingerprint = ui->utlsFingerprint->currentText();

    // 关闭连接统计，停止刷新前清空记录。
    if (NekoGui::dataStore->traffic_loop_interval == 0 || !NekoGui::dataStore->connection_statistics) {
        MW_dialog_message("", "ClearConnectionList");
    }

    return changes;
}

// slots

void DialogBasicSettings::on_set_custom_icon_clicked() {
    auto title = ui->set_custom_icon->text();
    auto parent = ui->set_custom_icon->window();
    auto c = QMessageBox::question(parent, title, tr("Please select a PNG file."),
                                   tr("Select"), tr("Reset"), tr("Cancel"), 2, 2);
    if (c == 0) {
        auto fn = QFileDialog::getOpenFileName(parent, QObject::tr("Select"), QDir::currentPath(),
                                               "*.png", nullptr, QFileDialog::Option::ReadOnly);
        if (fn.isEmpty()) return;
        QImage img(fn);
        if (img.isNull() || img.height() != img.width()) {
            MessageBoxWarning(title, tr("Please select a valid square image."));
            return;
        }
        CACHE.iconFile = fn;
    } else if (c == 1) {
        CACHE.iconFile.clear();
    } else {
        return;
    }
    CACHE.iconChanged = true;
}
