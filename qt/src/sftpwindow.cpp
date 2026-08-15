#include "sftpwindow.h"

#include <KIO/CopyJob>
#include <KIO/ListJob>
#include <KIO/JobUiDelegateFactory>
#include <KIO/UDSEntry>
#include <KJob>
#include <KJobUiDelegate>

#include <QAbstractItemView>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QLibrary>
#include <QLocale>
#include <QMessageBox>
#include <QMimeData>
#include <QSet>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QTableView>
#include <QToolBar>
#include <QUrl>

#include <functional>

namespace {
constexpr int UrlRole = Qt::UserRole + 1;
constexpr int DirectoryRole = Qt::UserRole + 2;

void attachKioUi(KIO::Job *job, QWidget *window)
{
    static QLibrary widgets(QStringLiteral("KF6KIOWidgets"), 6);
    static bool attempted = false;
    if (!attempted) {
        widgets.setLoadHints(QLibrary::PreventUnloadHint);
        widgets.load();
        attempted = true;
    }
    if (auto *delegate = KIO::createDefaultJobUiDelegate(
            KJobUiDelegate::AutoHandlingEnabled, window))
        job->setUiDelegate(delegate);
}

class RemoteModel final : public QStandardItemModel {
public:
    using QStandardItemModel::QStandardItemModel;    Qt::ItemFlags flags(const QModelIndex &index) const override
    {
        Qt::ItemFlags result = QStandardItemModel::flags(index);
        if (index.isValid())
            result |= Qt::ItemIsDragEnabled;
        return result;
    }

    QMimeData *mimeData(const QModelIndexList &indexes) const override
    {
        auto *mime = new QMimeData;
        QSet<int> rows;
        for (const QModelIndex &index : indexes) {
            if (index.isValid())
                rows.insert(index.row());
        }
        QList<QUrl> urls;
        for (int row : std::as_const(rows)) {
            const QUrl url = this->index(row, 0).data(UrlRole).toUrl();
            if (url.isValid())
                urls.append(url);
        }
        mime->setUrls(urls);
        return mime;
    }
};

class DropTableView final : public QTableView {
public:
    using QTableView::QTableView;
    std::function<void(const QList<QUrl> &, const QUrl &)> onUrlsDropped;

protected:    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasUrls()) {
            event->acceptProposedAction();
            return;
        }
        QTableView::dragEnterEvent(event);
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (event->mimeData()->hasUrls()) {
            event->acceptProposedAction();
            return;
        }
        QTableView::dragMoveEvent(event);
    }

    void dropEvent(QDropEvent *event) override
    {
        if (event->mimeData()->hasUrls() && onUrlsDropped) {
            QUrl destination;
            const QModelIndex hit = indexAt(event->position().toPoint());
            if (hit.isValid()) {
                const QModelIndex nameIndex = model()->index(hit.row(), 0);
                if (nameIndex.data(DirectoryRole).toBool())
                    destination = nameIndex.data(UrlRole).toUrl();
            }
            onUrlsDropped(event->mimeData()->urls(), destination);
            event->acceptProposedAction();
            return;
        }
        QTableView::dropEvent(event);
    }
};
} // namespace

