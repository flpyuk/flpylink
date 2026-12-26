#pragma once

#include <QWidget>
#include <QJsonObject>

class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTableView;
class QTimer;
class QToolButton;
class QSortFilterProxyModel;
class SshTrend;
class SshProcessModel;

class SshPerformancePanel final : public QWidget {
    Q_OBJECT
public:
    explicit SshPerformancePanel(QWidget *parent = nullptr);
    void setSnapshot(const QJsonObject &data);
    void setError(const QString &message);
    void setConnected(bool connected);

signals:
    void refreshRequested();
    void collapseRequested();

private:
    struct Capacity {
        QLabel *share;
        QProgressBar *bar;
        QLabel *amount;
    };
    QToolButton *m_refresh;
    QLabel *m_status;
    QWidget *m_stats;
    QLabel *m_cpu;
    QLabel *m_load;
    QLabel *m_uptime;
    QLabel *m_rx;
    QLabel *m_tx;
    Capacity m_memory;
    Capacity m_disk;
    SshTrend *m_cpuChart;
    SshTrend *m_netChart;
};

class SshProcessPanel final : public QWidget {
    Q_OBJECT
public:
    explicit SshProcessPanel(QWidget *parent = nullptr);
    void setSnapshot(const QJsonObject &data);
    void setError(const QString &message);
    void setConnected(bool connected);
    void setProcessResult(bool success, const QString &message);

signals:
    void refreshRequested();
    void collapseRequested();
    void signalRequested(qint64 pid, quint64 startTicks, bool force);

private:
    QJsonObject selectedProcess() const;
    void updateActions();
    void confirmSignal(bool force);
    SshProcessModel *m_model;
    QSortFilterProxyModel *m_sorted;
    QTableView *m_table;
    QLabel *m_status;
    QLabel *m_count;
    QToolButton *m_refresh;
    QPushButton *m_end;
    QPushButton *m_force;
    QTimer *m_resultTimer;
    bool m_pending = false;
};
