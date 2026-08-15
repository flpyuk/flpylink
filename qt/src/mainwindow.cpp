#include "mainwindow.h"
#include "profilemodel.h"

#include <QAction>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QProcess>
#include <QSortFilterProxyModel>
#include <QSize>
#include <QSplitter>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTableView>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

class ProfileFilterModel final : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void setGroup(const QString &group)
    {
        if (m_group == group)
            return;
        beginFilterChange();
        m_group = group;
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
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
        return QSortFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
    }

private:
    QString m_group;
};

MainWindow::MainWindow(QString backend, QWidget *parent)
    : QMainWindow(parent), m_backend(std::move(backend))
{
    setupActions();
    setupUi();
    reloadProfiles();
}
void MainWindow::setupActions()
{
    auto *newAction = new QAction(QIcon::fromTheme("document-new"), tr("新建连接"), this);
    newAction->setShortcut(QKeySequence::New);
    connect(newAction, &QAction::triggered, this, &MainWindow::createProfile);

    m_connectAction = new QAction(QIcon::fromTheme("network-connect"), tr("连接"), this);
    m_connectAction->setShortcut(Qt::Key_Return);
    connect(m_connectAction, &QAction::triggered, this, &MainWindow::connectSelected);

    m_editAction = new QAction(QIcon::fromTheme("document-edit"), tr("编辑"), this);
    connect(m_editAction, &QAction::triggered, this, &MainWindow::editSelected);

    auto *refreshAction = new QAction(QIcon::fromTheme("view-refresh"), tr("刷新"), this);
    refreshAction->setShortcut(QKeySequence::Refresh);
    connect(refreshAction, &QAction::triggered, this, &MainWindow::reloadProfiles);

    auto *folderAction = new QAction(QIcon::fromTheme("folder-open"), tr("打开配置目录"), this);
    connect(folderAction, &QAction::triggered, this, &MainWindow::openProfileFolder);

    auto *quitAction = new QAction(QIcon::fromTheme("application-exit"), tr("退出 Remmina"), this);
    quitAction->setShortcut(QKeySequence::Quit);
    quitAction->setMenuRole(QAction::QuitRole);
    connect(quitAction, &QAction::triggered, qApp, &QApplication::quit);

    auto *aboutAction = new QAction(QIcon::fromTheme("help-about"), tr("关于 Remmina"), this);
    aboutAction->setMenuRole(QAction::AboutRole);
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);

    auto *settingsAction = new QAction(QIcon::fromTheme("settings-configure"), tr("设置…"), this);
    settingsAction->setShortcut(QKeySequence::Preferences);
    settingsAction->setMenuRole(QAction::PreferencesRole);
    connect(settingsAction, &QAction::triggered, this, [this] {
        launchBackend({QStringLiteral("-p"), QStringLiteral("0")});
    });

    auto *searchAction = new QAction(QIcon::fromTheme("edit-find"), tr("搜索"), this);
    searchAction->setShortcut(QKeySequence::Find);
    connect(searchAction, &QAction::triggered, this, [this] {
        if (m_search) m_search->setFocus();
    });

    menuBar()->setNativeMenuBar(true);
    auto *appMenu = menuBar()->addMenu(tr("Remmina"));
    appMenu->addAction(aboutAction);
    appMenu->addAction(settingsAction);
    appMenu->addSeparator();
    appMenu->addAction(quitAction);

    auto *fileMenu = menuBar()->addMenu(tr("文件(&F)"));
    fileMenu->addAction(newAction);
    fileMenu->addAction(folderAction);

    auto *connectionMenu = menuBar()->addMenu(tr("连接(&C)"));
    connectionMenu->addAction(m_connectAction);
    connectionMenu->addAction(m_editAction);

    auto *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    viewMenu->addAction(searchAction);
    viewMenu->addAction(refreshAction);

    auto *helpMenu = menuBar()->addMenu(tr("帮助(&H)"));
    helpMenu->addAction(aboutAction);

    auto *toolbar = addToolBar(tr("主要操作"));
    toolbar->setObjectName(QStringLiteral("mainToolbar"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    toolbar->setIconSize(QSize(18, 18));
    toolbar->addAction(newAction);
    toolbar->addAction(m_connectAction);
    toolbar->addAction(m_editAction);
    toolbar->addSeparator();
    toolbar->addAction(refreshAction);
}
void MainWindow::setupUi()
{
    setWindowTitle(tr("Remmina"));
    setWindowIcon(QIcon::fromTheme("org.remmina.Remmina"));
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
    m_groups->setFrameShape(QFrame::NoFrame);
    groupsLayout->addWidget(m_groups, 1);

    auto *contentPane = new QWidget(splitter);
    auto *contentLayout = new QVBoxLayout(contentPane);
    contentLayout->setContentsMargins(12, 10, 12, 12);
    contentLayout->setSpacing(10);

    m_search = new QLineEdit(contentPane);
    m_search->setClearButtonEnabled(true);
    m_search->setPlaceholderText(tr("搜索名称、服务器、协议或分组…"));
    contentLayout->addWidget(m_search);

    m_table = new QTableView(contentPane);
    m_table->setModel(m_proxy);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setShowGrid(false);
    m_table->setSortingEnabled(true);
    m_table->setAlternatingRowColors(false);
    m_table->setContextMenuPolicy(Qt::ActionsContextMenu);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(44);
    m_table->horizontalHeader()->setHighlightSections(false);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setSectionResizeMode(ProfileModel::NameColumn, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(ProfileModel::GroupColumn, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ProfileModel::ServerColumn, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(ProfileModel::ProtocolColumn, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(ProfileModel::LastUsedColumn, QHeaderView::ResizeToContents);
    m_table->addAction(m_connectAction);
    m_table->addAction(m_editAction);
    contentLayout->addWidget(m_table, 1);
    splitter->addWidget(groupsPane);
    splitter->addWidget(contentPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    setCentralWidget(splitter);

    m_menuStatus = new QLabel(this);
    statusBar()->addPermanentWidget(m_menuStatus);

    connect(m_search, &QLineEdit::textChanged, m_proxy, &QSortFilterProxyModel::setFilterFixedString);
    connect(m_groups, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *item) {
        m_proxy->setGroup(item ? item->data(Qt::UserRole).toString() : QString());
        updateStatus();
    });
    connect(m_table, &QTableView::doubleClicked, this, [this](const QModelIndex &) {
        connectSelected();
    });
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this] { updateStatus(); });
    connect(m_proxy, &QAbstractItemModel::rowsInserted, this, [this] { updateStatus(); });
    connect(m_proxy, &QAbstractItemModel::rowsRemoved, this, [this] { updateStatus(); });

    m_table->sortByColumn(ProfileModel::NameColumn, Qt::AscendingOrder);
}
void MainWindow::reloadProfiles()
{
    const QString oldGroup = m_groups && m_groups->currentItem()
        ? m_groups->currentItem()->data(Qt::UserRole).toString() : QString();
    m_model->reload();
    updateGroups();
    for (int row = 0; row < m_groups->count(); ++row) {
        if (m_groups->item(row)->data(Qt::UserRole).toString() == oldGroup) {
            m_groups->setCurrentRow(row);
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
        m_groups->addItem(item);
    }
    m_groups->setCurrentRow(0);
}
void MainWindow::updateStatus()
{
    const bool hasSelection = selectedProfile() != nullptr;
    m_connectAction->setEnabled(hasSelection);
    m_editAction->setEnabled(hasSelection);
    statusBar()->showMessage(tr("%1 个连接").arg(m_proxy->rowCount()));

    bool globalMenu = false;
    if (auto *iface = QDBusConnection::sessionBus().interface()) {
        const auto reply = iface->isServiceRegistered(QStringLiteral("com.canonical.AppMenu.Registrar"));
        globalMenu = reply.isValid() && reply.value();
    }
    m_menuStatus->setText(globalMenu
        ? tr("KDE 全局菜单：已连接")
        : tr("KDE 全局菜单：未启用"));
}

const RemminaProfile *MainWindow::selectedProfile() const
{
    if (!m_table || !m_table->selectionModel()->hasSelection())
        return nullptr;
    const QModelIndex proxyIndex = m_table->selectionModel()->selectedRows().constFirst();
    const QModelIndex sourceIndex = m_proxy->mapToSource(proxyIndex);
    return m_model->profileAt(sourceIndex.row());
}
void MainWindow::launchBackend(const QStringList &arguments) const
{
    QString program = m_backend;
    if (!program.contains(QDir::separator())) {
        const QString found = QStandardPaths::findExecutable(program);
        if (!found.isEmpty())
            program = found;
    }
    if (!QProcess::startDetached(program, arguments)) {
        QMessageBox::warning(const_cast<MainWindow *>(this), tr("无法启动 Remmina"),
                             tr("无法启动后端：%1").arg(program));
    }
}

void MainWindow::connectSelected()
{
    if (const auto *profile = selectedProfile())
        launchBackend({QStringLiteral("-c"), profile->filePath});
}

void MainWindow::editSelected()
{
    if (const auto *profile = selectedProfile())
        launchBackend({QStringLiteral("-e"), profile->filePath});
}

void MainWindow::createProfile()
{
    launchBackend({QStringLiteral("-n")});
}
void MainWindow::openProfileFolder()
{
    const QString dir = QDir::homePath() + QStringLiteral("/.local/share/remmina");
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, tr("关于 Remmina Qt"),
        tr("Remmina Qt Shell\n\n"
           "实验性的 Qt 6 / KDE 主界面。\n"
           "当前直接读取既有 .remmina 配置，并将连接与编辑操作交给现有 Remmina 后端。\n\n"
           "目标是逐步迁移 UI，同时保留成熟的 RDP/SSH/SFTP 协议实现。"));
}
