#include "mainwindow.h"
#include "profilemodel.h"
#include "profileeditor.h"
#include "profileconnection.h"
#include "protocolhelpers.h"
#include "profiledocument.h"
#include "preferencesdialog.h"
#include "preferencesdocument.h"
#if defined(REMMINA_HAVE_QTERMWIDGET) || defined(REMMINA_HAVE_VNC) || defined(REMMINA_HAVE_RDP)
#include "sessionwindow.h"
#endif

#include <QAction>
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
#include <QStackedWidget>
#include <QSortFilterProxyModel>
#include <QSettings>
#include <QSize>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QSystemTrayIcon>
#include <QListView>
#include <QPainter>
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

class ProfileFilterModel final : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setGroup(const QString &group)
    {
        if (m_group == group)
            return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        m_group = group;
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        m_group = group;
        invalidateFilter();
#endif
    }

    void setLabel(const QString &label)
    {
        if (m_label == label)
            return;
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
        beginFilterChange();
        m_label = label;
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
        m_label = label;
        invalidateFilter();
#endif
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        const auto *model = qobject_cast<const ProfileModel *>(sourceModel());
        const RemminaProfile *profile = model ? model->profileAt(sourceRow) : nullptr;
        if (!profile)
            return false;
        if (!m_group.isEmpty() && profile->group != m_group)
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
        return QSortFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
    }

private:
    QString m_group;
    QString m_label;
};

class ConnectionCardDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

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
        const int rows = metrics.headingHeight + 4 + metrics.detailHeight
            + (labels.trimmed().isEmpty() ? 0 : 4 + metrics.tagHeight);
        return QSize(option.rect.width(), 6 + 2 * 11 + rows);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option,
               const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool focused = option.state & QStyle::State_HasFocus;
        const QRect card = option.rect.adjusted(5, 3, -5, -3);
        const QColor base = option.palette.base().color();
        const QColor highlight = option.palette.highlight().color();
        const auto tinted = [](const QColor &under, const QColor &over, qreal weight) {
            return QColor::fromRgbF(under.redF() + (over.redF() - under.redF()) * weight,
                                    under.greenF() + (over.greenF() - under.greenF()) * weight,
                                    under.blueF() + (over.blueF() - under.blueF()) * weight);
        };
        const QColor background = tinted(base, highlight, selected ? 0.13 : hovered ? 0.055 : 0.0);
        const QColor lineColor = selected || focused ? highlight
            : tinted(base, option.palette.text().color(), hovered ? 0.28 : 0.13);
        painter->setPen(QPen(lineColor, selected || focused ? 1.5 : 1.0));
        painter->setBrush(background);
        painter->drawRoundedRect(card, 11, 11);

        if (selected) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(highlight);
            painter->drawRoundedRect(QRect(card.left() + 1, card.center().y() - 13, 3, 26), 1.5, 1.5);
        }
        if (focused) {
            painter->setBrush(Qt::NoBrush);
            painter->setPen(QPen(highlight, 1, Qt::DotLine));
            painter->drawRoundedRect(card.adjusted(5, 4, -5, -4), 8, 8);
        }

        // In a narrow split view, keep the name and endpoint, not the decorative tile.
        const bool showIcon = card.width() >= 90 + 16 * option.fontMetrics.horizontalAdvance(QLatin1Char('M'));
        if (showIcon) {
            const QRect iconTile(card.left() + 13, card.center().y() - 22, 44, 44);
            painter->setPen(Qt::NoPen);
            painter->setBrush(tinted(base, highlight, selected ? 0.23 : 0.10));
            painter->drawRoundedRect(iconTile, 10, 10);
            QIcon icon = qvariant_cast<QIcon>(index.data(Qt::DecorationRole));
            if (icon.isNull()) icon = QApplication::style()->standardIcon(QStyle::SP_ComputerIcon);
            icon.paint(painter, iconTile.adjusted(10, 10, -10, -10));
        }

        const QString name = index.data(Qt::DisplayRole).toString();
        const QString group = index.sibling(index.row(), ProfileModel::GroupColumn).data().toString();
        const QString labels = index.sibling(index.row(), ProfileModel::LabelsColumn).data().toString();
        const QString server = index.sibling(index.row(), ProfileModel::ServerColumn).data().toString();
        const QString protocol = index.sibling(index.row(), ProfileModel::ProtocolColumn).data().toString();
        const QString lastUsed = index.sibling(index.row(), ProfileModel::LastUsedColumn).data().toString();

        const Metrics metrics(option.font);
        const int textLeft = card.left() + (showIcon ? 69 : 14);
        const int right = card.right() - 14;
        const int bodyWidth = right - textLeft;
        const int protocolWidth = option.fontMetrics.horizontalAdvance(protocol);
        const bool compactSftp = protocol == ProfileModel::tr("SFTP-Only")
            && protocolWidth + 12 > bodyWidth * 2 / 5;
        const QString badgeText = compactSftp ? QStringLiteral("SFTP") : protocol;
        const int badgeWidth = qMin(bodyWidth / 2,
                                    qMax(54, option.fontMetrics.horizontalAdvance(badgeText) + 20));
        const QRect titleRect(textLeft, card.top() + 11, bodyWidth - badgeWidth - 10,
                              metrics.headingHeight);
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
        if (!lastUsed.isEmpty())
            detail += QStringLiteral("  ·  ") + lastUsed;
        const QFontMetrics detailMetrics(metrics.detail);
        const QRect detailRect(textLeft, titleRect.bottom() + 5, bodyWidth, metrics.detailHeight);
        painter->drawText(detailRect, Qt::AlignVCenter | Qt::AlignLeft,
                          detailMetrics.elidedText(detail, Qt::ElideRight, detailRect.width()));

        if (!labels.trimmed().isEmpty()) {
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
                const QRect tagRect(x, detailRect.bottom() + 5, width, metrics.tagHeight);
                const QColor tagBackground = tinted(base, highlight, selected ? 0.17 : 0.075);
                painter->setPen(Qt::NoPen);
                painter->setBrush(tagBackground);
                painter->drawRoundedRect(tagRect, 9, 9);
                painter->setPen(option.palette.text().color());
                painter->drawText(tagRect, Qt::AlignCenter, visibleTag);
                x += width + 6;
            }
        }

        const QRect badge(right - badgeWidth, titleRect.top(), badgeWidth, metrics.headingHeight);
        QColor badgeColor = option.palette.alternateBase().color();
        if (selected)
            badgeColor = tinted(base, highlight, 0.25);
        painter->setPen(Qt::NoPen);
        painter->setBrush(badgeColor);
        painter->drawRoundedRect(badge, 12, 12);
        painter->setPen(option.palette.text().color());
        painter->setFont(option.font);
        painter->drawText(badge, Qt::AlignCenter,
                          option.fontMetrics.elidedText(badgeText, Qt::ElideRight, badgeWidth - 12));
        painter->restore();
    }
};

