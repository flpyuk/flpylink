#pragma once

#include <QCoreApplication>
#include <QString>

// Show the effective grant on a single tab. Keep paths out of activity rows,
// search text and tooltips, even when the grant is later revoked.
struct FileAccessLabel {
    bool granted;
    bool automatic;
    bool local;
    bool remoteRoot;
    bool localRoot;

    QString text() const
    {
        if (!granted) return tr("AI 文件未授权");
        if (automatic) return tr("AI 全局授权");
        if (!local) return remoteRoot ? tr("AI 仅远端根目录已授权") : tr("AI 仅远端已授权");
        if (remoteRoot && localRoot) return tr("AI 双端根目录已授权");
        if (remoteRoot) return tr("AI 远端根目录已授权");
        if (localRoot) return tr("AI 本地根目录已授权");
        return tr("AI 传输已授权");
    }

    Q_DECLARE_TR_FUNCTIONS(FileAccessLabel)
};
