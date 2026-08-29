#pragma once

#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

class ProfileDocument {
public:
    bool load(const QString &path, QString *error = nullptr);
    QString value(const QString &key) const;
    void setValue(const QString &key, const QString &value);
    void setSecretMarker(const QString &key, bool stored);
    bool secretMarkerStored(const QString &key) const;

    bool save(QString *error = nullptr);
    bool saveAs(const QString &path, QString *error = nullptr);

    QString filePath() const { return m_path; }
    static QString defaultProfileDirectory();
    static QString uniqueProfilePath(const QString &name,
                                     const QString &protocol);
    static const QSet<QString> &editableKeys();

private:
    QString render() const;
    QString m_path;
    QStringList m_lines;
    QMap<QString, QString> m_values;
    QMap<QString, QString> m_updates;
};