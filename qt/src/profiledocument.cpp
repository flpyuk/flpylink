#include "profiledocument.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>

const QSet<QString> &ProfileDocument::editableKeys()
{
    static const QSet<QString> keys = {
        QStringLiteral("name"), QStringLiteral("group"),
        QStringLiteral("labels"), QStringLiteral("server"), QStringLiteral("protocol"),
        QStringLiteral("username"), QStringLiteral("domain"), QStringLiteral("flpylink_proxy"),
        QStringLiteral("ssh_auth"), QStringLiteral("ssh_privatekey"),
        QStringLiteral("ssh_certfile"), QStringLiteral("ssh_tunnel_enabled"),
        QStringLiteral("run_line"), QStringLiteral("exec"),
        QStringLiteral("ssh_proxycommand"), QStringLiteral("ssh_compression"),
        QStringLiteral("ssh_stricthostkeycheck"), QStringLiteral("ssh_forward_x11"),
        QStringLiteral("ssh_copy_on_select"), QStringLiteral("ssh_allow_ssh_rsa"),
        QStringLiteral("disablepasswordstoring"),
        QStringLiteral("remmina_qt_remember_passphrase"),
        QStringLiteral("drive"), QStringLiteral("resolution"),
        QStringLiteral("multimon"), QStringLiteral("force_multimon"),
        QStringLiteral("span"), QStringLiteral("monitorids"),
        QStringLiteral("gateway_server"), QStringLiteral("gateway_username"),
        QStringLiteral("gateway_domain"), QStringLiteral("clientname"),
        QStringLiteral("execpath"),
        QStringLiteral("shareprinter"), QStringLiteral("sharesmartcard"),
        QStringLiteral("disableclipboard"), QStringLiteral("cert_ignore"),
        QStringLiteral("disableautoreconnect"), QStringLiteral("multitransport"),
        QStringLiteral("websockets"), QStringLiteral("allow_empty_pass")
    };
    return keys;
}

bool ProfileDocument::load(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = file.errorString();
        return false;
    }

    m_path = path;
    m_lines = QString::fromUtf8(file.readAll()).split('\n');
    if (!m_lines.isEmpty() && m_lines.constLast().isEmpty())
        m_lines.removeLast();
    m_values.clear();
    m_updates.clear();

    bool inRemmina = false;
    for (const QString &line : std::as_const(m_lines)) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith('[') && trimmed.endsWith(']')) {
            inRemmina = (trimmed == QStringLiteral("[remmina]"));
            continue;
        }
        if (!inRemmina || trimmed.startsWith('#') || trimmed.startsWith(';'))
            continue;
        const qsizetype equals = line.indexOf('=');
        if (equals <= 0)
            continue;
        const QString key = line.left(equals).trimmed();
        if (editableKeys().contains(key) && !m_values.contains(key))
            m_values.insert(key, line.mid(equals + 1));
    }
    return true;
}

QString ProfileDocument::value(const QString &key) const
{
    return m_updates.contains(key) ? m_updates.value(key) : m_values.value(key);
}

void ProfileDocument::setValue(const QString &key, const QString &value)
{
    if (editableKeys().contains(key))
        m_updates.insert(key, value);
}

void ProfileDocument::setSecretMarker(const QString &key, bool stored)
{
    static const QSet<QString> secretKeys = {
        QStringLiteral("password"), QStringLiteral("ssh_passphrase"),
        QStringLiteral("gateway_password")
    };
    if (secretKeys.contains(key))
        m_updates.insert(key, stored ? QStringLiteral(".") : QString());
}

