#pragma once

#include <QDialog>
#include "main/NekoGui.hpp"

QT_BEGIN_NAMESPACE
namespace Ui {
    class DialogHotkey;
}
QT_END_NAMESPACE

class DialogHotkey : public QDialog {
    Q_OBJECT

public:
    explicit DialogHotkey(QWidget *parent = nullptr);

    ~DialogHotkey() override;

    void saveSettings();

public slots:
    void accept() override;

private:
    Ui::DialogHotkey *ui;
};
