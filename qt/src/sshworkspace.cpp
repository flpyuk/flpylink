#include "sshworkspace.h"
#include "sshforwardpanel.h"
#include "sshmonitor.h"
#include "sshmonitorpanel.h"
#include "profiletypes.h"
#include "workspacechrome.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <qtermwidget.h>

namespace {
QSplitter *splitter(Qt::Orientation orientation, const char *name)
{
    auto *split = new QSplitter(orientation);
    split->setObjectName(QString::fromLatin1(name));
    split->setChildrenCollapsible(false);
    split->setHandleWidth(5);
    return split;
}

// Keep dialogs and table controls reachable in narrow side-by-side file views.
QScrollArea *scrollable(QWidget *panel)
{
    auto *area = new QScrollArea;
    area->setFrameShape(QFrame::NoFrame);
    area->setWidgetResizable(true);
    area->setWidget(panel);
    area->setMinimumSize(125, 98);
    WorkspaceChrome::scrollBar(area->horizontalScrollBar());
    WorkspaceChrome::scrollBar(area->verticalScrollBar());
    return area;
}
}

SshWorkspace::SshWorkspace(const RemminaProfile &profile, QTermWidget *terminal, bool automated, QWidget *parent)
    : QWidget(parent), m_automated(automated), m_terminal(terminal),
      m_horizontal(splitter(Qt::Horizontal, "sshColumns")),
      m_vertical(splitter(Qt::Vertical, "sshRows")),
      m_tools(splitter(Qt::Horizontal, "sshTools")),
      m_monitor(new SshMonitor(this)), m_performance(new SshPerformancePanel),
      m_processes(new SshProcessPanel), m_forwarding(new SshForwardPanel(profile)),
      m_panels{m_performance, scrollable(m_processes), scrollable(m_forwarding)},
      m_watch(new QTimer(this))
{
    setObjectName(QStringLiteral("sshWorkspace"));
    if (!profile.filePath.isEmpty() && !automated) {
        const auto identity = profile.filePath + QChar::Null + profile.server + QChar::Null + profile.username;
        m_prefix = QStringLiteral("sshWorkspace/") +
            QString::fromLatin1(QCryptographicHash::hash(identity.toUtf8(), QCryptographicHash::Sha256).toHex()) + '/';
    }
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_horizontal);
    m_horizontal->addWidget(m_performance);
    m_horizontal->addWidget(m_vertical);
    m_vertical->addWidget(terminal);
    m_vertical->addWidget(m_tools);
    m_tools->addWidget(m_panels[Processes]);
    m_tools->addWidget(m_panels[Forwarding]);
    m_horizontal->setStretchFactor(1, 1);
    m_vertical->setStretchFactor(0, 1);
    m_tools->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_vertical->setMinimumSize(140, 80);
    QSettings settings;
    for (auto panel : {Performance, Processes, Forwarding})
        m_panels[panel]->setVisible(!m_prefix.isEmpty() && settings.value(key(panel), false).toBool());
    m_tools->setVisible(expanded(Processes) || expanded(Forwarding));
    for (auto *split : {m_horizontal, m_vertical, m_tools})
        connect(split, &QSplitter::splitterMoved, this, &SshWorkspace::saveSizes);
    connect(m_horizontal, &QSplitter::splitterMoved, this, &SshWorkspace::arrangeTools);

    connect(m_performance, &SshPerformancePanel::collapseRequested, this, [this] { setExpanded(Performance, false); });
    connect(m_processes, &SshProcessPanel::collapseRequested, this, [this] { setExpanded(Processes, false); });
    connect(m_forwarding, &SshForwardPanel::collapseRequested, this, [this] { setExpanded(Forwarding, false); });
    connect(m_forwarding, &SshForwardPanel::runningCountChanged, this, [this](int count) {
        m_forwardCount = count;
        emit panelsChanged();
    });
    connect(m_performance, &SshPerformancePanel::refreshRequested, m_monitor, &SshMonitor::refresh);
    connect(m_processes, &SshProcessPanel::refreshRequested, m_monitor, &SshMonitor::refresh);
    connect(m_processes, &SshProcessPanel::signalRequested, m_monitor, &SshMonitor::signalProcess);
    connect(m_monitor, &SshMonitor::processResult, m_processes, &SshProcessPanel::setProcessResult);
    connect(m_monitor, &SshMonitor::snapshot, this, [this](const QJsonObject &data) {
        if (m_sampling) m_performance->setSnapshot(data);
        if (m_listing) m_processes->setSnapshot(data);
    });
    connect(m_monitor, &SshMonitor::error, this, [this](const QString &message) {
        if (m_sampling) m_performance->setError(message);
        if (m_listing) m_processes->setError(message);
    });
    connect(m_watch, &QTimer::timeout, this, &SshWorkspace::watchControl);
    m_performance->setConnected(false);
    m_processes->setConnected(false);
    m_forwarding->setConnected(false, false);
}

