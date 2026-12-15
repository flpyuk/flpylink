#if defined(__APPLE__)
#include <Security/Security.h>
#else
#include <libsecret/secret.h>
#endif

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDBusVariant>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QString>
#include <QTimer>
#include <QVBoxLayout>

#include <cstdio>
#include <cstring>
#include <optional>

static bool isScopedPassphraseKey(const QByteArray &key)
{
    const QByteArray prefix = QByteArrayLiteral("ssh_passphrase:");
    if (!key.startsWith(prefix) || key.size() != prefix.size() + 64) return false;
    for (qsizetype i = prefix.size(); i < key.size(); ++i)
        if (!((key.at(i) >= '0' && key.at(i) <= '9') ||
              (key.at(i) >= 'a' && key.at(i) <= 'f')))
            return false;
    return true;
}

static bool allowedSecretKey(const QByteArray &key)
{
    return isScopedPassphraseKey(key) || key == QByteArrayLiteral("password") ||
           key == QByteArrayLiteral("ssh_passphrase") ||
           key == QByteArrayLiteral("gateway_password");
}

#if defined(Q_OS_MACOS)
// Login Keychain (not an iCloud/Data Protection access group). The helper is
// the only process that retrieves passwords. An automated SSH operation never
// triggers a Keychain unlock/access dialog.
namespace {
constexpr char keychainService[] = "uk.flpy.FlpyLink.credentials";

class KeychainInteraction {
public:
    KeychainInteraction()
        : required(qEnvironmentVariableIsSet("REMMINA_ASKPASS_NO_PROMPT"))
    {
        if (required)
            configured = SecKeychainGetUserInteractionAllowed(&previous) == errSecSuccess &&
                         SecKeychainSetUserInteractionAllowed(false) == errSecSuccess;
    }
    ~KeychainInteraction()
    {
        if (required && configured) SecKeychainSetUserInteractionAllowed(previous);
    }
    explicit operator bool() const { return configured; }
private:
    bool required;
    bool configured = !required;
    Boolean previous = true;
};

QByteArray keychainAccount(const QByteArray &path, const QByteArray &key)
{
    // Length prefix makes the profile/key namespace unambiguous. Paths and
    // private-key scope hashes are metadata, not passphrases.
    return QByteArray::number(path.size()) + ':' + path + key;
}

OSStatus findKeychainItem(SecKeychainRef keychain, const QByteArray &account,
                          UInt32 *length, void **data, SecKeychainItemRef *item)
{
    return SecKeychainFindGenericPassword(keychain, sizeof(keychainService) - 1, keychainService,
                                          UInt32(account.size()), account.constData(), length, data, item);
}
}

static QByteArray lookupSecret(const QByteArray &path, const QByteArray &key)
{
    if (path.isEmpty() || !allowedSecretKey(key)) return {};
    const KeychainInteraction interaction;
    SecKeychainRef keychain = nullptr;
    if (!interaction || SecKeychainCopyDefault(&keychain) != errSecSuccess) return {};
    UInt32 length = 0;
    void *data = nullptr;
    const OSStatus status = findKeychainItem(keychain, keychainAccount(path, key), &length, &data, nullptr);
    const QByteArray result = status == errSecSuccess && data
        ? QByteArray(static_cast<const char *>(data), qsizetype(length)) : QByteArray();
    if (data) SecKeychainItemFreeContent(nullptr, data);
    CFRelease(keychain);
    return result;
}

static bool storeSecret(const QByteArray &path, const QByteArray &key, const QByteArray &value)
{
    if (path.isEmpty() || !allowedSecretKey(key) || value.isEmpty()) return false;
    const KeychainInteraction interaction;
    SecKeychainRef keychain = nullptr;
    if (!interaction || SecKeychainCopyDefault(&keychain) != errSecSuccess) return false;
    const auto account = keychainAccount(path, key);
    SecKeychainItemRef existing = nullptr;
    OSStatus status = findKeychainItem(keychain, account, nullptr, nullptr, &existing);
    if (status == errSecSuccess && existing) {
        status = SecKeychainItemModifyAttributesAndData(existing, nullptr, UInt32(value.size()), value.constData());
    } else if (status == errSecItemNotFound) {
        status = SecKeychainAddGenericPassword(keychain, sizeof(keychainService) - 1, keychainService,
                                               UInt32(account.size()), account.constData(),
                                               UInt32(value.size()), value.constData(), nullptr);
    }
    if (existing) CFRelease(existing);
    CFRelease(keychain);
    return status == errSecSuccess;
}

