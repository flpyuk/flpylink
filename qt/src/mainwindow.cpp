#include "mainwindow.h"
#include "connectionrequests.h"
#include "profilemodel.h"
#include "profileeditor.h"
#include "profileconnection.h"
#include "profileproxy.h"
#include "protocolhelpers.h"
#include "profiledocument.h"
#include "preferencesdialog.h"
#include "preferencesdocument.h"
#include "dialogchrome.h"
#if defined(REMMINA_HAVE_QTERMWIDGET) || defined(REMMINA_HAVE_VNC) || defined(REMMINA_HAVE_RDP)
#include "sessionwindow.h"
#include "sessionactivitydialog.h"
#endif

#include <QAction>
#include <cmath>
#include <QApplication>
#include <QCloseEvent>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusServiceWatcher>
#include <QDesktopServices>
#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHeaderView>
#include <QStyleHints>
#include <QGuiApplication>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QResizeEvent>
#include <QStackedWidget>
#include <QSortFilterProxyModel>
#include <QSettings>
#include <QSize>
#include <QSplitter>
#include <QStandardPaths>
#include <QToolButton>
#include <QSystemTrayIcon>
#include <QListView>
#include <QPainter>
#include <QCryptographicHash>
#include <QSet>
#include "workspaceicons.h"
#include "workspacechrome.h"
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QDialog>
#include <QTreeWidget>
#include <QHBoxLayout>
#include <QTimer>
#include <QTextDocument>
#include <QUuid>
#include <QJsonDocument>
#include <QJsonObject>
#include "sshagentenvironment.h"

using WorkspaceIcons::Glyph;

class ProfileFilterModel final : public QSortFilterProxyModel {
public:
    enum { PinnedRole = Qt::UserRole + 31, CountRole };

    explicit ProfileFilterModel(QObject *parent) : QSortFilterProxyModel(parent)
    {
        const auto saved = QSettings().value(QStringLiteral("frontend/pinnedProfiles")).toStringList();
        for (const auto &key : saved) m_pins.insert(key);
        m_recent = QSettings().value(QStringLiteral("frontend/orderByModified"), false).toBool();
    }

    bool isPinned(const QString &path) const { return !m_pins.isEmpty() && m_pins.contains(keyFor(path)); }
    bool pinsOnly() const { return m_pinsOnly; }
    bool recentFirst() const { return m_recent; }
    void togglePin(const QString &path)
    {
        const auto key = keyFor(path);
        if (!m_pins.remove(key)) m_pins.insert(key);
        // Keep local presentation state out of .remmina files and avoid
        // recording profile names, endpoints, or paths in the settings.
        QSettings().setValue(QStringLiteral("frontend/pinnedProfiles"), QStringList(m_pins.cbegin(), m_pins.cend()));
        invalidate();
        if (rowCount()) emit dataChanged(index(0, 0), index(rowCount() - 1, 0), {PinnedRole});
    }

    void setRecentFirst(bool recent)
    {
        if (m_recent == recent) return;
        m_recent = recent;
        QSettings().setValue(QStringLiteral("frontend/orderByModified"), recent);
        invalidate();
    }

    QVariant data(const QModelIndex &item, int role = Qt::DisplayRole) const override
    {
        if (role == PinnedRole)
            return isPinned(QSortFilterProxyModel::data(item, Qt::UserRole).toString());
        if (role == Qt::AccessibleDescriptionRole && data(item, PinnedRole).toBool())
            return tr("已收藏 · ") + QSortFilterProxyModel::data(item, role).toString();
        return QSortFilterProxyModel::data(item, role);
    }

    void setQuery(const QString &query)
    {
        const auto words = query.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (words == m_words) return;
        m_words = words;
        invalidate();
    }

    void setFilters(const QString &group, bool pinsOnly, const QString &label, const QString &protocol)
    {
        if (m_group == group && m_pinsOnly == pinsOnly && m_label == label && m_protocol == protocol)
            return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
#endif
        m_group = group;
        m_pinsOnly = pinsOnly;
        m_label = label;
        m_protocol = protocol;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        invalidateFilter();
#endif
    }

protected:
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        if (!m_pins.isEmpty()) {
            const bool a = isPinned(left.data(Qt::UserRole).toString());
            const bool b = isPinned(right.data(Qt::UserRole).toString());
            if (a != b) return a;
        }
        // This column is the profile file's modification date, NOT connection
        // history. Its ISO-ordered string has minute precision.
        if (m_recent) {
            const auto a = left.siblingAtColumn(ProfileModel::LastUsedColumn).data().toString();
            const auto b = right.siblingAtColumn(ProfileModel::LastUsedColumn).data().toString();
            if (a != b) return a > b;
        }
        return QSortFilterProxyModel::lessThan(left, right);
    }

    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        const auto *model = qobject_cast<const ProfileModel *>(sourceModel());
        const RemminaProfile *profile = model ? model->profileAt(sourceRow) : nullptr;
        if (!profile)
            return false;
        if (m_pinsOnly && !isPinned(profile->filePath)) return false;
        if (!m_protocol.isEmpty() && profile->protocol.compare(m_protocol, Qt::CaseInsensitive) != 0)
            return false;
        if (!m_group.isEmpty() && profile->group.trimmed() != m_group)
            return false;
        if (!m_label.isEmpty()) {
            bool found = false;
            const QStringList labels = profile->labels.split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (const QString &label : labels) {
                if (label.trimmed().compare(m_label, Qt::CaseInsensitive) == 0) {
                    found = true;
                    break;
                }
            }
            if (!found) return false;
        }
        for (const auto &word : m_words) {
            if (!profile->name.contains(word, Qt::CaseInsensitive) &&
                !profile->group.contains(word, Qt::CaseInsensitive) &&
                !profile->labels.contains(word, Qt::CaseInsensitive) &&
                !profile->server.contains(word, Qt::CaseInsensitive) &&
                !profile->protocol.contains(word, Qt::CaseInsensitive) &&
                !profile->lastUsed.contains(word, Qt::CaseInsensitive)) return false;
        }
        return true;
    }

private:
    static QString keyFor(const QString &path)
    {
        return QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex());
    }
    QSet<QString> m_pins;
    QStringList m_words;
    bool m_pinsOnly = false;
    bool m_recent = false;
    QString m_group;
    QString m_label;
    QString m_protocol;
};

// The navigation rail is one surface. Its two QListWidgets retain native
// keyboard navigation and accessibility, without two competing selection bars.
class FilterDelegate final : public QStyledItemDelegate {
public:
    explicit FilterDelegate(QListWidget *list, bool neutralFirst)
        : QStyledItemDelegate(list), m_neutralFirst(neutralFirst) {}

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &) const override
    {
        return QSize(140, qMax(34, opt.fontMetrics.height() + 14));
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override
    {
        const bool active = (opt.state & QStyle::State_Selected) && (index.row() || !m_neutralFirst);
        const bool focus = opt.state & QStyle::State_HasFocus;
        const QRect row = opt.rect.adjusted(1, 2, -1, -2);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (active || focus || (opt.state & QStyle::State_MouseOver)) {
            QColor fill = opt.palette.highlight().color();
            fill.setAlphaF(active ? 0.18 : 0.08);
            p->setBrush(fill);
            p->setPen(focus ? QPen(opt.palette.highlight(), 1.5) : QPen(Qt::NoPen));
            p->drawRoundedRect(row, 8, 8);
        }
        QRect text = row.adjusted(10, 0, -8, 0);
        const QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
        if (!icon.isNull()) {
            icon.paint(p, QRect(text.left(), row.center().y() - 8, 16, 16));
            text.adjust(24, 0, 0, 0);
        }
        QFont font = opt.font;
        font.setBold(active);
        const QString count = index.data(ProfileFilterModel::CountRole).toString();
        const int countWidth = opt.fontMetrics.horizontalAdvance(count);
        if (!count.isEmpty() && text.width() >= countWidth + 4 * opt.fontMetrics.height()) {
            QColor muted = opt.palette.windowText().color();
            muted.setAlphaF(0.7);
            p->setPen(muted);
            p->setFont(opt.font);
            p->drawText(text, Qt::AlignVCenter | Qt::AlignRight, count);
            text.adjust(0, 0, -countWidth - 10, 0);
        }
        p->setFont(font);
        p->setPen(opt.palette.windowText().color());
        p->drawText(text, Qt::AlignVCenter | Qt::AlignLeading,
                    QFontMetrics(font).elidedText(index.data().toString(), Qt::ElideRight, text.width()));
        p->restore();
    }
private:
    bool m_neutralFirst;
};

// A single accent action, driven by the system palette and the same QAction
// as File / New. Compact widths retain the plus, tooltip and accessible name.
class NewConnectionButton final : public QToolButton {
public:
    using QToolButton::QToolButton;
    QSize minimumSizeHint() const override
    {
        const int edge = qMax(36, fontMetrics().height() + 14);
        return QSize(edge, edge);
    }
    QSize sizeHint() const override
    {
        return minimumSizeHint() + QSize(fontMetrics().horizontalAdvance(text()) + 8, 0);
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF box = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setPen(hasFocus() ? QPen(palette().text(), 2) : QPen(Qt::NoPen));
        // Some system accents (e.g. Breeze light blue) are designed for
        // selection, not for a solid text button. Preserve the accent hue.
        QColor accent = palette().highlight().color();
        const QColor ink = palette().highlightedText().color();
        const auto luminance = [](const QColor &c) {
            const auto linear = [](double n) {
                return n <= 0.04045 ? n / 12.92 : std::pow((n + 0.055) / 1.055, 2.4);
            };
            return 0.2126 * linear(c.redF()) + 0.7152 * linear(c.greenF()) + 0.0722 * linear(c.blueF());
        };
        const double foreground = luminance(ink) + 0.05;
        const bool lightInk = foreground > 0.23;
        for (int i = 0; i < 16; ++i) {
            const double background = luminance(accent) + 0.05;
            if (lightInk ? foreground >= 4.5 * background : background >= 4.5 * foreground)
                break;
            accent = lightInk ? accent.darker(110) : accent.lighter(110);
        }
        if (isDown() || underMouse())
            accent = lightInk ? accent.darker(isDown() ? 128 : 111) : accent.lighter(isDown() ? 128 : 111);
        p.setBrush(accent);
        p.drawRoundedRect(box, 9, 9);
        p.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap));
        const int textWidth = fontMetrics().horizontalAdvance(text());
        const bool compact = width() < textWidth + 32;
        const QPointF center(compact ? width() / 2.0 : (width() - textWidth - 8) / 2.0, height() / 2.0);
        p.drawLine(center - QPointF(5, 0), center + QPointF(5, 0));
        p.drawLine(center - QPointF(0, 5), center + QPointF(0, 5));
        if (!compact)
            p.drawText(rect().adjusted(19, 0, 0, 0), Qt::AlignCenter, text());
    }
};

