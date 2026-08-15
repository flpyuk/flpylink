#include "preferencesdocument.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

const QSet<QString> &PreferencesDocument::readableKeys()
{
    static const QSet<QString> keys = {
        QStringLiteral("save_view_mode"),
        QStringLiteral("confirm_close"),
        QStringLiteral("fullscreen_on_auto"),
        QStringLiteral("start_fullscreen"),
        QStringLiteral("hide_searchbar"),
        QStringLiteral("hide_toolbar"),
        QStringLiteral("disable_tray_icon"),
        QStringLiteral("dark_theme"),
        QStringLiteral("dark_theme_auto"),
        QStringLiteral("tab_mode"),
        QStringLiteral("default_action")
    };
    return keys;
}

QString PreferencesDocument::defaultPath()
{
    QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (config.isEmpty())
        config = QDir::homePath() + QStringLiteral("/.config");
    return QDir(config).filePath(QStringLiteral("remmina/remmina.pref"));
}bool PreferencesDocument::load(QString *error)
{
    m_path = defaultPath();
    QFile file(m_path);
    if (!file.exists()) {
        m_lines.clear();
        m_values.clear();
        m_updates.clear();
        return true;
    }
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = file.errorString();
        return false;
    }

    m_lines = QString::fromUtf8(file.readAll()).split('\n');
    if (!m_lines.isEmpty() && m_lines.constLast().isEmpty())
        m_lines.removeLast();
    m_values.clear();
    m_updates.clear();

    bool inPreferences = false;
    for (const QString &line : std::as_const(m_lines)) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith('[') && trimmed.endsWith(']')) {
            inPreferences = trimmed == QStringLiteral("[remmina_pref]");
            continue;
        }        if (!inPreferences || trimmed.startsWith('#') || trimmed.startsWith(';'))
            continue;
        const qsizetype equals = line.indexOf('=');
        if (equals <= 0)
            continue;
        const QString key = line.left(equals).trimmed();
        if (readableKeys().contains(key) && !m_values.contains(key))
            m_values.insert(key, line.mid(equals + 1).trimmed());
    }
    return true;
}

QString PreferencesDocument::value(const QString &key, const QString &fallback) const
{
    if (m_updates.contains(key))
        return m_updates.value(key);
    return m_values.value(key, fallback);
}

bool PreferencesDocument::contains(const QString &key) const
{
    return m_updates.contains(key) || m_values.contains(key);
}

bool PreferencesDocument::booleanValue(const QString &key, bool fallback) const
{
    const QString raw = value(key).trimmed().toLower();
    if (raw == QStringLiteral("true") || raw == QStringLiteral("1") || raw == QStringLiteral("yes"))
        return true;
    if (raw == QStringLiteral("false") || raw == QStringLiteral("0") || raw == QStringLiteral("no"))
        return false;
    return fallback;
}int PreferencesDocument::integerValue(const QString &key, int fallback) const
{
    bool ok = false;
    const int result = value(key).toInt(&ok);
    return ok ? result : fallback;
}

void PreferencesDocument::setValue(const QString &key, const QString &value)
{
    if (readableKeys().contains(key))
        m_updates.insert(key, value);
}

void PreferencesDocument::setBoolean(const QString &key, bool value)
{
    setValue(key, value ? QStringLiteral("true") : QStringLiteral("false"));
}

void PreferencesDocument::setInteger(const QString &key, int value)
{
    setValue(key, QString::number(value));
}

QString PreferencesDocument::render() const
{
    QStringList out;
    QSet<QString> emitted;
    bool inPreferences = false;
    bool hadPreferences = false;

    auto appendMissing = [&] {
        for (auto it = m_updates.cbegin(); it != m_updates.cend(); ++it) {
            if (!emitted.contains(it.key())) {
                out.append(it.key() + '=' + it.value());
                emitted.insert(it.key());
            }
        }
    };    for (const QString &line : m_lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith('[') && trimmed.endsWith(']')) {
            if (inPreferences)
                appendMissing();
            inPreferences = trimmed == QStringLiteral("[remmina_pref]");
            hadPreferences = hadPreferences || inPreferences;
            out.append(line);
            continue;
        }
        if (inPreferences && !trimmed.startsWith('#') && !trimmed.startsWith(';')) {
            const qsizetype equals = line.indexOf('=');
            if (equals > 0) {
                const QString key = line.left(equals).trimmed();
                if (m_updates.contains(key)) {
                    if (!emitted.contains(key)) {
                        out.append(key + '=' + m_updates.value(key));
                        emitted.insert(key);
                    }
                    continue;
                }
            }
        }
        out.append(line);
    }

    if (inPreferences)
        appendMissing();
    if (!hadPreferences) {
        if (!out.isEmpty() && !out.constLast().isEmpty())
            out.append(QString());
        out.append(QStringLiteral("[remmina_pref]"));
        appendMissing();
    }
    return out.join('\n') + '\n';
}bool PreferencesDocument::save(QString *error)
{
    if (m_path.isEmpty())
        m_path = defaultPath();

    QDir().mkpath(QFileInfo(m_path).absolutePath());
    const QString backup = m_path + QStringLiteral(".qt.bak");
    if (QFileInfo::exists(m_path)) {
        QFile::remove(backup);
        if (!QFile::copy(m_path, backup)) {
            if (error) *error = QStringLiteral("无法创建设置备份：%1").arg(backup);
            return false;
        }
    }

    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error) *error = file.errorString();
        return false;
    }
    const QByteArray bytes = render().toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }

    m_lines = QString::fromUtf8(bytes).split('\n');
    if (!m_lines.isEmpty() && m_lines.constLast().isEmpty())
        m_lines.removeLast();
    for (auto it = m_updates.cbegin(); it != m_updates.cend(); ++it)
        m_values.insert(it.key(), it.value());
    m_updates.clear();
    return true;
}