static bool deleteSecret(const QByteArray &path, const QByteArray &key)
{
    if (path.isEmpty() || !allowedSecretKey(key)) return false;
    const KeychainInteraction interaction;
    SecKeychainRef keychain = nullptr;
    if (!interaction || SecKeychainCopyDefault(&keychain) != errSecSuccess) return false;
    SecKeychainItemRef item = nullptr;
    OSStatus status = findKeychainItem(keychain, keychainAccount(path, key), nullptr, nullptr, &item);
    if (status == errSecSuccess && item) status = SecKeychainItemDelete(item);
    if (item) CFRelease(item);
    CFRelease(keychain);
    return status == errSecSuccess || status == errSecItemNotFound;
}

static void printBackendStatus()
{
    auto state = "unavailable";
    bool usable = false;
    SecKeychainRef keychain = nullptr;
    if (SecKeychainCopyDefault(&keychain) == errSecSuccess) {
        SecKeychainStatus status = 0;
        if (SecKeychainGetStatus(keychain, &status) == errSecSuccess) {
            usable = status & kSecUnlockStateStatus;
            state = usable ? "ready" : "locked";
        }
        CFRelease(keychain);
    }
    std::printf("selected=keychain\nactive=keychain\nusable=%d\nkeychain=%s\n", usable ? 1 : 0, state);
    std::fflush(stdout);
}
#else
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

enum class CredentialBackend {
    Auto,
    KWallet,
    SecretService,
};

static bool preferKWallet()
{
    const QString desktop = QString::fromLocal8Bit(qgetenv("XDG_CURRENT_DESKTOP"));
    return desktop.contains(QStringLiteral("KDE"), Qt::CaseInsensitive) ||
           qEnvironmentVariableIsSet("KDE_FULL_SESSION");
}

static CredentialBackend configuredBackend()
{
    QString value = QString::fromLocal8Bit(qgetenv("REMMINA_CREDENTIAL_BACKEND")).trimmed().toLower();
    if (value.isEmpty()) {
        QSettings settings(QStringLiteral("Remmina"), QStringLiteral("Remmina Qt"));
        value = settings.value(QStringLiteral("credentials/backend"), QStringLiteral("auto"))
                    .toString().trimmed().toLower();
    }
    if (value == QStringLiteral("kwallet")) return CredentialBackend::KWallet;
    if (value == QStringLiteral("secret-service") || value == QStringLiteral("libsecret") ||
        value == QStringLiteral("gnome"))
        return CredentialBackend::SecretService;
    return CredentialBackend::Auto;
}

static QString backendName(CredentialBackend backend)
{
    switch (backend) {
    case CredentialBackend::KWallet: return QStringLiteral("kwallet");
    case CredentialBackend::SecretService: return QStringLiteral("secret-service");
    case CredentialBackend::Auto: return QStringLiteral("auto");
    }
    return QStringLiteral("auto");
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
    bool ok = exists.isValid();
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
    switch (configuredBackend()) {
    case CredentialBackend::KWallet:
        return lookupKWallet(path, key);
    case CredentialBackend::SecretService:
        return lookupLibsecret(path, key);
    case CredentialBackend::Auto:
        if (preferKWallet()) {
            const QByteArray walletSecret = lookupKWallet(path, key);
            if (!walletSecret.isEmpty()) return walletSecret;
            return lookupLibsecret(path, key);
        }
        {
            const QByteArray secretServiceSecret = lookupLibsecret(path, key);
            if (!secretServiceSecret.isEmpty()) return secretServiceSecret;
            return lookupKWallet(path, key);
        }
    }
    return {};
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
    switch (configuredBackend()) {
    case CredentialBackend::KWallet:
        return storeKWallet(path, key, value);
    case CredentialBackend::SecretService:
        return storeLibsecret(path, key, value);
    case CredentialBackend::Auto:
        if (preferKWallet()) {
            if (storeKWallet(path, key, value)) return true;
            return storeLibsecret(path, key, value);
        }
        if (storeLibsecret(path, key, value)) return true;
        return storeKWallet(path, key, value);
    }
    return false;
}

static bool deleteLibsecret(const QByteArray &path, const QByteArray &key)
{
    auto *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return false;
    const auto serviceName = QStringLiteral("org.freedesktop.secrets");
    const auto registered = bus->isServiceRegistered(serviceName);
    const auto activatable = bus->activatableServiceNames();
    if (registered.isValid() && !registered.value() && activatable.isValid() &&
        !activatable.value().contains(serviceName))
        return true; // An absent backend cannot contain a stale copy.

    GError *error = nullptr;
    secret_password_clear_sync(&remminaSecretSchema, nullptr, &error,
        "filename", path.constData(), "key", key.constData(), nullptr);
    if (!error) return true; // No matching item is already forgotten.
    g_error_free(error);
    return false;
}