class CountBadge final : public QLabel {
public:
    using QLabel::QLabel;
    void paintEvent(QPaintEvent *event) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor fill = palette().text().color();
        fill.setAlphaF(0.08);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRoundedRect(rect(), height() / 2.0, height() / 2.0);
        p.end();
        QLabel::paintEvent(event);
    }
};

class ConnectionActions final : public QToolBar {
public:
    explicit ConnectionActions(QWidget *parent) : QToolBar(parent)
    {
        auto *space = new QWidget(this);
        space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        m_spaceAction = addWidget(space);
        m_space = space;
    }

    void resizeEvent(QResizeEvent *event) override
    {
        // Keep all four actions available when the sidebar leaves little room.
        const auto style = event->size().width() < qMax(370, 21 * fontMetrics().height())
            ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon;
        if (style != toolButtonStyle()) setToolButtonStyle(style);
        m_spaceAction->setVisible(event->size().width() >= 230);
        QToolBar::resizeEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QColor surface = palette().text().color();
        surface.setAlphaF(0.045);
        p.setPen(Qt::NoPen);
        p.setBrush(surface);
        p.drawRoundedRect(rect(), 10, 10);
        if (!m_space->isVisible() || m_space->width() < 70) return;
        p.setPen(palette().text().color());
        const QRect label = m_space->geometry().adjusted(6, 0, -6, 0);
        p.drawText(label, Qt::AlignVCenter | Qt::AlignLeading,
                   fontMetrics().elidedText(accessibleDescription(), Qt::ElideRight, label.width()));
    }

private:
    QWidget *m_space;
    QAction *m_spaceAction;
};

class ConnectionCardDelegate final : public QStyledItemDelegate {
public:
    explicit ConnectionCardDelegate(QObject *parent) : QStyledItemDelegate(parent),
        m_compact(QSettings().value(QStringLiteral("frontend/compactCards"), false).toBool()) {}
    void setCompact(bool compact)
    {
        m_compact = compact;
        QSettings().setValue(QStringLiteral("frontend/compactCards"), compact);
    }
private:
    bool m_compact = false;
public:

    // Layout and painting must agree when the desktop uses a larger font.
    struct Metrics {
        QFont title, detail, tag;
        int headingHeight, detailHeight, tagHeight;

        explicit Metrics(const QFont &font) : title(font), detail(font), tag(font)
        {
            title.setBold(true);
            if (font.pointSizeF() > 0) {
                title.setPointSizeF(font.pointSizeF() + 0.8);
                detail.setPointSizeF(qMax(8.0, font.pointSizeF() - 0.5));
                tag.setPointSizeF(qMax(7.5, font.pointSizeF() - 1.0));
            }
            headingHeight = qMax(24, QFontMetrics(title).height() + 4);
            detailHeight = qMax(22, QFontMetrics(detail).height() + 2);
            tagHeight = qMax(20, QFontMetrics(tag).height() + 6);
        }
    };

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const QString labels = index.sibling(index.row(), ProfileModel::LabelsColumn).data().toString();
        const Metrics metrics(option.font);
        const int rows = metrics.headingHeight + 1 + metrics.detailHeight
            + (m_compact || labels.trimmed().isEmpty() ? 0 : 3 + metrics.tagHeight);
        return QSize(option.rect.width(), (m_compact ? 16 : 27) + rows);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool focused = option.state & QStyle::State_HasFocus;
        const int gap = m_compact ? 2 : 4;
        const QRect card = option.rect.adjusted(2, gap, -2, -gap);
        const QColor base = option.palette.base().color();
        const QColor highlight = option.palette.highlight().color();
        const auto tinted = [](const QColor &under, const QColor &over, qreal weight) {
            return QColor::fromRgbF(under.redF() + (over.redF() - under.redF()) * weight,
                                    under.greenF() + (over.greenF() - under.greenF()) * weight,
                                    under.blueF() + (over.blueF() - under.blueF()) * weight);
        };
        const QColor background = tinted(base, highlight, selected ? 0.085 : hovered ? 0.045 : 0.0);
        const QColor lineColor = focused ? tinted(base, highlight, 0.92) : selected ? tinted(base, highlight, 0.55)
            : tinted(base, option.palette.text().color(), hovered ? 0.28 : 0.13);
        painter->setPen(QPen(lineColor, focused ? 1.6 : 1.0));
        painter->setBrush(background);
        painter->drawRoundedRect(card, 11, 11);

        if (selected) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(highlight);
            painter->drawRoundedRect(QRect(card.left() + 1, card.center().y() - 13, 3, 26), 1.5, 1.5);
        }

        // In a narrow split view, keep the name and endpoint, not the decorative tile.
        const bool showIcon = card.width() >= 90 + 16 * option.fontMetrics.horizontalAdvance(QLatin1Char('M'));
        const QString protocol = index.sibling(index.row(), ProfileModel::ProtocolColumn).data().toString();
        const bool ssh = protocol == QStringLiteral("SSH");
        const bool files = protocol == ProfileModel::tr("SFTP-Only") || protocol == QStringLiteral("FTP");
        const bool desktop = protocol == QStringLiteral("RDP") || protocol == QStringLiteral("VNC");
        const bool dark = base.lightnessF() < 0.5;
        const QColor accent = ssh ? QColor(dark ? "#69e1c4" : "#05765f")
            : files ? QColor(dark ? "#9abaff" : "#295ac2")
            : desktop ? QColor(dark ? "#c4abff" : "#7144bd") : highlight;
        const auto glyph = ssh ? Glyph::Terminal : files ? Glyph::Files : desktop ? Glyph::Desktop : Glyph::Cloud;
        const int tileSize = m_compact ? 32 : 42;
        if (showIcon) {
            const QRect iconTile(card.left() + 14, card.center().y() - tileSize / 2, tileSize, tileSize);
            painter->setPen(Qt::NoPen);
            painter->setBrush(tinted(background, accent, dark ? 0.16 : 0.11));
            painter->drawRoundedRect(iconTile, 11, 11);
            const int pad = m_compact ? 6 : 9;
            WorkspaceIcons::draw(*painter, iconTile.adjusted(pad, pad, -pad, -pad), glyph, accent);
        }

        const QString name = index.data(Qt::DisplayRole).toString();
        const QString group = index.sibling(index.row(), ProfileModel::GroupColumn).data().toString();
        const QString labels = index.sibling(index.row(), ProfileModel::LabelsColumn).data().toString();
        const QString server = index.sibling(index.row(), ProfileModel::ServerColumn).data().toString();
        const QString lastUsed = index.sibling(index.row(), ProfileModel::LastUsedColumn).data().toString();

        const Metrics metrics(option.font);
        const int textLeft = card.left() + (showIcon ? tileSize + 26 : 14);
        const int right = card.right() - 14;
        const int bodyWidth = right - textLeft;
        const QString badgeText = protocol == ProfileModel::tr("SFTP-Only") ? QStringLiteral("SFTP") : protocol;
        const int badgeWidth = qMin(bodyWidth / 2,
                                    qMax(48, option.fontMetrics.horizontalAdvance(badgeText) + 18));
        const int top = card.top() + (m_compact ? 5 : 9);
        const bool pinned = index.data(ProfileFilterModel::PinnedRole).toBool();
        const int star = pinned && bodyWidth > 150 ? 23 : 0;
        if (star) WorkspaceIcons::draw(*painter, QRect(textLeft, top + (metrics.headingHeight - 16) / 2, 16, 16),
                                       Glyph::Star, QColor(dark ? "#ffcc70" : "#b17602"));
        const QRect titleRect(textLeft + star, top, bodyWidth - badgeWidth - 10 - star, metrics.headingHeight);
        painter->setFont(metrics.title);
        painter->setPen(option.palette.text().color());
        const QFontMetrics titleMetrics(metrics.title);
        painter->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft,
                          titleMetrics.elidedText(name, Qt::ElideRight, titleRect.width()));

        painter->setFont(metrics.detail);
        painter->setPen(tinted(background, option.palette.text().color(), 0.74));
        QString detail = server;
        if (!group.isEmpty())
            detail += QStringLiteral("  ·  ") + group;
        const QFontMetrics detailMetrics(metrics.detail);
        const QString modified = MainWindow::tr("修改于 %1").arg(lastUsed);
        const int stamp = detailMetrics.horizontalAdvance(modified);
        const bool showStamp = !lastUsed.isEmpty() && bodyWidth > stamp + 275;
        const QRect detailRect(textLeft, titleRect.bottom() + 2,
                               bodyWidth - (showStamp ? stamp + 20 : 0), metrics.detailHeight);
        if (showStamp) {
            painter->save();
            painter->setPen(tinted(background, option.palette.text().color(), 0.62));
            painter->drawText(QRect(right - stamp - 1, detailRect.top(), stamp + 2, metrics.detailHeight),
                              Qt::AlignVCenter | Qt::AlignRight, modified);
            painter->restore();
        }
        painter->drawText(detailRect, Qt::AlignVCenter | Qt::AlignLeft,
                          detailMetrics.elidedText(detail, Qt::ElideRight, detailRect.width()));

        if (!m_compact && !labels.trimmed().isEmpty()) {
            painter->setFont(metrics.tag);
            const QFontMetrics tagMetrics(metrics.tag);
            int x = textLeft;
            const QStringList tags = labels.split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (const QString &rawTag : tags) {
                const QString tag = rawTag.trimmed();
                if (tag.isEmpty()) continue;
                const int available = right - x - 18;
                if (available <= 0) break;
                const int textWidth = tagMetrics.horizontalAdvance(tag);
                const QString visibleTag = textWidth <= available ? tag
                    : tagMetrics.elidedText(tag, Qt::ElideRight, available);
                if (visibleTag.isEmpty() || visibleTag == QStringLiteral("…")) break;
                const int width = qMin(textWidth, available) + 18;
                const QRect tagRect(x, detailRect.bottom() + 4, width, metrics.tagHeight);
                const QColor tagBackground = tinted(background, option.palette.text().color(), dark ? 0.09 : 0.055);
                painter->setPen(Qt::NoPen);
                painter->setBrush(tagBackground);
                painter->drawRoundedRect(tagRect, 9, 9);
                painter->setPen(option.palette.text().color());
                painter->drawText(tagRect, Qt::AlignCenter, visibleTag);
                x += width + 6;
            }
        }

        const QRect badge(right - badgeWidth, titleRect.top(), badgeWidth, metrics.headingHeight);
        const QColor badgeColor = tinted(background, accent, dark ? 0.15 : 0.085);
        painter->setPen(Qt::NoPen);
        painter->setBrush(badgeColor);
        painter->drawRoundedRect(badge, 7, 7);
        painter->setPen(accent);
        painter->setFont(option.font);
        painter->drawText(badge, Qt::AlignCenter,
                          option.fontMetrics.elidedText(badgeText, Qt::ElideRight, badgeWidth - 12));
        painter->restore();
    }
};

