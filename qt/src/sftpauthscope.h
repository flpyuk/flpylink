#pragma once

#include <QUrl>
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
inline QUrl workerUrl(QUrl url, int auth, bool hasPrivateAgent)
{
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
    if (url.scheme() == QStringLiteral("flpylink-agent") ||
        url.scheme() == QStringLiteral("flpylink-password"))
        url.setScheme(QStringLiteral("sftp"));
    return url;
}
}
