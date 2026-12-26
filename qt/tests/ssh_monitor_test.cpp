#include "sshmonitor.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

namespace {
template <typename Check>
bool waitFor(Check done)
{
    QElapsedTimer timer;
    timer.start();
    while (!done() && timer.elapsed() < 5000) {
        QCoreApplication::processEvents();
        QThread::msleep(3);
    }
    return done();
}
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    if (!tmp.isValid()) return 1;
    QFile ssh(tmp.filePath("test ssh"));
    if (!ssh.open(QIODevice::WriteOnly)) return 2;
    // No network access. Only the local fixture mode runs the actual collector.
    ssh.write(R"SH(#!/bin/sh
set -eu
test "$1" = -F && test "$2" = /dev/null && test "$3" = -S && test "$4" = "$TEST_CONTROL" || exit 72
shift 4
for opt in ControlMaster=no ProxyCommand=false BatchMode=yes ClearAllForwardings=yes; do
    test "$1" = -o && test "$2" = "$opt" || exit 73
    shift 2
done
test "$1" = -T && test "$2" = flpylink-session && test "$#" = 3 || exit 74
case "$TEST_MODE" in
    first) printf 'U 100\nC 120 30\nM 64 10\nD 17 12\nN 100 200\nH 100\nP 23 701 100 10 5 S alice a b\n';;
    second) printf 'U 102\nC 320 180\nM 64 10\nD 17 12\nN 700 400\nH 100\nP 23 701 150 10 5 S alice a b\n';;
    rejected) case "$3" in *kill\ -KILL\ 23*) exit 61;; *) exit 75;; esac;;
    hidden) exec sleep 15;;
    overflow) head -c 600000 /dev/zero;;
    unsupported) echo 'PRIVATE'; exit 60;;
    collector) exec /bin/sh -c "$3";;
    *) exit 76;;
esac
)SH");
    ssh.close();
    if (!ssh.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return 3;
    qputenv("REMMINA_QT_SSH", ssh.fileName().toUtf8());
    const auto path = tmp.filePath("control space ' quote");
    qputenv("TEST_CONTROL", path.toUtf8());
    SshMonitor monitor;
    QJsonObject data;
    int samples = 0, errors = 0, actions = 0;
    bool success = false;
    QString error, result;
    QObject::connect(&monitor, &SshMonitor::snapshot, [&](const QJsonObject &d) { ++samples; data = d; });
    QObject::connect(&monitor, &SshMonitor::error, [&](const QString &msg) { ++errors; error = msg; });
    QObject::connect(&monitor, &SshMonitor::processResult, [&](bool ok, const QString &msg) {
        ++actions;
        success = ok;
        result = msg;
    });
    monitor.setDemand(true, true);
    if (errors != 1 || samples) return 4;
    qputenv("TEST_MODE", "first");
    monitor.setControlPath(path);
    if (!waitFor([&] { return samples == 1; }) || data.contains("cpu") || data.contains("rxRate") ||
        data["memTotal"] != 65536 || data["diskUsed"] != 12288) return 5;
    qputenv("TEST_MODE", "second");
    monitor.refresh();
    if (!waitFor([&] { return samples == 2; }) || data["cpu"] != 25 || data["rxRate"] != 300 ||
        data["txRate"] != 100) return 6;
    auto row = data["processes"].toArray().at(0).toObject();
    if (row["cpu"] != 25 || row["mem"] != 5120 || row["name"] != "a b" || row["pid"] != 23) return 7;
    monitor.signalProcess(1, 701, false);
    monitor.signalProcess(23, 702, true);
    if (actions != 2 || success) return 8;
    qputenv("TEST_MODE", "rejected");
    monitor.signalProcess(23, 701, true);
    monitor.setDemand(false, false);
    if (!waitFor([&] { return actions == 3; }) || success || !result.contains("PID")) return 9;
    qputenv("TEST_MODE", "unsupported");
    monitor.setDemand(true, false);
    if (!waitFor([&] { return errors == 2; }) || error.contains("PRIVATE") || !error.contains("Linux")) return 10;
    qputenv("TEST_MODE", "overflow");
    monitor.refresh();
    if (!waitFor([&] { return errors == 3; }) || samples != 2) return 11;
    qputenv("TEST_MODE", "hidden");
    monitor.refresh();
    monitor.setDemand(false, false);
    qputenv("TEST_MODE", "collector");
#ifdef Q_OS_LINUX
    // Expose only this test's child to the collector. Keep the fixture
    // deterministic on busy hosts and minimal build images without procps.
    QFile ps(tmp.filePath("ps"));
    if (!ps.open(QIODevice::WriteOnly)) return 17;
    ps.write("#!/bin/sh\ntest -n \"$TEST_PID\" && echo \"$TEST_PID fixture 0 64\"\n");
    ps.close();
    if (!ps.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return 18;
    qputenv("PATH", tmp.path().toUtf8() + ":" + qgetenv("PATH"));
    qunsetenv("TEST_PID");
    monitor.setDemand(true, true);
    if (!waitFor([&] { return samples == 3; }) || !data.contains("memUsed") ||
        !data.contains("diskTotal") || !data.contains("load1") || errors != 3) return 12;
    // Restrict the signal test to a short-lived fixture child we own.
    QProcess sleeper;
    sleeper.start("sleep", {"20"});
    if (!sleeper.waitForStarted(2000)) return 13;
    qputenv("TEST_PID", QByteArray::number(sleeper.processId()));
    monitor.refresh();
    if (!waitFor([&] { return samples == 4; }) || !data.contains("cpu")) return 14;
    quint64 start = 0;
    for (const auto &entry : data["processes"].toArray()) {
        const auto item = entry.toObject();
        if (item["pid"].toInteger() == sleeper.processId() && item["name"] == "sleep")
            start = item["startTicks"].toInteger();
    }
    if (!start || sleeper.state() != QProcess::Running) return 15;
    monitor.signalProcess(sleeper.processId(), start, false);
    monitor.setDemand(false, false);
    if (!waitFor([&] { return actions == 4 && sleeper.state() == QProcess::NotRunning; }) || !success)
        return 16;
#endif
    monitor.stop();
    return 0;
}
