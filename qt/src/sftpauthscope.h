#pragma once

#include "profileproxy.h"
#include <QUrl>
#include <QUrlQuery>
#ifdef Q_OS_LINUX
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <sys/stat.h>
#endif

namespace SftpAuthScope {
#ifdef Q_OS_LINUX
inline bool isSocket(const QByteArray &path)
{
    struct stat status {};
    return path.startsWith('/') && ::stat(path.constData(), &status) == 0 && S_ISSOCK(status.st_mode);
}

inline QByteArray desktopSocket(const QByteArray &appSocket)
{
    const QFileInfo current(QFile::decodeName(appSocket));
    if (!current.isAbsolute() || current.fileName() != QStringLiteral("agent.sock")) return {};
    const auto link = QFileInfo(current.dir(), QStringLiteral("desktop.sock"));
    const auto socket = QFile::encodeName(link.symLinkTarget());
    return socket != appSocket && isSocket(socket) ? socket : QByteArray{};
}
#endif

// KIO pools workers by protocol, not by SSH authentication mode. These two
// schemes are private to the application, never profile or display values.
inline QUrl workerUrl(QUrl url, int auth, bool hasPrivateAgent, const QString &proxy = {},
                      const QString &scope = {})
{
    if (!proxy.isEmpty() && (url.scheme() == "ftp" || url.scheme() == "sftp")) {
        QUrlQuery query;
        query.addQueryItem(QStringLiteral("scope"), scope);
        query.addQueryItem(QStringLiteral("route"), ProfileProxy{proxy}.valid() ? proxy : QStringLiteral("invalid"));
        if (url.scheme() == "sftp") {
            const QString mode = auth == 0 ? "password" : auth == 5 ? "interactive" :
                auth == 2 && hasPrivateAgent ? "desktop" : auth == 3 ? "auto" : auth == 4 ? "gss" : "agent";
            query.addQueryItem(QStringLiteral("auth"), mode);
        }
        url.setScheme(QStringLiteral("flpy-") + url.scheme());
        url.setQuery(query);
        return url;
    }
#ifdef Q_OS_LINUX
    if (url.scheme() == QStringLiteral("sftp")) {
        if (auth == 2 && hasPrivateAgent)
            url.setScheme(QStringLiteral("flpylink-agent"));
        else if (auth == 0 || auth == 5)
            url.setScheme(QStringLiteral("flpylink-password"));
    }
#else
    Q_UNUSED(auth)
    Q_UNUSED(hasPrivateAgent)
#endif
    return url;
}

inline QUrl publicUrl(QUrl url)
{
    url.setPassword({});
    if (url.scheme() == "flpy-ftp" || url.scheme() == "flpy-sftp") {
        url.setScheme(url.scheme().mid(5));
        url.setQuery(QString());
    }
    if (url.scheme() == QStringLiteral("flpylink-agent") ||
        url.scheme() == QStringLiteral("flpylink-password"))
        url.setScheme(QStringLiteral("sftp"));
    return url;
}
}
