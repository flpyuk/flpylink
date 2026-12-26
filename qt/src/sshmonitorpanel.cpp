#include "sshmonitorpanel.h"
#include "workspacechrome.h"
#include "workspaceicons.h"

#include <QAbstractTableModel>
#include <QBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QSortFilterProxyModel>
#include <QTableView>
#include <QTime>
#include <QTimer>
#include <QToolButton>

#include <limits>

namespace {
using WorkspaceIcons::Glyph;

QLabel *label(const QString &text, bool strong = false)
{
    auto *l = new QLabel(text);
    l->setTextFormat(Qt::PlainText);
    if (strong) {
        auto font = l->font();
        font.setWeight(QFont::DemiBold);
        l->setFont(font);
    }
    return l;
}

QToolButton *tool(const QString &id, Glyph glyph, const QString &text)
{
    auto *button = new QToolButton;
    button->setObjectName(id);
    button->setToolTip(text);
    button->setAccessibleName(text);
    button->setAutoRaise(true);
    button->setIcon(WorkspaceIcons::icon(glyph));
    button->setIconSize(QSize(17, 17));
    button->setFixedSize(28, 28);
    return button;
}

QString bytes(double value)
{
    if (value < 0 || value >= double(std::numeric_limits<qint64>::max())) return QStringLiteral("—");
    return QLocale::c().formattedDataSize(qint64(value), 1, QLocale::DataSizeIecFormat);
}

QString percent(double value)
{
    return value < 0 ? QStringLiteral("—") : QString::number(value, 'f', 1) + QLatin1Char('%');
}

QString rate(double value)
{
    return value < 0 ? QStringLiteral("—") : bytes(value) + QStringLiteral("/s");
}
}

// Leave gaps when a counter was reset or a sample is unavailable.
class SshTrend final : public QWidget {
public:
    explicit SshTrend(bool network) : m_network(network)
    {
        setFixedHeight(qMax(52, fontMetrics().height() * 3));
        setToolTip(SshPerformancePanel::tr("最近 40 次采样"));
    }

    void reset() { m_history.clear(); update(); }

    void append(double first, double second = -1)
    {
        if (m_history.size() == 40) m_history.removeFirst();
        m_history.append(QPointF(first, second));
        update();
    }

    static QColor uploadColor(const QPalette &palette)
    {
        const QColor accent = palette.highlight().color();
        return QColor::fromHsv((accent.hsvHue() + 290) % 360, 185,
                               palette.base().color().lightness() > 128 ? 133 : 225);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto bounds = QRectF(rect()).adjusted(3, 4, -3, -4);
        auto grid = palette().text().color();
        grid.setAlpha(32);
        p.setPen(grid);
        for (int i = 0; i <= 2; ++i) {
            const qreal y = bounds.top() + i * bounds.height()/2;
            p.drawLine(QPointF(bounds.left(), y), QPointF(bounds.right(), y));
        }
        double maximum = 100;
        if (m_network) {
            maximum = 1;
            for (const auto &point : m_history)
                maximum = qMax(maximum, qMax(point.x(), point.y()));
        }
        const auto draw = [&](bool upload, const QColor &color) {
            QPainterPath line;
            QPointF last;
            bool connected = false;
            for (int i = 0; i < m_history.size(); ++i) {
                const auto point = m_history.at(i);
                const double value = upload ? point.y() : point.x();
                if (value < 0) { connected = false; continue; }
                last = {bounds.right() - (m_history.size()-1-i) * bounds.width()/39,
                        bounds.bottom() - qMin(1., value/maximum) * bounds.height()};
                if (connected) line.lineTo(last);
                else line.moveTo(last);
                connected = true;
            }
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(line);
            if (connected) {
                p.setPen(Qt::NoPen);
                p.setBrush(color);
                p.drawEllipse(last, 3, 3);
            }
        };
        draw(false, palette().highlight().color());
        if (m_network) draw(true, uploadColor(palette()));
    }
private:
    bool m_network;
    QList<QPointF> m_history;
};

