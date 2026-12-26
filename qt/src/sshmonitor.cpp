#include "sshmonitor.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QProcess>
#include <cmath>

namespace {
// Records only contain counters, account names and kernel comm names. Never
// read cmdline, environment variables or the user's interactive shell output.
// Exclude guest ticks (already included in user/nice) and the loopback NIC.
constexpr char header[] = R"SH(
export LC_ALL=C
test "$(uname -s)" = Linux && test -r /proc/uptime && command -v awk >/dev/null || exit 60
awk '{print "U", $1; exit}' /proc/uptime
)SH";
constexpr char performance[] = R"SH(
awk '/^cpu /{t=0; for(i=2;i<=9;i++) t+=$i; printf "C %.0f %.0f\n", t,$5+$6; exit}' /proc/stat
awk '/^MemTotal:/{t=$2} /^MemAvailable:/{a=$2;found=1}
    END{if(t&&found) printf "M %.0f %.0f\n",t,t-a}' /proc/meminfo
awk '{print "L",$1,$2,$3;exit}' /proc/loadavg
awk -F: 'NF==2 && $1!~/^[ ]*lo$/ {split($2,f," ");rx+=f[1];tx+=f[9]}
    END{printf "N %.0f %.0f\n",rx,tx}' /proc/net/dev
df -Pk / | awk 'NR==2{print "D",$2,$3}'
)SH";
// Read stat once per displayed PID. comm can contain spaces and ')'.
// Discard rows that raced a process exit, and never output command arguments.
constexpr char processes[] = R"SH(
echo H "$(getconf CLK_TCK)"
ps -eo pid=,user:32=,pcpu=,rss= --sort=-pcpu | awk '
    $1~/^[0-9]+$/ && NF==4 {
        if (n>=2048) { print "TRUNCATED"; exit }
        path="/proc/" $1 "/stat"
        ok=(getline line < path); close(path)
        if (ok<=0) next
        stat=line; sub(/^.*\) /,"",stat)
        if (split(stat,s," ")<22 || s[20]!~/^[0-9]+$/) next
        name=substr(line,index(line,"(")+1,length(line)-length(stat)-index(line,"(")-2)
        gsub(/[[:cntrl:]]/,"?",name)
        printf "P %s %s %.0f %s %s %s %s %s\n",$1,s[20],s[12]+s[13],$3,$4,s[1],$2,name
        n++
    }'
)SH";

// Only decimal IDs from the current snapshot and a fixed signal name are
// substituted. Recheck the kernel start time immediately before signalling.
constexpr char sendSignal[] = R"SH(
set -f
IFS= read -r line < /proc/%1/stat || exit 61
fields=${line##*) }
set -- $fields
test "${20}" = "%2" || exit 61
kill -%3 %1 || exit 62
)SH";

QString remoteCommand(QString body)
{
    return QStringLiteral("sh -c '") + body.replace(QLatin1Char('\''), QStringLiteral("'\\''")) + QLatin1Char('\'');
}

// Reap asynchronously even when a panel is closed while ssh is starting.
// QProcess destruction on a running process would block the GUI.
void dispose(QProcess *child)
{
    if (!child) return;
    child->disconnect();
    for (auto *timer : child->findChildren<QTimer *>()) timer->stop();
    if (child->state() == QProcess::NotRunning) {
        child->deleteLater();
        return;
    }
    child->setParent(QCoreApplication::instance());
    QObject::connect(child, &QProcess::finished, child, &QObject::deleteLater);
    QObject::connect(child, &QProcess::errorOccurred, child, [child](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) child->deleteLater();
    });
    if (child->state() == QProcess::Starting)
        QObject::connect(child, &QProcess::started, child, &QProcess::kill);
    else
        child->kill();
}

void cancel(QProcess *&child)
{
    dispose(child);
    child = nullptr;
}
}

SshMonitor::SshMonitor(QObject *parent) : QObject(parent)
{
    m_poll.setSingleShot(true);
    m_poll.setInterval(3000);
    connect(&m_poll, &QTimer::timeout, this, &SshMonitor::refresh);
}

SshMonitor::~SshMonitor()
{
    stop();
}

