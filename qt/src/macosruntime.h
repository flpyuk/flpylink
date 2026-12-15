#pragma once

// Keep distribution runtime setup separate from Linux and from stdin/stdout.
#if defined(Q_OS_MACOS)
#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QProcess>
#include <QString>
#include <mach-o/dyld.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>

namespace FlpyMacRuntime {
inline QString realExecutable()
{
    uint32_t size = 1024;
    QByteArray path(size, '\0');
    if (_NSGetExecutablePath(path.data(), &size) != 0) {
        path.resize(size);
        if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
    }
    return QFileInfo(QFile::decodeName(path.constData())).canonicalFilePath();
}

inline bool socketResponds(const QByteArray &name)
{
    struct sockaddr_un sockaddr{};
    sockaddr.sun_family = AF_UNIX;
    sockaddr.sun_len = sizeof(sockaddr);
    if (name.size() >= sizeof(sockaddr.sun_path)) return false;
    std::memcpy(sockaddr.sun_path, name.constData(), size_t(name.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return false;
    const bool ready = ::connect(fd, reinterpret_cast<struct sockaddr *>(&sockaddr),
                                 sizeof(sockaddr)) == 0;
    ::close(fd);
    return ready;
}

// Finder and stdio clients usually have different PATH values and neither
// exports DBUS_SESSION_BUS_ADDRESS. Give the app and its compatibility MCP
// entry point the same per-user local bus without an installed launch agent.
inline void prepare()
{
    const QString executable = realExecutable();
    if (executable.isEmpty()) return;
    const QDir binary(QFileInfo(executable).absolutePath());
    if (!binary.path().endsWith(QStringLiteral(".app/Contents/MacOS"))) return;
    const QString daemon = binary.filePath(QStringLiteral("dbus-daemon"));
    if (!QFileInfo(daemon).isExecutable()) return; // build tree, no deployed bundle
    const auto path = QFile::encodeName(binary.path());
    const auto inherited = qgetenv("PATH");
    qputenv("PATH", path + ":/usr/bin:/bin:/usr/sbin:/sbin" +
                    (inherited.isEmpty() ? QByteArray() : ":" + inherited));
    if (qEnvironmentVariableIsSet("DBUS_SESSION_BUS_ADDRESS")) return;

    const size_t size = ::confstr(_CS_DARWIN_USER_TEMP_DIR, nullptr, 0);
    if (size < 2 || size > 256) return;
    QByteArray base(qsizetype(size), '\0');
    if (::confstr(_CS_DARWIN_USER_TEMP_DIR, base.data(), size) != size) return;
    base.chop(1);
    base += "/flpylink";
    const auto socket = base + "/bus";
    struct stat attr{};
    if (::mkdir(base.constData(), 0700) != 0 && errno != EEXIST) return;
    if (::lstat(base.constData(), &attr) != 0 || !S_ISDIR(attr.st_mode) ||
        attr.st_uid != ::geteuid() || (attr.st_mode & 0777) != 0700) return;

    QLockFile lock(QFile::decodeName(base + "/lock"));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(3500)) return;
    if (!socketResponds(socket)) {
        if (::lstat(socket.constData(), &attr) == 0 &&
            (!S_ISSOCK(attr.st_mode) || attr.st_uid != ::geteuid() ||
             ::unlink(socket.constData()) != 0)) return;
        const QString config = binary.absoluteFilePath(QStringLiteral("../Resources/flpylink-bus.conf"));
        const QString address = QStringLiteral("--address=unix:path=") + QFile::decodeName(socket);
        QProcess start;
        start.setStandardInputFile(QProcess::nullDevice());
        start.setStandardOutputFile(QProcess::nullDevice());
        start.setStandardErrorFile(QProcess::nullDevice());
        start.start(daemon, {QStringLiteral("--config-file=") + config, address, QStringLiteral("--fork")});
        if (!start.waitForFinished(4500) || start.exitCode() != 0 || !socketResponds(socket)) return;
    }
    qputenv("DBUS_SESSION_BUS_ADDRESS", "unix:path=" + socket);
}
} // namespace FlpyMacRuntime
#endif
