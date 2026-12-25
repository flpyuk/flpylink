#include "profileconnection.h"
#include "profileproxy.h"

#include "profiledocument.h"
#include "sshagentenvironment.h"
#include "protocolhelpers.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

namespace {
bool loadProfile(const QString &path, RemminaProfile *profile)
{
    ProfileDocument document;
    if (!profile || !document.load(path))
        return false;

    profile->filePath = path;
    profile->name = document.value(QStringLiteral("name"));
    if (profile->name.isEmpty())
        profile->name = QFileInfo(path).baseName();
    profile->group = document.value(QStringLiteral("group"));
    profile->labels = document.value(QStringLiteral("labels"));
    profile->server = document.value(QStringLiteral("server"));
    profile->protocol = document.value(QStringLiteral("protocol"));
    profile->username = document.value(QStringLiteral("username"));
    profile->sshAuth = document.value(QStringLiteral("ssh_auth")).toInt();
    profile->sshPrivateKey = document.value(QStringLiteral("ssh_privatekey"));
    profile->sshCertFile = document.value(QStringLiteral("ssh_certfile"));
    profile->proxy = document.value(QStringLiteral("flpylink_proxy"));
    profile->sshProxyCommand = document.value(QStringLiteral("ssh_proxycommand"));
    profile->sshCompression = document.value(QStringLiteral("ssh_compression")).toInt() != 0;
    profile->sshStrictHostKeyCheck =
        document.value(QStringLiteral("ssh_stricthostkeycheck")).toInt() != 0;
    profile->sshForwardX11 = document.value(QStringLiteral("ssh_forward_x11")).toInt() != 0;
    profile->sshTunnelEnabled = document.value(QStringLiteral("ssh_tunnel_enabled")).toInt() != 0;
    profile->lastUsed = QFileInfo(path).lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
    return true;
}

QStringList profileDirectories()
{
    QStringList dirs = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation, QStringLiteral("remmina"),
        QStandardPaths::LocateDirectory);
    const QString fallback = QDir::homePath() + QStringLiteral("/.local/share/remmina");
    if (QDir(fallback).exists() && !dirs.contains(fallback))
        dirs.append(fallback);
    return dirs;
}

QStringList commonSshOptions(const RemminaProfile &profile, QString *error)
{
    const RemoteEndpoint endpoint = parseRemoteEndpoint(profile.server, 22);
    if (!endpoint.valid) {
        if (error)
            *error = QStringLiteral("Profile has no valid SSH server endpoint");
        return {};
    }

    QStringList args;
    if (!profile.username.trimmed().isEmpty())
        args << QStringLiteral("-l") << profile.username.trimmed();
    if (profile.sshCompression)
        args << QStringLiteral("-C");
    if (profile.sshForwardX11)
        args << QStringLiteral("-X");
    args << QStringLiteral("-o")
         << (profile.sshStrictHostKeyCheck
                 ? QStringLiteral("StrictHostKeyChecking=yes")
                 : QStringLiteral("StrictHostKeyChecking=accept-new"));
    args << QStringLiteral("-o") << QStringLiteral("NumberOfPasswordPrompts=1");
    const auto proxy = ProfileProxy{profile.proxy}.sshCommand(profile.server, profile.sshProxyCommand);
    if (!proxy.isEmpty())
        args << QStringLiteral("-o")
             << (QStringLiteral("ProxyCommand=") + proxy);
    if (profile.sshAuth == 1 && !profile.sshPrivateKey.trimmed().isEmpty())
        args << QStringLiteral("-i") << profile.sshPrivateKey.trimmed();
    if (!profile.sshCertFile.trimmed().isEmpty())
        args << QStringLiteral("-o")
             << (QStringLiteral("CertificateFile=") + profile.sshCertFile.trimmed());

    switch (profile.sshAuth) {
    case 0:
        args << QStringLiteral("-o")
             << QStringLiteral("PreferredAuthentications=password,keyboard-interactive");
        break;
    case 4:
        args << QStringLiteral("-o") << QStringLiteral("GSSAPIAuthentication=yes");
        break;
    case 5:
        args << QStringLiteral("-o")
             << QStringLiteral("PreferredAuthentications=keyboard-interactive,password");
        break;
    default:
        break;
    }
    return args;
}

