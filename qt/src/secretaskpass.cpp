#include <libsecret/secret.h>

#include <QApplication>
#include <QByteArray>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusReply>
#include <QInputDialog>
#include <QFile>
#include <QLineEdit>
#include <QMessageBox>
#include <QString>

#include <cstdio>
#include <cstring>

static const SecretSchema remminaSecretSchema = {
    "org.remmina.Password", SECRET_SCHEMA_NONE,
    {
        { "filename", SECRET_SCHEMA_ATTRIBUTE_STRING },
        { "key", SECRET_SCHEMA_ATTRIBUTE_STRING },
        { nullptr, SECRET_SCHEMA_ATTRIBUTE_STRING }
    }
};

static constexpr auto kwalletFolder = "Remmina";
static constexpr auto kwalletAppId = "remmina-qt";

static bool preferKWallet()
{
    const QString desktop = QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP"));
    return desktop.contains(QStringLiteral("KDE"), Qt::CaseInsensitive) ||
           qEnvironmentVariableIsSet("KDE_FULL_SESSION");
}

static QString kwalletServiceName()
{
    auto *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return {};
    const QDBusReply<QStringList> activatable = bus->activatableServiceNames();
    const QStringList services = activatable.isValid() ? activatable.value() : QStringList{};
    if (bus->isServiceRegistered(QStringLiteral("org.kde.kwalletd6")) ||
        services.contains(QStringLiteral("org.kde.kwalletd6")))
        return QStringLiteral("org.kde.kwalletd6");
    if (bus->isServiceRegistered(QStringLiteral("org.kde.kwalletd5")) ||
        services.contains(QStringLiteral("org.kde.kwalletd5")))
        return QStringLiteral("org.kde.kwalletd5");
    return {};
}

static QString kwalletObjectPath(const QString &service)
{
    return service.endsWith(QLatin1Char('5'))
        ? QStringLiteral("/modules/kwalletd5")
        : QStringLiteral("/modules/kwalletd6");
}

static int openKWallet(QDBusInterface &wallet)
{
    QDBusReply<QString> walletName = wallet.call(QStringLiteral("localWallet"));
    if (!walletName.isValid() || walletName.value().isEmpty()) return -1;
    QDBusReply<int> handle = wallet.call(QStringLiteral("open"), walletName.value(),
                                          qlonglong(0), QString::fromLatin1(kwalletAppId));
    return handle.isValid() ? handle.value() : -1;
}

static void closeKWallet(QDBusInterface &wallet, int handle)
{
    if (handle >= 0)
        wallet.call(QStringLiteral("close"), handle, false, QString::fromLatin1(kwalletAppId));
}

static QString kwalletEntry(const QByteArray &path, const QByteArray &key)
{
    return QString::fromUtf8(key) + QLatin1Char(';') + QString::fromUtf8(path);
}

static QByteArray lookupKWallet(const QByteArray &path, const QByteArray &key)
{
    if (path.isEmpty() || key.isEmpty()) return {};
    const QString service = kwalletServiceName();
    if (service.isEmpty()) return {};
    QDBusInterface wallet(service, kwalletObjectPath(service),
                           QStringLiteral("org.kde.KWallet"), QDBusConnection::sessionBus());
    if (!wallet.isValid()) return {};
    const int handle = openKWallet(wallet);
    if (handle < 0) return {};
    QDBusReply<bool> hasFolder = wallet.call(QStringLiteral("hasFolder"), handle,
                                              QString::fromLatin1(kwalletFolder),
                                              QString::fromLatin1(kwalletAppId));
    QByteArray result;
    if (hasFolder.isValid() && hasFolder.value()) {
        QDBusReply<QString> password = wallet.call(QStringLiteral("readPassword"), handle,
            QString::fromLatin1(kwalletFolder), kwalletEntry(path, key),
            QString::fromLatin1(kwalletAppId));
        if (password.isValid()) result = password.value().toUtf8();
    }
    closeKWallet(wallet, handle);
    return result;
}

static bool storeKWallet(const QByteArray &path, const QByteArray &key, const QByteArray &value)
{
    if (path.isEmpty() || key.isEmpty() || value.isEmpty()) return false;
    const QString service = kwalletServiceName();
    if (service.isEmpty()) return false;
    QDBusInterface wallet(service, kwalletObjectPath(service),
                           QStringLiteral("org.kde.KWallet"), QDBusConnection::sessionBus());
    if (!wallet.isValid()) return false;
    const int handle = openKWallet(wallet);
    if (handle < 0) return false;
    QDBusReply<bool> hasFolder = wallet.call(QStringLiteral("hasFolder"), handle,
                                              QString::fromLatin1(kwalletFolder),
                                              QString::fromLatin1(kwalletAppId));
    bool ready = hasFolder.isValid() && hasFolder.value();
    if (!ready) {
        QDBusReply<bool> created = wallet.call(QStringLiteral("createFolder"), handle,
            QString::fromLatin1(kwalletFolder), QString::fromLatin1(kwalletAppId));
        ready = created.isValid() && created.value();
    }
    bool ok = false;
    if (ready) {
        QDBusReply<int> written = wallet.call(QStringLiteral("writePassword"), handle,
            QString::fromLatin1(kwalletFolder), kwalletEntry(path, key),
            QString::fromUtf8(value), QString::fromLatin1(kwalletAppId));
        ok = written.isValid() && written.value() == 0;
    }
    closeKWallet(wallet, handle);
    return ok;
}