static bool deleteSecret(const QByteArray &path, const QByteArray &key)
{
    if (path.isEmpty() || !allowedSecretKey(key)) return false;
    // "Forget password" must not leave a stale copy in a backend that is not
    // currently selected. Missing entries are treated as success.
    const bool walletOk = deleteKWallet(path, key);
    const bool secretServiceOk = deleteLibsecret(path, key);
    return walletOk && secretServiceOk;
}


static QString kwalletState()
{
    const QString service = kwalletServiceName();
    if (service.isEmpty()) return QStringLiteral("unavailable");
    QDBusInterface wallet(service, kwalletObjectPath(service),
                           QStringLiteral("org.kde.KWallet"), QDBusConnection::sessionBus());
    if (!wallet.isValid()) return QStringLiteral("unavailable");
    QDBusReply<QString> walletName = wallet.call(QStringLiteral("localWallet"));
    if (!walletName.isValid() || walletName.value().isEmpty()) return QStringLiteral("unavailable");
    QDBusReply<bool> open = wallet.call(QStringLiteral("isOpen"), walletName.value());
    if (!open.isValid()) return QStringLiteral("unavailable");
    return open.value() ? QStringLiteral("ready") : QStringLiteral("locked");
}

static QString secretServiceState()
{
    auto *bus = QDBusConnection::sessionBus().interface();
    if (!bus) return QStringLiteral("unavailable");
    const QDBusReply<QStringList> activatable = bus->activatableServiceNames();
    const QStringList services = activatable.isValid() ? activatable.value() : QStringList{};
    const QString serviceName = QStringLiteral("org.freedesktop.secrets");
    if (!bus->isServiceRegistered(serviceName) && !services.contains(serviceName))
        return QStringLiteral("unavailable");

    QDBusInterface service(serviceName, QStringLiteral("/org/freedesktop/secrets"),
                           QStringLiteral("org.freedesktop.Secret.Service"),
                           QDBusConnection::sessionBus());
    if (!service.isValid()) return QStringLiteral("unavailable");
    QDBusReply<QDBusObjectPath> alias = service.call(QStringLiteral("ReadAlias"), QStringLiteral("default"));
    if (!alias.isValid() || alias.value().path() == QStringLiteral("/"))
        alias = service.call(QStringLiteral("ReadAlias"), QStringLiteral("login"));
    if (!alias.isValid() || alias.value().path() == QStringLiteral("/"))
        return QStringLiteral("available");
    QDBusInterface collection(serviceName, alias.value().path(),
                              QStringLiteral("org.freedesktop.Secret.Collection"),
                              QDBusConnection::sessionBus());
    if (!collection.isValid()) return QStringLiteral("unavailable");
    const QVariant locked = collection.property("Locked");
    if (!locked.isValid()) return QStringLiteral("available");
    return locked.toBool() ? QStringLiteral("locked") : QStringLiteral("ready");
}

static void printBackendStatus()
{
    const CredentialBackend selected = configuredBackend();
    const QString kwallet = kwalletState();
    const QString secretService = secretServiceState();
    QString active;
    bool usable = false;
    if (selected == CredentialBackend::KWallet) {
        active = QStringLiteral("kwallet");
        usable = kwallet == QStringLiteral("ready");
    } else if (selected == CredentialBackend::SecretService) {
        active = QStringLiteral("secret-service");
        usable = secretService == QStringLiteral("ready");
    } else if (preferKWallet()) {
        active = QStringLiteral("kwallet");
        usable = kwallet == QStringLiteral("ready");
    } else {
        active = QStringLiteral("secret-service");
        usable = secretService == QStringLiteral("ready");
    }
    std::printf("selected=%s\nactive=%s\nusable=%d\nkwallet=%s\nsecret-service=%s\n",
                backendName(selected).toUtf8().constData(), active.toUtf8().constData(), usable ? 1 : 0,
                kwallet.toUtf8().constData(), secretService.toUtf8().constData());
    std::fflush(stdout);
}

#endif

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