QString remoteHostForScp(const QString &host)
{
    return host.contains(QLatin1Char(':'))
        ? QStringLiteral("[") + host + QStringLiteral("]")
        : host;
}
} // namespace

QVector<RemminaProfile> discoverRemminaProfiles()
{
    QVector<RemminaProfile> profiles;
    QSet<QString> seen;
    for (const QString &dirPath : profileDirectories()) {
        const QDir dir(dirPath);
        for (const QString &fileName : dir.entryList({QStringLiteral("*.remmina")}, QDir::Files)) {
            const QString path = dir.absoluteFilePath(fileName);
            const QString canonical = QFileInfo(path).canonicalFilePath();
            if (!canonical.isEmpty() && seen.contains(canonical))
                continue;
            if (!canonical.isEmpty())
                seen.insert(canonical);
            RemminaProfile profile;
            if (loadProfile(path, &profile))
                profiles.push_back(std::move(profile));
        }
    }
    std::sort(profiles.begin(), profiles.end(), [](const auto &a, const auto &b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return profiles;
}

bool findRemminaProfile(const QString &selector, RemminaProfile *profile, QString *error)
{
    if (!profile || selector.trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("A profile name or path is required");
        return false;
    }

    const QString trimmed = selector.trimmed();
    const QFileInfo direct(trimmed);
    if (direct.isFile() && direct.suffix().compare(QStringLiteral("remmina"), Qt::CaseInsensitive) == 0) {
        if (loadProfile(direct.absoluteFilePath(), profile))
            return true;
        if (error)
            *error = QStringLiteral("Unable to read the selected profile");
        return false;
    }
    const QVector<RemminaProfile> profiles = discoverRemminaProfiles();
    QVector<RemminaProfile> exact;
    QVector<RemminaProfile> folded;
    for (const RemminaProfile &candidate : profiles) {
        const QString base = QFileInfo(candidate.filePath).baseName();
        if (candidate.name == trimmed || base == trimmed)
            exact.push_back(candidate);
        else if (candidate.name.compare(trimmed, Qt::CaseInsensitive) == 0 ||
                 base.compare(trimmed, Qt::CaseInsensitive) == 0)
            folded.push_back(candidate);
    }

    const QVector<RemminaProfile> &matches = exact.isEmpty() ? folded : exact;
    if (matches.size() == 1) {
        *profile = matches.constFirst();
        return true;
    }
    if (error) {
        *error = matches.isEmpty()
            ? QStringLiteral("Profile not found: %1").arg(trimmed)
            : QStringLiteral("Profile selector is ambiguous: %1 (%2 matches)")
                  .arg(trimmed).arg(matches.size());
    }
    return false;
}

bool profileSupportsSsh(const RemminaProfile &profile)
{
    return profile.protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0 ||
           profile.protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0;
}

QString profileAuthenticationName(int sshAuth)
{
    switch (sshAuth) {
    case 0: return QStringLiteral("password");
    case 1: return QStringLiteral("private-key");
    case 2: return QStringLiteral("ssh-agent");
    case 3: return QStringLiteral("automatic-public-key");
    case 4: return QStringLiteral("gssapi");
    case 5: return QStringLiteral("keyboard-interactive");
    default: return QStringLiteral("automatic");
    }
}

CredentialStoreStatus credentialStoreStatus(const QString &backendOverride)
{
    CredentialStoreStatus status;
    const QString helper = askpassHelperPath();
    if (!QFileInfo::exists(helper))
        return status;

    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!backendOverride.trimmed().isEmpty())
        env.insert(QStringLiteral("REMMINA_CREDENTIAL_BACKEND"), backendOverride.trimmed());
    process.setProcessEnvironment(env);
    process.start(helper, {QStringLiteral("--backend-status")});
    if (!process.waitForStarted(2000) || !process.waitForFinished(4000) ||
        process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
        return status;

    status.helperAvailable = true;
    const QString output = QString::fromUtf8(process.readAllStandardOutput());
    for (const QString &line : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (equals <= 0) continue;
        const QString key = line.left(equals).trimmed();
        const QString value = line.mid(equals + 1).trimmed();
        if (key == QStringLiteral("selected")) status.selected = value;
        else if (key == QStringLiteral("active")) status.active = value;
        else if (key == QStringLiteral("usable")) status.usable = value == QStringLiteral("1");
        else if (key == QStringLiteral("kwallet")) status.kwallet = value;
        else if (key == QStringLiteral("secret-service")) status.secretService = value;
        else if (key == QStringLiteral("keychain")) status.keychain = value;
    }
    return status;
}

QString credentialStoreStatusText(const CredentialStoreStatus &status)
{
    if (!status.helperAvailable)
        return QStringLiteral("凭据 helper 不可用；无法读取或保存密码。");

    auto backendLabel = [](const QString &value) {
        if (value == QStringLiteral("kwallet")) return QStringLiteral("KDE Wallet");
        if (value == QStringLiteral("secret-service")) return QStringLiteral("GNOME Secret Service");
        return QStringLiteral("自动选择");
    };
    auto stateLabel = [](const QString &value) {
        if (value == QStringLiteral("ready")) return QStringLiteral("可访问");
        if (value == QStringLiteral("locked")) return QStringLiteral("已锁定");
        if (value == QStringLiteral("available")) return QStringLiteral("可用（锁定状态未知）");
        return QStringLiteral("不可用");
    };

    if (status.active == QStringLiteral("keychain")) {
        return QStringLiteral("macOS 钥匙串：%1\n\n%2").arg(stateLabel(status.keychain),
            status.usable ? QStringLiteral("是否允许读取单条凭据，由钥匙串的访问控制决定。")
                          : QStringLiteral("请在本机解锁登录钥匙串后重试。"));
    }

    return QStringLiteral("当前：%1（%2）\nKDE Wallet：%3\nGNOME Secret Service：%4\n\n%5")
        .arg(backendLabel(status.active),
             status.usable ? QStringLiteral("可直接读取凭据") : QStringLiteral("当前不可直接读取凭据"),
             stateLabel(status.kwallet), stateLabel(status.secretService),
             status.usable
                 ? QStringLiteral("保存的密码可以直接使用。")
                 : QStringLiteral("连接时可能要求解锁钱包或重新输入密码。"));
}

bool profileSecretStored(const RemminaProfile &profile, const QByteArray &key)
{
    const QString helper = askpassHelperPath();
    if (!QFileInfo::exists(helper) || profile.filePath.isEmpty() || key.isEmpty())
        return false;

    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), profile.filePath);
    env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QString::fromLatin1(key));
    env.insert(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"), QStringLiteral("1"));
    process.setProcessEnvironment(env);
    process.start(helper, {QStringLiteral("--check")});
    if (!process.waitForStarted(2000))
        return false;
    return process.waitForFinished(4000) && process.exitStatus() == QProcess::NormalExit &&
           process.exitCode() == 0;
}

