#ifndef DIALOG_BASIC_SETTINGS_H
#define DIALOG_BASIC_SETTINGS_H

#include <QDialog>
#include <QJsonObject>
#include <QStringList>

class QLineEdit;
class QCheckBox;
class QComboBox;

namespace Ui {
    class DialogBasicSettings;
}

class DialogBasicSettings : public QDialog {
    Q_OBJECT

public:
    explicit DialogBasicSettings(QWidget *parent = nullptr);

    ~DialogBasicSettings();

    QWidget *takePage(const QString &name);
    bool validateSettings();
    QStringList saveSettings();

public slots:

    void accept();

private:
    Ui::DialogBasicSettings *ui;

    struct {
        QJsonObject extraCore;
        QString custom_inbound;
        QString iconFile;
        bool iconChanged = false;
        int builtInThemes = 0;
    } CACHE;

    QLineEdit *inboundUsername;
    QLineEdit *inboundPassword;
    QLineEdit *underlyingDns;
    QCheckBox *enableClashApi;
    QLineEdit *clashPort;
    QLineEdit *clashSecret;
#ifdef Q_OS_WIN
    QComboBox *proxyFormat;
#endif

private slots:
    void on_set_custom_icon_clicked();
};

#endif // DIALOG_BASIC_SETTINGS_H