MainWindow::MainWindow(QString backend, QWidget *parent)
    : QMainWindow(parent), m_backend(std::move(backend))
{
    setupActions();
    setupUi();
    applyPreferences();
    reloadProfiles();
}

bool MainWindow::trayActive() const
{
    return m_tray && m_tray->isVisible();
}
void MainWindow::setupActions()
{
    auto *newAction = new QAction(QIcon::fromTheme("document-new"), tr("新建连接"), this);
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, &MainWindow::createProfile);

    m_connectAction = new QAction(QIcon::fromTheme("network-connect"), tr("连接"), this);
    m_connectAction->setShortcut(Qt::Key_Return);
    connect(m_connectAction, &QAction::triggered, this, &MainWindow::connectSelected);

    m_sftpAction = new QAction(QIcon::fromTheme("folder-remote"), tr("SFTP 文件"), this);
    m_sftpAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    connect(m_sftpAction, &QAction::triggered, this, &MainWindow::openSftp);

    m_editAction = new QAction(QIcon::fromTheme("document-edit"), tr("编辑"), this);
    connect(m_editAction, &QAction::triggered, this, &MainWindow::editSelected);

    m_duplicateAction = new QAction(QIcon::fromTheme("edit-copy"), tr("复制连接"), this);
    m_duplicateAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    connect(m_duplicateAction, &QAction::triggered, this, &MainWindow::duplicateSelected);

    m_deleteAction = new QAction(QIcon::fromTheme("edit-delete"), tr("移到回收目录"), this);
    m_deleteAction->setShortcut(QKeySequence::Delete);
    connect(m_deleteAction, &QAction::triggered, this, &MainWindow::deleteSelected);

    auto *refreshAction = new QAction(QIcon::fromTheme("view-refresh"), tr("刷新"), this);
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

    auto *settingsAction = new QAction(QIcon::fromTheme("settings-configure"), tr("设置…"), this);
    settingsAction->setShortcut(QKeySequence::Preferences);
    settingsAction->setMenuRole(QAction::PreferencesRole);
    connect(settingsAction, &QAction::triggered, this, &MainWindow::showPreferences);

    auto *searchAction = new QAction(QIcon::fromTheme("edit-find"), tr("搜索"), this);
    searchAction->setShortcut(QKeySequence::Find);
    connect(searchAction, &QAction::triggered, this, [this] {
        m_search->show();
        m_search->setFocus(Qt::ShortcutFocusReason);
        m_search->selectAll();
    });

    menuBar()->setNativeMenuBar(true);
    auto *appMenu = menuBar()->addMenu(tr("FlpyLink"));
    appMenu->addAction(aboutAction);
    appMenu->addAction(settingsAction);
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
    connectionMenu->addAction(m_duplicateAction);
    connectionMenu->addSeparator();
    connectionMenu->addAction(m_deleteAction);

    auto *sessionsAction = new QAction(QIcon::fromTheme("view-list-details"), tr("活动会话…"), this);
    sessionsAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+M")));
    connect(sessionsAction, &QAction::triggered, this, &MainWindow::showSessionManager);