void SshMonitor::setControlPath(const QString &path)
{
    if (m_path == path) return;
    cancelSample();
    cancel(m_action);
    m_path = path;
    if (!path.isEmpty()) refresh();
}

void SshMonitor::cancelSample()
{
    m_poll.stop();
    cancel(m_sample);
    m_total = m_idle = m_rx = m_tx = -1;
    m_time = -1;
    m_pids.clear();
}

void SshMonitor::stop()
{
    cancelSample();
    cancel(m_action);
    m_performance = m_processes = false;
    m_path.clear();
}

void SshMonitor::setDemand(bool performance, bool processes)
{
    if (m_performance == performance && m_processes == processes) return;
    // Hiding a panel stops sampling but does not interrupt an approved action.
    cancelSample();
    m_performance = performance;
    m_processes = processes;
    refresh();
}

void SshMonitor::refresh()
{
    if ((!m_performance && !m_processes) || m_sample) return;
    m_poll.stop();
    QString body = QString::fromLatin1(header);
    if (m_performance) body += QString::fromLatin1(performance);
    if (m_processes) body += QString::fromLatin1(processes);
    run(body, false);
}

void SshMonitor::signalProcess(qint64 pid, quint64 startTicks, bool force)
{
    const auto row = m_pids.constFind(pid);
    if (!m_processes || pid <= 1 || !startTicks || row == m_pids.cend() || row->start != startTicks) {
        emit processResult(false, tr("进程已变化，请刷新后重新选择。"));
        return;
    }
    if (m_action) {
        emit processResult(false, tr("上一项进程操作仍在进行。"));
        return;
    }
    run(QString::fromLatin1(sendSignal).arg(pid).arg(startTicks).arg(force ? "KILL" : "TERM"), true);
}

void SshMonitor::run(const QString &script, bool action)
{
    if (!QDir::isAbsolutePath(m_path)) {
        const auto message = tr("正在等待 SSH 会话建立。");
        if (action) emit processResult(false, message);
        else emit error(message);
        return;
    }
    // A missing/stale socket must fail locally. The dummy proxy prevents
    // OpenSSH from falling back to a second independent login.
    const QStringList args{"-F", "/dev/null", "-S", m_path, "-o", "ControlMaster=no",
        "-o", "ProxyCommand=false", "-o", "BatchMode=yes", "-o", "ClearAllForwardings=yes",
        "-T", "flpylink-session", remoteCommand(script)};
    auto *child = new QProcess(this);
    (action ? m_action : m_sample) = child;
    child->setStandardInputFile(QProcess::nullDevice());
    child->setStandardErrorFile(QProcess::nullDevice());
    auto *deadline = new QTimer(child);
    deadline->setSingleShot(true);
    const auto finish = [this, child, action](int code) {
        auto &slot = action ? m_action : m_sample;
        if (slot != child) return;
        slot = nullptr;
        dispose(child);
        if (action) {
            emit processResult(code == 0, code == 0 ? tr("已发送信号。")
                : code == 61 ? tr("进程已退出或 PID 已被重用。")
                : code == 62 ? tr("操作失败，请检查进程状态和权限。")
                : tr("无法确认操作结果，请刷新进程列表。"));
            refresh();
            return;
        }
        if (code == 0 && child->bytesAvailable() <= 512 * 1024) {
            parseSample(child->readAllStandardOutput());
        } else {
            m_pids.clear();
            emit error(code == 60 ? tr("监控需要 Linux、/proc 和 awk。")
                       : code == -2 ? tr("采集超时，请重试。")
                       : code == -3 ? tr("采样数据过大。")
                       : tr("无法使用当前 SSH 会话采集数据，请检查连接后刷新。"));
        }
    };
    connect(child, &QProcess::readyReadStandardOutput, this, [child, finish] {
        if (child->bytesAvailable() > 512 * 1024) {
            finish(-3);
        }
    });
    connect(deadline, &QTimer::timeout, this, [finish] { finish(-2); });
    connect(child, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) finish(-1);
    });
    connect(child, &QProcess::finished, this, [finish](int code, QProcess::ExitStatus status) {
        finish(status == QProcess::NormalExit ? code : -1);
    });
    deadline->start(12000);
    child->start(qEnvironmentVariable("REMMINA_QT_SSH", "ssh"), args);
}