SshPerformancePanel::SshPerformancePanel(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("sshPerformancePanel"));
    setMinimumWidth(190);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    setForegroundRole(QPalette::Text);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *heading = new QHBoxLayout;
    heading->setContentsMargins(13, 6, 6, 4);
    heading->setSpacing(3);
    root->addLayout(heading);
    heading->addWidget(label(tr("主机性能"), true), 1);
    m_refresh = tool("performanceRefresh", Glyph::Refresh, tr("刷新性能数据"));
    auto *collapse = tool("performanceCollapse", Glyph::Back, tr("折叠性能面板"));
    heading->addWidget(m_refresh);
    heading->addWidget(collapse);
    connect(m_refresh, &QToolButton::clicked, this, &SshPerformancePanel::refreshRequested);
    connect(collapse, &QToolButton::clicked, this, &SshPerformancePanel::collapseRequested);

    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    WorkspaceChrome::scrollBar(scroll->verticalScrollBar());
    root->addWidget(scroll, 1);
    auto *content = new QWidget;
    content->setBackgroundRole(QPalette::Base);
    content->setForegroundRole(QPalette::Text);
    auto *body = new QVBoxLayout(content);
    body->setContentsMargins(13, 0, 13, 12);
    body->setSpacing(12);
    m_status = label({});
    m_status->setObjectName("performanceStatus");
    m_status->setWordWrap(true);
    body->addWidget(m_status);
    m_stats = new QWidget;
    auto *stats = new QVBoxLayout(m_stats);
    stats->setContentsMargins(0, 0, 0, 0);
    stats->setSpacing(5);
    body->addWidget(m_stats);
    body->addStretch();
    scroll->setWidget(content);

    const auto row = [stats](const QString &title, bool strong = true, QColor mark = {}) {
        auto *line = new QHBoxLayout;
        if (mark.isValid()) {
            auto *dot = new QWidget;
            dot->setFixedSize(8, 8);
            dot->setStyleSheet(QStringLiteral("background: %1; border-radius: 4px;").arg(mark.name()));
            line->addWidget(dot);
        }
        line->addWidget(label(title, strong));
        auto *value = label({}, strong);
        value->setAccessibleName(title);
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        line->addWidget(value, 1);
        stats->addLayout(line);
        return value;
    };
    m_cpu = row(tr("CPU"));
    m_cpuChart = new SshTrend(false);
    stats->addWidget(m_cpuChart);
    auto *loadTitle = label(tr("负载 · 1/5/15 分钟"));
    loadTitle->setObjectName("performanceLoadTitle");
    loadTitle->setWordWrap(true);
    stats->addWidget(loadTitle);
    m_load = label({});
    m_load->setWordWrap(true);
    stats->addWidget(m_load);
    const auto capacity = [&](const QString &title) {
        stats->addSpacing(10);
        auto *share = row(title);
        auto *bar = new QProgressBar;
        bar->setAccessibleName(title);
        bar->setRange(0, 1000);
        bar->setTextVisible(false);
        bar->setFixedHeight(6);
        bar->setStyleSheet(QStringLiteral(
            "QProgressBar { border: none; background: palette(alternate-base); border-radius: 3px; }"
            "QProgressBar::chunk { background: palette(highlight); border-radius: 3px; }"));
        stats->addWidget(bar);
        auto *amount = label({});
        amount->setWordWrap(true);
        stats->addWidget(amount);
        return Capacity{share, bar, amount};
    };
    m_memory = capacity(tr("内存"));
    m_disk = capacity(tr("磁盘  /"));
    stats->addSpacing(10);
    stats->addWidget(label(tr("网络速率"), true));
    m_netChart = new SshTrend(true);
    stats->addWidget(m_netChart);
    m_rx = row(tr("接收"), false, palette().highlight().color());
    m_tx = row(tr("发送"), false, SshTrend::uploadColor(palette()));
    m_rx->setWordWrap(true);
    m_tx->setWordWrap(true);
    stats->addSpacing(10);
    m_uptime = label({});
    m_uptime->setWordWrap(true);
    stats->addWidget(m_uptime);
    setConnected(false);
}

void SshPerformancePanel::setConnected(bool connected)
{
    if (connected && m_refresh->isEnabled()) return;
    m_refresh->setEnabled(connected);
    setError(connected ? tr("正在获取主机数据…") : tr("等待 SSH 连接"));
}

void SshPerformancePanel::setError(const QString &message)
{
    m_status->setText(message);
    m_stats->hide();
    m_cpuChart->reset();
    m_netChart->reset();
}

