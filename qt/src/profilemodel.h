#pragma once

#include <QAbstractTableModel>
#include <QString>
#include <QVector>

struct RemminaProfile {
    QString filePath;
    QString name;
    QString group;
    QString server;
    QString protocol;
    QString username;
    bool sshTunnelEnabled = false;
    QString lastUsed;
};

class ProfileModel final : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column {
        NameColumn,
        GroupColumn,
        ServerColumn,
        ProtocolColumn,
        LastUsedColumn,
        ColumnCount
    };

    explicit ProfileModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    int columnCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role) const override;

    void reload();
    const RemminaProfile *profileAt(int row) const;
    QStringList groups() const;

private:
    QVector<RemminaProfile> m_profiles;
};