SftpWindow::SftpWindow(const RemminaProfile &profile, QWidget *parent)
    : QMainWindow(parent), m_profile(profile)
{
    setupUi();
    loadUrl(profileUrl(profile), false);
}void SftpWindow::setupUi()
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(tr("SFTP — %1").arg(m_profile.name));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("folder-remote")));
    resize(920, 620);

    auto *toolbar = addToolBar(tr("SFTP 导航"));
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);

    m_backAction = toolbar->addAction(QIcon::fromTheme("go-previous"), tr("后退"));
    m_upAction = toolbar->addAction(QIcon::fromTheme("go-up"), tr("上一级"));
    m_refreshAction = toolbar->addAction(QIcon::fromTheme("view-refresh"), tr("刷新"));
    toolbar->addSeparator();

    m_address = new QLineEdit(toolbar);
    m_address->setClearButtonEnabled(true);
    m_address->setMinimumWidth(360);
    toolbar->addWidget(m_address);
    auto *dolphinAction = toolbar->addAction(QIcon::fromTheme("system-file-manager"),
                                              tr("在 Dolphin 中打开"));

    auto *model = new RemoteModel(this);
    m_model = model;
    m_model->setHorizontalHeaderLabels({tr("名称"), tr("大小"), tr("修改时间")});

    auto *view = new DropTableView(this);
    m_view = view;
    m_view->setModel(m_model);    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setShowGrid(false);
    m_view->setSortingEnabled(true);
    m_view->setDragEnabled(true);
    m_view->setAcceptDrops(true);
    m_view->viewport()->setAcceptDrops(true);
    m_view->setDragDropMode(QAbstractItemView::DragDrop);
    m_view->setDefaultDropAction(Qt::CopyAction);
    m_view->verticalHeader()->hide();
    m_view->verticalHeader()->setDefaultSectionSize(38);
    m_view->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_view->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_view->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    setCentralWidget(m_view);

    m_status = new QLabel(tr("可从 Dolphin 拖入文件上传，也可把远端文件拖回 Dolphin"), this);
    statusBar()->addWidget(m_status, 1);

    view->onUrlsDropped = [this](const QList<QUrl> &urls, const QUrl &destination) {
        uploadUrls(urls, destination);
    };
    connect(m_backAction, &QAction::triggered, this, &SftpWindow::goBack);
    connect(m_upAction, &QAction::triggered, this, &SftpWindow::goUp);
    connect(m_refreshAction, &QAction::triggered, this, &SftpWindow::refresh);
    connect(dolphinAction, &QAction::triggered, this, [this] {
        QDesktopServices::openUrl(m_currentUrl);
    });
    connect(m_view, &QTableView::doubleClicked, this, &SftpWindow::openSelected);    connect(m_address, &QLineEdit::returnPressed, this, [this] {
        const QString text = m_address->text().trimmed();
        if (text.isEmpty())
            return;
        QUrl target;
        if (text.startsWith('/')) {
            target = m_currentUrl;
            target.setPath(text);
        } else {
            target = QUrl::fromUserInput(text);
        }
        if (target.scheme().compare(QStringLiteral("sftp"), Qt::CaseInsensitive) != 0) {
            QMessageBox::warning(this, tr("无效地址"), tr("这里只接受 sftp:// 地址或远端绝对路径。"));
            return;
        }
        loadUrl(target);
    });
}

QUrl SftpWindow::profileUrl(const RemminaProfile &profile)
{
    QString server = profile.server.trimmed();
    QString host = server;
    int port = -1;

    if (server.startsWith('[')) {
        const int close = server.indexOf(']');
        if (close > 0) {
            host = server.mid(1, close - 1);
            if (close + 2 < server.size() && server.at(close + 1) == ':')
                port = server.mid(close + 2).toInt();
        }
    } else {
        const int colon = server.lastIndexOf(':');
        bool ok = false;
        const int parsed = colon > 0 ? server.mid(colon + 1).toInt(&ok) : -1;
        if (ok && server.count(':') == 1) {
            host = server.left(colon);
            port = parsed;
        }
    }    QUrl url;
    url.setScheme(QStringLiteral("sftp"));
    url.setHost(host);
    if (!profile.username.isEmpty())
        url.setUserName(profile.username);
    if (port > 0)
        url.setPort(port);
    url.setPath(QStringLiteral("/"));
    return url;
}

