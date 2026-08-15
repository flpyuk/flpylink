#include "mainwindow.h"
#include "profilemodel.h"
#include "profileeditor.h"
#include "preferencesdialog.h"
#include "preferencesdocument.h"
#ifdef REMMINA_HAVE_KIO
#include "sftpwindow.h"
#endif

#include <QAction>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDesktopServices>
#include <QDir>
#include <QDateTime>
#include <QFile>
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
    applyPreferences();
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
    connect(settingsAction, &QAction::triggered, this, &MainWindow::showPreferences);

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
    connectionMenu->addAction(m_sftpAction);
    connectionMenu->addAction(m_editAction);
    connectionMenu->addAction(m_duplicateAction);
    connectionMenu->addSeparator();
    connectionMenu->addAction(m_deleteAction);

    auto *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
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
    m_table->addAction(m_sftpAction);
    m_table->addAction(m_editAction);
    m_table->addAction(m_duplicateAction);
    m_table->addAction(m_deleteAction);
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
        if (m_defaultActionMode == 1)
            editSelected();
        else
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
void MainWindow::applyPreferences()
{
    PreferencesDocument preferences;
    if (!preferences.load())
        return;

    if (m_search)
        m_search->setVisible(!preferences.booleanValue(QStringLiteral("hide_searchbar"), false));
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
         profile->protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0);
    m_sftpAction->setEnabled(sftpCapable);
    m_editAction->setEnabled(hasSelection);
    m_duplicateAction->setEnabled(hasSelection);
    m_deleteAction->setEnabled(hasSelection);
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

void MainWindow::selectProfilePath(const QString &path)
{
    if (path.isEmpty())
        return;
    m_groups->setCurrentRow(0);
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QModelIndex source = m_model->index(row, ProfileModel::NameColumn);
        if (source.data(Qt::UserRole).toString() != path)
            continue;
        const QModelIndex proxy = m_proxy->mapFromSource(source);
        if (proxy.isValid()) {
            m_table->selectRow(proxy.row());
            m_table->scrollTo(proxy, QAbstractItemView::PositionAtCenter);
        }
        break;
    }
    updateStatus();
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
    if (profile->sshTunnelEnabled) {
        QMessageBox::information(this, tr("暂不支持此 SFTP 配置"),
            tr("这个连接启用了 Remmina SSH 隧道。当前 Qt/KIO SFTP 浏览器只支持直接 SFTP，"
               "因此不会绕过隧道直接连接。普通 Remmina 连接仍可正常使用。"));
        return;
    }
#ifdef REMMINA_HAVE_KIO
    auto *window = new SftpWindow(*profile, this);
    window->show();
    window->raise();
    window->activateWindow();
#else
    QMessageBox::information(this, tr("SFTP 未启用"),
                             tr("当前构建没有启用 KDE KIO SFTP 支持。"));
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
    QMessageBox::about(this, tr("关于 Remmina Qt"),
        tr("Remmina Qt Shell\n\n"
           "实验性的 Qt 6 / KDE 主界面。\n"
           "已提供 Qt 原生配置管理和 KIO SFTP 文件浏览器。\n"
           "远程桌面/SSH 会话仍使用成熟的 Remmina 协议后端。\n\n"
           "目标是逐步迁移 UI，同时保留成熟的协议实现。"));
}
