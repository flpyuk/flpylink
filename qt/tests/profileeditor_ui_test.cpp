#include "profileeditor.h"

#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QTabWidget>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    ProfileEditor editor(QString(), {});

    auto *tabs = editor.findChild<QTabWidget *>();
    if (!tabs || tabs->count() != 3)
        return 1;
    auto *password = editor.findChild<QLineEdit *>(QStringLiteral("passwordField"));
    auto *labels = editor.findChild<QLineEdit *>(QStringLiteral("labelsField"));
    if (!password || password->echoMode() != QLineEdit::Password)
        return 7;
    if (!labels || !labels->placeholderText().contains(QStringLiteral("生产")))
        return 8;
    if (tabs->tabText(0) != QStringLiteral("基本") ||
        tabs->tabText(1) != QStringLiteral("SSH") ||
        tabs->tabText(2) != QStringLiteral("RDP"))
        return 2;
    if (!tabs->isTabVisible(1) || tabs->isTabVisible(2))
        return 3;

    QComboBox *protocol = nullptr;
    for (auto *combo : editor.findChildren<QComboBox *>()) {
        if (combo->findText(QStringLiteral("SSH")) >= 0 &&
            combo->findText(QStringLiteral("RDP")) >= 0) {
            protocol = combo;
            break;
        }
    }
    if (!protocol)
        return 4;

    protocol->setCurrentText(QStringLiteral("RDP"));
    QApplication::processEvents();
    if (tabs->isTabVisible(1) || !tabs->isTabVisible(2))
        return 5;

    protocol->setCurrentText(QStringLiteral("VNC"));
    QApplication::processEvents();
    if (tabs->isTabVisible(1) || tabs->isTabVisible(2))
        return 6;
    return 0;
}