MainWindow::MainWindow(QString backend, QWidget *parent)
    : QMainWindow(parent), m_backend(std::move(backend))
{
    setupUi();
    applyPreferences();
    updateGroups();
    applyFilters();
}

bool MainWindow::trayActive() const
{
    return m_tray && m_tray->isVisible();
}
void MainWindow::setupActions(QHBoxLayout *heading, QVBoxLayout *navigation)
{
    auto *newAction = new QAction(QIcon::fromTheme("document-new"), tr("新建连接"), this);
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, &MainWindow::createProfile);

    m_connectAction = new QAction(WorkspaceIcons::icon(Glyph::Connect), tr("连接"), this);
    m_connectAction->setShortcuts({QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)});
    m_connectAction->setShortcutContext(Qt::WidgetShortcut);
    connect(m_connectAction, &QAction::triggered, this, &MainWindow::connectSelected);

    m_sftpAction = new QAction(WorkspaceIcons::icon(Glyph::Files), tr("SFTP 文件"), this);
    m_sftpAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    connect(m_sftpAction, &QAction::triggered, this, &MainWindow::openSftp);

    m_editAction = new QAction(WorkspaceIcons::icon(Glyph::Edit), tr("编辑"), this);
    connect(m_editAction, &QAction::triggered, this, &MainWindow::editSelected);

    m_duplicateAction = new QAction(QIcon::fromTheme("edit-copy"), tr("复制连接"), this);
    m_duplicateAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    connect(m_duplicateAction, &QAction::triggered, this, &MainWindow::duplicateSelected);

    m_deleteAction = new QAction(QIcon::fromTheme("edit-delete"), tr("移到回收目录"), this);
    m_deleteAction->setShortcut(QKeySequence::Delete);
    connect(m_deleteAction, &QAction::triggered, this, &MainWindow::deleteSelected);

    auto *refreshAction = new QAction(
        WorkspaceIcons::icon(Glyph::Refresh),
        tr("刷新"), this);
    refreshAction->setShortcut(QKeySequence::Refresh);
    connect(refreshAction, &QAction::triggered, this, &MainWindow::reloadProfiles);

    auto *folderAction = new QAction(QIcon::fromTheme("folder-open"), tr("打开配置目录"), this);
    connect(folderAction, &QAction::triggered, this, &MainWindow::openProfileFolder);

    auto *restoreAction = new QAction(QIcon::fromTheme("edit-undo"), tr("恢复已移除连接…"), this);
    connect(restoreAction, &QAction::triggered, this, &MainWindow::restoreDeletedProfile);

    auto *quitAction = new QAction(QIcon::fromTheme("application-exit"), tr("退出 FlpyLink"), this);
    quitAction->setShortcut(QKeySequence::Quit);
    quitAction->setMenuRole(QAction::QuitRole);
    connect(quitAction, &QAction::triggered, qApp, &QApplication::quit);

    auto *aboutAction = new QAction(QIcon::fromTheme("help-about"), tr("关于 FlpyLink"), this);
    aboutAction->setMenuRole(QAction::AboutRole);
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);

    auto *settingsAction = new QAction(WorkspaceIcons::icon(Glyph::Settings), tr("设置…"), this);
    settingsAction->setShortcut(QKeySequence::Preferences);
    settingsAction->setMenuRole(QAction::PreferencesRole);
    connect(settingsAction, &QAction::triggered, this, &MainWindow::showPreferences);

    m_mcpAction = new QAction(WorkspaceIcons::icon(Glyph::Shield), tr("AI / MCP"), this);
    connect(m_mcpAction, &QAction::triggered, this, [this] { openPreferences(true); });

    auto *searchAction = new QAction(WorkspaceIcons::icon(Glyph::Search), tr("搜索"), this);
    searchAction->setShortcuts({QKeySequence(QKeySequence::Find), QKeySequence(QStringLiteral("Ctrl+K"))});
    connect(searchAction, &QAction::triggered, this, [this] {
        m_searchRow->show();
        m_search->setFocus(Qt::ShortcutFocusReason);
        m_search->selectAll();
    });

    menuBar()->setNativeMenuBar(true);
    auto *appMenu = menuBar()->addMenu(tr("FlpyLink"));
    appMenu->addAction(aboutAction);
    appMenu->addAction(settingsAction);
    appMenu->addAction(m_mcpAction);
    appMenu->addSeparator();
    appMenu->addAction(quitAction);

    auto *fileMenu = menuBar()->addMenu(tr("文件(&F)"));
    fileMenu->addAction(newAction);
    fileMenu->addAction(restoreAction);
    fileMenu->addSeparator();
    fileMenu->addAction(folderAction);

    auto *connectionMenu = menuBar()->addMenu(tr("连接(&C)"));
    connectionMenu->addAction(m_connectAction);
    connectionMenu->addAction(m_sftpAction);
    connectionMenu->addAction(m_editAction);
    m_pinAction = new QAction(WorkspaceIcons::icon(Glyph::Star), tr("收藏"), this);
    m_pinAction->setObjectName(QStringLiteral("pinProfileAction"));
    m_pinAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+P")));
    connect(m_pinAction, &QAction::triggered, this, [this] {
        const auto *selected = selectedProfile();
        if (!selected) return;
        const QString path = selected->filePath;
        m_proxy->togglePin(path);
        updateFavoriteCount();
        selectProfilePath(path, false);
        m_list->viewport()->update();
    });
    addAction(m_pinAction);
    connectionMenu->addAction(m_pinAction);
    connectionMenu->addAction(m_duplicateAction);
    connectionMenu->addSeparator();
    connectionMenu->addAction(m_deleteAction);

    auto *sessionsAction = new QAction(WorkspaceIcons::icon(Glyph::Rows), tr("活动会话…"), this);
    sessionsAction->setToolTip(tr("查看活动会话、接管 SSH 输入或撤销文件授权 (Ctrl+Shift+M)"));
    sessionsAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+M")));
    connect(sessionsAction, &QAction::triggered, this, &MainWindow::showSessionManager);
#ifndef REMMINA_HAVE_QTERMWIDGET
    sessionsAction->setEnabled(false);
