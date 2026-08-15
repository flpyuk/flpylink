#include "protocolhelpers.h"

#include <QCoreApplication>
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

QByteArray lookupProfileSecret(const QString &profilePath, const QByteArray &key)
{
    if (profilePath.isEmpty() || key.isEmpty())
        return {};
    const QString helper = QCoreApplication::applicationDirPath()
        + QStringLiteral("/remmina-qt-askpass");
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
