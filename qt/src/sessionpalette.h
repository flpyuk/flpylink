#pragma once

#include <algorithm>
#include <utility>
#include <QAction>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPointer>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QVBoxLayout>

#include "workspacechrome.h"

// Per-invocation, in-memory navigation only. No shell dispatch, terminal
// scraping, command history or access to saved credentials.
class SessionPalette final : public QDialog {
public:
    enum Kind { All, Tab, Action, Copy };
    struct Entry {
        Kind kind;
        QIcon icon;
        QString title;
        QString detail;
        QString value;
        QPointer<QAction> action;
    };

    SessionPalette(QList<Entry> entries, QWidget *parent)
        : QDialog(parent), m_entries(std::move(entries))
    {
        setObjectName(QStringLiteral("sessionPalette"));
        setWindowTitle(tr("快速切换"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(14, 14, 14, 12);
        layout->setSpacing(9);
        m_search = new QLineEdit(this);
        m_search->setObjectName(QStringLiteral("sessionPaletteFilter"));
        m_search->setAccessibleName(tr("搜索标签页和操作"));
        m_search->setPlaceholderText(tr("搜索标签、操作或命令，用空格组合关键词"));
        m_search->setClearButtonEnabled(true);
        m_search->setMaxLength(256);
        m_search->setMinimumHeight(qMax(38, fontMetrics().height() + 16));
        WorkspaceChrome::field(m_search);
        layout->addWidget(m_search);
        m_search->installEventFilter(this);

        m_categories = new QTabBar(this);
        m_categories->setObjectName(QStringLiteral("sessionPaletteSections"));
        m_categories->setDocumentMode(true);
        m_categories->setExpanding(false);
        m_categories->setDrawBase(false);
        m_categories->setStyleSheet(QStringLiteral(
            "QTabBar::tab { border: none; padding: 5px 12px; border-bottom: 2px solid transparent; }"
            "QTabBar::tab:selected { border-bottom-color: palette(highlight); background: palette(alternate-base); }"));
        m_categories->addTab(tr("全部"));
        m_categories->addTab(tr("标签页"));
        m_categories->addTab(tr("操作"));
        for (const auto &entry : m_entries) {
            if (entry.kind != Copy) continue;
            m_categories->addTab(tr("命令片段"));
            break;
        }
        layout->addWidget(m_categories);

        m_rows = new QListWidget(this);
        m_rows->setObjectName(QStringLiteral("sessionPaletteMatches"));
        WorkspaceChrome::scrollBar(m_rows->verticalScrollBar());
        m_rows->setAccessibleName(tr("匹配结果"));
        m_rows->setUniformItemSizes(true);
        m_rows->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_rows->setFrameShape(QFrame::NoFrame);
        m_rows->setItemDelegate(new ResultDelegate(m_rows));
        m_rows->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        layout->addWidget(m_rows, 1);
        m_hint = new QLabel(this);
        m_hint->setWordWrap(true);
        layout->addWidget(m_hint);

        connect(m_search, &QLineEdit::textChanged, this, [this] { filter(); });
        connect(m_categories, &QTabBar::currentChanged, this, [this] {
            filter();
            m_search->setFocus();
        });
        connect(m_search, &QLineEdit::returnPressed, this, [this] { activate(m_rows->currentItem()); });
        connect(m_rows, &QListWidget::currentRowChanged, this, [this] {
            const auto entry = current();
            m_hint->setText(!entry ? tr("没有匹配项。换个关键词或切换分类。")
                : entry->kind == Copy ? tr("Enter 仅复制命令，不向终端发送。粘贴后请自行确认。")
                : entry->kind == Tab ? tr("↑ ↓ 选择   ·   Enter 切换标签   ·   Esc 取消")
                                     : tr("↑ ↓ 选择   ·   Enter 使用操作   ·   Esc 取消"));
        });
        connect(m_rows, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) { activate(item); });
        connect(m_rows, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) { activate(item); });
        filter();
        resize(qMin(qMax(460, parent->width() - 24), 620), qBound(330, parent->height() - 40, 510));
        m_search->setFocus();
    }

    const Entry *current() const
    {
        const auto *item = m_rows->currentItem();
        if (!item) return nullptr;
        return &m_entries.at(item->data(Qt::UserRole).toInt());
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_search && event->type() == QEvent::KeyPress) {
            const auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Up || key->key() == Qt::Key_Down) {
                const int count = m_rows->count();
                if (count) m_rows->setCurrentRow((m_rows->currentRow() + count +
                    (key->key() == Qt::Key_Down ? 1 : -1)) % count);
                return true;
            }
        }
        return QDialog::eventFilter(watched, event);
    }

private:
    class ResultDelegate final : public QStyledItemDelegate {
    public:
        using QStyledItemDelegate::QStyledItemDelegate;
        QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &) const override
        {
            return {160, 2 * option.fontMetrics.height() + 20};
        }
        void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
        {
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            const auto &palette = option.palette;
            const auto r = option.rect.adjusted(3, 2, -3, -2);
            const bool chosen = option.state.testFlag(QStyle::State_Selected);
            if (chosen || option.state.testFlag(QStyle::State_MouseOver)) {
                p->setBrush(palette.alternateBase());
                p->setPen(chosen ? palette.color(QPalette::Highlight) : QColor(Qt::transparent));
                p->drawRoundedRect(r, 8, 8);
            }
            const auto icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            icon.paint(p, QRect(r.left() + 12, r.center().y() - 10, 20, 20));
            const int w = qMax(0, r.width() - 56), h = option.fontMetrics.height();
            const auto box = QRect(r.left() + 43, r.center().y() - h, w, h);
            auto ink = palette.color(QPalette::Text);
            auto title = option.font;
            title.setBold(true);
            p->setFont(title);
            p->setPen(ink);
            p->drawText(box, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(title).elidedText(
                index.data().toString(), Qt::ElideMiddle, w));
            ink.setAlpha(194);
            p->setPen(ink);
            p->setFont(option.font);
            p->drawText(box.translated(0, h + 1), Qt::AlignVCenter | Qt::AlignLeft,
                option.fontMetrics.elidedText(index.data(Qt::UserRole + 1).toString(), Qt::ElideRight, w));
            p->restore();
        }
    };

    void activate(QListWidgetItem *item)
    {
        if (!item || !isVisible()) return;
        m_rows->setCurrentItem(item);
        accept();
    }
    void filter()
    {
        const auto tokens = m_search->text().simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const int chosen = m_categories->currentIndex();
        m_rows->clear();
        for (qsizetype i = 0; i < m_entries.size(); ++i) {
            const auto &entry = m_entries.at(i);
            if (chosen != All && chosen != entry.kind) continue;
            const QString text = entry.title + QLatin1Char(' ') + entry.detail;
            if (std::any_of(tokens.cbegin(), tokens.cend(), [&text](const QString &token) {
                    return !text.contains(token, Qt::CaseInsensitive);
                })) continue;
            auto *item = new QListWidgetItem(entry.icon, entry.title, m_rows);
            item->setData(Qt::UserRole, i);
            item->setData(Qt::UserRole + 1, entry.detail);
            item->setData(Qt::AccessibleTextRole, text);
            item->setToolTip(text.toHtmlEscaped());
        }
        if (m_rows->count()) m_rows->setCurrentRow(0);
        else m_hint->setText(tr("没有匹配项。换个关键词或切换分类。"));
    }

    QList<Entry> m_entries;
    QLineEdit *m_search;
    QTabBar *m_categories;
    QListWidget *m_rows;
    QLabel *m_hint;
};
