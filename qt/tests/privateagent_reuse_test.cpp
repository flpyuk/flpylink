#include "privateagent.h"
#include "sshagentenvironment.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>

static int run(const QString &app, const QStringList &args, const QProcessEnvironment &env)
{
    QProcess p;
    p.setProcessEnvironment(env);
    p.start(app, args);
    if (!p.waitForStarted(2000) || !p.waitForFinished(5000)) return -20;
    return p.exitCode();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    if (!temp.isValid()) return 1;
    const QString key = QDir(temp.path()).filePath(QStringLiteral("example_ed25519"));
    const QString gen = QStandardPaths::findExecutable(QStringLiteral("ssh-keygen"));
    const QString add = QStandardPaths::findExecutable(QStringLiteral("ssh-add"));
    if (gen.isEmpty() || add.isEmpty()) return 2;
    if (run(gen, {QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("ed25519"),
                 QStringLiteral("-N"), QString(), QStringLiteral("-f"), key},
            QProcessEnvironment::systemEnvironment())) return 3;

    qputenv("SSH_AUTH_SOCK", QByteArrayLiteral("/not-an-agent/external"));
    QByteArray socket;
    {
        PrivateAgent agent;
        if (!agent.start() || !agent.isRunning()) return 4;
        socket = agent.socket();
        if (socket.isEmpty() || socket == QByteArrayLiteral("/not-an-agent/external")) return 5;
        if (qgetenv("SSH_AUTH_SOCK") != socket) return 6;
        if (RemminaQtSshAgent::socketForSshChild(1) != socket) return 7;
        if (RemminaQtSshAgent::socketForSshChild(2) != QByteArrayLiteral("/not-an-agent/external")) return 8;
        QProcessEnvironment child = QProcessEnvironment::systemEnvironment();
        if (run(add, {QStringLiteral("-q"), key}, child)) return 9;
        if (run(add, {QStringLiteral("-l")}, child)) return 10;
        // Password-only SFTP temporarily suppresses the ambient agent, but a
        // private-key SSH tab must still be able to access its own agent.
        RemminaQtSshAgent::acquirePasswordSftpSuppression();
        if (qEnvironmentVariableIsSet("SSH_AUTH_SOCK")) return 11;
        if (RemminaQtSshAgent::socketForSshChild(1) != socket) return 12;
        RemminaQtSshAgent::releasePasswordSftpSuppression();
        if (qgetenv("SSH_AUTH_SOCK") != socket) return 13;
    }
    if (qgetenv("SSH_AUTH_SOCK") != QByteArrayLiteral("/not-an-agent/external")) return 14;
    // Agent lifetime is strictly scoped to the owner process.
    QProcessEnvironment old = QProcessEnvironment::systemEnvironment();
    old.insert(QStringLiteral("SSH_AUTH_SOCK"), QString::fromLocal8Bit(socket));
    if (run(add, {QStringLiteral("-l")}, old) == 0) return 15;
    return 0;
}