#ifndef REMMINA_HAVE_QTERMWIDGET
    sessionsAction->setEnabled(false);
#endif
    auto *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    viewMenu->addAction(sessionsAction);
    viewMenu->addAction(searchAction);
    viewMenu->addAction(refreshAction);

    auto *helpMenu = menuBar()->addMenu(tr("帮助(&H)"));
    helpMenu->addAction(aboutAction);

    m_toolbar = addToolBar(tr("主要操作"));
    m_toolbar->setObjectName(QStringLiteral("mainToolbar"));
    m_toolbar->setMovable(false);
    m_toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_toolbar->setIconSize(QSize(18, 18));
    m_toolbar->addAction(newAction);
    m_toolbar->addAction(m_connectAction);
    m_toolbar->addAction(m_sftpAction);
    m_toolbar->addAction(m_editAction);
    m_toolbar->addSeparator();
    m_toolbar->addAction(refreshAction);
    m_toolbar->addAction(sessionsAction);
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
    groupsPane->setMinimumWidth(170);
    groupsPane->setMaximumWidth(260);
    auto *groupsLayout = new QVBoxLayout(groupsPane);
    groupsLayout->setContentsMargins(10, 10, 10, 10);
    groupsLayout->addWidget(new QLabel(tr("分组"), groupsPane));
    m_groups = new QListWidget(groupsPane);
    m_groups->setAccessibleName(tr("连接分组"));
    m_groups->setFrameShape(QFrame::NoFrame);
    m_groups->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_groups->setTextElideMode(Qt::ElideRight);
    groupsLayout->addWidget(m_groups, 1);
    groupsLayout->addWidget(new QLabel(tr("标签"), groupsPane));
    m_tags = new QListWidget(groupsPane);
    m_tags->setAccessibleName(tr("连接标签"));
    m_tags->setFrameShape(QFrame::NoFrame);
    m_tags->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tags->setTextElideMode(Qt::ElideRight);
    groupsLayout->addWidget(m_tags, 1);

    auto *contentPane = new QWidget(splitter);
    contentPane->setMinimumWidth(276);
    auto *contentLayout = new QVBoxLayout(contentPane);
    contentLayout->setContentsMargins(12, 10, 12, 12);
    contentLayout->setSpacing(10);

    auto *contentHeader = new QHBoxLayout;
    auto *contentTitle = new QLabel(tr("连接"), contentPane);
    QFont headingFont = contentTitle->font();
    headingFont.setBold(true);
    headingFont.setPointSizeF(qMax(12.0, headingFont.pointSizeF() * 1.42));
    contentTitle->setFont(headingFont);
    m_connectionCount = new QLabel(contentPane);
    m_connectionCount->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    contentHeader->addWidget(contentTitle);
    contentHeader->addStretch();
    contentHeader->addWidget(m_connectionCount);
    contentLayout->addLayout(contentHeader);

    m_search = new QLineEdit(contentPane);
    m_search->setAccessibleName(tr("搜索连接"));
    m_search->setClearButtonEnabled(true);
    m_search->setPlaceholderText(tr("搜索名称、服务器、协议、分组或标签…"));
    contentLayout->addWidget(m_search);

    m_list = new QListView(contentPane);
    m_list->setAccessibleName(tr("连接列表"));
    m_list->setModel(m_proxy);
    m_list->setModelColumn(ProfileModel::NameColumn);
    m_list->setItemDelegate(new ConnectionCardDelegate(m_list));
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_list->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_list->setSpacing(3);
    m_list->setMouseTracking(true);
    m_list->setResizeMode(QListView::Adjust);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->addAction(m_connectAction);
    m_list->addAction(m_sftpAction);
    m_list->addAction(m_editAction);
    m_list->addAction(m_duplicateAction);
    m_list->addAction(m_deleteAction);
    m_connectionStack = new QStackedWidget(contentPane);
    m_connectionStack->addWidget(m_list);
    auto *emptyPane = new QWidget(m_connectionStack);
    emptyPane->setObjectName(QStringLiteral("connectionEmptyPane"));
    auto *emptyLayout = new QVBoxLayout(emptyPane);
    emptyLayout->addStretch();
    m_emptyConnections = new QLabel(emptyPane);
    m_emptyConnections->setObjectName(QStringLiteral("connectionEmptyMessage"));
    m_emptyConnections->setAlignment(Qt::AlignCenter);
    m_emptyConnections->setWordWrap(true);
    emptyLayout->addWidget(m_emptyConnections);
    m_emptyConnectionAction = new QPushButton(emptyPane);
    m_emptyConnectionAction->setObjectName(QStringLiteral("connectionEmptyAction"));
    emptyLayout->addWidget(m_emptyConnectionAction, 0, Qt::AlignHCenter);
    emptyLayout->addStretch();
    m_connectionStack->addWidget(emptyPane);
    contentLayout->addWidget(m_connectionStack, 1);
    connect(m_emptyConnectionAction, &QPushButton::clicked, this, [this] {
        if (m_model->rowCount() == 0) {
            createProfile();
            return;
        }
        m_search->clear();
        m_groups->setCurrentRow(0);
        m_tags->setCurrentRow(0);
        if (m_search->isVisible())
            m_search->setFocus();
        else
            m_list->setFocus();
    });
    auto *dismissSearch = new QShortcut(QKeySequence(Qt::Key_Escape), m_search);
    dismissSearch->setContext(Qt::WidgetShortcut);
    connect(dismissSearch, &QShortcut::activated, this, [this] {
        m_search->clear();
        if (m_searchHiddenByDefault)
            m_search->hide();
        if (m_list->isVisible())
            m_list->setFocus(Qt::ShortcutFocusReason);
        else
            m_emptyConnectionAction->setFocus(Qt::ShortcutFocusReason);
    });
    splitter->addWidget(groupsPane);
    splitter->addWidget(contentPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    setCentralWidget(splitter);

    // Query once, then track the registrar instead of blocking every selection
    // and filter change on a session bus round trip.
    auto *menuStatus = new QLabel(this);
    statusBar()->addPermanentWidget(menuStatus);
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

    connect(m_search, &QLineEdit::textChanged, m_proxy, &QSortFilterProxyModel::setFilterFixedString);
    connect(m_groups, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        m_proxy->setGroup(item ? item->data(Qt::UserRole).toString() : QString());
        updateStatus();
    });
    connect(m_tags, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        m_proxy->setLabel(item ? item->data(Qt::UserRole).toString() : QString());
        updateStatus();
    });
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
void MainWindow::reloadProfiles()
{
    const QString oldGroup = m_groups && m_groups->currentItem()
        ? m_groups->currentItem()->data(Qt::UserRole).toString() : QString();
    const QString oldLabel = m_tags && m_tags->currentItem()
        ? m_tags->currentItem()->data(Qt::UserRole).toString() : QString();
    m_model->reload();
    updateGroups();
    for (int row = 0; row < m_groups->count(); ++row) {
        if (m_groups->item(row)->data(Qt::UserRole).toString() == oldGroup) {
            m_groups->setCurrentRow(row);
            break;
        }
    }
    for (int row = 0; row < m_tags->count(); ++row) {
        if (m_tags->item(row)->data(Qt::UserRole).toString() == oldLabel) {
            m_tags->setCurrentRow(row);
            break;
        }
    }
    updateStatus();
}