#endif
    auto *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    viewMenu->addAction(sessionsAction);
    viewMenu->addAction(searchAction);
    viewMenu->addAction(refreshAction);
    viewMenu->addSeparator();
    auto *recent = viewMenu->addAction(tr("最近修改优先"));
    recent->setObjectName(QStringLiteral("recentProfilesAction"));
    recent->setCheckable(true);
    recent->setChecked(m_proxy->recentFirst());
    connect(recent, &QAction::toggled, m_proxy, &ProfileFilterModel::setRecentFirst);
    auto *compact = viewMenu->addAction(tr("紧凑列表"));
    compact->setObjectName(QStringLiteral("compactProfilesAction"));
    compact->setCheckable(true);
    compact->setChecked(QSettings().value(QStringLiteral("frontend/compactCards"), false).toBool());
    connect(compact, &QAction::toggled, this, [this](bool enabled) {
        static_cast<ConnectionCardDelegate *>(m_list->itemDelegate())->setCompact(enabled);
        m_list->doItemsLayout();
        m_list->viewport()->update();
    });
    m_viewOptions = new QToolButton(this);
    m_viewOptions->setObjectName(QStringLiteral("connectionViewOptions"));
    m_viewOptions->setAccessibleName(tr("排序与列表外观"));
    m_viewOptions->setToolTip(m_viewOptions->accessibleName());
    m_viewOptions->setIcon(WorkspaceIcons::icon(Glyph::Sort));
    m_viewOptions->setIconSize(QSize(19, 19));
    m_viewOptions->setAutoRaise(true);
    m_viewOptions->setFocusPolicy(Qt::StrongFocus);
    m_viewOptions->setPopupMode(QToolButton::InstantPopup);
    auto *options = new QMenu(m_viewOptions);
    options->addAction(recent);
    options->addAction(compact);
    m_viewOptions->setMenu(options);

    auto *helpMenu = menuBar()->addMenu(tr("帮助(&H)"));
    helpMenu->addAction(aboutAction);

    // The local menu is compact by default. Keep the desktop's native menus
    // and register actions on the window too, so no shortcut depends on a bar.
    addActions({newAction, restoreAction, folderAction, m_connectAction, m_sftpAction,
                m_editAction, m_duplicateAction, m_deleteAction, sessionsAction,
                refreshAction, searchAction, settingsAction, aboutAction, quitAction});
    auto *refresh = new QToolButton(this);
    refresh->setDefaultAction(refreshAction);
    refresh->setAccessibleName(refreshAction->text());
    refresh->setToolButtonStyle(refresh->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
    refresh->setAutoRaise(true);
    refresh->setFocusPolicy(Qt::StrongFocus);
    refresh->setIconSize(QSize(18, 18));
    heading->addWidget(refresh);
    auto *create = new NewConnectionButton(this);
    create->setObjectName(QStringLiteral("newConnectionButton"));
    create->setDefaultAction(newAction);
    create->setAccessibleName(newAction->text());
    create->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    create->setFocusPolicy(Qt::StrongFocus);
    heading->addWidget(create);

    auto *menuButton = new QToolButton(this);
    menuButton->setObjectName(QStringLiteral("applicationMenuButton"));
    menuButton->setIcon(WorkspaceIcons::icon(Glyph::Menu));
    menuButton->setText(tr("菜单"));
    menuButton->setAccessibleName(tr("主菜单"));
    menuButton->setToolTip(tr("主菜单 (F10)"));
    menuButton->setToolButtonStyle(menuButton->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
    menuButton->setIconSize(QSize(20, 20));
    menuButton->setFocusPolicy(Qt::StrongFocus);
    menuButton->setAutoRaise(true);
    menuButton->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(menuButton);
    menu->addAction(refreshAction);
    menu->addAction(searchAction);
    menu->addAction(sessionsAction);
    menu->addAction(m_mcpAction);
    menu->addSeparator();
    for (auto *section : {fileMenu, connectionMenu, viewMenu, helpMenu})
        menu->addMenu(section);
    menu->addSeparator();
    menu->addAction(settingsAction);
    menu->addAction(quitAction);
    menuButton->setMenu(menu);
    menuButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    heading->addWidget(menuButton);

    const auto popup = [menuButton](QMenu *target) {
        target->popup(menuButton->mapToGlobal(QPoint(0, menuButton->height())));
        target->setActiveAction(target->actions().constFirst());
    };
    auto *openMenu = new QShortcut(QKeySequence(Qt::Key_F10), this);
    connect(openMenu, &QShortcut::activated, this, [popup, menu] { popup(menu); });
    if (!menuBar()->isNativeMenuBar()) {
        auto *showBar = viewMenu->addAction(tr("显示菜单栏"));
        showBar->setShortcut(QKeySequence(QStringLiteral("Ctrl+M")));
        showBar->setCheckable(true);
        showBar->setChecked(QSettings().value(QStringLiteral("frontend/showMenuBar"), false).toBool());
        addAction(showBar);
        menuBar()->setVisible(showBar->isChecked());
        connect(showBar, &QAction::toggled, this, [this](bool visible) {
            menuBar()->setVisible(visible);
            QSettings().setValue(QStringLiteral("frontend/showMenuBar"), visible);
        });
        for (auto *section : {fileMenu, connectionMenu, viewMenu, helpMenu}) {
            auto *key = new QShortcut(QKeySequence::mnemonic(section->title()), this);
            key->setEnabled(!showBar->isChecked());
            connect(showBar, &QAction::toggled, key, [key](bool visible) { key->setEnabled(!visible); });
            connect(key, &QShortcut::activated, this, [section, popup] { popup(section); });
        }
    }

    auto *divider = new QFrame(this);
    divider->setFixedHeight(1);
    divider->setStyleSheet(QStringLiteral("background: palette(midlight);"));
    navigation->addWidget(divider);
    const auto shortcut = [this](QAction *action, const QString &name) {
        auto *button = new QToolButton(this);
        button->setObjectName(name);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(true);
        button->setMinimumHeight(qMax(32, fontMetrics().height() + 10));
        button->setIconSize(QSize(17, 17));
        button->setFocusPolicy(Qt::StrongFocus);
        button->setStyleSheet(QStringLiteral(
            "QToolButton { border: 1px solid transparent; padding: 3px 6px; border-radius: 6px; }"
            "QToolButton:hover { background: palette(base); }"
            "QToolButton:focus, QToolButton:pressed { border-color: palette(highlight); }"));
        return button;
    };
    if (sessionsAction->isEnabled())
        navigation->addWidget(shortcut(sessionsAction, QStringLiteral("activityButton")), 0, Qt::AlignLeft);
    auto *footer = new QHBoxLayout;
    auto *mcp = shortcut(m_mcpAction, QStringLiteral("mcpSettingsButton"));
    mcp->setAccessibleName(tr("AI / MCP 设置"));
    footer->addWidget(mcp);
    footer->addStretch();
    auto *settings = shortcut(settingsAction, QStringLiteral("preferencesButton"));
    settings->setToolButtonStyle(Qt::ToolButtonIconOnly);
    settings->setAccessibleName(settingsAction->text());
    footer->addWidget(settings);
    navigation->addLayout(footer);

    m_toolbar = new ConnectionActions(this);
    m_toolbar->setWindowTitle(tr("选中连接的操作"));
    m_toolbar->setAccessibleName(m_toolbar->windowTitle());
    m_toolbar->setObjectName(QStringLiteral("mainToolbar"));
    m_toolbar->setMovable(false);
    m_toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_toolbar->setIconSize(QSize(17, 17));
    m_toolbar->setStyleSheet(QStringLiteral(
        "QToolBar { border: none; spacing: 4px; padding: 5px 8px; }"
        "QToolButton { border: 1px solid transparent; border-radius: 6px; padding: 5px 7px; }"
        "QToolButton#connectProfileButton:enabled:!pressed { background: palette(base); border-color: palette(highlight); }"
        "QToolButton:hover, QToolButton:focus { background: palette(base); border-color: palette(highlight); }"
        "QToolButton:pressed { background: palette(highlight); color: palette(highlighted-text); }"));
    m_toolbar->addAction(m_connectAction);
    m_toolbar->widgetForAction(m_connectAction)->setObjectName(QStringLiteral("connectProfileButton"));
    m_toolbar->addAction(m_sftpAction);
    m_toolbar->addAction(m_pinAction);
    m_toolbar->addAction(m_editAction);

    // Keep diagnostics under Help, rather than a permanent status strip.
    auto *menuStatus = helpMenu->addAction(QString());
    menuStatus->setEnabled(false);
    const auto setMenuStatus = [menuStatus](bool active) {
        menuStatus->setText(active ? tr("KDE 全局菜单：已连接") : tr("KDE 全局菜单：未启用"));
    };
    const QString registrar = QStringLiteral("com.canonical.AppMenu.Registrar");
    const auto bus = QDBusConnection::sessionBus();
    auto *watcher = new QDBusServiceWatcher(registrar, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, menuStatus,
            [setMenuStatus](const QString &, const QString &, const QString &owner) {
                setMenuStatus(!owner.isEmpty());
            });
    auto *iface = bus.interface();
    setMenuStatus(iface && iface->isServiceRegistered(registrar).value());
}
void MainWindow::setupUi()
{
    setWindowTitle(tr("FlpyLink"));
    setWindowIcon(qApp->windowIcon());
    resize(1080, 720);

    m_model = new ProfileModel(this);
    m_proxy = new ProfileFilterModel(this);
    m_proxy->setSourceModel(m_model);
    m_proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_proxy->setFilterKeyColumn(-1);
    m_proxy->setSortCaseSensitivity(Qt::CaseInsensitive);

    auto *splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    auto *groupsPane = new QWidget(splitter);
    groupsPane->setMaximumWidth(260);
    auto *groupsLayout = new QVBoxLayout(groupsPane);
    groupsLayout->setContentsMargins(14, 18, 14, 14);
    groupsLayout->setSpacing(5);

    auto *brand = new QHBoxLayout;
    brand->setContentsMargins(6, 0, 0, 0);
    if (!windowIcon().isNull()) {
        auto *mark = new QLabel(groupsPane);
        mark->setPixmap(windowIcon().pixmap(QSize(32, 32), devicePixelRatioF()));
        brand->addWidget(mark);
    }
    auto *brandTitle = new QLabel(tr("FlpyLink"), groupsPane);
    QFont brandFont = brandTitle->font();
    brandFont.setBold(true);
    // The wordmark is decorative. Bound its width, not the user's list font.
    brandFont.setPointSizeF(qBound(12.0, brandFont.pointSizeF() * 1.33, 13.0));
    brandTitle->setFont(brandFont);
    brandTitle->setObjectName(QStringLiteral("flpyLinkWordmark"));
    brand->addWidget(brandTitle);
    brand->addStretch();
    groupsLayout->addLayout(brand);
    groupsLayout->addSpacing(8);

    const auto addFilters = [groupsPane, groupsLayout](const QString &heading,
                                                       const QString &name, bool tags) {
        auto *label = new QLabel(heading, groupsPane);
        label->setIndent(10);
        QFont font = label->font();
        font.setBold(true);
        label->setFont(font);
        groupsLayout->addWidget(label);
        auto *list = new QListWidget(groupsPane);
        // Breeze fills the scrollbar container using the list's Base role,
        // even when the viewport and scrollbar itself are transparent.
        list->setStyleSheet(QStringLiteral("QListWidget { background: palette(window); border: 0px; }"));
        WorkspaceChrome::scrollBar(list->verticalScrollBar());
        // Share the rail equally when crowded, but give a shorter section's
        // spare space to its neighbour before introducing a scrollbar.
        list->setUniformItemSizes(true); // FilterDelegate uses a single font-based row height.
        list->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
        list->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Maximum);
        list->setAccessibleName(name);
        list->setFrameShape(QFrame::NoFrame);
        list->viewport()->setAutoFillBackground(false);
        list->setItemDelegate(new FilterDelegate(list, tags));
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setMouseTracking(true);
        groupsLayout->addWidget(list, 1);
        return list;
    };
    m_groups = addFilters(tr("分组"), tr("连接分组"), false);
    groupsLayout->addSpacing(4);
    m_tags = addFilters(tr("标签"), tr("连接标签"), true);
    groupsLayout->addStretch(0); // Keep Settings at the bottom once both lists fit.

    auto *contentPane = new QWidget(splitter);
    contentPane->setAutoFillBackground(true);
    contentPane->setBackgroundRole(QPalette::Base);
    contentPane->setForegroundRole(QPalette::Text);
    auto *contentLayout = new QVBoxLayout(contentPane);
    contentLayout->setContentsMargins(20, 17, 20, 12);
    contentLayout->setSpacing(12);

    auto *contentHeader = new QHBoxLayout;
    contentHeader->setSpacing(8);
    auto *contentTitle = new QLabel(tr("连接"), contentPane);
    QFont headingFont = contentTitle->font();
    headingFont.setBold(true);
    headingFont.setPointSizeF(qMax(14.0, headingFont.pointSizeF() * 1.58));
    contentTitle->setFont(headingFont);
    contentTitle->setObjectName(QStringLiteral("connectionHeading"));
    contentTitle->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_connectionCount = new CountBadge(contentPane);
    m_connectionCount->setAccessibleName(tr("连接数量"));
    m_connectionCount->setContentsMargins(8, 3, 8, 3);
    m_connectionCount->setAlignment(Qt::AlignCenter);
    m_connectionCount->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    contentHeader->addWidget(contentTitle);
    contentHeader->addWidget(m_connectionCount);
    contentHeader->addStretch();
    setupActions(contentHeader, groupsLayout);
    // Reserve room for the wordmark and the two footer shortcuts at large text sizes.
    groupsPane->setMinimumWidth(qBound(152, groupsLayout->minimumSize().width(), groupsPane->maximumWidth()));
    contentLayout->addLayout(contentHeader);

    m_searchRow = new QWidget(contentPane);
    auto *searchLayout = new QHBoxLayout(m_searchRow);
    searchLayout->setContentsMargins(0, 0, 0, 0);
    searchLayout->setSpacing(8);
    m_search = new QLineEdit(m_searchRow);
    m_search->setAccessibleName(tr("搜索连接"));
    m_search->setClearButtonEnabled(true);
    m_search->setTextMargins(6, 0, 6, 0);
    m_search->setObjectName(QStringLiteral("connectionSearch"));
    m_search->setToolTip(tr("Ctrl+K 搜索，空格组合关键词，方向键选择结果，Esc 清空搜索"));
    m_search->addAction(WorkspaceIcons::icon(Glyph::Search), QLineEdit::LeadingPosition);
    m_search->setPlaceholderText(tr("搜索名称、服务器、分组或标签…    Ctrl+K"));
    searchLayout->addWidget(m_search, 1);
    m_protocol = new DialogChrome::Combo(m_searchRow);
    m_protocol->setObjectName(QStringLiteral("connectionProtocol"));
    m_protocol->setAccessibleName(tr("按协议筛选连接"));
    m_protocol->setToolTip(tr("精确匹配协议，可与搜索、分组和标签组合使用"));
    m_protocol->setFixedWidth(fontMetrics().horizontalAdvance(tr("全部协议")) + 44);
    searchLayout->addWidget(m_protocol);
    searchLayout->addWidget(m_viewOptions);
    DialogChrome::fields(m_searchRow);
    const int fieldHeight = qMax(38, m_search->fontMetrics().height() + 16);
    m_search->setMinimumHeight(fieldHeight);
    m_protocol->setMinimumHeight(fieldHeight);
    m_viewOptions->setMinimumHeight(fieldHeight);
    contentLayout->addWidget(m_searchRow);

    m_list = new QListView(contentPane);
    WorkspaceChrome::scrollBar(m_list->verticalScrollBar());
    m_list->setAccessibleName(tr("连接列表"));
    m_list->setMinimumWidth(236);
    m_list->setModel(m_proxy);
    m_list->setModelColumn(ProfileModel::NameColumn);
    m_list->setItemDelegate(new ConnectionCardDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setSpacing(0);
    m_list->setMouseTracking(true);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->addAction(m_connectAction);
    m_list->addAction(m_sftpAction);
    m_list->addAction(m_pinAction);
    m_list->addAction(m_editAction);
    m_list->addAction(m_duplicateAction);
    m_list->addAction(m_deleteAction);
    m_connectionStack = new QStackedWidget(contentPane);
    m_connectionStack->addWidget(m_list);
    auto *emptyPane = new QWidget(m_connectionStack);
    emptyPane->setObjectName(QStringLiteral("connectionEmptyPane"));
    auto *emptyLayout = new QVBoxLayout(emptyPane);
    emptyLayout->addStretch();
    m_emptyHeading = new QLabel(emptyPane);
    m_emptyHeading->setFont(headingFont);
    m_emptyHeading->setAlignment(Qt::AlignCenter);
    m_emptyHeading->setWordWrap(true);
    emptyLayout->addWidget(m_emptyHeading);
    m_emptyConnections = new QLabel(emptyPane);
    m_emptyConnections->setObjectName(QStringLiteral("connectionEmptyMessage"));
    m_emptyConnections->setAlignment(Qt::AlignCenter);
    m_emptyConnections->setWordWrap(true);
    emptyLayout->addWidget(m_emptyConnections);
    emptyLayout->addSpacing(10);
    m_emptyConnectionAction = new QPushButton(emptyPane);
    m_emptyConnectionAction->setObjectName(QStringLiteral("connectionEmptyAction"));
    DialogChrome::button(m_emptyConnectionAction);
    emptyLayout->addWidget(m_emptyConnectionAction, 0, Qt::AlignHCenter);
    emptyLayout->addStretch();
    m_connectionStack->addWidget(emptyPane);
    contentLayout->addWidget(m_connectionStack, 1);
    contentLayout->addWidget(m_toolbar);
    connect(m_emptyConnectionAction, &QPushButton::clicked, this, [this] {
        if (m_model->rowCount() == 0) {
            createProfile();
            return;
        }
        clearFilters();
        if (m_search->isVisible())
            m_search->setFocus();
        else
            m_list->setFocus();
    });
    auto *dismissSearch = new QShortcut(QKeySequence(Qt::Key_Escape), m_search);
    dismissSearch->setContext(Qt::WidgetShortcut);
    connect(dismissSearch, &QShortcut::activated, this, [this] {
        m_search->clear();
        if (m_searchHiddenByDefault) {
            m_protocol->setCurrentIndex(0);
            m_searchRow->hide();
        }
        if (m_list->isVisible())
            m_list->setFocus(Qt::ShortcutFocusReason);
        else
            m_emptyConnectionAction->setFocus(Qt::ShortcutFocusReason);
    });
    const auto focusResult = [this](bool last) {
        const int rows = m_proxy->rowCount();
        if (!rows) return;
        m_list->setCurrentIndex(m_proxy->index(last ? rows - 1 : 0, ProfileModel::NameColumn));
        m_list->setFocus(Qt::ShortcutFocusReason);
    };
    for (auto key : {Qt::Key_Down, Qt::Key_Up}) {
        auto *jump = new QShortcut(QKeySequence(key), m_search);
        jump->setContext(Qt::WidgetShortcut);
        connect(jump, &QShortcut::activated, this, [focusResult, key] { focusResult(key == Qt::Key_Up); });
    }
    connect(m_search, &QLineEdit::returnPressed, this, [focusResult] { focusResult(false); });
    splitter->addWidget(groupsPane);
    splitter->addWidget(contentPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({218, width() - 218});
    setCentralWidget(splitter);

    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &query) {
        m_proxy->setQuery(query);
        updateStatus();
    });
    connect(m_groups, &QListWidget::currentItemChanged, this, &MainWindow::applyFilters);
    connect(m_tags, &QListWidget::currentItemChanged, this, &MainWindow::applyFilters);
    connect(m_protocol, &QComboBox::currentIndexChanged, this, &MainWindow::applyFilters);
    connect(m_list, &QListView::doubleClicked, this, [this](const QModelIndex &) {
        if (m_defaultActionMode == 1)
            editSelected();
        else
            connectSelected();
    });
    connect(m_list->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this] { updateStatus(); });
    connect(m_proxy, &QAbstractItemModel::rowsInserted, this, [this] { updateStatus(); });
    connect(m_proxy, &QAbstractItemModel::rowsRemoved, this, [this] { updateStatus(); });

    m_proxy->sort(ProfileModel::NameColumn, Qt::AscendingOrder);
}

