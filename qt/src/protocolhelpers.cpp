#include "protocolhelpers.h"

#include <QCoreApplication>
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

QString askpassHelperPath()
{
    const QString fromLauncher = QCoreApplication::applicationDirPath()
        + QStringLiteral("/remmina-qt-askpass");
    if (QFileInfo::exists(fromLauncher))
        return fromLauncher;

    // Packaged launchers may be symlinks in /usr/bin to executables in libexec.
    const QString executable = QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
    if (!executable.isEmpty()) {
        const QString alongsideExecutable = QFileInfo(executable).dir()
            .filePath(QStringLiteral("remmina-qt-askpass"));
        if (QFileInfo::exists(alongsideExecutable))
            return alongsideExecutable;
    }

    return fromLauncher;
}

QByteArray lookupProfileSecret(const QString &profilePath, const QByteArray &key)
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
    process.setProcessEnvironment(env);
    process.start(helper, {QStringLiteral("--lookup")});
    if (!process.waitForStarted(3000))
        return {};
    if (!process.waitForFinished(5000) || process.exitCode() != 0)
        return {};
    return process.readAllStandardOutput();
}