static bool preferRememberPassphrase(const QByteArray &profilePath)
{
    QFile file(QString::fromLocal8Bit(profilePath));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
    bool inRemmina = false;
    while (!file.atEnd()) {
        const QByteArray line = file.readLine(4096).trimmed();
        if (line.startsWith('[')) {
            inRemmina = line == QByteArrayLiteral("[remmina]");
        } else if (inRemmina && line.startsWith("remmina_qt_remember_passphrase=")) {
            const QByteArray value = line.mid(sizeof("remmina_qt_remember_passphrase=") - 1).trimmed();
            return value == QByteArrayLiteral("1") || value == QByteArrayLiteral("true");
        }
    }
    return false;
}

static void answer(const QByteArray &value)
{
    std::fwrite(value.constData(), 1, size_t(value.size()), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}
static std::optional<int> runWithoutGui(int argc, char **argv, const QByteArray &profilePath,
                                        const QString &prompt)
{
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

    if (argc > 1 && std::strcmp(argv[1], "--backend-status") == 0) {
        printBackendStatus();
        return 0;
    }
#if !defined(Q_OS_MACOS)
    if (argc > 1 && std::strcmp(argv[1], "--check-kwallet") == 0)
        return lookupKWallet(profilePath, requestedKey).isEmpty() ? 1 : 0;
    if (argc > 1 && std::strcmp(argv[1], "--check-libsecret") == 0)
        return lookupLibsecret(profilePath, requestedKey).isEmpty() ? 1 : 0;
    if (argc > 1 && std::strcmp(argv[1], "--delete-libsecret") == 0)
        return deleteLibsecret(profilePath, requestedKey) ? 0 : 1;
    if (argc > 1 && std::strcmp(argv[1], "--migrate-to-kwallet") == 0) {
        const QByteArray legacy = lookupLibsecret(profilePath, requestedKey);
        return !legacy.isEmpty() && storeKWallet(profilePath, requestedKey, legacy) ? 0 : 1;
    }
#endif
    if (argc > 1 && std::strcmp(argv[1], "--check") == 0) {
#if defined(Q_OS_MACOS)
        // Merely opening a saved profile must not display a Keychain prompt.
        qputenv("REMMINA_ASKPASS_NO_PROMPT", "1");
#endif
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

    // Fast path for saved credentials: do not initialize a GUI platform at all.
    // This lets OpenSSH/SSHFS use the helper from detached or headless child processes.
    const QByteArray promptKey = secretKeyForPrompt(prompt);
    const bool keyPrompt = promptKey == QByteArrayLiteral("ssh_passphrase");
    const QByteArray scope = qgetenv("REMMINA_QT_SFTP_PASSPHRASE_KEY");
    const bool useScoped = keyPrompt && isScopedPassphraseKey(scope);
    const bool retry = prompt.contains(QStringLiteral("bad passphrase"), Qt::CaseInsensitive);
    if (!promptKey.isEmpty() && !isHostConfirmation(prompt) && !(keyPrompt && retry)) {
        const QByteArray saved = lookupSecret(profilePath, useScoped ? scope : promptKey);
        if (!saved.isEmpty()) {
            answer(saved);
            return 0;
        }
    }

    // When SSH is owned by FlpyLink, show authentication *in the main GUI*
    // instead of relying on Wayland activation of a detached askpass window.
    // The short-lived AF_UNIX socket is user-only; no secret goes via argv/env.
    const QString guiSocket = qEnvironmentVariable("REMMINA_QT_ASKPASS_SOCKET");
    const QString guiToken = qEnvironmentVariable("REMMINA_QT_ASKPASS_TOKEN");
    if (!guiSocket.isEmpty() && !guiToken.isEmpty() &&
        !qEnvironmentVariableIsSet("REMMINA_ASKPASS_NO_PROMPT")) {
        QLocalSocket socket;
        socket.connectToServer(guiSocket, QIODevice::ReadWrite);
        if (socket.waitForConnected(1500)) {
            const QJsonObject request{{QStringLiteral("token"), guiToken},
                                      {QStringLiteral("prompt"), prompt}};
            socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
            if (socket.waitForBytesWritten(1500) && socket.waitForReadyRead(120000)) {
                const QJsonDocument result = QJsonDocument::fromJson(socket.readAll());
                if (result.isObject() && result.object().value(QStringLiteral("accepted")).toBool()) {
                    const QByteArray secret = QByteArray::fromBase64(
                        result.object().value(QStringLiteral("value")).toString().toLatin1());
                    if (promptKey == QByteArrayLiteral("ssh_passphrase") &&
                        !useScoped && result.object().value(QStringLiteral("remember")).toBool() &&
                        !storeSecret(profilePath, promptKey, secret)) {
                        // Failed store does not block the current connection.
                        std::fprintf(stderr, "FlpyLink: unable to save SSH key passphrase\n");
                    }
                    answer(secret);
                    return 0;
                }
            }
            // A cancelled/failed in-GUI request must not open another dialog.
            return 1;
        }
    }

    // CLI automation must never fall back to a password dialog. It either uses
    // an already stored secret or fails cleanly without exposing credentials.
    if (useScoped || qEnvironmentVariableIsSet("REMMINA_ASKPASS_NO_PROMPT"))
        return 1;

    return std::nullopt;
}

int main(int argc, char **argv)
{
    const QByteArray profilePath = qgetenv("REMMINA_PROFILE_PATH");
    const QString prompt = argc > 1 ? QString::fromLocal8Bit(argv[1])
                                    : QStringLiteral("SSH authentication");
    {
        // QtDBus requires a QCoreApplication even for its synchronous methods.
        // Do not load a window-system plugin for wallet commands or cached answers.
        QCoreApplication core(argc, argv);
        if (const auto status = runWithoutGui(argc, argv, profilePath, prompt))
            return *status;
    }

    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("FlpyLink Askpass"));
    const QByteArray promptKey = secretKeyForPrompt(prompt);

    if (isHostConfirmation(prompt)) {
        QMessageBox confirm(QMessageBox::Question, QObject::tr("确认 SSH 主机"), prompt,
                            QMessageBox::Yes | QMessageBox::No);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        confirm.setDefaultButton(QMessageBox::No);
        const auto result = confirm.exec();
        answer(result == QMessageBox::Yes ? QByteArrayLiteral("yes") : QByteArrayLiteral("no"));
        return result == QMessageBox::Yes ? 0 : 1;
    }

    // This is an application-owned dialog, not a compositor/system password prompt.
    // A standalone askpass process has no Qt parent in Remmina's process; request
    // attention/focus explicitly (Wayland may still enforce activation policies).
    QDialog dialog;
    dialog.setObjectName(QStringLiteral("remminaAskpassDialog"));
    dialog.setWindowTitle(promptKey == QByteArrayLiteral("ssh_passphrase")
                              ? QObject::tr("FlpyLink · 解锁 SSH 私钥")
                              : QObject::tr("FlpyLink · SSH 认证"));
    dialog.setWindowFlag(Qt::WindowStaysOnTopHint);
    dialog.setWindowModality(Qt::ApplicationModal);
    dialog.setMinimumWidth(430);
    auto *layout = new QVBoxLayout(&dialog);
    auto *title = new QLabel(QObject::tr("需要输入 SSH 认证信息才能继续连接"), &dialog);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    title->setFont(titleFont);
    layout->addWidget(title);
    auto *promptLabel = new QLabel(prompt, &dialog);
    promptLabel->setTextFormat(Qt::PlainText);
    promptLabel->setWordWrap(true);
    promptLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(promptLabel);
    auto *input = new QLineEdit(&dialog);
    input->setObjectName(QStringLiteral("sshSecretInput"));
    input->setEchoMode(QLineEdit::Password);
    input->setPlaceholderText(QObject::tr("请输入口令"));
    layout->addWidget(input);
    QCheckBox *remember = nullptr;
    if (promptKey == QByteArrayLiteral("ssh_passphrase") && !profilePath.isEmpty()) {
#if defined(Q_OS_MACOS)
        remember = new QCheckBox(QObject::tr("将此私钥口令存到 macOS 钥匙串"), &dialog);
#else
        remember = new QCheckBox(QObject::tr("记住此私钥口令（KWallet / Secret Service）"), &dialog);
#endif
        remember->setObjectName(QStringLiteral("rememberKeyPassphrase"));
        remember->setChecked(preferRememberPassphrase(profilePath));
        layout->addWidget(remember);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QObject::tr("解锁并连接"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QObject::tr("取消"));
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(input, &QLineEdit::returnPressed, &dialog, &QDialog::accept);
    QTimer::singleShot(0, &dialog, [&dialog, input] {
        dialog.raise();
        dialog.activateWindow();
        input->setFocus(Qt::OtherFocusReason);
    });
    if (dialog.exec() != QDialog::Accepted) return 1;
    const QByteArray typed = input->text().toUtf8();
    if (remember && remember->isChecked() && !typed.isEmpty() &&
        !storeSecret(profilePath, QByteArrayLiteral("ssh_passphrase"), typed)) {
        QMessageBox::warning(&dialog, QObject::tr("未能记住私钥口令"),
                             QObject::tr("系统凭据存储未能保存此口令，本次连接仍会继续。"));
    }
    answer(typed);
    return 0;
}