static bool deleteKWallet(const QByteArray &path, const QByteArray &key)
{
    const QString service = kwalletServiceName();
    if (service.isEmpty()) return true;
    QDBusInterface wallet(service, kwalletObjectPath(service),
                           QStringLiteral("org.kde.KWallet"), QDBusConnection::sessionBus());
    if (!wallet.isValid()) return false;
    const int handle = openKWallet(wallet);
    if (handle < 0) return false;
    QDBusReply<bool> exists = wallet.call(QStringLiteral("hasEntry"), handle,
        QString::fromLatin1(kwalletFolder), kwalletEntry(path, key),
        QString::fromLatin1(kwalletAppId));
    bool ok = true;
    if (exists.isValid() && exists.value()) {
        QDBusReply<int> removed = wallet.call(QStringLiteral("removeEntry"), handle,
            QString::fromLatin1(kwalletFolder), kwalletEntry(path, key),
            QString::fromLatin1(kwalletAppId));
        ok = removed.isValid() && removed.value() == 0;
    }
    closeKWallet(wallet, handle);
    return ok;
}

static QByteArray lookupLibsecret(const QByteArray &path, const QByteArray &key)
{
    if (path.isEmpty() || key.isEmpty()) return {};
    GError *error = nullptr;
    gchar *password = secret_password_lookup_sync(
        &remminaSecretSchema, nullptr, &error,
        "filename", path.constData(), "key", key.constData(), nullptr);
    QByteArray result;
    if (!error && password) result = QByteArray(password);
    if (password) secret_password_free(password);
    if (error) g_error_free(error);
    return result;
}

static QByteArray lookupSecret(const QByteArray &path, const QByteArray &key)
{
    if (preferKWallet()) {
        const QByteArray walletSecret = lookupKWallet(path, key);
        if (!walletSecret.isEmpty()) return walletSecret;
        const QByteArray legacySecret = lookupLibsecret(path, key);
        if (!legacySecret.isEmpty()) {
            storeKWallet(path, key, legacySecret);
            return legacySecret;
        }
        return {};
    }
    return lookupLibsecret(path, key);
}

static bool allowedSecretKey(const QByteArray &key)
{
    return key == QByteArrayLiteral("password") ||
           key == QByteArrayLiteral("ssh_passphrase") ||
           key == QByteArrayLiteral("gateway_password");
}

static bool storeLibsecret(const QByteArray &path, const QByteArray &key, const QByteArray &value)
{
    GError *error = nullptr;
    const gboolean ok = secret_password_store_sync(
        &remminaSecretSchema, SECRET_COLLECTION_DEFAULT, "Remmina", value.constData(),
        nullptr, &error, "filename", path.constData(), "key", key.constData(), nullptr);
    if (error) g_error_free(error);
    return ok;
}

static bool storeSecret(const QByteArray &path, const QByteArray &key, const QByteArray &value)
{
    if (path.isEmpty() || !allowedSecretKey(key) || value.isEmpty()) return false;
    if (preferKWallet() && storeKWallet(path, key, value)) return true;
    return storeLibsecret(path, key, value);
}

static bool deleteLibsecret(const QByteArray &path, const QByteArray &key)
{
    GError *error = nullptr;
    const gboolean ok = secret_password_clear_sync(
        &remminaSecretSchema, nullptr, &error,
        "filename", path.constData(), "key", key.constData(), nullptr);
    if (error) g_error_free(error);
    return ok;
}

static bool deleteSecret(const QByteArray &path, const QByteArray &key)
{
    if (path.isEmpty() || !allowedSecretKey(key)) return false;
    const bool walletOk = deleteKWallet(path, key);
    const bool legacyOk = deleteLibsecret(path, key);
    return preferKWallet() ? walletOk : legacyOk;
}

