#include "privateagent.h"
#include "sftpauthscope.h"
#include "sftpauthworker.h"
#include "sshagentenvironment.h"

#include <KProtocolInfo>
#include <QCoreApplication>
#include <QLibrary>
#include <QLocalServer>
#include <QTemporaryDir>

// No login or desktop agent is needed. The real-process and real-network
// case is exercised separately by run-sftp-transfers-loopback.sh.
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const auto alias = KProtocolInfo::exec(QStringLiteral("flpylink-agent"));
    const auto native = SftpAuthWorker::nativeWorker();
    if (alias.isEmpty() || native.isEmpty() ||
        alias != KProtocolInfo::exec(QStringLiteral("flpylink-password")) ||
        QFileInfo(alias).canonicalPath() != QCoreApplication::applicationDirPath() + QStringLiteral("/kf6/kio"))
        return 1;
    if (QFileInfo(native).canonicalFilePath() != QFileInfo(KProtocolInfo::exec(QStringLiteral("sftp"))).canonicalFilePath())
        return 2;
    if (!QLibrary::resolve(alias, "kdemain") || !QLibrary::resolve(native, "kdemain")) return 3;

    const QUrl source(QStringLiteral("sftp://dev@[::1]:2201/测试%20%23"));
    for (int auth : {0, 1, 2, 3, 4, 5}) {
        auto worker = SftpAuthScope::workerUrl(source, auth, true);
        const auto expected = auth == 2 ? QStringLiteral("flpylink-agent")
            : auth == 0 || auth == 5 ? QStringLiteral("flpylink-password") : QStringLiteral("sftp");
        if (worker.scheme() != expected) return 4;
        worker.setPassword(QStringLiteral("test-only"));
        if (SftpAuthScope::publicUrl(worker) != source) return 5;
    }
    const QUrl ftp(QStringLiteral("ftp://example.invalid/"));
    if (SftpAuthScope::workerUrl(ftp, 2, true) != ftp ||
        SftpAuthScope::workerUrl(source, 2, false) != source) return 6;

    for (const auto &url : {ftp, source}) {
        auto routed = SftpAuthScope::workerUrl(url, 2, true, "socks5://proxy.invalid:1080");
        if (routed.scheme() != "flpy-" + url.scheme() || KProtocolInfo::exec(routed.scheme()).isEmpty()) return 21;
        routed.setPassword(QStringLiteral("fixture-only"));
        if (SftpAuthScope::publicUrl(routed) != url) return 22;
    }
    QTemporaryDir root;
    QLocalServer fake;
    if (!root.isValid() || !fake.listen(root.filePath(QStringLiteral("desktop")))) return 7;
    const QByteArray desktop = QFile::encodeName(fake.fullServerName());
    qputenv("SSH_AUTH_SOCK", desktop);
    {
        PrivateAgent agent;
        if (!agent.start() || agent.socket() == desktop) return 8;
        if (SftpAuthWorker::selectAgent("wrong") || qgetenv("SSH_AUTH_SOCK") != agent.socket()) return 9;
        if (!SftpAuthWorker::selectAgent("flpylink-agent") || qgetenv("SSH_AUTH_SOCK") != desktop) return 10;
        if (!SftpAuthWorker::selectAgent("flpylink-password") || qEnvironmentVariableIsSet("SSH_AUTH_SOCK"))
            return 11;
        if (RemminaQtSshAgent::socketForSshChild(1) != agent.socket() ||
            RemminaQtSshAgent::socketForSshChild(2) != desktop) return 12;
    }
    if (qgetenv("SSH_AUTH_SOCK") != desktop || !QFileInfo::exists(fake.fullServerName())) return 13;
    qunsetenv("SSH_AUTH_SOCK");
    {
        PrivateAgent agent;
        if (!agent.start() || SftpAuthWorker::selectAgent("flpylink-agent")) return 14;
    }
    return 0;
}