QStringList sshArgumentsForProfile(const RemminaProfile &profile, bool forceTty, QString *error)
{
    const RemoteEndpoint endpoint = parseRemoteEndpoint(profile.server, 22);
    if (!endpoint.valid) {
        if (error)
            *error = QStringLiteral("Profile has no valid SSH server endpoint");
        return {};
    }
    QStringList args = commonSshOptions(profile, error);
    if (args.isEmpty() && error && !error->isEmpty())
        return {};
    if (endpoint.port != 22)
        args << QStringLiteral("-p") << QString::number(endpoint.port);
    if (forceTty)
        args << QStringLiteral("-tt");
    args << endpoint.host;
    return args;
}

QStringList scpArgumentsForProfile(const RemminaProfile &profile, QString *error)
{
    const RemoteEndpoint endpoint = parseRemoteEndpoint(profile.server, 22);
    if (!endpoint.valid) {
        if (error)
            *error = QStringLiteral("Profile has no valid SSH server endpoint");
        return {};
    }

    QStringList args;
    if (endpoint.port != 22)
        args << QStringLiteral("-P") << QString::number(endpoint.port);
    if (profile.sshCompression)
        args << QStringLiteral("-C");
    if (!profile.username.trimmed().isEmpty())
        args << QStringLiteral("-o")
             << (QStringLiteral("User=") + profile.username.trimmed());
    args << QStringLiteral("-o")
         << (profile.sshStrictHostKeyCheck
                 ? QStringLiteral("StrictHostKeyChecking=yes")
                 : QStringLiteral("StrictHostKeyChecking=accept-new"));
    args << QStringLiteral("-o") << QStringLiteral("NumberOfPasswordPrompts=1");
    const auto proxy = ProfileProxy{profile.proxy}.sshCommand(profile.server, profile.sshProxyCommand);
    if (!proxy.isEmpty())
        args << QStringLiteral("-o")
             << (QStringLiteral("ProxyCommand=") + proxy);
    if (profile.sshAuth == 1 && !profile.sshPrivateKey.trimmed().isEmpty())
        args << QStringLiteral("-i") << profile.sshPrivateKey.trimmed();
    if (!profile.sshCertFile.trimmed().isEmpty())
        args << QStringLiteral("-o")
             << (QStringLiteral("CertificateFile=") + profile.sshCertFile.trimmed());
    if (profile.sshAuth == 0)
        args << QStringLiteral("-o")
             << QStringLiteral("PreferredAuthentications=password,keyboard-interactive");
    else if (profile.sshAuth == 4)
        args << QStringLiteral("-o") << QStringLiteral("GSSAPIAuthentication=yes");
    else if (profile.sshAuth == 5)
        args << QStringLiteral("-o")
             << QStringLiteral("PreferredAuthentications=keyboard-interactive,password");
    return args;
}