void MainWindow::applyFilters()
{
    const auto *group = m_groups->currentItem();
    const auto *tag = m_tags->currentItem();
    m_proxy->setFilters(group ? group->data(Qt::UserRole).toString() : QString(),
                        group && group->data(ProfileFilterModel::PinnedRole).toBool(),
                        tag ? tag->data(Qt::UserRole).toString() : QString(),
                        m_protocol->currentData().toString());
    updateStatus();
}

void MainWindow::clearFilters()
{
    m_search->clear();
    m_protocol->setCurrentIndex(0);
    m_groups->setCurrentRow(0);
    m_tags->setCurrentRow(0);
}

void MainWindow::reloadProfiles()
{
    const auto *selected = selectedProfile();
    const QString path = selected ? selected->filePath : QString();
    m_model->reload();
    updateGroups();
    applyFilters();
    if (!path.isEmpty()) selectProfilePath(path, false);
}

static void setFilterCount(QListWidgetItem *item, int count)
{
    item->setData(ProfileFilterModel::CountRole, count);
    item->setData(Qt::AccessibleDescriptionRole, MainWindow::tr("共 %1 个连接").arg(count));
}

void MainWindow::updateFavoriteCount()
{
    int count = 0;
    for (int i = 0; i < m_model->rowCount(); ++i)
        if (m_proxy->isPinned(m_model->profileAt(i)->filePath)) ++count;
    setFilterCount(m_groups->item(1), count);
}

void MainWindow::updateGroups()
{
    // Populate all three controls before filtering so a refresh doesn't
    // momentarily select another connection or discard the current scope.
    const QSignalBlocker groups(m_groups), tags(m_tags), protocol(m_protocol);
    const bool savedOnly = m_proxy->pinsOnly();
    const QString oldGroup = m_groups->currentItem()
        ? m_groups->currentItem()->data(Qt::UserRole).toString() : QString();
    const QString oldLabel = m_tags->currentItem()
        ? m_tags->currentItem()->data(Qt::UserRole).toString() : QString();
    const QString oldProtocol = m_protocol->currentData().toString();

    m_protocol->clear();
    m_protocol->addItem(tr("全部协议"), QString());
    for (const auto &name : m_model->protocols()) m_protocol->addItem(name, name);
    m_protocol->setCurrentIndex(qMax(0, m_protocol->findData(oldProtocol)));
    m_protocol->setEnabled(m_protocol->count() > 1);

    m_groups->clear();
    auto *allItem = new QListWidgetItem(WorkspaceIcons::icon(Glyph::Grid), tr("全部连接"));
    allItem->setData(Qt::UserRole, QString());
    setFilterCount(allItem, m_model->rowCount());
    m_groups->addItem(allItem);
    auto *pinned = new QListWidgetItem(WorkspaceIcons::icon(Glyph::Star), tr("我的收藏"));
    pinned->setData(ProfileFilterModel::PinnedRole, true);
    m_groups->addItem(pinned);
    updateFavoriteCount();
    m_groups->setCurrentRow(savedOnly ? 1 : 0);

    for (const QString &group : m_model->groups()) {
        auto *item = new QListWidgetItem(WorkspaceIcons::icon(Glyph::Folder), group);
        item->setData(Qt::UserRole, group);
        item->setToolTip(Qt::convertFromPlainText(group));
        setFilterCount(item, m_model->groupCount(group));
        m_groups->addItem(item);
        if (group == oldGroup) m_groups->setCurrentItem(item);
    }

    m_tags->clear();
    auto *allTags = new QListWidgetItem(WorkspaceIcons::icon(Glyph::Tag), tr("全部标签"));
    allTags->setData(Qt::UserRole, QString());
    setFilterCount(allTags, m_model->rowCount());
    m_tags->addItem(allTags);
    m_tags->setCurrentRow(0);
    for (const QString &label : m_model->labels()) {
        auto *item = new QListWidgetItem(WorkspaceIcons::icon(Glyph::Tag), label);
        item->setData(Qt::UserRole, label);
        item->setToolTip(Qt::convertFromPlainText(label));
        setFilterCount(item, m_model->labelCount(label));
        m_tags->addItem(item);
        if (label.compare(oldLabel, Qt::CaseInsensitive) == 0) m_tags->setCurrentItem(item);
    }
}
void MainWindow::applyPreferences()
{
    PreferencesDocument preferences;
    if (!preferences.load())
        return;

    m_searchHiddenByDefault = preferences.booleanValue(QStringLiteral("hide_searchbar"), false);
    if (m_searchHiddenByDefault) {
        m_search->clear();
        m_protocol->setCurrentIndex(0);
    }
    m_searchRow->setVisible(!m_searchHiddenByDefault);
    m_toolbarEnabled = !preferences.booleanValue(QStringLiteral("hide_toolbar"), false);
    m_toolbar->setVisible(m_toolbarEnabled && m_proxy->rowCount() > 0);

    m_defaultActionMode = preferences.integerValue(QStringLiteral("default_action"), 0);

    const bool autoTheme = preferences.booleanValue(
        QStringLiteral("dark_theme_auto"), !preferences.contains(QStringLiteral("dark_theme")));
    if (auto *hints = QGuiApplication::styleHints()) {
        if (autoTheme)
            hints->unsetColorScheme();
        else
            hints->setColorScheme(preferences.booleanValue(QStringLiteral("dark_theme"), false)
                                      ? Qt::ColorScheme::Dark
                                      : Qt::ColorScheme::Light);
    }

    QSettings frontendSettings;
    m_mcpAction->setToolTip(frontendSettings.value(QStringLiteral("ai/globalAccess"), false).toBool()
        ? tr("AI / MCP 设置 · FTP/SFTP 已启用全局文件授权")
        : tr("AI / MCP 设置 · FTP/SFTP 文件访问按标签页授权"));
    updateTray(frontendSettings.value(QStringLiteral("frontend/showTray"), true).toBool());
}

