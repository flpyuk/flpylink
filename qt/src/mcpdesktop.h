#pragma once

#include <QtGlobal>

#if defined(Q_OS_LINUX)
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace McpDesktop {
#if defined(Q_OS_LINUX)
namespace Detail {
inline bool ownedSocket(const QByteArray &path, uid_t user)
{
    struct stat info{};
    return ::lstat(path.constData(), &info) == 0 && S_ISSOCK(info.st_mode) && info.st_uid == user;
}

// Some stdio clients pass HOME and PATH but omit the desktop environment.
// The GUI and credential helper must use the same local bus. Never replace
// an explicit address (even an empty one) or discover another user's session.
inline void restore(const QByteArray &runtime, const QByteArray &loginHome, uid_t user)
{
    if (qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS") ||
        qEnvironmentVariableIntValue("REMMINA_QT_HEADLESS_PTY") == 1 ||
        loginHome.isEmpty() || qgetenv("HOME") != loginHome ||
        (qEnvironmentVariableIsSet("XDG_RUNTIME_DIR") && qgetenv("XDG_RUNTIME_DIR") != runtime))
        return;

    struct stat info{};
    const auto bus = runtime + "/bus";
    if (::lstat(runtime.constData(), &info) != 0 || !S_ISDIR(info.st_mode) ||
        info.st_uid != user || (info.st_mode & 0777) != 0700 || !ownedSocket(bus, user))
        return;
    qputenv("XDG_RUNTIME_DIR", runtime);
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + bus);

    // An existing desktop host needs only the bus. Auto-start a missing host
    // only when the graphical session can be identified unambiguously.
    if (qEnvironmentVariableIsSet("DISPLAY") || qEnvironmentVariableIsSet("WAYLAND_DISPLAY") ||
        qEnvironmentVariableIsSet("WAYLAND_SOCKET") || qEnvironmentVariableIsSet("QT_QPA_PLATFORM"))
        return;
    const QDir directory(QFile::decodeName(runtime));
    const auto entries = directory.entryList({QStringLiteral("wayland-*")}, QDir::System | QDir::NoSymLinks);
    QByteArray display;
    for (const auto &entry : entries) {
        const auto name = QFile::encodeName(entry);
        if (!ownedSocket(runtime + '/' + name, user)) continue;
        if (!display.isEmpty()) return;
        display = name;
    }
    if (!display.isEmpty()) qputenv("WAYLAND_DISPLAY", display);
}
} // namespace Detail
#endif

// Call before the first Qt D-Bus lookup. Child processes inherit the result.
inline void prepare()
{
#if defined(Q_OS_LINUX)
    const auto user = ::getuid();
    if (user != ::geteuid() || qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS")) return;
    struct passwd entry{};
    struct passwd *found = nullptr;
    char buffer[16384];
    if (::getpwuid_r(user, &entry, buffer, sizeof(buffer), &found) != 0 || !found || !entry.pw_dir)
        return;
    Detail::restore("/run/user/" + QByteArray::number(user), entry.pw_dir, user);
#endif
}
} // namespace McpDesktop
