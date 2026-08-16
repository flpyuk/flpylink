#pragma once

#include "profiletypes.h"

#include <QAbstractTableModel>
#include <QString>
#include <QVector>

class ProfileModel final : public QAbstractTableModel {
    Q_OBJECT

public:
    enum Column {
        NameColumn,
        GroupColumn,
        LabelsColumn,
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
    QStringList labels() const;

private:
    QVector<RemminaProfile> m_profiles;
};
