#include "sessionactivitydialog.h"
#include "dialogchrome.h"
#include "fileaccesslabel.h"

#include <algorithm>
#include <utility>
#include <QBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyledItemDelegate>

namespace {
enum Role { Id = Qt::UserRole, Index, Detail, Access, Active };
using WorkspaceIcons::Glyph;

class ActivityRow final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
    {
        return {180, qMax(58, option.fontMetrics.height() * 2 + 19)};
    }

    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        const auto &palette = option.palette;
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const bool active = index.data(Active).toBool();
        const auto rect = option.rect.adjusted(1, 2, -1, -2);
        p->setPen(Qt::NoPen);
        p->setBrush(selected ? palette.highlight()
            : option.state.testFlag(QStyle::State_MouseOver) ? palette.alternateBase() : palette.base());
        p->drawRoundedRect(rect, 8, 8);
        const QColor fg = selected ? palette.highlightedText().color() : palette.text().color();
        const auto detail = index.data(Detail).toString();
        const auto glyph = detail.startsWith(QStringLiteral("SSH")) ? Glyph::Terminal
            : detail.startsWith(QStringLiteral("SFTP")) || detail.startsWith(QStringLiteral("FTP"))
            ? Glyph::Files : detail.startsWith(QStringLiteral("MCP")) ? Glyph::Connect : Glyph::Desktop;
        WorkspaceIcons::draw(*p, QRectF(rect.left()+12, rect.center().y()-11, 22, 22), glyph, fg);
        const auto inner = rect.adjusted(46, 4, -12, -4);
        const int half = inner.height() / 2;
        const auto label = [](QPainter *p, QRect bounds, const QString &text, Qt::Alignment align) {
            p->drawText(bounds, align | Qt::AlignVCenter,
                        p->fontMetrics().elidedText(text, Qt::ElideRight, qMax(0, bounds.width())));
        };
        auto title = option.font;
        title.setWeight(QFont::DemiBold);
        p->setFont(title);
        p->setPen(fg);
        const auto access = index.data(Access).toString();
        const int right = qMin(p->fontMetrics().horizontalAdvance(access) + 4, inner.width()/2);
        const auto top = inner.adjusted(0, 0, 0, -half);
        label(p, top.adjusted(0, 0, -right-12, 0), index.data().toString(), Qt::AlignLeft);
        label(p, top.adjusted(top.width()-right, 0, 0, 0), access, Qt::AlignRight);
        const auto bottom = inner.adjusted(0, half, 0, 0);
        auto muted = fg;
        muted.setAlpha(205);
        p->setFont(option.font);
        p->setPen(muted);
        const auto activity = active ? SessionActivityDialog::tr("AI 活动") : QString();
        const auto activityWidth = active ? p->fontMetrics().horizontalAdvance(activity) + 20 : 0;
        label(p, bottom.adjusted(0, 0, -activityWidth, 0), detail, Qt::AlignLeft);
        if (active) {
            p->setPen(fg);
            label(p, bottom, activity, Qt::AlignRight);
            p->setPen(Qt::NoPen);
            p->setBrush(selected ? fg : palette.highlight().color());
            p->drawEllipse(QPoint(bottom.right()-activityWidth+10, bottom.center().y()), 3, 3);
        }
        p->restore();
    }
};
} // namespace