void SshPerformancePanel::setSnapshot(const QJsonObject &data)
{
    if (!m_refresh->isEnabled()) return;
    m_stats->show();
    m_status->setText(tr("更新于 %1").arg(QTime::currentTime().toString("HH:mm:ss")));
    const auto value = [&data](const char *key) { return data.value(key).toDouble(-1); };
    const auto load = [&](const char *key) {
        return value(key) < 0 ? QStringLiteral("—") : QString::number(value(key), 'f', 2);
    };
    m_cpu->setText(percent(value("cpu")));
    m_cpuChart->append(value("cpu"));
    m_load->setText(load("load1") + " / " + load("load5") + " / " + load("load15"));
    const auto capacity = [](const Capacity &part, double used, double total) {
        const double ratio = total > 0 && used >= 0 ? 100*used/total : -1;
        part.share->setText(percent(ratio));
        part.bar->setValue(qBound(0, qRound(ratio * 10), 1000));
        part.amount->setText(bytes(used) + " / " + bytes(total));
    };
    capacity(m_memory, value("memUsed"), value("memTotal"));
    capacity(m_disk, value("diskUsed"), value("diskTotal"));
    const auto rx = value("rxRate"), tx = value("txRate");
    m_netChart->append(rx, tx);
    m_rx->setText(rate(rx));
    m_tx->setText(rate(tx));
    const qint64 uptime = value("uptime") < double(std::numeric_limits<qint64>::max()) ?
        qint64(value("uptime")) : -1;
    m_uptime->setText(uptime < 0 ? tr("运行时间  —")
        : uptime >= 86400 ? tr("已运行 %1 天 %2 小时").arg(uptime/86400).arg(uptime/3600%24)
                          : tr("已运行 %1 小时 %2 分").arg(uptime/3600).arg(uptime/60%60));
}

class SshProcessModel final : public QAbstractTableModel {
public:
    using QAbstractTableModel::QAbstractTableModel;
    enum Column { Name, Pid, User, Cpu, Memory, State, Count };

    int rowCount(const QModelIndex & = {}) const override { return m_rows.size(); }
    int columnCount(const QModelIndex & = {}) const override { return Count; }
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override
    {
        if (role != Qt::DisplayRole || orientation != Qt::Horizontal) return {};
        switch (section) {
        case Name: return SshProcessPanel::tr("进程名称");
        case Pid: return QStringLiteral("PID");
        case User: return SshProcessPanel::tr("用户");
        case Cpu: return QStringLiteral("CPU");
        case Memory: return SshProcessPanel::tr("内存");
        case State: return SshProcessPanel::tr("状态");
        default: return {};
        }
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        const auto column = index.column();
        if (role == Qt::TextAlignmentRole && (column == Pid || column == State))
            return int(Qt::AlignCenter);
        if (role == Qt::TextAlignmentRole && (column == Cpu || column == Memory))
            return int(Qt::AlignRight | Qt::AlignVCenter);
        if (!index.isValid() || (role != Qt::DisplayRole && role != Qt::UserRole)) return {};
        static const char *keys[] = {"name", "pid", "user", "cpu", "mem", "state"};
        const auto field = process(index.row()).value(keys[column]);
        if (column == Pid || column == Cpu || column == Memory) {
            if (role == Qt::UserRole) return field.toDouble(-1);
            if (column == Cpu) return percent(field.toDouble(-1));
            if (column == Memory) return bytes(field.toDouble(-1));
            if (field.isDouble()) return QString::number(field.toInteger());
        }
        if (column == State && role == Qt::DisplayRole) {
            if (field == "R") return SshProcessPanel::tr("运行");
            if (field == "S") return SshProcessPanel::tr("睡眠");
            if (field == "D") return SshProcessPanel::tr("等待");
            if (field == "T") return SshProcessPanel::tr("暂停");
            if (field == "I") return SshProcessPanel::tr("空闲");
            if (field == "Z") return SshProcessPanel::tr("僵尸");
        }
        return field.toString(QStringLiteral("—"));
    }

    void updateRows(const QJsonArray &rows)
    {
        beginResetModel();
        m_rows = rows;
        endResetModel();
    }

    QJsonObject process(int row) const
    {
        return row < 0 || row >= m_rows.size() ? QJsonObject{} : m_rows.at(row).toObject();
    }

private:
    QJsonArray m_rows;
};