QString SshWorkspace::key(Panel panel) const
{
    static const char *names[] = {"performance", "processes", "forwarding"};
    return m_prefix + QString::fromLatin1(names[panel]);
}

bool SshWorkspace::expanded(Panel panel) const
{
    return !m_panels[panel]->isHidden();
}

void SshWorkspace::setExpanded(Panel panel, bool open)
{
    if (expanded(panel) == open) return;
    if (!m_prefix.isEmpty()) QSettings().setValue(key(panel), open);
    m_panels[panel]->setVisible(open);
    m_tools->setVisible(expanded(Processes) || expanded(Forwarding));
    arrangeTools();
    restoreSizes();
    updateDemand();
    emit panelsChanged();
}

void SshWorkspace::saveSizes()
{
    QSettings settings;
    if (expanded(Performance)) settings.setValue("sshWorkspace/sidebarWidth", m_performance->width());
    if (m_tools->isVisible()) settings.setValue("sshWorkspace/toolsHeight", m_tools->height());
    if (expanded(Processes) && expanded(Forwarding)) {
        const auto sizes = m_tools->sizes();
        const int extent = sizes.first() + sizes.last();
        if (extent > 0) settings.setValue("sshWorkspace/processShare", sizes.first() * 1000 / extent);
    }
}

void SshWorkspace::restoreSizes()
{
    QSettings settings;
    if (expanded(Performance)) {
        const int side = qBound(175, settings.value("sshWorkspace/sidebarWidth", 244).toInt(), qMax(175, width()/2));
        m_horizontal->setSizes({side, qMax(140, width() - side - 5)});
    }
    if (!m_tools->isHidden()) {
        const bool stacked = m_tools->orientation() == Qt::Vertical && expanded(Processes) && expanded(Forwarding);
        const int lower = qBound(stacked ? 205 : 110, settings.value("sshWorkspace/toolsHeight", stacked ? 360 : 242).toInt(),
                                 qMax(stacked ? 205 : 110, height() * 2 / 3));
        m_vertical->setSizes({qMax(80, height() - lower - 5), lower});
        const int share = qBound(150, settings.value("sshWorkspace/processShare", 475).toInt(), 850);
        m_tools->setSizes({share, 1000 - share});
    }
}

void SshWorkspace::arrangeTools()
{
    const int available = width() - (expanded(Performance) ? m_performance->width() + 5 : 0);
    m_tools->setOrientation(available >= 1010 ? Qt::Horizontal : Qt::Vertical);
}

void SshWorkspace::updateDemand()
{
    const bool performance = m_connected && isVisible() && expanded(Performance);
    const bool processes = m_connected && isVisible() && expanded(Processes);
    if (performance == m_sampling && processes == m_listing) return;
    if (m_sampling != performance) m_performance->setConnected(performance);
    if (m_listing != processes) m_processes->setConnected(processes);
    m_sampling = performance;
    m_listing = processes;
    m_monitor->setDemand(performance, processes);
}

void SshWorkspace::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    arrangeTools();
    restoreSizes();
    updateDemand();
}

void SshWorkspace::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    updateDemand();
}

void SshWorkspace::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const auto previous = m_tools->orientation();
    arrangeTools();
    if (previous != m_tools->orientation()) restoreSizes();
}

QStringList SshWorkspace::startMaster()
{
    stopMaster();
    // A separate 0700 directory per terminal prevents two profiles for the
    // same host from sharing authentication, rules, or remote processes.
    // Reserve room for OpenSSH's random suffix on Unix socket names.
    auto runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty() || runtime.toUtf8().size() > 58 || runtime.contains('%'))
        runtime = QStringLiteral("/tmp");
    m_directory = std::make_unique<QTemporaryDir>(runtime + QStringLiteral("/flpy-ssh-XXXXXX"));
    if (!m_directory->isValid()) {
        const auto error = tr("无法创建 SSH 会话控制目录");
        m_performance->setError(error);
        m_processes->setError(error);
        return {};
    }
    const auto path = m_directory->filePath("control");
    m_watch->start(350);
    return {"-S", path, "-o", "ControlMaster=yes", "-o", "ControlPersist=no"};
}

void SshWorkspace::watchControl()
{
    if (m_terminal->getShellPID() <= 0) {
        stopMaster();
        return;
    }
    // OpenSSH creates its control socket only after authentication. A PTY
    // process alone can still be waiting for a host key or a password.
    const auto path = m_directory->filePath("control");
    if (!QFileInfo::exists(path)) {
        if (m_connected) stopMaster();
        return;
    }
    if (m_connected) return;
    m_connected = true;
    m_watch->setInterval(1000);
    m_monitor->setControlPath(path);
    m_forwarding->setControlPath(path);
    m_forwarding->setConnected(true, !m_automated);
    updateDemand();
}

void SshWorkspace::stopMaster()
{
    m_watch->stop();
    m_connected = false;
    updateDemand();
    m_monitor->stop();
    m_forwarding->setConnected(false, false);
    m_directory.reset();
}