QStringList sftpArgumentsForProfile(const RemminaProfile &profile, QString *error)
{
    return scpArgumentsForProfile(profile, error);
}

QProcessEnvironment sshEnvironmentForProfile(const RemminaProfile &profile)
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("REMMINA_SECRET_KEY"));
    // The GUI's remote-copy and lftp paths use this adapter too. Never
    // silently substitute its private agent for a desktop-agent profile.
    if (profile.sshAuth == 0 || profile.sshAuth == 5) {
        env.remove(QStringLiteral("SSH_AUTH_SOCK"));
    } else if (profile.sshAuth == 1 || profile.sshAuth == 2) {
        const auto socket = RemminaQtSshAgent::socketForSshChild(profile.sshAuth);
        if (socket.isEmpty()) env.remove(QStringLiteral("SSH_AUTH_SOCK"));
        else env.insert(QStringLiteral("SSH_AUTH_SOCK"), QString::fromLocal8Bit(socket));
    }
    const QString helper = askpassHelperPath();
    if (QFileInfo::exists(helper)) {
        env.insert(QStringLiteral("SSH_ASKPASS"), helper);
        env.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
        env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), profile.filePath);
        env.insert(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"), QStringLiteral("1"));
    }
    return env;
}

QString scpRemoteTarget(const RemminaProfile &profile, const QString &path, QString *error)
{
    const RemoteEndpoint endpoint = parseRemoteEndpoint(profile.server, 22);
    if (!endpoint.valid) {
        if (error)
            *error = QStringLiteral("Profile has no valid SSH server endpoint");
        return {};
    }
    return remoteHostForScp(endpoint.host) + QLatin1Char(':') + path;
}

QString shellQuote(const QString &value)
{
    if (value.isEmpty())
        return QStringLiteral("''");
    QString escaped = value;
    escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + escaped + QLatin1Char('\'');
}
