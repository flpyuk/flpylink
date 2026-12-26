#pragma once

#include <QWidget>
#include <QTemporaryDir>
#include <memory>

class QSplitter;
class QTermWidget;
class QTimer;
class SshMonitor;
class SshPerformancePanel;
class SshProcessPanel;
class SshForwardPanel;
struct RemminaProfile;

// One workspace belongs to one terminal. Its controls never follow the
// globally selected tab while an asynchronous operation is in flight.
class SshWorkspace final : public QWidget {
    Q_OBJECT
public:
    enum Panel { Performance, Processes, Forwarding };
    SshWorkspace(const RemminaProfile &profile, QTermWidget *terminal, bool automated, QWidget *parent);
    bool expanded(Panel panel) const;
    void setExpanded(Panel panel, bool open);
    int forwardCount() const { return m_forwardCount; }
    QStringList startMaster();
    void stopMaster();

signals:
    void panelsChanged();

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void updateDemand();
    void watchControl();
    void arrangeTools();
    void restoreSizes();
    void saveSizes();
    QString key(Panel panel) const;

    bool m_automated;
    QString m_prefix;
    QTermWidget *m_terminal;
    QSplitter *m_horizontal, *m_vertical, *m_tools;
    SshMonitor *m_monitor;
    SshPerformancePanel *m_performance;
    SshProcessPanel *m_processes;
    SshForwardPanel *m_forwarding;
    QWidget *m_panels[3];
    QTimer *m_watch;
    std::unique_ptr<QTemporaryDir> m_directory;
    bool m_connected = false;
    bool m_sampling = false;
    bool m_listing = false;
    int m_forwardCount = 0;
};
