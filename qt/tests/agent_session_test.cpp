#include "sshsessionpage.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>
#include <QThread>

static bool waitForText(SshSessionPage &page, const QString &needle)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        if (page.visibleTerminalText().contains(needle))
            return true;
        QThread::msleep(10);
    }
    return false;
}

static bool waitForStopped(SshSessionPage &page)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 3000) {
        QCoreApplication::processEvents();
        if (!page.agentSessionRunning())
            return true;
        QThread::msleep(10);
    }
    return false;
}

int main(int argc, char **argv)
{
    const QString root = QDir::temp().filePath(
        QStringLiteral("remmina-qt-agent-session-%1").arg(QCoreApplication::applicationPid()));
    QDir().mkpath(root);
    const QString fakeSsh = root + QStringLiteral("/fake-ssh.sh");
    QFile script(fakeSsh);
    if (!script.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream out(&script);
    out << "#!/bin/sh\n"
           "i=1\n"
           "while [ $i -le 40 ]; do printf 'OLD_MARKER_%02d\\n' \"$i\"; i=$((i+1)); done\n"
           "printf 'VISIBLE_AGENT_READY\\n'\n"
           "while IFS= read -r line; do\n"
           "  [ \"$line\" = '__QUIT__' ] && exit 0\n"
           "  printf 'ECHO:%s\\n' \"$line\"\n"
           "done\n";
    script.close();
    QFile::setPermissions(fakeSsh, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                   QFileDevice::ExeOwner);
    qputenv("REMMINA_QT_SSH", fakeSsh.toUtf8());

    QApplication app(argc, argv);
    RemminaProfile profile;
    profile.name = QStringLiteral("Agent Session Test");
    profile.protocol = QStringLiteral("SSH");
    profile.server = QStringLiteral("example.invalid");
    profile.username = QStringLiteral("tester");
    profile.sshAuth = 1;

    SshSessionPage page(profile);
    page.resize(720, 320);
    page.show();
    if (!waitForText(page, QStringLiteral("VISIBLE_AGENT_READY")))
        return 2;

    const QString visible = page.visibleTerminalText();
    if (visible.contains(QStringLiteral("OLD_MARKER_01")))
        return 3;
    if (!visible.contains(QStringLiteral("VISIBLE_AGENT_READY")))
        return 4;

    page.setInputOwner(QStringLiteral("user"));
    if (page.sendAgentText(QStringLiteral("must not be sent")) ||
        page.sendAgentKey(QStringLiteral("Enter"))) return 13;
    page.setInputOwner(QStringLiteral("mcp"));
    if (!page.sendAgentText(QStringLiteral("hello agent")))
        return 5;
    if (!page.sendAgentKey(QStringLiteral("Enter")))
        return 6;
    if (!waitForText(page, QStringLiteral("ECHO:hello agent")))
        return 7;
    if (!page.sendAgentKey(QStringLiteral("Ctrl+C")))
        return 8;
    if (page.sendAgentKey(QStringLiteral("DefinitelyNotAKey")))
        return 9;

    // End the fake SSH process explicitly. The test is about agent I/O, not
    // terminal teardown, and leaving the helper blocked in read(2) makes the
    // QTermWidget/KPty destructor path dependent on the CI image version.
    if (!page.sendAgentText(QStringLiteral("__QUIT__")))
        return 10;
    if (!page.sendAgentKey(QStringLiteral("Enter")))
        return 11;
    if (!waitForStopped(page))
        return 12;

    QDir(root).removeRecursively();
    return 0;
}