SessionActivityDialog::SessionActivityDialog(QWidget *parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("sessionActivity"));
    setWindowTitle(tr("活动会话 · FlpyLink"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 16);
    root->setSpacing(10);
    auto *summary = new QHBoxLayout;
    auto *title = new QLabel(tr("活动会话"), this);
    auto font = title->font();
    font.setBold(true);
    font.setPointSizeF(qMax(13., font.pointSizeF()*1.35));
    title->setFont(font);
    summary->addWidget(title);
    m_counts = new QLabel(this);
    m_counts->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_counts->setWordWrap(true);
    summary->addWidget(m_counts, 1);
    root->addLayout(summary);

    m_search = new QLineEdit(this);
    m_search->setObjectName(QStringLiteral("activitySearch"));
    m_search->setPlaceholderText(tr("搜索名称、协议、输入或文件权限…  Ctrl+K"));
    m_search->setAccessibleName(tr("筛选活动会话与任务"));
    m_search->setClearButtonEnabled(true);
    m_search->setMaxLength(256);
    m_search->installEventFilter(this);
    WorkspaceChrome::field(m_search);
    m_search->setMinimumHeight(qMax(36, fontMetrics().height() + 14));
    root->addWidget(m_search);
    m_categories = new QTabBar(this);
    m_categories->setObjectName(QStringLiteral("activitySections"));
    m_categories->setExpanding(false);
    m_categories->setDrawBase(false);
    m_categories->setStyleSheet(QStringLiteral(
        "QTabBar::tab { border: none; padding: 6px 11px; border-bottom: 2px solid transparent; }"
        "QTabBar::tab:selected { border-bottom-color: palette(highlight); background: palette(base); }"));
    for (const auto &name : {tr("全部"), tr("AI 活动"), tr("后台"), tr("文件授权")})
        m_categories->addTab(name);
    root->addWidget(m_categories);

    m_list = new QListWidget(this);
    m_list->setObjectName(QStringLiteral("activityRows"));
    WorkspaceChrome::scrollBar(m_list->verticalScrollBar());
    m_list->setAccessibleName(tr("当前标签页和独立任务"));
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setItemDelegate(new ActivityRow(m_list));
    m_list->setUniformItemSizes(true);
    m_list->setMouseTracking(true);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    root->addWidget(m_list, 1);
    m_empty = new QLabel(this);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setWordWrap(true);
    root->addWidget(m_empty, 1);
    m_hint = new QLabel(this);
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setWordWrap(true);
    m_hint->setMinimumHeight(fontMetrics().height()*2+4);
    root->addWidget(m_hint);

    m_actions = new QBoxLayout(QBoxLayout::LeftToRight);
    auto *primary = new QHBoxLayout;
    auto *control = new QHBoxLayout;
    m_actions->addLayout(primary);
    m_actions->addLayout(control);
    root->addLayout(m_actions);
    const auto button = [this](QHBoxLayout *row, const QString &label, const char *name, Action action) {
        auto *b = new QPushButton(label, this);
        b->setObjectName(QString::fromLatin1(name));
        b->setAutoDefault(false);
        DialogChrome::button(b, action == Action::Open);
        row->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, action] { dispatch(action); });
        return b;
    };
    m_open = button(primary, tr("打开标签页"), "activityOpen", Action::Open);
    m_close = button(primary, tr("断开"), "activityClose", Action::Close);
    primary->addStretch();
    control->addStretch();
    m_take = button(control, tr("接管输入"), "activityTake", Action::Take);
    m_share = button(control, tr("共享输入"), "activityShare", Action::Share);
    m_give = button(control, tr("交给 AI"), "activityGive", Action::Give);
    m_revoke = button(control, tr("撤销文件授权"), "activityRevoke", Action::Revoke);

    connect(new QShortcut(QKeySequence(QStringLiteral("Ctrl+K")), this), &QShortcut::activated,
            this, [this] { m_search->setFocus(); m_search->selectAll(); });
    connect(m_search, &QLineEdit::textChanged, this, &SessionActivityDialog::filter);
    connect(m_categories, &QTabBar::currentChanged, this, &SessionActivityDialog::filter);
    connect(m_list, &QListWidget::itemSelectionChanged, this, &SessionActivityDialog::updateControls);
    connect(m_list, &QListWidget::currentRowChanged, this, &SessionActivityDialog::updateControls);
    connect(m_list, &QListWidget::itemActivated, this, [this] { dispatch(Action::Open); });
    connect(m_search, &QLineEdit::returnPressed, this, [this] { dispatch(Action::Open); });
    filter();
    resize(760, 520);
    m_search->setFocus();
}

void SessionActivityDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    m_actions->setDirection(width() < qMax(570, fontMetrics().height()*33)
                            ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

bool SessionActivityDialog::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_search && event->type() == QEvent::KeyPress) {
        const auto key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Down || key == Qt::Key_Up) {
            if (m_list->count()) {
                const auto row = m_list->currentRow();
                const int next = row < 0 ? 0 : row + (key == Qt::Key_Up ? -1 : 1);
                m_list->setCurrentRow(qBound(0, next, m_list->count()-1));
            }
            return true;
        }
    }
    return QDialog::eventFilter(object, event);
}

void SessionActivityDialog::updateSnapshot(const QStringList &tabs, const QStringList &tasks)
{
    QList<Row> rows;
    QSet<QString> ids;
    for (const auto &json : tabs) {
        const auto info = QJsonDocument::fromJson(json.toUtf8()).object();
        Row row;
        row.id = info.value(QStringLiteral("tab_id")).toString();
        if (row.id.isEmpty() || ids.contains(row.id)) continue;
        ids.insert(row.id);
        row.title = info.value(QStringLiteral("title")).toString().simplified();
        const auto protocol = info.value(QStringLiteral("protocol")).toString();
        const bool running = info.value(QStringLiteral("running")).toBool(true);
        row.active = info.value(QStringLiteral("agent_active")).toBool();
        row.background = !info.value(QStringLiteral("visible")).toBool();
        const QString state = !running ? tr("已结束") : row.background ? tr("后台")
            : info.value(QStringLiteral("selected")).toBool() ? tr("已选中") : tr("已打开");
        row.detail = tr("%1 · %2 · 窗口 %3 / 标签 %4").arg(protocol, state)
            .arg(info.value(QStringLiteral("window_index")).toInt()+1)
            .arg(info.value(QStringLiteral("tab_index")).toInt()+1);
        if (info.value(QStringLiteral("origin")).toString() == QStringLiteral("mcp"))
            row.detail += tr(" · AI 创建");
        else if (info.value(QStringLiteral("user_confirmed")).toBool())
            row.detail += tr(" · 已在本机确认 AI 请求");
        else if (protocol == QStringLiteral("SSH") && running)
            row.detail += tr(" · 手动打开");
        if (protocol == QStringLiteral("SSH") && running) {
            row.sessionId = info.value(QStringLiteral("session_id")).toString();
            row.owner = info.value(QStringLiteral("input_owner")).toString();
            row.access = row.owner == QStringLiteral("user") ? tr("我已接管")
                : row.owner == QStringLiteral("mcp") ? tr("AI 输入")
                : row.owner == QStringLiteral("shared") ? tr("共享输入") : tr("未知");
        } else if (protocol == QStringLiteral("SFTP") || protocol == QStringLiteral("FTP")) {
            row.granted = info.value(QStringLiteral("file_agent_allowed")).toBool();
            row.access = FileAccessLabel{
                .granted = row.granted,
                .automatic = info.value(QStringLiteral("file_agent_global")).toBool(),
                .local = info.value(QStringLiteral("file_agent_local_allowed")).toBool(),
                .remoteRoot = info.value(QStringLiteral("file_agent_remote_root")) == QStringLiteral("/"),
                .localRoot = info.value(QStringLiteral("file_agent_local_root")) == QStringLiteral("/")
            }.text();
        }
        rows.append(row);
    }
    for (const auto &task : tasks) {
        const auto fields = task.split(QLatin1Char('\t'));
        if (fields.size() != 3 || fields[0].isEmpty() || ids.contains(fields[0])) continue;
        ids.insert(fields[0]);
        Row row;
        row.id = fields[0];
        row.title = fields[1].simplified();
        row.detail = tr("MCP · 独立任务 · %1").arg(fields[2].simplified());
        row.task = row.active = row.background = true;
        rows.append(row);
    }
    if (rows == m_rows) return;
    m_rows = std::move(rows);
    filter();
}

