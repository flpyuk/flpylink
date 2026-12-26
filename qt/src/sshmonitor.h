#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

class QProcess;

// The session supplies its own private OpenSSH control path after login.
// No profile, password or terminal input is needed by these channels.
class SshMonitor final : public QObject {
    Q_OBJECT
public:
    explicit SshMonitor(QObject *parent = nullptr);
    ~SshMonitor() override;
    void setControlPath(const QString &path);
    void setDemand(bool performance, bool processes);
    void refresh();
    void stop();
    void signalProcess(qint64 pid, quint64 startTicks, bool force);

signals:
    void snapshot(const QJsonObject &data);
    void error(const QString &message);
    void processResult(bool success, const QString &message);

private:
    struct ProcessTicks {
        quint64 start;
        quint64 ticks;
    };
    void cancelSample();
    void run(const QString &script, bool action);
    void parseSample(const QByteArray &output);

    QTimer m_poll;
    QString m_path;
    bool m_performance = false;
    bool m_processes = false;
    QProcess *m_sample = nullptr;
    QProcess *m_action = nullptr;
    QHash<qint64, ProcessTicks> m_pids;
    double m_time = -1;
    qint64 m_total = -1, m_idle = -1;
    qint64 m_rx = -1, m_tx = -1;
};
