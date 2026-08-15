#include "profilemodel.h"
#include "profiledocument.h"

#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QSet>
#include <QStandardPaths>

#include <algorithm>

ProfileModel::ProfileModel(QObject *parent)
    : QAbstractTableModel(parent)
{
    reload();
}

int ProfileModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_profiles.size();
}

int ProfileModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}
QVariant ProfileModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_profiles.size())
        return {};

    const auto &profile = m_profiles.at(index.row());
    if (role == Qt::UserRole)
        return profile.filePath;
    if (role == Qt::DecorationRole && index.column() == NameColumn) {
        QString iconName = QStringLiteral("computer");
        if (profile.protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0)
            iconName = QStringLiteral("utilities-terminal");
        else if (profile.protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0)
            iconName = QStringLiteral("folder");
        else if (profile.protocol.compare(QStringLiteral("RDP"), Qt::CaseInsensitive) == 0)
            iconName = QStringLiteral("computer");
        else if (profile.protocol.compare(QStringLiteral("VNC"), Qt::CaseInsensitive) == 0)
            iconName = QStringLiteral("preferences-desktop-display");
        return QIcon::fromTheme(iconName, QIcon::fromTheme(QStringLiteral("computer")));
    }
    if (role != Qt::DisplayRole)
        return {};

    switch (index.column()) {
    case NameColumn: return profile.name;
    case GroupColumn: return profile.group;
    case LabelsColumn: return profile.labels;
    case ServerColumn: return profile.server;
    case ProtocolColumn: return profile.protocol;
    case LastUsedColumn: return profile.lastUsed;
    default: return {};
    }
}
QVariant ProfileModel::headerData(int section, Qt::Orientation orientation,
                                  int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};

    switch (section) {
    case NameColumn: return tr("名称");
    case GroupColumn: return tr("分组");
    case LabelsColumn: return tr("标签");
    case ServerColumn: return tr("服务器");
    case ProtocolColumn: return tr("协议");
    case LastUsedColumn: return tr("最近修改");
    default: return {};
    }
}

void ProfileModel::reload()
{
    beginResetModel();
    m_profiles.clear();

    QSet<QString> seen;
    QStringList dirs = QStandardPaths::locateAll(
        QStandardPaths::GenericDataLocation, QStringLiteral("remmina"),
        QStandardPaths::LocateDirectory);
    const QString fallback = QDir::homePath() + QStringLiteral("/.local/share/remmina");
    if (QDir(fallback).exists() && !dirs.contains(fallback))
        dirs.append(fallback);

    for (const QString &dirPath : std::as_const(dirs)) {
        const QDir dir(dirPath);
        for (const QString &fileName : dir.entryList({QStringLiteral("*.remmina")}, QDir::Files)) {
            const QString path = dir.absoluteFilePath(fileName);
            const QString canonical = QFileInfo(path).canonicalFilePath();
            if (seen.contains(canonical))
                continue;
            seen.insert(canonical);

            ProfileDocument document;
            if (!document.load(path))
                continue;
            RemminaProfile profile;
            profile.filePath = path;
            profile.name = document.value(QStringLiteral("name"));
            if (profile.name.isEmpty())
                profile.name = QFileInfo(path).baseName();
            profile.group = document.value(QStringLiteral("group"));
            profile.labels = document.value(QStringLiteral("labels"));
            profile.server = document.value(QStringLiteral("server"));
            profile.protocol = document.value(QStringLiteral("protocol"));
            profile.username = document.value(QStringLiteral("username"));
            profile.sshAuth = document.value(QStringLiteral("ssh_auth")).toInt();
            profile.sshPrivateKey = document.value(QStringLiteral("ssh_privatekey"));
            profile.sshCertFile = document.value(QStringLiteral("ssh_certfile"));
            profile.sshProxyCommand = document.value(QStringLiteral("ssh_proxycommand"));
            profile.sshCompression = document.value(QStringLiteral("ssh_compression")).toInt() != 0;
            profile.sshStrictHostKeyCheck = document.value(QStringLiteral("ssh_stricthostkeycheck")).toInt() != 0;
            profile.sshForwardX11 = document.value(QStringLiteral("ssh_forward_x11")).toInt() != 0;
            profile.sshTunnelEnabled = document.value(QStringLiteral("ssh_tunnel_enabled")).toInt() != 0;
            profile.lastUsed = QFileInfo(path).lastModified().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
            m_profiles.push_back(std::move(profile));
        }
    }
    std::sort(m_profiles.begin(), m_profiles.end(), [](const auto &a, const auto &b) {
        return a.name.localeAwareCompare(b.name) < 0;
    });
    endResetModel();
}

const RemminaProfile *ProfileModel::profileAt(int row) const
{
    if (row < 0 || row >= m_profiles.size())
        return nullptr;
    return &m_profiles.at(row);
}

QStringList ProfileModel::groups() const
{
    QSet<QString> values;
    for (const auto &profile : m_profiles) {
        if (!profile.group.trimmed().isEmpty())
            values.insert(profile.group.trimmed());
    }
    QStringList result(values.begin(), values.end());
    result.sort(Qt::CaseInsensitive);
    return result;
}

QStringList ProfileModel::labels() const
{
    QSet<QString> values;
    for (const auto &profile : m_profiles) {
        const QStringList parts = profile.labels.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &part : parts) {
            const QString label = part.trimmed();
            if (!label.isEmpty()) values.insert(label);
        }
    }
    QStringList result(values.begin(), values.end());
    result.sort(Qt::CaseInsensitive);
    return result;
}