static bool copyProfileSecrets(const QByteArray &sourcePath, const QByteArray &targetPath)
{
    if (sourcePath.isEmpty() || targetPath.isEmpty())
        return false;
    static const QByteArray keys[] = {
        QByteArrayLiteral("password"),
        QByteArrayLiteral("ssh_passphrase"),
        QByteArrayLiteral("gateway_password"),
    };
    QList<QByteArray> copiedKeys;
    for (const QByteArray &key : keys) {
        const QByteArray secret = lookupSecret(sourcePath, key);
        if (secret.isEmpty())
            continue;
        if (!storeSecret(targetPath, key, secret)) {
            for (const QByteArray &copiedKey : copiedKeys)
                deleteSecret(targetPath, copiedKey);
            return false;
        }
        copiedKeys.append(key);
    }
    return true;
}

static bool isHostConfirmation(const QString &prompt)
{
    return prompt.contains(QStringLiteral("yes/no"), Qt::CaseInsensitive) ||
           prompt.contains(QStringLiteral("authenticity of host"), Qt::CaseInsensitive) ||
           prompt.contains(QStringLiteral("fingerprint"), Qt::CaseInsensitive);
}

static QByteArray secretKeyForPrompt(const QString &prompt)
{
    if (prompt.contains(QStringLiteral("passphrase"), Qt::CaseInsensitive))
        return QByteArrayLiteral("ssh_passphrase");
    if (prompt.contains(QStringLiteral("password"), Qt::CaseInsensitive))
        return QByteArrayLiteral("password");
    return {};
}

static void answer(const QByteArray &value)
{
    std::fwrite(value.constData(), 1, size_t(value.size()), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}
int main(int argc, char **argv)
{
    const QByteArray profilePath = qgetenv("REMMINA_PROFILE_PATH");
    const QByteArray requestedKey = qgetenv("REMMINA_SECRET_KEY").isEmpty()
        ? QByteArrayLiteral("password") : qgetenv("REMMINA_SECRET_KEY");

    if (argc > 1 && std::strcmp(argv[1], "--store") == 0) {
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly)) return 2;
        return storeSecret(profilePath, requestedKey, input.readAll()) ? 0 : 1;
    }
    if (argc > 1 && std::strcmp(argv[1], "--delete") == 0)
        return deleteSecret(profilePath, requestedKey) ? 0 : 1;
    if (argc > 2 && std::strcmp(argv[1], "--copy-profile-secrets") == 0)
        return copyProfileSecrets(profilePath, QByteArray(argv[2])) ? 0 : 1;

    if (argc > 1 && std::strcmp(argv[1], "--check-kwallet") == 0)
        return lookupKWallet(profilePath, requestedKey).isEmpty() ? 1 : 0;
    if (argc > 1 && std::strcmp(argv[1], "--migrate-to-kwallet") == 0) {
        const QByteArray legacy = lookupLibsecret(profilePath, requestedKey);
        return !legacy.isEmpty() && storeKWallet(profilePath, requestedKey, legacy) ? 0 : 1;
    }
    if (argc > 1 && std::strcmp(argv[1], "--check") == 0) {
        return lookupSecret(profilePath, requestedKey).isEmpty() ? 1 : 0;
    }
    if (argc > 1 && std::strcmp(argv[1], "--lookup") == 0) {
        const QByteArray secret = lookupSecret(profilePath, requestedKey);
        if (secret.isEmpty())
            return 1;
        std::fwrite(secret.constData(), 1, size_t(secret.size()), stdout);
        std::fflush(stdout);
        return 0;
    }

    const QString prompt = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                    : QStringLiteral("SSH authentication");

    // Fast path for saved credentials: do not initialize a GUI platform at all.
    // This lets OpenSSH/SSHFS use the helper from detached or headless child processes.
    const QByteArray promptKey = secretKeyForPrompt(prompt);
    if (!promptKey.isEmpty()) {
        const QByteArray saved = lookupSecret(profilePath, promptKey);
        if (!saved.isEmpty()) {
            answer(saved);
            return 0;
        }
    }

    // CLI automation must never fall back to a password dialog. It either uses
    // an already stored secret or fails cleanly without exposing credentials.
    if (qEnvironmentVariableIsSet("REMMINA_ASKPASS_NO_PROMPT"))
        return 1;

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Remmina Qt Askpass"));

    if (isHostConfirmation(prompt)) {
        const auto result = QMessageBox::question(nullptr, QObject::tr("确认 SSH 主机"), prompt,
                                                   QMessageBox::Yes | QMessageBox::No,
                                                   QMessageBox::No);
        answer(result == QMessageBox::Yes ? QByteArrayLiteral("yes") : QByteArrayLiteral("no"));
        return result == QMessageBox::Yes ? 0 : 1;
    }

    bool ok = false;
    const QString typed = QInputDialog::getText(
        nullptr, QObject::tr("SSH 认证"), prompt,
        QLineEdit::Password, QString(), &ok);
    if (!ok)
        return 1;
    answer(typed.toUtf8());
    return 0;
}