void MainWindow::updateGroups()
{
    m_groups->clear();
    auto *allItem = new QListWidgetItem(QIcon::fromTheme("view-list-details"), tr("全部连接"));
    allItem->setData(Qt::UserRole, QString());
    m_groups->addItem(allItem);

    for (const QString &group : m_model->groups()) {
        auto *item = new QListWidgetItem(QIcon::fromTheme("folder"), group);
        item->setData(Qt::UserRole, group);
        item->setToolTip(Qt::convertFromPlainText(group));
        m_groups->addItem(item);
    }
    m_groups->setCurrentRow(0);

    m_tags->clear();
    auto *allTags = new QListWidgetItem(QIcon::fromTheme("tag"), tr("全部标签"));
    allTags->setData(Qt::UserRole, QString());
    m_tags->addItem(allTags);
    for (const QString &label : m_model->labels()) {
        auto *item = new QListWidgetItem(QIcon::fromTheme("tag"), label);
        item->setData(Qt::UserRole, label);
        item->setToolTip(Qt::convertFromPlainText(label));
        m_tags->addItem(item);
    }
    m_tags->setCurrentRow(0);
}
void MainWindow::applyPreferences()
{
    PreferencesDocument preferences;
    if (!preferences.load())
        return;

    m_searchHiddenByDefault = preferences.booleanValue(QStringLiteral("hide_searchbar"), false);
    if (m_searchHiddenByDefault)
        m_search->clear();
    m_search->setVisible(!m_searchHiddenByDefault);
    if (m_toolbar)
        m_toolbar->setVisible(!preferences.booleanValue(QStringLiteral("hide_toolbar"), false));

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
    PreferencesDialog dialog(this);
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
    m_editAction->setEnabled(hasSelection);
    m_duplicateAction->setEnabled(hasSelection);
    m_deleteAction->setEnabled(hasSelection);
    const bool noProfiles = m_model->rowCount() == 0;
    const bool noMatches = m_proxy->rowCount() == 0;
    m_emptyConnections->setText(noProfiles
        ? tr("还没有保存的连接。新建连接后，它会显示在这里。")
        : tr("没有符合当前搜索或筛选条件的连接。"));
    m_emptyConnectionAction->setText(noProfiles ? tr("新建连接…") : tr("清除筛选"));
    m_connectionStack->setCurrentIndex(noMatches ? 1 : 0);
    const auto connectionCount = tr("%1 个连接").arg(m_proxy->rowCount());
    m_connectionCount->setText(m_proxy->rowCount() == m_model->rowCount()
        ? connectionCount : tr("%1 / %2 个连接").arg(m_proxy->rowCount()).arg(m_model->rowCount()));
}

