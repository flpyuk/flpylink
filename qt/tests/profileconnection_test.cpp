#include "profileconnection.h"
#include "profileproxy.h"
#include "sshagentenvironment.h"

#include <QCoreApplication>
#include <QProcessEnvironment>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    RemminaProfile profile;
    profile.filePath = QStringLiteral("/tmp/remmina-qt-test-profile.remmina");
    profile.name = QStringLiteral("Test");
    profile.protocol = QStringLiteral("SSH");
    profile.server = QStringLiteral("example.invalid:2222");
    profile.username = QStringLiteral("tester");
    profile.sshAuth = 0;
    profile.sshCompression = true;

    QString error;
    const QStringList ssh = sshArgumentsForProfile(profile, false, &error);
    if (!error.isEmpty() || ssh.isEmpty()) return 1;
    if (!ssh.contains(QStringLiteral("-p")) || !ssh.contains(QStringLiteral("2222"))) return 2;
    if (!ssh.contains(QStringLiteral("-l")) || !ssh.contains(QStringLiteral("tester"))) return 3;
    if (ssh.constLast() != QStringLiteral("example.invalid")) return 4;

    qputenv("REMMINA_SECRET_KEY", QByteArrayLiteral("must-not-leak"));
    const QProcessEnvironment env = sshEnvironmentForProfile(profile);
    if (env.contains(QStringLiteral("REMMINA_SECRET_KEY"))) return 5;
    if (env.value(QStringLiteral("REMMINA_PROFILE_PATH")) != profile.filePath) return 6;
    if (env.value(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT")) != QStringLiteral("1")) return 7;

    const QString quoted = shellQuote(QStringLiteral("a'b c"));
    if (quoted != QStringLiteral("'a'\\''b c'")) return 8;

    const QString remote = scpRemoteTarget(profile, QStringLiteral("/tmp/a b"), &error);
    if (!error.isEmpty() || remote != QStringLiteral("example.invalid:/tmp/a b")) return 9;

    const QString key = QStringLiteral("SSH_AUTH_SOCK");
    qputenv("SSH_AUTH_SOCK", QByteArrayLiteral("/test/desktop"));
    RemminaQtSshAgent::installPrivateAgent(QByteArrayLiteral("/test/private"));
    for (int auth : {0, 5}) {
        profile.sshAuth = auth;
        if (sshEnvironmentForProfile(profile).contains(key)) return 11;
    }
    profile.sshAuth = 2;
    if (sshEnvironmentForProfile(profile).value(key) != QStringLiteral("/test/desktop")) return 12;
    profile.sshAuth = 1;
    if (sshEnvironmentForProfile(profile).value(key) != QStringLiteral("/test/private")) return 13;
    RemminaQtSshAgent::uninstallPrivateAgent();

    profile.sshProxyCommand = "old-command";
    profile.proxy = "direct";
    if (!sshArgumentsForProfile(profile).contains("ProxyCommand=none")) return 14;
    profile.proxy = "socks5://127.0.0.1:1080";
    if (!scpArgumentsForProfile(profile).join(' ').contains("SOCKS5-CONNECT:127.0.0.1:1080:example.invalid:2222")) return 15;
    profile.proxy = "http://proxy.example:3128";
    if (!sshArgumentsForProfile(profile).join(' ').contains("PROXY:proxy.example:example.invalid:2222,proxyport=3128")) return 16;
    for (const auto *invalid : {"http://user:pw@host:80", "http://proxy:0", "http://proxy:80/path",
                                "socks5://proxy:1080?test", "http://proxy", "http://host:80;false"}) {
        profile.proxy = QString::fromLatin1(invalid);
        if (ProfileProxy{profile.proxy}.valid() || !sshArgumentsForProfile(profile).contains("ProxyCommand=false")) return 17;
    }
    profile.protocol = QStringLiteral("RDP");
    if (profileSupportsSsh(profile)) return 10;
    return 0;
}