SshProcessPanel::SshProcessPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName("sshProcessPanel");
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    setForegroundRole(QPalette::Text);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(10, 5, 6, 4);
    root->setSpacing(4);
    auto *heading = new QHBoxLayout;
    heading->setSpacing(6);
    root->addLayout(heading);
    heading->addWidget(label(tr("进程"), true));
    m_count = label({});
    heading->addWidget(m_count);
    auto *search = new QLineEdit;
    search->setObjectName("processSearch");
    search->setPlaceholderText(tr("搜索名称、用户或 PID…"));
    search->setAccessibleName(tr("筛选远程进程"));
    search->setMaxLength(128);
    search->setClearButtonEnabled(true);
    search->setMinimumWidth(55);
    search->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    WorkspaceChrome::field(search);
    heading->addWidget(search, 1);
    m_end = new QPushButton(tr("结束…"));
    m_force = new QPushButton(tr("强制结束…"));
    m_end->setObjectName("processTerminate");
    m_force->setObjectName("processKill");
    for (auto *button : {m_end, m_force}) {
        button->setAutoDefault(false);
        button->setStyleSheet(QStringLiteral(
            "QPushButton { background: palette(alternate-base); border: 1px solid palette(midlight);"
            " border-radius: 6px; padding: 4px 8px; }"
            "QPushButton:hover, QPushButton:focus { border-color: palette(highlight); }"));
        heading->addWidget(button);
    }
    m_refresh = tool("processRefresh", Glyph::Refresh, tr("刷新远程进程"));
    auto *collapse = tool("processCollapse", Glyph::Up, tr("折叠进程面板"));
    collapse->setToolButtonStyle(Qt::ToolButtonIconOnly);
    collapse->setArrowType(Qt::DownArrow);
    heading->addWidget(m_refresh);
    heading->addWidget(collapse);
    m_status = label({});
    m_status->setObjectName("processStatus");
    m_status->setWordWrap(true);
    m_resultTimer = new QTimer(this);
    m_resultTimer->setSingleShot(true);
    connect(m_resultTimer, &QTimer::timeout, m_status, &QLabel::hide);
    root->addWidget(m_status);
    m_model = new SshProcessModel(this);
    m_sorted = new QSortFilterProxyModel(this);
    m_sorted->setSourceModel(m_model);
    m_sorted->setFilterKeyColumn(-1);
    m_sorted->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_sorted->setSortRole(Qt::UserRole);
    m_table = new QTableView;
    m_table->setObjectName("processTable");
    m_table->setAccessibleName(tr("当前 SSH 主机的进程"));
    m_table->setModel(m_sorted);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setFrameShape(QFrame::NoFrame);
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(qMax(26, fontMetrics().height() + 8));
    auto *header = m_table->horizontalHeader();
    header->setHighlightSections(false);
    header->setStyleSheet(QStringLiteral(
        "QHeaderView::section { border: none; background: palette(alternate-base); padding: 4px; }"
        "QHeaderView::section:hover { background: palette(midlight); }"));
    header->setMinimumSectionSize(54);
    header->setSectionResizeMode(SshProcessModel::Name, QHeaderView::Stretch);
    header->resizeSection(SshProcessModel::Pid, 90);
    header->resizeSection(SshProcessModel::User, 105);
    header->resizeSection(SshProcessModel::Cpu, 88);
    header->resizeSection(SshProcessModel::Memory, 106);
    header->resizeSection(SshProcessModel::State, 72);
    m_table->setSortingEnabled(true);
    m_table->sortByColumn(SshProcessModel::Cpu, Qt::DescendingOrder);
    WorkspaceChrome::scrollBar(m_table->verticalScrollBar());
    WorkspaceChrome::scrollBar(m_table->horizontalScrollBar());
    root->addWidget(m_table, 1);
    connect(m_refresh, &QToolButton::clicked, this, &SshProcessPanel::refreshRequested);
    connect(collapse, &QToolButton::clicked, this, &SshProcessPanel::collapseRequested);
    connect(m_end, &QPushButton::clicked, this, [this] { confirmSignal(false); });
    connect(m_force, &QPushButton::clicked, this, [this] { confirmSignal(true); });
    connect(search, &QLineEdit::textChanged, m_sorted, &QSortFilterProxyModel::setFilterFixedString);
    connect(search, &QLineEdit::textChanged, this, &SshProcessPanel::updateActions);
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this, &SshProcessPanel::updateActions);
    setConnected(false);
}

QJsonObject SshProcessPanel::selectedProcess() const
{
    const auto rows = m_table->selectionModel()->selectedRows();
    return rows.size() == 1 ? m_model->process(m_sorted->mapToSource(rows.first()).row()) : QJsonObject();
}

