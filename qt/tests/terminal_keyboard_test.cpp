#include <qtermwidget.h>

#include <QApplication>
#include <QCoreApplication>
#include <QFile>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QString keytabPath = QCoreApplication::applicationDirPath()
        + QStringLiteral("/kb-layouts/default.keytab");
    QFile keytab(keytabPath);
    if (!keytab.open(QIODevice::ReadOnly | QIODevice::Text)) return 1;
    const QByteArray text = keytab.readAll();
    if (!text.contains("key Up") || !text.contains("key Down")
        || !text.contains("key Left") || !text.contains("key Right")) return 2;
    if (!text.contains("key End") || !text.contains("+KeyPad")) return 3;

    QTermWidget terminal(0);
    terminal.setKeyBindings(QStringLiteral("default"));
    if (!QTermWidget::availableKeyBindings().contains(QStringLiteral("default"))) return 4;
    if (terminal.keyBindings() != QStringLiteral("default")) return 5;
    return 0;
}