void SessionActivityDialog::filter()
{
    const auto *selected = m_list->currentItem();
    const QString before = selected ? selected->data(Id).toString() : QString();
    const auto scroll = m_list->verticalScrollBar()->value();
    const auto words = m_search->text().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QSignalBlocker guard(m_list);
    m_list->clear();
    int tabs = 0, active = 0, granted = 0;
    for (int i = 0; i < m_rows.size(); ++i) {
        const auto &row = m_rows.at(i);
        tabs += !row.task;
        active += row.active;
        granted += row.granted;
        const int category = m_categories->currentIndex();
        if ((category == 1 && !row.active) || (category == 2 && !row.background)
            || (category == 3 && !row.granted)) continue;
        const auto text = row.title + QLatin1Char(' ') + row.detail + QLatin1Char(' ') + row.access
            + (row.active ? tr(" AI 活动") : QString());
        if (!std::all_of(words.begin(), words.end(), [&text](const auto &word) {
                return text.contains(word, Qt::CaseInsensitive);
            })) continue;
        auto *item = new QListWidgetItem(row.title, m_list);
        item->setData(Index, i);
        item->setData(Id, row.id);
        item->setData(Detail, row.detail);
        item->setData(Access, row.access);
        item->setData(Active, row.active);
        item->setData(Qt::AccessibleTextRole, text);
        if (row.id == before) m_list->setCurrentItem(item);
    }
    m_counts->setText(tr("标签 %1  ·  AI 活动 %2  ·  文件授权 %3").arg(tabs).arg(active).arg(granted));
    m_empty->setText(m_rows.isEmpty() ? tr("暂无打开的标签页或后台任务")
                                      : tr("没有匹配项，试试其他关键词或分类"));
    m_empty->setVisible(!m_list->count());
    m_list->setVisible(m_list->count() > 0);
    m_list->verticalScrollBar()->setValue(scroll);
    updateControls();
}

const SessionActivityDialog::Row *SessionActivityDialog::current() const
{
    const auto *item = m_list->currentItem();
    if (!item || !item->isSelected()) return nullptr;
    const auto index = item->data(Index).toInt();
    if (index < 0 || index >= m_rows.size() || m_rows.at(index).id != item->data(Id).toString())
        return nullptr;
    return &m_rows.at(index);
}

void SessionActivityDialog::updateControls()
{
    const auto *row = current();
    const bool tab = row && !row->task;
    const bool ssh = tab && !row->sessionId.isEmpty();
    m_open->setEnabled(tab);
    m_close->setEnabled(tab);
    for (auto *button : {m_take, m_share, m_give}) button->setVisible(ssh);
    m_take->setEnabled(ssh && row->owner != QStringLiteral("user"));
    m_share->setEnabled(ssh && row->owner != QStringLiteral("shared"));
    m_give->setEnabled(ssh && row->owner != QStringLiteral("mcp"));
    m_revoke->setVisible(tab && row->granted);
    m_revoke->setEnabled(tab && row->granted);
    m_hint->setText(!row ? tr("↑ ↓ 选择，Enter 打开标签。AI 活动表示正在操作或刚刚访问，不代表已获得文件权限。")
        : row->task ? tr("独立任务不占用标签，不能在这里接管或断开。")
        : ssh ? tr("接管后 AI 不能输入或关闭终端，但仍能查看屏幕，已运行的命令不受影响。交给 AI 后本地输入停用。")
        : row->granted ? tr("撤销将停止此标签的 AI 文件任务并清除目录授权，不会断开连接。")
        : tr("打开标签可查看详情。文件访问须在原标签页授权。"));
}

void SessionActivityDialog::showNotice(const QString &message)
{
    m_hint->setText(message);
}

void SessionActivityDialog::dispatch(Action action)
{
    const auto *row = current();
    if (!row || row->task) return;
    if (action == Action::Revoke && !row->granted) return;
    const bool control = action == Action::Take || action == Action::Share || action == Action::Give;
    if (control && row->sessionId.isEmpty()) return;
    // A nested confirmation or refresh may remove the original item. Capture
    // identity, never an index or a pointer to a mutable view row.
    emit actionRequested(action, control ? row->sessionId : row->id);
}