void MainWindow::updateTray(bool enabled)
{
    if (!enabled || !QSystemTrayIcon::isSystemTrayAvailable()) {
        if (m_tray)
            m_tray->hide();
        qApp->setQuitOnLastWindowClosed(true);
        return;
    }

    if (!m_tray) {
        m_tray = new QSystemTrayIcon(windowIcon(), this);
        m_tray->setToolTip(tr("FlpyLink"));
        auto *menu = new QMenu(this);
        menu->addAction(QIcon::fromTheme(QStringLiteral("window")), tr("显示主窗口"), this, [this] {
            showNormal();
            raise();
            activateWindow();
        });
        menu->addAction(QIcon::fromTheme(QStringLiteral("view-list-details")), tr("活动会话…"),
                        this, &MainWindow::showSessionManager);
        menu->addAction(QIcon::fromTheme(QStringLiteral("document-new")), tr("新建连接"),
                        this, &MainWindow::createProfile);
        menu->addAction(QIcon::fromTheme(QStringLiteral("settings-configure")), tr("设置…"),
                        this, &MainWindow::showPreferences);
        menu->addSeparator();
        menu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), tr("退出 FlpyLink"),
                        qApp, &QApplication::quit);
        m_tray->setContextMenu(menu);
        connect(m_tray, &QSystemTrayIcon::activated, this,
                [this](QSystemTrayIcon::ActivationReason reason) {
            if (reason != QSystemTrayIcon::Trigger && reason != QSystemTrayIcon::DoubleClick)
                return;
            if (isVisible() && isActiveWindow())
                hide();
            else {
                showNormal();
                raise();
                activateWindow();
            }
        });
    }
    qApp->setQuitOnLastWindowClosed(false);
    m_tray->show();
}

void MainWindow::showPreferences()
{
    openPreferences(false);
}

void MainWindow::openPreferences(bool mcpPage)
{
    PreferencesDialog dialog(this);
    if (mcpPage) dialog.showMcpPage();
#if defined(REMMINA_HAVE_KIO) && defined(REMMINA_HAVE_QTERMWIDGET)
    connect(&dialog, &PreferencesDialog::globalAiAccessChanged, &SessionWindow::applyGlobalAiAccess);
#endif
    if (dialog.exec() == QDialog::Accepted)
        applyPreferences();
}

void MainWindow::updateStatus()
{
    const RemminaProfile *profile = selectedProfile();
    const bool hasSelection = profile != nullptr;
    m_connectAction->setEnabled(hasSelection);
    const bool sftpCapable = profile &&
        (profile->protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0 ||
         profile->protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0 ||
         profile->protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0);
    m_sftpAction->setEnabled(sftpCapable);
    if (m_sftpAction) {
        const bool ftp = profile && profile->protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0;
        m_sftpAction->setText(ftp ? tr("FTP 文件") : tr("SFTP 文件"));
    }
    m_pinAction->setEnabled(hasSelection);
    m_pinAction->setText(profile && m_proxy->isPinned(profile->filePath) ? tr("取消收藏") : tr("收藏"));
    m_editAction->setEnabled(hasSelection);
    m_duplicateAction->setEnabled(hasSelection);
    m_deleteAction->setEnabled(hasSelection);
    const bool noProfiles = m_model->rowCount() == 0;
    const bool noMatches = m_proxy->rowCount() == 0;
    m_toolbar->setVisible(m_toolbarEnabled && !noMatches);
    m_toolbar->setAccessibleDescription(profile ? profile->name : tr("选择一个连接"));
    m_toolbar->update();
    m_emptyHeading->setText(noProfiles ? tr("添加第一个连接") : tr("没有匹配的连接"));
    m_emptyConnections->setText(noProfiles
        ? tr("保存后，就可以从这里打开终端、传输文件或连接远程桌面。")
        : m_proxy->pinsOnly() && m_search->text().isEmpty() && m_tags->currentRow() <= 0 && m_protocol->currentIndex() <= 0
            ? tr("从全部连接中选择一项，点击收藏。收藏的连接会排在前面。")
            : tr("换个关键词，或清除协议、分组和标签筛选。"));
    m_emptyConnectionAction->setText(noProfiles ? tr("新建连接…") : tr("清除筛选"));
    m_connectionStack->setCurrentIndex(noMatches ? 1 : 0);
    m_connectionCount->setText(m_proxy->rowCount() == m_model->rowCount()
        ? QString::number(m_proxy->rowCount())
        : tr("%1 / %2").arg(m_proxy->rowCount()).arg(m_model->rowCount()));
}

void MainWindow::selectProfilePath(const QString &path, bool reveal)
{
    if (path.isEmpty())
        return;
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QModelIndex source = m_model->index(row, ProfileModel::NameColumn);
        if (source.data(Qt::UserRole).toString() != path)
            continue;
        QModelIndex proxy = m_proxy->mapFromSource(source);
        if (!proxy.isValid() && reveal) {
            clearFilters();
            proxy = m_proxy->mapFromSource(source);
        }
        if (proxy.isValid()) {
            m_list->setCurrentIndex(proxy);
            m_list->selectionModel()->select(
                proxy, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            m_list->scrollTo(proxy, reveal ? QAbstractItemView::PositionAtCenter : QAbstractItemView::EnsureVisible);
        }
        break;
    }
    updateStatus();
}

const RemminaProfile *MainWindow::selectedProfile() const
{
    if (!m_list || !m_model || !m_proxy)
        return nullptr;

    QItemSelectionModel *selection = m_list->selectionModel();
    if (!selection)
        return nullptr;

    QModelIndex proxyIndex = m_list->currentIndex();
    if (!proxyIndex.isValid() || !selection->isSelected(proxyIndex)) {
        const QModelIndexList selected = selection->selectedIndexes();
        if (selected.isEmpty())
            return nullptr;
        proxyIndex = selected.constFirst();
    }

    const QModelIndex sourceIndex = m_proxy->mapToSource(proxyIndex);
    if (!sourceIndex.isValid())
        return nullptr;
    return m_model->profileAt(sourceIndex.row());
}
void MainWindow::launchBackend(const QStringList &arguments) const
{
    QString program = m_backend;
    if (!program.contains(QDir::separator()))
        program = QStandardPaths::findExecutable(program);

    if (program.isEmpty() || !QFileInfo(program).isExecutable()) {
        QMessageBox::warning(const_cast<MainWindow *>(this), tr("找不到 Remmina 后端"),
                             tr("无法找到可执行的 Remmina 后端。\n\n当前设置：%1").arg(m_backend));
        return;
    }
    if (QFileInfo(program).canonicalFilePath() == QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath()) {
        QMessageBox::warning(const_cast<MainWindow *>(this), tr("后端配置错误"),
                             tr("Remmina 后端不能指向 FlpyLink 自身。"));
        return;
    }

    QStringList backendArgs = arguments;
    if (trayActive() && !backendArgs.contains(QStringLiteral("--no-tray-icon")))
        backendArgs.prepend(QStringLiteral("--no-tray-icon"));
    if (!QProcess::startDetached(program, backendArgs)) {
        QMessageBox::warning(const_cast<MainWindow *>(this), tr("无法启动上游 Remmina 后端"),
                             tr("无法启动后端：%1").arg(program));
    }
}

void MainWindow::connectSelected()
{
    const auto *profile = selectedProfile();
    if (!profile)
        return;

    const bool passwordAuth = profile->sshAuth == 0 || profile->sshAuth == 5 ||
        profile->protocol.compare(QStringLiteral("RDP"), Qt::CaseInsensitive) == 0 ||
        profile->protocol.compare(QStringLiteral("VNC"), Qt::CaseInsensitive) == 0;
    if (passwordAuth) {
        ProfileDocument credentialDocument;
        if (credentialDocument.load(profile->filePath) &&
            credentialDocument.secretMarkerStored(QStringLiteral("password"))) {
            const CredentialStoreStatus status = credentialStoreStatus();
            if (!status.helperAvailable || !status.usable) {
                QMessageBox warning(QMessageBox::Warning, tr("凭据存储不可访问"),
                    tr("这个连接标记为已保存密码，但当前凭据存储无法直接访问。\n\n%1")
                        .arg(credentialStoreStatusText(status)),
                    QMessageBox::NoButton, this);
                auto *settingsButton = warning.addButton(tr("打开凭据设置"), QMessageBox::ActionRole);
                auto *continueButton = warning.addButton(tr("仍然连接 / 尝试解锁"), QMessageBox::AcceptRole);
                auto *cancelButton = warning.addButton(QMessageBox::Cancel);
                warning.exec();
                if (warning.clickedButton() == settingsButton) {
                    showPreferences();
                    return;
                }
                if (warning.clickedButton() == cancelButton || warning.clickedButton() != continueButton)
                    return;
            }
        }
    }
#if defined(REMMINA_HAVE_KIO) && defined(REMMINA_HAVE_QTERMWIDGET)
    if (profile->protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0 ||
        profile->protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0) {
        openSftp();
        return;
    }
#endif
#ifdef REMMINA_HAVE_QTERMWIDGET
    if (profile->protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0 &&
        !profile->sshTunnelEnabled) {
        SessionWindow::openSshSession(*profile);
        return;
    }
#endif
#ifdef REMMINA_HAVE_VNC
    if (profile->protocol.compare(QStringLiteral("VNC"), Qt::CaseInsensitive) == 0) {
        SessionWindow::openVncSession(*profile);
        return;
    }
#endif
#ifdef REMMINA_HAVE_RDP
    if (profile->protocol.compare(QStringLiteral("RDP"), Qt::CaseInsensitive) == 0) {
        SessionWindow::openRdpSession(*profile);
        return;
    }
#endif
    launchBackend({QStringLiteral("-c"), profile->filePath});
}

void MainWindow::openSftpProfilePath(const QString &path)
{
    selectProfilePath(path);
    const auto *profile = selectedProfile();
    if (!profile || profile->filePath != path) {
        QMessageBox::warning(this, tr("找不到连接"),
                             tr("没有在当前 Remmina 配置目录中找到：%1").arg(path));
        return;
    }
    openSftp();
}

void MainWindow::openSftp()
{
    const auto *profile = selectedProfile();
    if (!profile)
        return;
    if (profile->protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) != 0 &&
        profile->sshTunnelEnabled) {
        QMessageBox::information(this, tr("暂不支持此 SFTP 配置"),
            tr("这个连接启用了 Remmina SSH 隧道。当前 Qt/KIO SFTP 浏览器只支持直接 SFTP，"
               "因此不会绕过隧道直接连接。普通 Remmina 连接仍可正常使用。"));
        return;
    }
#if defined(REMMINA_HAVE_KIO) && defined(REMMINA_HAVE_QTERMWIDGET)
    SessionWindow::openSftpSession(*profile);
