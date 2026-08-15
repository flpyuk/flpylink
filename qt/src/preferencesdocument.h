#pragma once

#include <QMap>
#include <QSet>
#include <QString>
#include <QStringList>

class PreferencesDocument {
public:
    bool load(QString *error = nullptr);
    QString value(const QString &key, const QString &fallback = {}) const;
    bool contains(const QString &key) const;
    bool booleanValue(const QString &key, bool fallback) const;
    int integerValue(const QString &key, int fallback) const;

    void setValue(const QString &key, const QString &value);
    void setBoolean(const QString &key, bool value);
    void setInteger(const QString &key, int value);
    bool save(QString *error = nullptr);

    QString filePath() const { return m_path; }
    static QString defaultPath();
    static const QSet<QString> &readableKeys();

private:
    QString render() const;
    QString m_path;
    QStringList m_lines;
    QMap<QString, QString> m_values;
    QMap<QString, QString> m_updates;
};