void SshMonitor::parseSample(const QByteArray &output)
{
    QJsonObject data;
    QJsonArray rows;
    QHash<qint64, ProcessTicks> pids;
    qint64 rx = -1, tx = -1;
    double now = -1, hz = 0;
    for (const auto &line : output.split('\n')) {
        const auto f = line.split(' ');
        const auto &tag = f.first();
        const auto number = [&](int i) {
            bool ok = false;
            const auto v = f.at(i).toDouble(&ok);
            return ok && std::isfinite(v) && v >= 0 ? v : -1.;
        };
        const auto counter = [&](int i) {
            bool ok = false;
            const auto n = f.at(i).toLongLong(&ok);
            return ok && n >= 0 ? n : qint64(-1);
        };
        if (tag == "U" && f.size() == 2) {
            now = number(1);
            if (now >= 0) data.insert("uptime", now);
        } else if (tag == "H" && f.size() == 2) {
            hz = number(1);
        } else if (tag == "L" && f.size() == 4) {
            if (number(1) >= 0) data.insert("load1", number(1));
            if (number(2) >= 0) data.insert("load5", number(2));
            if (number(3) >= 0) data.insert("load15", number(3));
        } else if ((tag == "M" || tag == "D") && f.size() == 3) {
            const auto total = counter(1), used = counter(2);
            if (total <= 0 || used < 0 || used > total || total > INT64_MAX/1024) continue;
            data.insert(tag == "M" ? "memTotal" : "diskTotal", total*1024);
            data.insert(tag == "M" ? "memUsed" : "diskUsed", used*1024);
        } else if (tag == "C" && f.size() == 3) {
            const auto total = counter(1), idle = counter(2);
            if (m_total >= 0 && m_idle >= 0 && total > m_total && idle >= m_idle && idle-m_idle <= total-m_total)
                data.insert("cpu", 100. * (1. - double(idle-m_idle)/(total-m_total)));
            m_total = total;
            m_idle = idle;
        } else if (tag == "N" && f.size() == 3) {
            rx = counter(1);
            tx = counter(2);
            if (m_time >= 0 && now > m_time && m_rx >= 0 && m_tx >= 0 && rx >= m_rx && tx >= m_tx) {
                data.insert("rxRate", (rx-m_rx)/(now-m_time));
                data.insert("txRate", (tx-m_tx)/(now-m_time));
            }
        } else if (tag == "TRUNCATED") {
            data.insert("truncated", true);
        } else if (tag == "P" && f.size() >= 9 && rows.size() < 2048) {
            const auto pid = counter(1), start = counter(2), ticks = counter(3), rss = counter(5);
            if (pid < 1 || pid > INT32_MAX || start < 1 || ticks < 0 || rss < 0 || rss > INT64_MAX/1024)
                continue;
            const auto previous = m_pids.constFind(pid);
            double cpu = number(4);
            if (previous != m_pids.cend() && previous->start == quint64(start) &&
                previous->ticks <= quint64(ticks) && m_time >= 0 && now > m_time && hz > 0)
                cpu = (ticks - previous->ticks)*100. / hz / (now - m_time);
            pids.insert(pid, {quint64(start), quint64(ticks)});
            QJsonObject row{{"pid", pid}, {"startTicks", start}, {"mem", rss*1024},
                {"state", QString::fromUtf8(f.at(6))}, {"user", QString::fromUtf8(f.at(7))},
                {"name", QString::fromUtf8(f.mid(8).join(' '))}};
            if (cpu >= 0) row.insert("cpu", cpu);
            rows.append(row);
        }
    }
    m_time = now;
    m_rx = rx;
    m_tx = tx;
    m_pids = std::move(pids);
    if (now < 0) {
        m_pids.clear();
        emit error(tr("未收到 Linux 主机数据，请检查 /proc 和 awk。"));
        return;
    }
    if (!rows.isEmpty()) data.insert("processes", rows);
    m_poll.start();
    emit snapshot(data);
}
