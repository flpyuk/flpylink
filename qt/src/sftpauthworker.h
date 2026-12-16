#pragma once

#include "sftpauthscope.h"
#include <QJsonObject>
#include <QLibraryInfo>
#include <QPluginLoader>

namespace SftpAuthWorker {
inline bool selectAgent(const QByteArray &mode)
{
    if (mode == "flpylink-password")
        return qunsetenv("SSH_AUTH_SOCK");
    if (mode != "flpylink-agent") return false;

    // There is no app-key fallback: the desktop link exists only inside
    // this GUI's private, short-lived agent directory.
    const auto desktop = SftpAuthScope::desktopSocket(qgetenv("SSH_AUTH_SOCK"));
    return !desktop.isEmpty() && qputenv("SSH_AUTH_SOCK", desktop);
}

inline QString nativeWorker()
{
    // Match the system Qt build, never a library name supplied by a URL,
    // a profile or the working directory.
    const QDir plugins(QLibraryInfo::path(QLibraryInfo::PluginsPath) + QStringLiteral("/kf6/kio"));
    if (!plugins.isAbsolute() || !plugins.exists()) return {};
    for (const auto &name : {QStringLiteral("sftp"), QStringLiteral("kio_sftp")}) {
        const QPluginLoader plugin(plugins.filePath(name));
        const auto path = QFileInfo(plugin.fileName()).canonicalFilePath();
        if (!path.isEmpty() && QFileInfo(path).path() == plugins.canonicalPath() &&
            plugin.metaData().value(QStringLiteral("IID")).toString() == QStringLiteral("org.kde.kio.worker.sftp"))
            return path;
    }
    return {};
}
}
