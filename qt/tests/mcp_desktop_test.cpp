#include "mcpdesktop.h"

#include <QCoreApplication>
#include <QTemporaryDir>

#if defined(Q_OS_LINUX)
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>

// Only create filesystem socket entries. No desktop services or credentials
// are accessed, and the fixture never listens for connections.
static bool socketEntry(const QByteArray &path)
{
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= qsizetype(sizeof(address.sun_path))) return false;
    std::memcpy(address.sun_path, path.constData(), size_t(path.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;
    const bool bound = ::bind(fd, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0;
    ::close(fd);
    return bound;
}
#endif

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
#if defined(Q_OS_LINUX)
    QTemporaryDir root;
    if (!root.isValid()) return 1;
    const auto runtime = QFile::encodeName(root.path());
    const auto home = runtime + "/home";
    const auto user = ::getuid();
    const auto reset = [&] {
        qputenv("HOME", home);
        for (auto *key : {"DBUS_SESSION_BUS_ADDRESS", "XDG_RUNTIME_DIR", "DISPLAY", "WAYLAND_DISPLAY",
                          "WAYLAND_SOCKET", "QT_QPA_PLATFORM", "REMMINA_QT_HEADLESS_PTY"})
            qunsetenv(key);
    };
    const auto restore = [&] { McpDesktop::Detail::restore(runtime, home, user); };
    const auto restored = [&] {
        return qgetenv("XDG_RUNTIME_DIR") == runtime &&
               qgetenv("DBUS_SESSION_BUS_ADDRESS") == "unix:path=" + runtime + "/bus";
    };
    const auto untouched = [] {
        return !qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS") &&
               !qEnvironmentVariableIsSet("XDG_RUNTIME_DIR") && !qEnvironmentVariableIsSet("WAYLAND_DISPLAY");
    };
    reset();
    restore();
    if (!untouched()) return 2;
    if (!socketEntry(runtime + "/other") ||
        ::symlink("other", (runtime + "/bus").constData()) != 0) return 3;
    restore();
    if (!untouched() || ::unlink((runtime + "/bus").constData()) != 0 ||
        !socketEntry(runtime + "/bus")) return 4;
    McpDesktop::Detail::restore(runtime, home, user + 1);
    if (!untouched() || ::chmod(runtime.constData(), 0755) != 0) return 5;
    restore();
    if (!untouched() || ::chmod(runtime.constData(), 0700) != 0) return 6;
    restore();
    if (!restored() || qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) return 7;

    reset();
    if (!socketEntry(runtime + "/wayland-7") ||
        ::symlink("other", (runtime + "/wayland-8").constData()) != 0) return 8;
    restore();
    if (!restored() || qgetenv("WAYLAND_DISPLAY") != "wayland-7") return 9;
    reset();
    qputenv("XDG_RUNTIME_DIR", runtime);
    qputenv("DISPLAY", ":test");
    restore();
    if (!restored() || qEnvironmentVariableIsSet("WAYLAND_DISPLAY") || qgetenv("DISPLAY") != ":test") return 10;
    reset();
    qputenv("WAYLAND_DISPLAY", "configured");
    restore();
    if (!restored() || qgetenv("WAYLAND_DISPLAY") != "configured") return 11;
    reset();
    if (!socketEntry(runtime + "/wayland-9")) return 12;
    restore();
    if (!restored() || qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) return 13;

    for (auto *address : {"", "unix:path=/nonexistent-isolated-bus"}) {
        reset();
        qputenv("DBUS_SESSION_BUS_ADDRESS", address);
        restore();
        if (qgetenv("DBUS_SESSION_BUS_ADDRESS") != address || qEnvironmentVariableIsSet("XDG_RUNTIME_DIR")) return 14;
    }
    reset();
    qputenv("XDG_RUNTIME_DIR", runtime + "/other-runtime");
    restore();
    if (qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS") ||
        qgetenv("XDG_RUNTIME_DIR") != runtime + "/other-runtime") return 15;
    reset();
    qputenv("REMMINA_QT_HEADLESS_PTY", "1");
    restore();
    if (!untouched()) return 16;
    reset();
    qputenv("HOME", runtime + "/alternate-home");
    restore();
    if (!untouched()) return 17;
#endif
    return 0;
}