#else
    QMessageBox::information(this, tr("SFTP 未启用"),
                             tr("当前构建没有启用 Qt 标签页 SFTP 支持。"));
#endif
}

void MainWindow::editSelected()
{
    const auto *profile = selectedProfile();
    if (!profile)
        return;
    const QString path = profile->filePath;
    ProfileEditor editor(path, m_model->groups(), this);
    if (editor.exec() == QDialog::Accepted) {
        reloadProfiles();
        selectProfilePath(editor.savedPath());
    }
}

void MainWindow::duplicateSelected()
{
    const auto *profile = selectedProfile();
    if (!profile)
        return;

    ProfileDocument document;
    QString error;
    if (!document.load(profile->filePath, &error)) {
        QMessageBox::critical(this, tr("复制失败"), error);
        return;
    }
    const QString copyName = profile->name + tr(" 副本");
    document.setValue(QStringLiteral("name"), copyName);
    const QString target = ProfileDocument::uniqueProfilePath(copyName, profile->protocol);
    if (!document.saveAs(target, &error)) {
        QMessageBox::critical(this, tr("复制失败"), error);
        return;
    }

    const QString helper = askpassHelperPath();
    if (QFileInfo::exists(helper)) {
        QProcess secretCopy;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), profile->filePath);
        secretCopy.setProcessEnvironment(env);
        secretCopy.start(helper, {QStringLiteral("--copy-profile-secrets"), target});
        if (!secretCopy.waitForStarted(3000) || !secretCopy.waitForFinished(10000)
            || secretCopy.exitCode() != 0) {
            QFile::remove(target);
            QMessageBox::critical(
                this, tr("复制失败"),
                tr("连接配置已复制，但保存的密码无法复制到新连接，因此已撤销复制。"));
            return;
        }
    } else {
        QFile::remove(target);
        QMessageBox::critical(this, tr("复制失败"),
                              tr("找不到凭据存储 helper，无法安全复制保存的密码。"));
        return;
    }

    reloadProfiles();
    selectProfilePath(target);
}

void MainWindow::deleteSelected()
{
    const auto *profile = selectedProfile();
    if (!profile)
        return;
    const QString source = profile->filePath;
    const QString name = profile->name;
    const auto answer = QMessageBox::question(
        this, tr("移到回收目录"),
        tr("确定要移除“%1”吗？\n\n配置不会永久删除，而会移动到 Remmina 的 .trash 目录。" ).arg(name),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes)
        return;

    QDir trash(ProfileDocument::defaultProfileDirectory() + QStringLiteral("/.trash"));
    if (!QDir().mkpath(trash.path())) {
        QMessageBox::critical(this, tr("删除失败"), tr("无法创建回收目录：%1").arg(trash.path()));
        return;
    }
    const QFileInfo info(source);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString target = trash.filePath(info.completeBaseName() + '-' + stamp + QStringLiteral(".remmina"));
    if (!QFile::rename(source, target)) {
        QMessageBox::critical(this, tr("删除失败"), tr("无法把配置移动到：%1").arg(target));
        return;
    }
    reloadProfiles();
}

void MainWindow::restoreDeletedProfile()
{
    const QString trashPath = ProfileDocument::defaultProfileDirectory() + QStringLiteral("/.trash");
    QDir trash(trashPath);
    if (!trash.exists() || trash.entryList({QStringLiteral("*.remmina")}, QDir::Files).isEmpty()) {
        QMessageBox::information(this, tr("没有可恢复的连接"), tr("回收目录中没有连接配置。"));
        return;
    }

    const QString source = QFileDialog::getOpenFileName(
        this, tr("恢复已移除连接"), trashPath, tr("Remmina 配置 (*.remmina)"));
    if (source.isEmpty())
        return;

    ProfileDocument document;
    QString error;
    if (!document.load(source, &error)) {
        QMessageBox::critical(this, tr("恢复失败"), error);
        return;
    }
    const QString target = ProfileDocument::uniqueProfilePath(
        document.value(QStringLiteral("name")), document.value(QStringLiteral("protocol")));
    if (!QFile::rename(source, target)) {
        QMessageBox::critical(this, tr("恢复失败"), tr("无法恢复到：%1").arg(target));
        return;
    }
    reloadProfiles();
    selectProfilePath(target);
}

void MainWindow::createProfile()
{
    ProfileEditor editor(QString(), m_model->groups(), this);
    if (editor.exec() == QDialog::Accepted) {
        reloadProfiles();
        selectProfilePath(editor.savedPath());
    }
}
void MainWindow::openProfileFolder()
{
    const QString dir = QDir::homePath() + QStringLiteral("/.local/share/remmina");
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, tr("关于 FlpyLink"),
        tr("FlpyLink\n\n"
           "为用户和 AI 设计的 Qt 远程工作台。原生远程标签页与本机 MCP 客户端共用会话列表；"
           "AI 正在操作时，标签上会显示 [AI]。\n\n"
           "兼容既有 Remmina 配置与系统凭据。FlpyLink 不是上游 Remmina 的官方发行版。"));
}
void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_tray && m_tray->isVisible()) {
        hide();
        event->ignore();
        return;
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::showMainWindow()
{
    show();
    if (isMinimized())
        showNormal();
    raise();
    activateWindow();
}

void MainWindow::connectProfilePath(const QString &input)
{
    QString target = input.trimmed();
    const QUrl url(target);
    if (url.isValid() && !url.scheme().isEmpty()) {
        if (url.isLocalFile()) {
            target = url.toLocalFile();
        } else {
            static const QSet<QString> allowedSchemes = {
                QStringLiteral("rdp"), QStringLiteral("vnc"), QStringLiteral("ssh"),
                QStringLiteral("sftp"), QStringLiteral("ftp"), QStringLiteral("spice"),
                QStringLiteral("http"), QStringLiteral("https"),
                QStringLiteral("remmina")
            };
            if (!allowedSchemes.contains(url.scheme().toLower())) {
                QMessageBox::warning(this, tr("不支持的连接地址"),
                                     tr("不支持的 URI 协议：%1").arg(url.scheme()));
                return;
            }
            launchBackend({QStringLiteral("-c"), target});
            return;
        }
    }

    const QFileInfo info(target);
    if (!info.exists() || !info.isFile()) {
        QMessageBox::warning(this, tr("找不到连接配置"),
                             tr("连接配置不存在：%1").arg(target));
        showMainWindow();
        return;
    }

    const QString path = info.absoluteFilePath();
    selectProfilePath(path);
    const auto *profile = selectedProfile();
    if (profile && QFileInfo(profile->filePath).absoluteFilePath() == path) {
        connectSelected();
        return;
    }
    launchBackend({QStringLiteral("-c"), path});
}

QStringList MainWindow::agentTabList()
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentTabs();
#else
    return {};
#endif
}

QString MainWindow::agentFileTabOperation(const QString &id, const QString &operation, const QString &argumentsJson)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentFileTabOperation(id, operation, argumentsJson);
#else
    Q_UNUSED(id)
    Q_UNUSED(operation)
    Q_UNUSED(argumentsJson)
    return QStringLiteral("{\"ok\":false,\"error\":\"Native remote tabs unavailable\"}");
#endif
}

QStringList MainWindow::agentSessionList()
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentSshSessions();
#else
    return {};
#endif
}

QString MainWindow::agentSessionView(const QString &sessionId)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentSshVisibleText(sessionId);
#else
    Q_UNUSED(sessionId)
    return {};
#endif
}

bool MainWindow::agentSessionSend(const QString &sessionId, const QString &text)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentSshSendText(sessionId, text);
#else
    Q_UNUSED(sessionId)
    Q_UNUSED(text)
    return false;
#endif
}

bool MainWindow::agentSessionKey(const QString &sessionId, const QString &key)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentSshSendKey(sessionId, key);
#else
    Q_UNUSED(sessionId)
    Q_UNUSED(key)
    return false;
#endif
}

