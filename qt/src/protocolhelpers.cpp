#include "runtimebasename.h"
#include "protocolhelpers.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QUrl>

RemoteEndpoint parseRemoteEndpoint(const QString &server, quint16 defaultPort)
{
    const QString value = server.trimmed();
    if (value.isEmpty())
        return {};

    QUrl url(QStringLiteral("tcp://") + value);
    if (!url.isValid() || url.host().isEmpty())
        return {};

    const int parsedPort = url.port(defaultPort);
    if (parsedPort <= 0 || parsedPort > 65535)
        return {};
    return {url.host(), quint16(parsedPort), true};
}

QString sftpPrivateKeyPath(const QString &privateKey)
{
    QString path = privateKey.trimmed();
    if (path.startsWith(QStringLiteral("~/")))
        path = QDir::homePath() + path.mid(1);
    const QFileInfo file(path);
    if (!QDir::isAbsolutePath(path) || !file.isFile() || !file.isReadable() ||
        file.size() <= 0 || file.size() > 1024 * 1024)
        return {};
    return file.canonicalFilePath();
}

QByteArray sftpPassphraseStorageKey(const QString &privateKey)
{
    const QString path = sftpPrivateKeyPath(privateKey);
    if (path.isEmpty()) return {};
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    // Hash the envelope, never write or expose it. The bounded read also
    // distinguishes a different key replacing the old one at the same path.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QFile::encodeName(path));
    hash.addData(QByteArray(1, '\0'));
    const auto envelope = file.read(1024 * 1024 + 1);
    if (envelope.isEmpty() || envelope.size() > 1024 * 1024) return {};
    hash.addData(envelope);
    return QByteArrayLiteral("ssh_passphrase:") + hash.result().toHex();
}

QString askpassHelperPath()
{
    const auto helper = runtimeBaseName(QCoreApplication::applicationFilePath()) + QStringLiteral("-askpass");
    const QString fromLauncher = QDir(QCoreApplication::applicationDirPath()).filePath(helper);
    if (QFileInfo::exists(fromLauncher))
        return fromLauncher;

    // Packaged launchers may be symlinks in /usr/bin to executables in libexec.
    const QString executable = QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
    if (!executable.isEmpty()) {
        const QString alongsideExecutable = QFileInfo(executable).dir()
            .filePath(helper);
        if (QFileInfo::exists(alongsideExecutable))
            return alongsideExecutable;
    }

    return fromLauncher;
}

QByteArray lookupProfileSecret(const QString &profilePath, const QByteArray &key, bool noPrompt)
{
    if (profilePath.isEmpty() || key.isEmpty())
        return {};
    const QString helper = askpassHelperPath();
    if (!QFileInfo::exists(helper))
        return {};

    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), profilePath);
    env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QString::fromLatin1(key));
    if (noPrompt)
        env.insert(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"), QStringLiteral("1"));
    process.setProcessEnvironment(env);
    process.start(helper, {QStringLiteral("--lookup")});
    if (!process.waitForStarted(3000))
        return {};
    if (!process.waitForFinished(5000) || process.exitCode() != 0)
        return {};
    return process.readAllStandardOutput();
}