void MainWindow::selectProfilePath(const QString &path)
{
    if (path.isEmpty())
        return;
    m_groups->setCurrentRow(0);
    if (m_tags) m_tags->setCurrentRow(0);
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QModelIndex source = m_model->index(row, ProfileModel::NameColumn);
        if (source.data(Qt::UserRole).toString() != path)
            continue;
        const QModelIndex proxy = m_proxy->mapFromSource(source);
        if (proxy.isValid()) {
            m_list->setCurrentIndex(proxy);
            m_list->selectionModel()->select(
                proxy, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
            m_list->scrollTo(proxy, QAbstractItemView::PositionAtCenter);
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

QString MainWindow::agentSessionStart(const QString &selector)
{
    auto result = [](const QJsonObject &obj) {
        return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    };
#ifdef REMMINA_HAVE_QTERMWIDGET
    int count = 0;
    for (const auto &line : SessionWindow::agentSshSessions())
        if (line.split(QLatin1Char('\t')).value(4) == QStringLiteral("mcp")) ++count;
    if (count >= 8) return result({{QStringLiteral("error"), QStringLiteral("maximum 8 managed MCP sessions; close unused sessions")}});
    RemminaProfile profile;
    QString error;
    if (!findRemminaProfile(selector.trimmed(), &profile, &error) || !profileSupportsSsh(profile))
        return result({{QStringLiteral("error"), error.isEmpty() ? QStringLiteral("Profile is not SSH/SFTP") : error}});
    if ((profile.sshAuth == 0 || profile.sshAuth == 5) &&
        (!QFileInfo::exists(askpassHelperPath()) || !profileSecretStored(profile, QByteArrayLiteral("password"))))
        return result({{QStringLiteral("error"), QStringLiteral("saved password unavailable; configure it in FlpyLink first")}});
    QStringList args = sshArgumentsForProfile(profile, true, &error);
    if (!error.isEmpty()) return result({{QStringLiteral("error"), error}});
    QString ssh = qEnvironmentVariable("REMMINA_QT_SSH").trimmed();
    if (ssh.isEmpty()) ssh = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (ssh.isEmpty() || !QFileInfo(ssh).isExecutable())
        return result({{QStringLiteral("error"), QStringLiteral("SSH executable not found")}});
    auto env = sshEnvironmentForProfile(profile);
    env.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
    env.insert(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"), QStringLiteral("1"));
    env.remove(QStringLiteral("REMMINA_SECRET_KEY"));
    env.remove(QStringLiteral("REMMINA_QT_ASKPASS_SOCKET"));
    env.remove(QStringLiteral("REMMINA_QT_ASKPASS_TOKEN"));
    const auto agentSocket = RemminaQtSshAgent::socketForSshChild(profile.sshAuth);
    env.remove(QStringLiteral("SSH_AUTH_SOCK"));
    if (!agentSocket.isEmpty()) env.insert(QStringLiteral("SSH_AUTH_SOCK"), QString::fromLocal8Bit(agentSocket));
    // Keep hidden, managed terminals alive when the main window is closed.
    qApp->setQuitOnLastWindowClosed(false);
    const QString id = SessionWindow::openAgentSshSession(profile, args, env.toStringList(), ssh);
    return result({{QStringLiteral("session_id"), id}, {QStringLiteral("state"), QStringLiteral("running")},
                   {QStringLiteral("source"), QStringLiteral("mcp")}, {QStringLiteral("managed"), true},
                   {QStringLiteral("hint"), QStringLiteral("Discover with session_list; visible in GUI Activity Sessions. Explicitly close when done.")}});
#else
    Q_UNUSED(selector)
    return result({{QStringLiteral("error"), QStringLiteral("Native SSH terminal support unavailable")}});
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
    QDialog dialog(this);
    dialog.setWindowTitle(tr("远程标签页 · FlpyLink"));
    dialog.resize(780, 430);
    auto *layout = new QVBoxLayout(&dialog);
    auto *description = new QLabel(tr("这里与 AI 看到的是同一份原生标签页列表。[AI] 表示工具正在操作或刚刚访问该标签。可在 SSH 标签接管输入，在文件标签的「文件」菜单管理 AI 权限。"), &dialog);
    description->setWordWrap(true);
    layout->addWidget(description);
    auto *tree = new QTreeWidget(&dialog);
    tree->setHeaderLabels({tr("标签页"), tr("协议"), tr("状态"), tr("AI 活动 / 权限")});
    tree->setRootIsDecorated(false);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(tree);
    auto *buttons = new QHBoxLayout;
    auto *attach = new QPushButton(tr("打开标签页"), &dialog);
    auto *take = new QPushButton(tr("接管输入"), &dialog);
    auto *give = new QPushButton(tr("交还 AI"), &dialog);
    auto *share = new QPushButton(tr("共享输入"), &dialog);
    auto *close = new QPushButton(tr("断开"), &dialog);
    for (auto *button : {attach, take, give, share, close}) buttons->addWidget(button);
    buttons->addStretch();
    layout->addLayout(buttons);
    auto selected = [tree] {
        auto *item = tree->currentItem();
        return item ? item->data(0, Qt::UserRole).toString() : QString();
    };
    auto updateButtons = [&] {
        const auto id = selected();
        const auto *item = tree->currentItem();
        const bool remoteTab = item && item->data(0, Qt::UserRole + 1).toBool();
        const bool ssh = remoteTab && item->text(1) == QStringLiteral("SSH");
        attach->setEnabled(remoteTab && !id.isEmpty());
        close->setEnabled(remoteTab && !id.isEmpty());
        for (auto *button : {take, give, share}) button->setEnabled(ssh);
    };
    QStringList lastTabs, lastTasks;
    auto refresh = [&] {
        const auto actualTabs = agentTabList();
        const auto tasks = agentTaskList();
        if (actualTabs == lastTabs && tasks == lastTasks) { updateButtons(); return; }
        lastTabs = actualTabs;
        lastTasks = tasks;
        const QString before = selected();
        tree->clear();
        for (const QString &line : actualTabs) {
            const auto row = QJsonDocument::fromJson(line.toUtf8()).object();
            const auto id = row.value(QStringLiteral("tab_id")).toString();
            if (id.isEmpty()) continue;
            const auto protocol = row.value(QStringLiteral("protocol")).toString();
            const QString state = row.contains(QStringLiteral("running")) && !row.value(QStringLiteral("running")).toBool()
                ? tr("已结束") : !row.value(QStringLiteral("visible")).toBool()
                ? tr("后台 · 未打开") : row.value(QStringLiteral("selected")).toBool()
                ? tr("已选中") : tr("已打开");
            const auto owner = row.value(QStringLiteral("input_owner")).toString();
            QString activity = row.value(QStringLiteral("agent_active")).toBool() ? tr("[AI] 活动中")
                : row.value(QStringLiteral("file_agent_local_allowed")).toBool() ? tr("AI 传输已授权")
                : row.value(QStringLiteral("file_agent_allowed")).toBool() ? tr("AI 远端访问已授权")
                : owner == QStringLiteral("user") ? tr("用户输入") : owner == QStringLiteral("mcp")
                ? tr("AI 输入") : owner == QStringLiteral("shared") ? tr("共享输入") : QStringLiteral("—");
            const auto title = row.value(QStringLiteral("title")).toString();
            auto *item = new QTreeWidgetItem(tree, {title, protocol, state, activity});
            item->setData(0, Qt::UserRole, id);
            item->setData(0, Qt::UserRole + 1, true);
            item->setToolTip(0, tr("窗口 %1 · 标签 %2")
                .arg(row.value(QStringLiteral("window_index")).toInt() + 1)
                .arg(row.value(QStringLiteral("tab_index")).toInt() + 1));
            if (id == before) tree->setCurrentItem(item);
        }
        for (const QString &line : tasks) {
            const auto f = line.split(QLatin1Char('\t'));
            auto *item = new QTreeWidgetItem(tree, {f.value(1) + QStringLiteral(" · ") + f.value(2), tr("独立任务"), tr("未占用标签"), tr("AI / MCP")});
            item->setData(0, Qt::UserRole, f.value(0));
            if (f.value(0) == before) tree->setCurrentItem(item);
        }
        updateButtons();
    };
    connect(tree, &QTreeWidget::itemSelectionChanged, &dialog, updateButtons);
    connect(attach, &QPushButton::clicked, &dialog, [&] {
        const auto id = selected();
        dialog.accept();
        SessionWindow::attachTab(id);
    });
    connect(tree, &QTreeWidget::itemDoubleClicked, &dialog, [&](QTreeWidgetItem *, int) {
        if (attach->isEnabled()) attach->click();
    });
    connect(take, &QPushButton::clicked, &dialog, [&] {
        SessionWindow::agentSshControl(selected(), QStringLiteral("user")); refresh();
    });
    connect(give, &QPushButton::clicked, &dialog, [&] {
        SessionWindow::agentSshControl(selected(), QStringLiteral("mcp")); refresh();
    });
    connect(share, &QPushButton::clicked, &dialog, [&] {
        SessionWindow::agentSshControl(selected(), QStringLiteral("shared")); refresh();
    });
    connect(close, &QPushButton::clicked, &dialog, [&] {
        const QString id = selected();
        if (QMessageBox::question(&dialog, tr("关闭远程标签页"), tr("关闭此标签？正在运行的任务可能中断。")) == QMessageBox::Yes)
            SessionWindow::closeTabById(id);
        refresh();
    });
    QTimer timer;
    connect(&timer, &QTimer::timeout, &dialog, refresh);
    timer.start(800);
    refresh();
    dialog.exec();
#endif
}