void SftpWindow::loadUrl(const QUrl &url, bool addHistory)
{
    if (!url.isValid() || url.host().isEmpty())
        return;
    if (addHistory && m_currentUrl.isValid() && m_currentUrl != url)
        m_history.append(m_currentUrl);

    m_currentUrl = url.adjusted(QUrl::NormalizePathSegments);
    if (m_currentUrl.path().isEmpty())
        m_currentUrl.setPath(QStringLiteral("/"));
    m_address->setText(m_currentUrl.toDisplayString(QUrl::RemovePassword));
    m_model->removeRows(0, m_model->rowCount());
    m_status->setText(tr("正在读取 %1 …").arg(m_currentUrl.host()));
    updateActions();

    auto *job = KIO::listDir(
        m_currentUrl, KIO::HideProgressInfo,
        KIO::ListJob::ListFlag::IncludeHidden |
            KIO::ListJob::ListFlag::ExcludeDotAndDotDot);

    connect(job, &KIO::ListJob::entries, this,
            [this](KIO::Job *, const KIO::UDSEntryList &entries) {
        for (const KIO::UDSEntry &entry : entries) {
            QString name = entry.stringValue(KIO::UDSEntry::UDS_DISPLAY_NAME);
            if (name.isEmpty())
                name = entry.stringValue(KIO::UDSEntry::UDS_NAME);
            if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
                continue;            QUrl child = m_currentUrl;
            QString path = child.path();
            if (!path.endsWith('/'))
                path += '/';
            child.setPath(path + name);

            const bool directory = entry.isDir();
            auto *nameItem = new QStandardItem(
                QIcon::fromTheme(directory ? QStringLiteral("folder")
                                           : QStringLiteral("text-x-generic")),
                name);
            nameItem->setData(child, UrlRole);
            nameItem->setData(directory, DirectoryRole);

            const qint64 size = entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1);
            auto *sizeItem = new QStandardItem(directory || size < 0
                ? QStringLiteral("—") : QLocale().formattedDataSize(size));

            const qint64 modified = entry.numberValue(
                KIO::UDSEntry::UDS_MODIFICATION_TIME, 0);
            auto *timeItem = new QStandardItem(modified > 0
                ? QDateTime::fromSecsSinceEpoch(modified).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
                : QString());
            m_model->appendRow({nameItem, sizeItem, timeItem});
        }
    });

    attachKioUi(job, this);
    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) {
            m_status->setText(tr("读取失败：%1").arg(finished->errorText()));
        } else {
            m_status->setText(tr("%1 个项目 — 可直接与 Dolphin 双向拖拽")
                                  .arg(m_model->rowCount()));
            m_view->sortByColumn(0, Qt::AscendingOrder);
        }
    });
}void SftpWindow::refresh()
{
    loadUrl(m_currentUrl, false);
}

void SftpWindow::goBack()
{
    if (m_history.isEmpty())
        return;
    const QUrl target = m_history.takeLast();
    loadUrl(target, false);
}

void SftpWindow::goUp()
{
    QUrl target = m_currentUrl;
    QString path = target.path();
    while (path.size() > 1 && path.endsWith('/'))
        path.chop(1);
    const qsizetype slash = path.lastIndexOf('/');
    path = slash <= 0 ? QStringLiteral("/") : path.left(slash + 1);
    target.setPath(path);
    if (target != m_currentUrl)
        loadUrl(target);
}

void SftpWindow::openSelected(const QModelIndex &index)
{
    const QModelIndex nameIndex = m_model->index(index.row(), 0);
    const QUrl url = nameIndex.data(UrlRole).toUrl();
    if (!url.isValid())
        return;
    if (nameIndex.data(DirectoryRole).toBool()) {
        loadUrl(url);
    } else {
        QDesktopServices::openUrl(url);
    }
}void SftpWindow::uploadUrls(const QList<QUrl> &urls, const QUrl &destination)
{
    QList<QUrl> sources;
    for (const QUrl &url : urls) {
        if (url.isValid())
            sources.append(url);
    }
    if (sources.isEmpty())
        return;

    const QUrl target = destination.isValid() ? destination : m_currentUrl;
    auto *job = KIO::copy(sources, target, KIO::HideProgressInfo);
    attachKioUi(job, this);
    m_status->setText(tr("正在传输 %1 个项目…").arg(sources.size()));
    connect(job, &KJob::percentChanged, this,
            [this](KJob *, unsigned long percent) {
        m_status->setText(tr("正在传输… %1%").arg(percent));
    });
    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) {
            m_status->setText(tr("传输失败：%1").arg(finished->errorText()));
            return;
        }
        m_status->setText(tr("传输完成"));
        refresh();
    });
}

void SftpWindow::updateActions()
{
    m_backAction->setEnabled(!m_history.isEmpty());
    const QString path = m_currentUrl.path();
    m_upAction->setEnabled(!path.isEmpty() && path != QStringLiteral("/"));
    m_refreshAction->setEnabled(m_currentUrl.isValid());
}