void SshProcessPanel::updateActions()
{
    const auto row = selectedProcess();
    const bool enabled = !m_pending && m_refresh->isEnabled()
        && row.value("pid").toInteger() > 1 && row.value("startTicks").toInteger() > 0;
    m_end->setEnabled(enabled);
    m_force->setEnabled(enabled);
}

void SshProcessPanel::confirmSignal(bool force)
{
    if (!m_end->isEnabled()) return;
    const auto row = selectedProcess();
    const auto pid = row.value("pid").toInteger();
    const auto ticks = row.value("startTicks").toInteger();
    if (pid <= 1 || ticks <= 0) return;
    auto *box = new QMessageBox(QMessageBox::Warning, tr("确认远程操作"), {},
                                QMessageBox::Yes | QMessageBox::Cancel, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setTextFormat(Qt::PlainText);
    box->setText((force ? tr("强制结束远程进程 %1（PID %2）？") : tr("结束远程进程 %1（PID %2）？"))
        .arg(row.value("name").toString().simplified(), QString::number(pid)));
    box->setInformativeText(force ? tr("将发送 SIGKILL。进程无法保存数据或清理资源。")
                                  : tr("将发送 SIGTERM。相关任务或服务可能中断。"));
    box->button(QMessageBox::Yes)->setText(force ? tr("强制结束") : tr("结束"));
    box->button(QMessageBox::Cancel)->setText(tr("取消"));
    box->setDefaultButton(QMessageBox::Cancel);
    connect(box, &QMessageBox::finished, this, [this, pid, ticks, force](int choice) {
        if (choice != QMessageBox::Yes || !m_end->isEnabled()) return;
        // Sorting and sampling continue while the user reviews the dialog.
        const auto selected = selectedProcess();
        if (pid != selected.value("pid").toInteger() || ticks != selected.value("startTicks").toInteger()) return;
        m_pending = true;
        updateActions();
        m_resultTimer->stop();
        m_status->setText(tr("正在请求结束进程 %1…").arg(pid));
        m_status->show();
        emit signalRequested(pid, quint64(ticks), force);
    });
    box->open();
}

void SshProcessPanel::setProcessResult(bool success, const QString &message)
{
    m_pending = false;
    updateActions();
    if (!m_refresh->isEnabled()) return;
    m_status->setText(message.isEmpty() ? (success ? tr("信号已发送") : tr("未能发送信号")) : message);
    m_status->show();
    m_resultTimer->start(5000);
}

void SshProcessPanel::setConnected(bool connected)
{
    if (connected && m_refresh->isEnabled()) return;
    m_refresh->setEnabled(connected);
    m_pending = false;
    setError(connected ? tr("正在获取进程列表…") : tr("等待 SSH 连接"));
}

void SshProcessPanel::setError(const QString &message)
{
    for (auto *dialog : findChildren<QMessageBox *>()) dialog->reject();
    m_resultTimer->stop();
    m_status->setText(message);
    m_status->show();
    m_model->updateRows({});
    m_count->clear();
    updateActions();
}

void SshProcessPanel::setSnapshot(const QJsonObject &data)
{
    if (!m_refresh->isEnabled()) return;
    if (!data.value("processes").isArray()) {
        setError(tr("未获取到进程列表。请检查远程 Linux 主机的 ps（procps）和 /proc 访问权限。"));
        return;
    }
    const auto rows = data.value("processes").toArray();
    const auto selected = selectedProcess();
    const int scroll = m_table->verticalScrollBar()->value();
    m_model->updateRows(rows);
    if (!selected.isEmpty()) {
        for (int i = 0; i < rows.size(); ++i) {
            const auto row = m_model->process(i);
            if (selected.value("pid") == row.value("pid") &&
                selected.value("startTicks") == row.value("startTicks")) {
                auto index = m_sorted->mapFromSource(m_model->index(i, 0));
                if (index.isValid()) m_table->selectRow(index.row());
                break;
            }
        }
    }
    m_table->verticalScrollBar()->setValue(scroll);
    m_count->setText(QString::number(rows.size()) + (data.value("truncated").toBool() ? "+" : ""));
    m_count->setToolTip(data.value("truncated").toBool() ? tr("仅显示部分进程") : QString());
    if (!m_pending && !m_resultTimer->isActive()) {
        m_status->setText(tr("暂无可用进程"));
        m_status->setVisible(rows.isEmpty());
    }
    updateActions();
}