bool ProfileDocument::secretMarkerStored(const QString &key) const
{
    if (m_updates.contains(key))
        return m_updates.value(key) == QStringLiteral(".");
    bool inRemmina = false;
    for (const QString &line : m_lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1Char('[')) && trimmed.endsWith(QLatin1Char(']'))) {
            inRemmina = trimmed == QStringLiteral("[remmina]");
            continue;
        }
        if (!inRemmina || trimmed.startsWith(QLatin1Char('#')) || trimmed.startsWith(QLatin1Char(';')))
            continue;
        const qsizetype equals = line.indexOf(QLatin1Char('='));
        if (equals <= 0)
            continue;
        if (line.left(equals).trimmed() == key)
            return line.mid(equals + 1).trimmed() == QStringLiteral(".");
    }
    return false;
}

QString ProfileDocument::render() const
{
    QStringList out;
    QSet<QString> emitted;
    bool inRemmina = false;
    bool hadRemmina = false;

    auto appendMissing = [&]() {
        for (auto it = m_updates.cbegin(); it != m_updates.cend(); ++it) {
            if (!emitted.contains(it.key())) {
                out.append(it.key() + '=' + it.value());
                emitted.insert(it.key());
            }
        }
    };

    for (const QString &line : m_lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith('[') && trimmed.endsWith(']')) {
            if (inRemmina)
                appendMissing();
            inRemmina = (trimmed == QStringLiteral("[remmina]"));
            hadRemmina = hadRemmina || inRemmina;
            out.append(line);
            continue;
        }
        if (inRemmina && !trimmed.startsWith('#') && !trimmed.startsWith(';')) {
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

    if (inRemmina)
        appendMissing();
    if (!hadRemmina) {
        if (!out.isEmpty() && !out.constLast().isEmpty())
            out.append(QString());
        out.append(QStringLiteral("[remmina]"));
        appendMissing();
    }
    return out.join('\n') + '\n';
}

bool ProfileDocument::save(QString *error)
{
    return saveAs(m_path, error);
}

bool ProfileDocument::saveAs(const QString &path, QString *error)
{
    if (path.isEmpty()) {
        if (error) *error = QStringLiteral("Empty profile path");
        return false;
    }

    const QString backup = path + QStringLiteral(".bak");
    if (QFileInfo::exists(path)) {
        QFile::remove(backup);
        if (!QFile::copy(path, backup)) {
            if (error) *error = QStringLiteral("无法创建备份：%1").arg(backup);
            return false;
        }
    }

    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error) *error = file.errorString();
        return false;
    }

    const QByteArray bytes = render().toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }

    m_path = path;
    m_lines = QString::fromUtf8(bytes).split('\n');
    if (!m_lines.isEmpty() && m_lines.constLast().isEmpty())
        m_lines.removeLast();
    for (auto it = m_updates.cbegin(); it != m_updates.cend(); ++it)
        m_values.insert(it.key(), it.value());
    m_updates.clear();
    return true;
}

QString ProfileDocument::defaultProfileDirectory()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    if (dir.isEmpty())
        dir = QDir::homePath() + QStringLiteral("/.local/share");
    return QDir(dir).filePath(QStringLiteral("remmina"));
}

QString ProfileDocument::uniqueProfilePath(const QString &name,
                                           const QString &protocol)
{
    QString safe = name.trimmed();
    safe.replace(QRegularExpression(QStringLiteral("[^\\p{L}\\p{N}._-]+")),
                 QStringLiteral("-"));
    safe = safe.trimmed();
    if (safe.isEmpty())
        safe = QStringLiteral("connection");

    QString proto = protocol.trimmed().toLower();
    proto.replace(QRegularExpression(QStringLiteral("[^a-z0-9_-]+")), QString());
    if (proto.isEmpty())
        proto = QStringLiteral("remote");

    const QDir dir(defaultProfileDirectory());
    QString path = dir.filePath(proto + '_' + safe + QStringLiteral(".remmina"));
    for (int suffix = 2; QFileInfo::exists(path); ++suffix) {
        path = dir.filePath(proto + '_' + safe + '-' + QString::number(suffix)
                            + QStringLiteral(".remmina"));
    }
    return path;
}