namespace {
QString sessionResult(const QJsonObject &obj)
{
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

QJsonObject sessionError(const QString &code, const QString &message)
{
    return {{QStringLiteral("ok"), false}, {QStringLiteral("reason_code"), code},
            {QStringLiteral("error"), message}};
}

#ifdef REMMINA_HAVE_QTERMWIDGET
QJsonObject showAgentTab(const QString &id, const QString &protocol, bool reused = false, bool agentOrigin = true)
{
    if (id.isEmpty() || !SessionWindow::attachTab(id)) {
        if (!id.isEmpty() && !reused) SessionWindow::closeTabById(id);
        return sessionError(QStringLiteral("session_open_failed"),
                            QStringLiteral("Could not display the session. Check tab_list before retrying."));
    }
    QJsonObject data{{QStringLiteral("ok"), true}, {QStringLiteral("tab_id"), id},
                     {QStringLiteral("protocol"), protocol}, {QStringLiteral("managed"), true},
                     {QStringLiteral("source"), agentOrigin ? QStringLiteral("mcp") : QStringLiteral("gui")},
                     {QStringLiteral("visibility"), QStringLiteral("visible")}, {QStringLiteral("reused"), reused},
                     {QStringLiteral("state"), reused ? QStringLiteral("existing") : QStringLiteral("starting")}};
    if (protocol == QStringLiteral("SSH")) {
        data.insert(QStringLiteral("session_id"), id);
        data.insert(QStringLiteral("input_owner"), agentOrigin ? QStringLiteral("mcp") : QStringLiteral("shared"));
    }
    return data;
}

enum class ConnectionMode { BackgroundSsh, Desktop, UserConfirmed };

QJsonObject startAgentConnection(const RemminaProfile &profile, ConnectionMode mode)
{
    const bool foreground = mode != ConnectionMode::BackgroundSsh;
    // ssh_pty_start always runs an SSH shell, even with an SFTP profile.
    const auto protocol = foreground ? profile.protocol.toUpper() : QStringLiteral("SSH");
    static const QSet<QString> supported{
        QStringLiteral("SSH"),
#ifdef REMMINA_HAVE_KIO
        QStringLiteral("FTP"), QStringLiteral("SFTP"),
#endif
#ifdef REMMINA_HAVE_RDP
        QStringLiteral("RDP"),
#endif
#ifdef REMMINA_HAVE_VNC
        QStringLiteral("VNC"),
#endif
    };
    if (!supported.contains(protocol) || (!foreground && !profileSupportsSsh(profile)))
        return sessionError(QStringLiteral("unsupported_protocol"),
                            QStringLiteral("This build cannot open that profile with the requested tool."));
    if (profile.sshTunnelEnabled)
        return sessionError(QStringLiteral("unsupported_tunnel"),
                            QStringLiteral("This profile requires a Remmina SSH tunnel. Refusing a direct connection."));
    if (protocol == QStringLiteral("RDP")) {
        ProfileDocument document;
        if (!document.load(profile.filePath) || !document.value(QStringLiteral("gateway_server")).trimmed().isEmpty())
            return sessionError(QStringLiteral("unsupported_gateway"),
                                QStringLiteral("Cannot confirm a direct RDP route. RD Gateway is unsupported."));
    }
    const QUrl endpoint(QStringLiteral("tcp://") + profile.server.trimmed(), QUrl::StrictMode);
    if (!endpoint.isValid() || endpoint.host().isEmpty() || endpoint.host().startsWith(QLatin1Char('-')) ||
        endpoint.port(22) < 1 || !endpoint.userInfo().isEmpty() || !endpoint.path().isEmpty() ||
        endpoint.hasQuery() || endpoint.hasFragment() || !ProfileProxy{profile.proxy}.valid())
        return sessionError(QStringLiteral("invalid_endpoint"),
                            QStringLiteral("Check the saved server, port and proxy settings in FlpyLink."));

    if (protocol == QStringLiteral("SFTP") || protocol == QStringLiteral("FTP")) {
        bool agentOrigin = false;
        const auto existing = SessionWindow::existingFileTab(profile, &agentOrigin);
        if (!existing.isEmpty()) return showAgentTab(existing, protocol, true, agentOrigin);
    }
    if (SessionWindow::agentSessionCount() >= 8)
        return sessionError(QStringLiteral("session_limit"),
                            QStringLiteral("Maximum 8 managed MCP sessions. Close unused sessions first."));
    if (mode == ConnectionMode::UserConfirmed) {
        // Only a local click can start the ordinary interactive GUI flow.
        // No MCP argument can skip the credential checks below.
        return showAgentTab(SessionWindow::openRequestedTab(profile, true), protocol, false, false);
    }
    if (protocol == QStringLiteral("SFTP") && profile.sshAuth == 1 &&
        sftpPassphraseStorageKey(profile.sshPrivateKey).isEmpty())
        return sessionError(QStringLiteral("private_key_unavailable"),
                            QStringLiteral("Choose a readable SFTP private key in FlpyLink before connecting."));
    const bool needsPassword = !profileSupportsSsh(profile) || profile.sshAuth == 0 || profile.sshAuth == 5;
    if (needsPassword && !profileSecretStored(profile, QByteArrayLiteral("password")))
        return sessionError(QStringLiteral("credential_unavailable"),
                            QStringLiteral("Saved password unavailable. Configure it in FlpyLink first."));
    if (protocol != QStringLiteral("SSH"))
        return showAgentTab(SessionWindow::openRequestedTab(profile, false), protocol);

    QString error;
    QStringList args = sshArgumentsForProfile(profile, true, &error);
    if (!error.isEmpty()) return sessionError(QStringLiteral("invalid_endpoint"), error);
    QString ssh = qEnvironmentVariable("REMMINA_QT_SSH").trimmed();
    if (ssh.isEmpty()) ssh = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (ssh.isEmpty() || !QFileInfo(ssh).isExecutable())
        return sessionError(QStringLiteral("ssh_unavailable"), QStringLiteral("SSH executable not found"));
    auto env = sshEnvironmentForProfile(profile);
    env.insert(QStringLiteral("SSH_ASKPASS"), askpassHelperPath());
    env.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
    env.insert(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"), QStringLiteral("1"));
    env.remove(QStringLiteral("REMMINA_SECRET_KEY"));
    env.remove(QStringLiteral("REMMINA_QT_ASKPASS_SOCKET"));
    env.remove(QStringLiteral("REMMINA_QT_ASKPASS_TOKEN"));
    env.remove(QStringLiteral("REMMINA_QT_SFTP_PASSPHRASE_KEY"));
    const auto agentSocket = RemminaQtSshAgent::socketForSshChild(profile.sshAuth);
    env.remove(QStringLiteral("SSH_AUTH_SOCK"));
    if (!agentSocket.isEmpty()) env.insert(QStringLiteral("SSH_AUTH_SOCK"), QString::fromLocal8Bit(agentSocket));
    // Managed terminals share the same app-private agent as manually opened
    // tabs. Never add keys to the user's external agent.
    if (profile.sshAuth == 1 && !profile.sshPrivateKey.trimmed().isEmpty() && RemminaQtSshAgent::hasPrivateAgent())
        args = QStringList{"-o", "AddKeysToAgent=yes", "-o", "IdentitiesOnly=yes"} + args;
    // Keep hidden, managed terminals alive when the main window is closed.
    qApp->setQuitOnLastWindowClosed(false);
    const QString id = SessionWindow::openAgentSshSession(profile, args, env.toStringList(), ssh);
    if (foreground) return showAgentTab(id, protocol);
    return {{QStringLiteral("session_id"), id}, {QStringLiteral("state"), QStringLiteral("running")},
            {QStringLiteral("source"), QStringLiteral("mcp")}, {QStringLiteral("managed"), true},
            {QStringLiteral("hint"), QStringLiteral("Discover with session_list. Explicitly close when done.")}};
}
#endif
} // namespace

QString MainWindow::agentSessionOpen(const QString &selector)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    // Select only from the desktop's saved list. Arbitrary files can include
    // local ProxyCommands. Never echo a submitted selector in an error.
    const auto profiles = discoverRemminaProfiles();
    const auto key = selector.trimmed();
    const RemminaProfile *match = nullptr;
    for (const auto &candidate : profiles) {
        if (candidate.name != key && candidate.filePath != key) continue;
        if (match)
            return sessionResult(sessionError(QStringLiteral("ambiguous_profile"),
                                QStringLiteral("Multiple saved profiles match. Use the absolute path of a saved profile.")));
        match = &candidate;
    }
    if (!match)
        return sessionResult(sessionError(QStringLiteral("profile_not_found"),
                            QStringLiteral("Saved profile not found. Use an exact name from profile_list.")));
    if (m_connectionRequests) {
        const auto pending = m_connectionRequests->pendingFor(match->filePath);
        if (!pending.isEmpty()) return sessionResult(pending);
    }
    const auto result = startAgentConnection(*match, ConnectionMode::Desktop);
    const auto reason = result.value(QStringLiteral("reason_code")).toString();
    if (reason != QStringLiteral("credential_unavailable") && reason != QStringLiteral("private_key_unavailable"))
        return sessionResult(result);
    if (!m_connectionRequests) m_connectionRequests = new ConnectionRequests(this);
    return sessionResult(m_connectionRequests->request(*match, reason, [](const auto &current) {
        return startAgentConnection(current, ConnectionMode::UserConfirmed);
    }));
#else
    Q_UNUSED(selector)
    return sessionResult(sessionError(QStringLiteral("unsupported_protocol"), QStringLiteral("Native session support unavailable")));
#endif
}

QString MainWindow::agentSessionOpenStatus(const QString &requestId)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    if (m_connectionRequests) return sessionResult(m_connectionRequests->status(requestId));
#else
    Q_UNUSED(requestId)
#endif
    return sessionResult(sessionError(QStringLiteral("request_not_found"), QStringLiteral("Unknown connection request.")));
}

QString MainWindow::agentSessionStart(const QString &selector)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    RemminaProfile profile;
    QString error;
    if (!findRemminaProfile(selector, &profile, &error))
        return sessionResult(sessionError(QStringLiteral("profile_not_found"), error));
    return sessionResult(startAgentConnection(profile, ConnectionMode::BackgroundSsh));
#else
    Q_UNUSED(selector)
    return sessionResult(sessionError(QStringLiteral("ssh_unavailable"), QStringLiteral("Native SSH terminal support unavailable")));
#endif
}

QString MainWindow::agentSessionRead(const QString &id, qlonglong offset)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentSshRead(id, offset);
#else
    Q_UNUSED(id)
    return QStringLiteral("{\"error\":\"Native SSH unavailable\"}");
#endif
}
bool MainWindow::agentSessionClose(const QString &id)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentSshClose(id);
#else
    Q_UNUSED(id)
    return false;
#endif
}
bool MainWindow::agentSessionAttach(const QString &id)
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    return SessionWindow::agentSshAttach(id);
#else
    Q_UNUSED(id)
    return false;
#endif
}

QString MainWindow::agentTaskStart(const QString &kind, const QString &profile)
{
    if (m_agentTasks.size() >= 128) return {};
    QString id = QStringLiteral("task-") + QUuid::createUuid().toString(QUuid::Id128).left(16);
    auto clean = [](QString value) {
        return value.replace(QLatin1Char('\t'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' ')).left(256);
    };
    m_agentTasks.insert(id, id + QLatin1Char('\t') + clean(profile) + QLatin1Char('\t') + clean(kind));
    QTimer::singleShot(135000, this, [this, id] { m_agentTasks.remove(id); });
    return id;
}
void MainWindow::agentTaskFinish(const QString &id) { m_agentTasks.remove(id); }
QStringList MainWindow::agentTaskList() { return m_agentTasks.values(); }

void MainWindow::showSessionManager()
{
#ifdef REMMINA_HAVE_QTERMWIDGET
    using Action = SessionActivityDialog::Action;
    QString activate;
    SessionActivityDialog dialog(this);
    const auto refresh = [this, &dialog] { dialog.updateSnapshot(agentTabList(), agentTaskList()); };
    connect(&dialog, &SessionActivityDialog::actionRequested, &dialog,
            [&dialog, &activate, refresh](Action action, const QString &id) {
        bool ok = false;
        switch (action) {
        case Action::Open:
            activate = id;
            return dialog.accept();
        case Action::Take: ok = SessionWindow::agentSshControl(id, QStringLiteral("user")); break;
        case Action::Give: ok = SessionWindow::agentSshControl(id, QStringLiteral("mcp")); break;
        case Action::Share: ok = SessionWindow::agentSshControl(id, QStringLiteral("shared")); break;
        case Action::Revoke: ok = SessionWindow::revokeTabFileAccess(id); break;
        case Action::Close:
            if (QMessageBox::question(&dialog, tr("关闭远程标签页"),
                    tr("断开此标签？正在运行的任务可能中断。"), QMessageBox::Yes | QMessageBox::Cancel,
                    QMessageBox::Cancel) != QMessageBox::Yes) return;
            ok = SessionWindow::closeTabById(id);
            break;
        }
        refresh();
        if (!ok) dialog.showNotice(action == Action::Close
            ? tr("未断开。请确认标签仍存在，并先处理打开的文件编辑器。")
            : tr("标签或权限已变化，请重新选择。"));
        else if (action == Action::Revoke) dialog.showNotice(tr("已撤销此标签的 AI 文件访问权限。"));
    });
    QTimer timer;
    connect(&timer, &QTimer::timeout, &dialog, refresh);
    timer.start(800);
    refresh();
    // Drop application modality before raising an existing background window.
    if (dialog.exec() == QDialog::Accepted && !activate.isEmpty() && !SessionWindow::attachTab(activate))
        QMessageBox::information(this, tr("活动会话"), tr("此标签已关闭。"));
#endif
}
