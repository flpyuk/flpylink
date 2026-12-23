#include "profilemodel.h"
#include "profileconnection.h"

#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QSet>
#include <QStandardPaths>
#include <QTextDocument>

#include <utility>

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
    if ((role == Qt::ToolTipRole || role == Qt::AccessibleDescriptionRole)
        && index.column() == NameColumn) {
        QStringList details{profile.protocol, profile.group, profile.labels};
        details.removeAll(QString());
        if (role == Qt::AccessibleDescriptionRole)
            return details.join(QStringLiteral(" · "));
        details.prepend(profile.name);
        return Qt::convertFromPlainText(details.join(QLatin1Char('\n')));
    }
    if (role == Qt::DecorationRole && index.column() == NameColumn) {
        QString iconName = QStringLiteral("computer");
        if (profile.protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0)
            iconName = QStringLiteral("utilities-terminal");
        else if (profile.protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0 ||
                 profile.protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0)
            iconName = QStringLiteral("folder-remote");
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
    case ProtocolColumn:
        return profile.protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0
            ? tr("SFTP-Only") : profile.protocol.toUpper();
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
    m_profiles = discoverRemminaProfiles();
    m_groups.clear();
    m_labels.clear();
    QSet<QString> protocols;
    QHash<QString, QString> labelNames;
    for (const auto &profile : std::as_const(m_profiles)) {
        const QString group = profile.group.trimmed();
        if (!group.isEmpty()) ++m_groups[group];
        if (!profile.protocol.isEmpty()) protocols.insert(profile.protocol.toUpper());
        // Label matching is case-insensitive. Count each connection once and
        // retain the first spelling in the sidebar without editing the profile.
        QSet<QString> seen;
        const auto parts = profile.labels.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const auto &part : parts) {
            const auto label = part.trimmed();
            const auto key = label.toCaseFolded();
            if (label.isEmpty() || seen.contains(key)) continue;
            seen.insert(key);
            if (!labelNames.contains(key)) labelNames.insert(key, label);
            ++m_labels[labelNames.value(key)];
        }
    }
    m_protocols = protocols.values();
    m_protocols.sort();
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
    QStringList result = m_groups.keys();
    result.sort(Qt::CaseInsensitive);
    return result;
}

QStringList ProfileModel::labels() const
{
    QStringList result = m_labels.keys();
    result.sort(Qt::CaseInsensitive);
    return result;
}
