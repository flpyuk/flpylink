#include "sftpsessionpage.h"
#include "ftpstatjob.h"
#include "agenttransfercard.h"
#include "sshdirectoryreport.h"
#include "remotetexteditor.h"
#include <QSharedPointer>
#include <KIO/StoredTransferJob>
#include "protocolhelpers.h"
#include "profileconnection.h"
#include "profiledocument.h"
#include "parallelsftpdownloadjob.h"
#include "sshagentenvironment.h"
#include "sftpauthscope.h"

#include <KIO/CopyJob>
#include <KIO/DeleteJob>
#include <KIO/FileCopyJob>
#include <KIO/Global>
#include <KIO/MkdirJob>
#include <KIO/ListJob>
#include <KIO/StatJob>
#include <KIO/TransferJob>
#include <KIO/UDSEntry>
#include <KJob>

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QQueue>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QIcon>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QKeySequence>
#include <QShortcut>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QMenu>
#include <QMouseEvent>
#include <QMimeData>
#include <QDrag>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPainter>
#include <QPaintEvent>
#include <QProgressBar>
#include <QPen>
#include <QPushButton>
#include <QStandardPaths>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLocalServer>
#include <QLocalSocket>
#include <QUuid>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QSortFilterProxyModel>
#include <QStyle>
#include <QStyleOptionFrame>
#include <QStandardItem>
#include <QStandardItemModel>
#include <QTableView>
#include <QFormLayout>
#include <QMap>
#include <QAbstractTableModel>
#include <algorithm>
#include <QToolBar>
#include <QCollator>
#include <QResizeEvent>
#include "workspaceicons.h"
#include "workspacechrome.h"
#include <QToolButton>
#include <QTreeWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>
#include <memory>
#include <utility>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace {
constexpr int UrlRole = Qt::UserRole + 1;
constexpr int DirectoryRole = Qt::UserRole + 2;
constexpr int SizeRole = Qt::UserRole + 3;
constexpr int ModifiedRole = Qt::UserRole + 4;
constexpr int PermissionsRole = Qt::UserRole + 5;
constexpr int LinkRole = Qt::UserRole + 6;
using WorkspaceIcons::Glyph;

// Never attach a UI delegate or let an agent operation supply credentials.
// Worker diagnostics can include URL userinfo, so do not return their text.
void configureAgentFileJob(KIO::Job *job)
{
    job->setUiDelegate(nullptr);
    job->setUiDelegateExtension(nullptr);
    job->addMetaData(QStringLiteral("no-auth-prompt"), QStringLiteral("true"));
}

QProcessEnvironment credentialEnvironment(const QString &profilePath, bool agentOrigin)
{
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), profilePath);
    env.remove(QStringLiteral("REMMINA_SECRET_KEY"));
    if (agentOrigin) {
        env.insert(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"), QStringLiteral("1"));
        env.remove(QStringLiteral("REMMINA_QT_ASKPASS_SOCKET"));
        env.remove(QStringLiteral("REMMINA_QT_ASKPASS_TOKEN"));
        env.remove(QStringLiteral("REMMINA_QT_SFTP_PASSPHRASE_KEY"));
    }
    return env;
}

// Compare KIO's original metadata, never "82 bytes" with "14.67 KiB"
// or timestamps rounded to the same minute. Keep folders first in either
// direction and use a stable human ordering for equal values.
class DirectoryProxy final : public QSortFilterProxyModel {
public:
    explicit DirectoryProxy(QObject *parent) : QSortFilterProxyModel(parent)
    {
        m_names.setCaseSensitivity(Qt::CaseInsensitive);
        m_names.setNumericMode(true);
    }
protected:
    bool lessThan(const QModelIndex &left, const QModelIndex &right) const override
    {
        const auto a = left.siblingAtColumn(0), b = right.siblingAtColumn(0);
        const bool folderA = a.data(DirectoryRole).toBool(), folderB = b.data(DirectoryRole).toBool();
        if (folderA != folderB)
            return sortOrder() == Qt::AscendingOrder ? folderA : folderB;
        if ((left.column() == 1 && !folderA) || left.column() == 2) {
            const int role = left.column() == 1 ? SizeRole : ModifiedRole;
            const auto one = a.data(role).toLongLong(), two = b.data(role).toLongLong();
            if (one != two) return one < two;
        }
        const auto first = a.data().toString(), second = b.data().toString();
        const int cmp = m_names.compare(first, second);
        return cmp ? cmp < 0 : first < second;
    }
private:
    QCollator m_names;
};


// Keep the full sanitized URL editable and accessible. When the file pane
// is narrow, preserve both the connection and the tail instead of displaying
// a horizontally scrolled fragment such as "v@host/path".
class DirectoryAddress final : public QLineEdit {
public:
    using QLineEdit::QLineEdit;
protected:
    void focusInEvent(QFocusEvent *event) override
    {
        if (!isReadOnly()) setClearButtonEnabled(true);
        QLineEdit::focusInEvent(event);
    }
    void focusOutEvent(QFocusEvent *event) override
    {
        QLineEdit::focusOutEvent(event);
        setClearButtonEnabled(false);
    }
    void paintEvent(QPaintEvent *event) override
    {
        const auto box = rect().adjusted(13, 0, -13, 0);
        const auto raw = text();
        if (hasFocus() || isModified() || hasSelectedText() || raw.isEmpty() ||
            fontMetrics().horizontalAdvance(raw) <= box.width()) {
            QLineEdit::paintEvent(event);
            return;
        }
        QStyleOptionFrame outline;
        initStyleOption(&outline);
        QPainter painter(this);
        style()->drawPrimitive(QStyle::PE_PanelLineEdit, &outline, &painter, this);
        painter.setPen(palette().color(QPalette::Text));
        const QUrl url(raw);
        const auto compact = url.host().isEmpty() ? raw :
            url.adjusted(QUrl::RemoveUserInfo).authority() + url.path();
        painter.drawText(box, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine,
                         fontMetrics().elidedText(compact, Qt::ElideMiddle, qMax(0, box.width())));
    }
};

class DirectoryBar final : public QToolBar {
public:
    using QToolBar::QToolBar;
    void adapt(QList<QAction *> actions) { m_labels = std::move(actions); }
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        const bool narrow = event->size().width() < qMax(720, fontMetrics().height() * 44);
        for (auto *action : std::as_const(m_labels)) {
            if (auto *button = qobject_cast<QToolButton *>(widgetForAction(action))) {
                button->setAccessibleName(action->text());
                button->setToolButtonStyle(narrow ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
            }
        }
        QToolBar::resizeEvent(event);
    }
private:
    QList<QAction *> m_labels;
};

enum TransferColumn {
    TransferOperation = 0,
    TransferName,
    TransferSize,
    TransferDone,
    TransferSpeed,
    TransferEta,
    TransferProgress,
    TransferState,
    TransferColumnCount
};

// KIO's raw error text can be just a path or an authenticated URL. The
// address bar already identifies the directory; give the user a safe next step.
QString listingErrorHint(int error)
{
    switch (error) {
    case KIO::ERR_DOES_NOT_EXIST:
        return SftpSessionPage::tr("目录不存在，请检查路径");
    case KIO::ERR_IS_FILE:
        return SftpSessionPage::tr("该路径指向文件，请选择目录");
    case KIO::ERR_ACCESS_DENIED:
        return SftpSessionPage::tr("没有读取权限，请检查账号能否访问此目录");
    case KIO::ERR_CANNOT_ENTER_DIRECTORY:
        return SftpSessionPage::tr("无法进入目录，请检查路径和访问权限");
    case KIO::ERR_UNKNOWN_HOST:
        return SftpSessionPage::tr("找不到服务器，请检查主机名和网络");
    case KIO::ERR_CANNOT_CONNECT:
        return SftpSessionPage::tr("无法连接服务器，请检查地址、端口和网络");
    case KIO::ERR_CANNOT_LOGIN:
    case KIO::ERR_CANNOT_AUTHENTICATE:
        return SftpSessionPage::tr("登录失败，请检查账号和认证方式");
    case KIO::ERR_CONNECTION_BROKEN:
        return SftpSessionPage::tr("连接已断开，请检查网络后重试");
    case KIO::ERR_SERVER_TIMEOUT:
        return SftpSessionPage::tr("服务器响应超时，请稍后重试");
    default:
        return SftpSessionPage::tr("无法读取目录，请重试（错误代码 %1）").arg(error);
    }
}

QString formatTransferBytes(qulonglong bytes)
{
    return QLocale().formattedDataSize(static_cast<qint64>(bytes));
}

QString formatTransferSpeed(qulonglong bytesPerSecond)
{
    if (bytesPerSecond == 0) return QStringLiteral("—");
    return QLocale().formattedDataSize(static_cast<qint64>(bytesPerSecond)) + QStringLiteral("/s");
}

QString formatTransferEta(qulonglong total, qulonglong done, qulonglong bytesPerSecond)
{
    if (total == 0 || bytesPerSecond == 0 || done > total) return QStringLiteral("—");
    qulonglong seconds = (total - done + bytesPerSecond - 1) / bytesPerSecond;
    if (seconds == 0) return QStringLiteral("0 秒");
    const qulonglong hours = seconds / 3600;
    seconds %= 3600;
    const qulonglong minutes = seconds / 60;
    seconds %= 60;
    if (hours) return QStringLiteral("%1:%2:%3").arg(hours).arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(minutes, 2, 10, QLatin1Char('0')).arg(seconds, 2, 10, QLatin1Char('0'));
}

class DropTableView final : public QTableView {
public:
    explicit DropTableView(QWidget *parent = nullptr) : QTableView(parent)
    {
        m_spinner.setInterval(75);
        connect(&m_spinner, &QTimer::timeout, this, [this] {
            m_spinnerFrame = (m_spinnerFrame + 1) % 18;
            viewport()->update();
        });
        setListingState(QStringLiteral("empty"));
    }

    void setListingState(const QString &state)
    {
        m_listingState = state;
        setProperty("remminaListingState", state);
        if (state == QStringLiteral("loading"))
            m_spinner.start();
        else
            m_spinner.stop();
        viewport()->update();
    }

    std::function<void(const QList<QUrl> &, const QUrl &)> onUrlsDropped;
    bool draggingFromSelf = false;

protected:
    void startDrag(Qt::DropActions supportedActions) override
    {
        draggingFromSelf = true;
        QTableView::startDrag(supportedActions);
        draggingFromSelf = false;
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (draggingFromSelf) {
            event->ignore();
            return;
        }
        if (event->mimeData()->hasUrls()) {
            updateDropTarget(event->position().toPoint());
            event->acceptProposedAction();
            return;
        }
        QTableView::dragEnterEvent(event);
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (event->mimeData()->hasUrls()) {
            updateDropTarget(event->position().toPoint());
            event->acceptProposedAction();
            return;
        }
        clearDropTarget();
        QTableView::dragMoveEvent(event);
    }

    void dragLeaveEvent(QDragLeaveEvent *event) override
    {
        clearDropTarget();
        QTableView::dragLeaveEvent(event);
    }

    void dropEvent(QDropEvent *event) override
    {
        if (draggingFromSelf) {
            clearDropTarget();
            event->ignore();
            return;
        }
        if (event->mimeData()->hasUrls() && onUrlsDropped) {
            const QUrl destination = destinationAt(event->position().toPoint());
            clearDropTarget();
            onUrlsDropped(event->mimeData()->urls(), destination);
            event->acceptProposedAction();
            return;
        }
        clearDropTarget();
        QTableView::dropEvent(event);
    }

    void paintEvent(QPaintEvent *event) override
    {
        QTableView::paintEvent(event);
        // A viewport overlay never creates a fake selectable file row.
        if (model() && model()->rowCount() == 0) {
            QPainter hint(viewport());
            hint.setRenderHint(QPainter::Antialiasing);
            const QPoint center = viewport()->rect().center();
            if (m_listingState == QStringLiteral("loading")) {
                hint.save();
                hint.translate(center.x(), center.y() - 14);
                hint.rotate(m_spinnerFrame * 20);
                QPen pen(palette().highlight().color(), 3, Qt::SolidLine, Qt::RoundCap);
                hint.setPen(pen);
                hint.drawArc(QRect(-14, -14, 28, 28), 0, 270 * 16);
                hint.restore();
            }
            QString message;
            if (m_listingState == QStringLiteral("loading")) message = tr("正在读取文件夹…");
            else if (m_listingState == QStringLiteral("empty")) message = tr("此文件夹为空");
            else if (m_listingState == QStringLiteral("ready")) message = tr("没有匹配的项目");
            // A failed listing already has a reason and retry action above the table.
            if (!message.isEmpty()) {
                hint.setPen(palette().placeholderText().color());
                hint.drawText(QRect(0, center.y() + 12, viewport()->width(), 28),
                              Qt::AlignHCenter | Qt::AlignVCenter, message);
            }
        }
        if (!m_externalDragActive)
            return;

        QPainter painter(viewport());
        QColor accent = palette().highlight().color();
        if (m_dropTargetRow >= 0) {
            QRect rowRect = visualRect(model()->index(m_dropTargetRow, 0));
            if (!rowRect.isValid())
                return;
            rowRect.setLeft(1);
            rowRect.setRight(viewport()->width() - 2);
            QColor fill = accent;
            fill.setAlpha(55);
            painter.fillRect(rowRect, fill);
            accent.setAlpha(210);
            painter.setPen(QPen(accent, 2));
            painter.drawRect(rowRect.adjusted(1, 1, -1, -1));
        } else {
            accent.setAlpha(170);
            painter.setPen(QPen(accent, 2));
            painter.drawRect(viewport()->rect().adjusted(1, 1, -2, -2));
        }
    }

private:
    QUrl destinationAt(const QPoint &pos) const
    {
        const QModelIndex hit = indexAt(pos);
        if (!hit.isValid())
            return {};
        const QModelIndex nameIndex = model()->index(hit.row(), 0);
        if (!nameIndex.data(DirectoryRole).toBool())
            return {};
        return nameIndex.data(UrlRole).toUrl();
    }

    void updateDropTarget(const QPoint &pos)
    {
        const QUrl destination = destinationAt(pos);
        int row = -1;
        if (destination.isValid()) {
            const QModelIndex hit = indexAt(pos);
            row = hit.isValid() ? hit.row() : -1;
        }
        const bool changed = !m_externalDragActive || row != m_dropTargetRow;
        m_externalDragActive = true;
        m_dropTargetRow = row;
        setProperty("remminaDropTargetRow", row);
        if (changed)
            viewport()->update();
    }

    void clearDropTarget()
    {
        if (!m_externalDragActive && m_dropTargetRow < 0)
            return;
        m_externalDragActive = false;
        m_dropTargetRow = -1;
        setProperty("remminaDropTargetRow", -1);
        viewport()->update();
    }

    bool m_externalDragActive = false;
    int m_dropTargetRow = -1;
    QTimer m_spinner;
    QString m_listingState;
    int m_spinnerFrame = 0;
};
} // namespace

SftpSessionPage::SftpSessionPage(const RemminaProfile &profile, QWidget *parent, bool agentOrigin)
    : QWidget(parent), m_profile(profile), m_agentOrigin(agentOrigin),
      m_routeScope(QUuid::createUuid().toString(QUuid::Id128))
{
#ifndef Q_OS_LINUX
    // Linux scopes the agent per KIO worker, not process-wide.
    if (usesSshTransport() && (m_profile.sshAuth == 0 || m_profile.sshAuth == 5)) {
        RemminaQtSshAgent::acquirePasswordSftpSuppression();
        m_suppressesSshAgent = true;
    }
#endif
    setupUi();
    QTimer::singleShot(0, this, [this] { loadUrl(profileUrl(m_profile), false); });
}

SftpSessionPage::~SftpSessionPage()
{
    if (m_uploadReview) m_uploadReview->reject();
    const auto textJobs = m_textJobs.values();
    for (auto job : textJobs) {
        if (!job) continue;
        job->disconnect(this);
        job->kill(KJob::Quietly);
    }
    setAgentFileAccess(false);
    if (m_keyChoiceDialog) {
        m_keyChoiceDialog->disconnect(this);
        m_keyChoiceDialog->close();
    }
    if (m_keyUnlockDialog) m_keyUnlockDialog->reject();
    if (m_keyUnlockProcess) {
        m_keyUnlockProcess->disconnect(this);
        m_keyUnlockProcess->kill();
        m_keyUnlockProcess->waitForFinished(300);
    }
    m_keyUnlockRemember.fill('\0');
    if (m_suppressesSshAgent)
        RemminaQtSshAgent::releasePasswordSftpSuppression();
}

bool SftpSessionPage::usesSshTransport() const
{
    return !isFtpProtocol();
}

bool SftpSessionPage::isFtpProtocol() const
{
    return m_profile.protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0;
}

bool SftpSessionPage::needsPassword() const
{
    return isFtpProtocol() || m_profile.sshAuth == 0 || m_profile.sshAuth == 5;
}

QString SftpSessionPage::protocolLabel() const
{
    return isFtpProtocol() ? QStringLiteral("FTP") : QStringLiteral("SFTP");
}

QString SftpSessionPage::remoteScheme() const
{
    return isFtpProtocol() ? QStringLiteral("ftp") : QStringLiteral("sftp");
}

QString SftpSessionPage::displayName() const
{
    return tr("%1 — %2").arg(protocolLabel(),
                              m_profile.name.isEmpty() ? m_profile.server : m_profile.name);
}

void SftpSessionPage::setupUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto *toolbar = new DirectoryBar(tr("%1 导航").arg(protocolLabel()), this);
    WorkspaceChrome::toolbar(toolbar);
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolbar->setIconSize(QSize(18, 18));
    toolbar->setContentsMargins(6, 5, 6, 5);
    root->addWidget(toolbar);

    m_backAction = toolbar->addAction(WorkspaceIcons::icon(Glyph::Back), tr("后退"));
    m_forwardAction = toolbar->addAction(WorkspaceIcons::icon(Glyph::Forward), tr("前进"));
    m_upAction = toolbar->addAction(WorkspaceIcons::icon(Glyph::Up), tr("上一级"));
    m_homeAction = toolbar->addAction(WorkspaceIcons::icon(Glyph::Home), tr("主目录"));
    m_refreshAction = toolbar->addAction(WorkspaceIcons::icon(Glyph::Refresh), tr("刷新"));
    toolbar->addSeparator();

    m_address = new DirectoryAddress(toolbar);
    WorkspaceChrome::field(m_address);
    m_address->setAccessibleName(tr("远程目录路径"));
    m_address->setToolTip(tr("远程目录路径（Ctrl+L）"));
    auto *focusPath = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_L), this);
    focusPath->setContext(Qt::WidgetWithChildrenShortcut);
    connect(focusPath, &QShortcut::activated, this, [this] {
        m_address->setFocus();
        m_address->selectAll();
    });
    m_address->setMinimumWidth(100);
    m_address->setMinimumHeight(qMax(34, m_address->fontMetrics().height() + 10));
    m_address->setTextMargins(6, 0, 6, 0);
    toolbar->addWidget(m_address);
    // Keep progress visible even when the toolbar overflows on narrow tabs.
    m_listingProgress = new QProgressBar(this);
    m_listingProgress->setObjectName(QStringLiteral("sftpListingProgress"));
    m_listingProgress->setRange(0, 0);
    m_listingProgress->setTextVisible(false);
    m_listingProgress->setFixedHeight(4);
    auto progressPolicy = m_listingProgress->sizePolicy();
    progressPolicy.setRetainSizeWhenHidden(true);
    m_listingProgress->setSizePolicy(progressPolicy);
    root->addWidget(m_listingProgress);
    m_listingProgress->hide();
    setupDirectoryTools(toolbar, root);
    toolbar->addSeparator();
    m_uploadAction = toolbar->addAction(WorkspaceIcons::icon(Glyph::Upload), tr("上传文件…"));
    m_uploadAction->setIconText(tr("上传"));
    toolbar->adapt({m_copyPath, m_filterAction, m_uploadAction});
    if (auto *upload = qobject_cast<QToolButton *>(toolbar->widgetForAction(m_uploadAction))) {
        upload->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        upload->setPopupMode(QToolButton::MenuButtonPopup);
        auto *choices = new QMenu(upload);
        choices->addAction(tr("上传文件…"), this, &SftpSessionPage::uploadFiles);
        choices->addAction(tr("上传整个文件夹…"), this, &SftpSessionPage::uploadFolder);
        auto *review = choices->addAction(WorkspaceIcons::icon(Glyph::Files),
            tr("预览并上传目录内容…"), this, &SftpSessionPage::uploadDirectoryContents);
        review->setObjectName(QStringLiteral("reviewUploadAction"));
        upload->setMenu(choices);
    }

    m_listingNotice = new QWidget(this);
    m_listingNotice->setObjectName(QStringLiteral("sftpListingNotice"));
    m_listingNotice->setBackgroundRole(QPalette::AlternateBase);
    m_listingNotice->setAutoFillBackground(true);
    auto *noticeLayout = new QHBoxLayout(m_listingNotice);
    noticeLayout->setContentsMargins(10, 4, 10, 4);
    m_listingNoticeText = new QLabel(m_listingNotice);
    m_listingNoticeText->setTextFormat(Qt::PlainText);
    m_listingNoticeText->setWordWrap(true);
    m_listingNoticeText->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    noticeLayout->addWidget(m_listingNoticeText, 1);
    auto *retryListing = new QPushButton(tr("重试"), m_listingNotice);
    retryListing->setObjectName(QStringLiteral("sftpRetryListing"));
    retryListing->setAccessibleName(tr("重试读取远程目录"));
    noticeLayout->addWidget(retryListing);
    connect(retryListing, &QPushButton::clicked, this, [this, retryListing] {
        const bool returnFocus = retryListing->hasFocus();
        loadUrl(m_currentUrl, false);
        if (returnFocus && !m_keyUnlockDialog && !m_listingNotice->isVisible()) m_view->setFocus();
    });
    root->addWidget(m_listingNotice);
    m_listingNotice->hide();

    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels({tr("名称"), tr("大小"), tr("修改时间")});

    auto *view = new DropTableView(this);
    m_view = view;
    m_view->setAccessibleName(tr("远程文件列表"));
    WorkspaceChrome::scrollBar(m_view->verticalScrollBar());
    WorkspaceChrome::scrollBar(m_view->horizontalScrollBar());
    m_filtered = new DirectoryProxy(this);
    m_filtered->setSourceModel(m_model);
    m_filtered->setFilterKeyColumn(0);
    m_filtered->setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_view->setModel(m_filtered);
    connect(m_filter, &QLineEdit::textChanged, this, [this](const QString &text) {
        // Never allow a hidden file or a replacement row to inherit selection.
        m_view->selectionModel()->clear();
        m_filtered->setFilterFixedString(text);
        updateFilterSummary();
    });
    connect(m_filter, &QLineEdit::returnPressed, m_view, [this] { m_view->setFocus(); });
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_view->setShowGrid(false);
    // Keep dates and values such as "14.67 KiB" on one line. Wrapping makes
    // ResizeToContents measure fragments, even when the name column has room.
    m_view->setWordWrap(false);
    m_view->setTextElideMode(Qt::ElideMiddle);
    m_view->setFrameShape(QFrame::NoFrame);
    m_view->horizontalHeader()->setSortIndicator(0, Qt::AscendingOrder);
    m_view->setSortingEnabled(true);
    m_view->setMouseTracking(true);
    m_view->setIconSize(QSize(18, 18));
    m_view->horizontalHeader()->setStyleSheet(QStringLiteral(
        "QHeaderView::section { border: none; background: palette(alternate-base);"
        " color: palette(text); padding: 5px 8px; font-weight: 600; }"));
    m_view->setStyleSheet(QStringLiteral(
        "QTableView::item { padding: 1px 5px; border: 0px; }"
        "QTableView::item:hover:!selected { background: palette(alternate-base); }"));
    m_view->setDragEnabled(false);
    // Item tooltips come from the directory model; do not repeat a generic
    // SSHFS/drag limitation message when hovering over unrelated files.
    m_view->setAcceptDrops(true);
    m_view->viewport()->setAcceptDrops(true);
    m_view->setDragDropMode(QAbstractItemView::DropOnly);
    m_view->setDefaultDropAction(Qt::CopyAction);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);

    m_copyAction = new QAction(WorkspaceIcons::icon(Glyph::Copy), tr("复制"), this);
    m_copyAction->setShortcut(QKeySequence::Copy);
    m_copyAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_cutAction = new QAction(QIcon::fromTheme("edit-cut"), tr("剪切"), this);
    m_cutAction->setShortcut(QKeySequence::Cut);
    m_cutAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_pasteAction = new QAction(QIcon::fromTheme("edit-paste"), tr("粘贴"), this);
    m_pasteAction->setShortcut(QKeySequence::Paste);
    m_pasteAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_view->addAction(m_copyAction);
    m_view->addAction(m_cutAction);
    m_view->addAction(m_pasteAction);

    m_view->verticalHeader()->hide();
    m_view->verticalHeader()->setDefaultSectionSize(qMax(38, m_view->fontMetrics().height() + 14));
    m_view->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_view->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_view->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_view->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->setObjectName(QStringLiteral("sftpContentTransferSplitter"));
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(m_view);

    auto *transferPane = new QWidget(splitter);
    auto *transferPaneLayout = new QVBoxLayout(transferPane);
    transferPaneLayout->setContentsMargins(0, 0, 0, 0);
    transferPaneLayout->setSpacing(0);

    m_transfers = new QTreeWidget(transferPane);
    m_transfers->setAccessibleName(tr("手动文件传输队列"));
    m_transfers->setObjectName(QStringLiteral("sftpTransferQueue"));
    m_transfers->setHeaderLabels({tr("操作"), tr("名称"), tr("大小"), tr("已传输"),
                                  tr("速度"), tr("ETA"), tr("进度"), tr("状态")});
    m_transfers->setRootIsDecorated(false);
    m_transfers->setFrameShape(QFrame::NoFrame);
    m_transfers->setAlternatingRowColors(true);
    m_transfers->setMinimumHeight(70);
    m_transfers->setContextMenuPolicy(Qt::CustomContextMenu);
    m_transfers->header()->setSectionResizeMode(TransferOperation, QHeaderView::ResizeToContents);
    m_transfers->header()->setSectionResizeMode(TransferName, QHeaderView::Stretch);
    for (int column = TransferSize; column < TransferColumnCount; ++column)
        m_transfers->header()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    transferPaneLayout->addWidget(m_transfers, 1);

    auto *transferButtons = new QHBoxLayout;
    transferButtons->setContentsMargins(8, 4, 8, 6);
    m_pauseTransfer = new QPushButton(QIcon::fromTheme("media-playback-pause"), tr("暂停"), this);
    m_resumeTransfer = new QPushButton(QIcon::fromTheme("media-playback-start"), tr("继续"), this);
    m_cancelTransfer = new QPushButton(QIcon::fromTheme("process-stop"), tr("终止"), this);
    m_parallelDownloads = new QCheckBox(tr("并行下载"), this);
    m_parallelDownloads->setObjectName(QStringLiteral("sftpParallelDownloads"));
    m_parallelDownloads->setToolTip(tr("仅针对手动下载的单个文件。兼容时使用多连接 SFTP；不影响 AI 批量传输。"));
    m_parallelDownloads->setChecked(
        QSettings().value(QStringLiteral("sftp/parallelDownloadEnabled"), true).toBool());
    m_parallelDownloads->setVisible(usesSshTransport());
    m_clearTransfers = new QPushButton(QIcon::fromTheme("edit-clear-history"), tr("清理完成"), this);
    transferButtons->addWidget(m_pauseTransfer);
    transferButtons->addWidget(m_resumeTransfer);
    transferButtons->addWidget(m_cancelTransfer);
    transferButtons->addStretch(1);
    transferButtons->addWidget(m_clearTransfers);
    transferPaneLayout->addLayout(transferButtons);
    splitter->addWidget(transferPane);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 1);
    root->addWidget(splitter, 1);
    setupFileDetails(root);
    m_treeTransfer = new AgentTransferCard(this);
    root->addWidget(m_treeTransfer);

    QSettings splitterSettings;
    const QByteArray splitterState = splitterSettings.value(
        QStringLiteral("sftp/transferSplitterState")).toByteArray();
    if (!splitterState.isEmpty())
        splitter->restoreState(splitterState);
    else
        splitter->setSizes({640, 180});
    connect(splitter, &QSplitter::splitterMoved, this, [splitter](int, int) {
        QSettings settings;
        settings.setValue(QStringLiteral("sftp/transferSplitterState"), splitter->saveState());
    });

    // A compact footer is always available, including before the first transfer.
    // Hide the pane rather than setting a zero splitter size: reopening should
    // restore the user's divider position, not replace the saved proportions.
    auto *queueFooter = new QHBoxLayout;
    queueFooter->setContentsMargins(10, 5, 14, 5);
    auto *queueToggle = new QToolButton(this);
    queueToggle->setObjectName(QStringLiteral("sftpToggleQueue"));
    queueToggle->setCheckable(true);
    queueToggle->setAutoRaise(true);
    queueToggle->setFocusPolicy(Qt::StrongFocus);
    queueToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    queueToggle->setArrowType(Qt::UpArrow);
    queueFooter->addWidget(queueToggle);
    auto *detailsToggle = new QToolButton(this);
    detailsToggle->setAutoRaise(true);
    detailsToggle->setFocusPolicy(Qt::StrongFocus);
    detailsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    detailsToggle->setDefaultAction(m_detailsAction);
    queueFooter->addWidget(detailsToggle);
    queueFooter->addStretch();
    queueFooter->addWidget(m_parallelDownloads);
    root->addLayout(queueFooter);
    transferPane->hide();
    connect(queueToggle, &QToolButton::toggled, transferPane, [queueToggle, transferPane](bool open) {
        if (!open && transferPane->isAncestorOf(QApplication::focusWidget()))
            queueToggle->setFocus();
        queueToggle->setArrowType(open ? Qt::DownArrow : Qt::UpArrow);
        transferPane->setVisible(open);
    });
    const auto refreshQueue = [this, queueToggle] {
        const int count = m_transfers->topLevelItemCount();
        queueToggle->setText(tr("手动队列 · %1").arg(count));
        if (!count) queueToggle->setChecked(false);
    };
    connect(m_transfers->model(), &QAbstractItemModel::rowsInserted, queueToggle,
            [refreshQueue, queueToggle](const QModelIndex &parent, int first, int) {
                refreshQueue();
                if (!parent.isValid() && first == 0) queueToggle->setChecked(true);
            });
    connect(m_transfers->model(), &QAbstractItemModel::rowsRemoved, queueToggle, refreshQueue);
    refreshQueue();

    connect(m_transfers, &QTreeWidget::itemSelectionChanged, this, &SftpSessionPage::updateTransferControls);
    connect(m_transfers, &QTreeWidget::customContextMenuRequested,
            this, &SftpSessionPage::showTransferContextMenu);
    connect(m_pauseTransfer, &QPushButton::clicked, this, &SftpSessionPage::pauseSelectedTransfer);
    connect(m_resumeTransfer, &QPushButton::clicked, this, &SftpSessionPage::resumeSelectedTransfer);
    connect(m_cancelTransfer, &QPushButton::clicked, this, &SftpSessionPage::cancelSelectedTransfer);
    connect(m_parallelDownloads, &QCheckBox::toggled, this, [](bool enabled) {
        QSettings().setValue(QStringLiteral("sftp/parallelDownloadEnabled"), enabled);
    });
    connect(m_clearTransfers, &QPushButton::clicked, this, &SftpSessionPage::clearFinishedTransfers);
    updateTransferControls();

    m_openFileWatcher = new QFileSystemWatcher(this);
    m_openFileDebounce = new QTimer(this);
    m_openFileDebounce->setSingleShot(true);
    m_openFileDebounce->setInterval(700);
    connect(m_openFileWatcher, &QFileSystemWatcher::fileChanged,
            this, &SftpSessionPage::noteOpenedRemoteFileChanged);
    connect(m_openFileWatcher, &QFileSystemWatcher::directoryChanged,
            this, &SftpSessionPage::noteOpenedRemoteFileChanged);
    connect(m_openFileDebounce, &QTimer::timeout, this, &SftpSessionPage::scanOpenedRemoteFiles);
    connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive)
            QTimer::singleShot(500, this, &SftpSessionPage::maybePromptChangedRemoteFiles);
    });

    view->onUrlsDropped = [this](const QList<QUrl> &urls, const QUrl &destination) {
        uploadUrls(urls, destination);
    };
    connect(m_backAction, &QAction::triggered, this, &SftpSessionPage::goBack);
    connect(m_forwardAction, &QAction::triggered, this, &SftpSessionPage::goForward);
    connect(m_upAction, &QAction::triggered, this, &SftpSessionPage::goUp);
    connect(m_homeAction, &QAction::triggered, this, &SftpSessionPage::goHome);
    connect(m_refreshAction, &QAction::triggered, this, &SftpSessionPage::refresh);
    connect(m_uploadAction, &QAction::triggered, this, &SftpSessionPage::uploadFiles);
    connect(m_copyAction, &QAction::triggered, this, &SftpSessionPage::copySelected);
    connect(m_cutAction, &QAction::triggered, this, &SftpSessionPage::cutSelected);
    connect(m_pasteAction, &QAction::triggered, this, &SftpSessionPage::pasteClipboard);
    connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, [this] { updateActions(); });
    connect(m_view, &QTableView::doubleClicked, this, &SftpSessionPage::openSelected);
    connect(m_view, &QWidget::customContextMenuRequested, this, &SftpSessionPage::showContextMenu);
    m_view->installEventFilter(this);
    m_view->viewport()->installEventFilter(this);
    toolbar->installEventFilter(this);
    m_address->installEventFilter(this);
    connect(m_address, &QLineEdit::returnPressed, this, [this] {
        const QString text = m_address->text().trimmed();
        if (text.isEmpty()) return;
        if (text == QStringLiteral("~") || text == QStringLiteral("~/")) {
            goHome();
            return;
        }
        QUrl target;
        if (text.startsWith('/')) {
            target = m_currentUrl;
            target.setPath(text);
        } else {
            target = QUrl::fromUserInput(text);
        }
        if (target.scheme().compare(remoteScheme(), Qt::CaseInsensitive) != 0) {
            QMessageBox::warning(this, tr("无效地址"),
                                 tr("这里只接受 %1:// 地址或远端绝对路径。").arg(remoteScheme()));
            return;
        }
        target.setPassword({});
        loadUrl(target);
    });
}

void SftpSessionPage::setupDirectoryTools(QToolBar *toolbar, QVBoxLayout *root)
{
    auto *places = toolbar->addAction(WorkspaceIcons::icon(Glyph::Star), tr("常用目录"));
    places->setObjectName(QStringLiteral("sftpPlaces"));
    places->setToolTip(tr("本标签的常用目录和上级路径（Ctrl+Shift+B）"));
    auto *locations = new QMenu(toolbar);
    locations->setObjectName(QStringLiteral("sftpPlacesMenu"));
    places->setMenu(locations);
    connect(locations, &QMenu::aboutToShow, this, [this, locations] { populatePlaces(locations); });
    if (auto *button = qobject_cast<QToolButton *>(toolbar->widgetForAction(places))) {
        button->setAccessibleName(tr("常用目录"));
        button->setPopupMode(QToolButton::InstantPopup);
    }
    auto *showPlaces = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+B")), this);
    showPlaces->setContext(Qt::WidgetWithChildrenShortcut);
    connect(showPlaces, &QShortcut::activated, this, [this, locations] {
        locations->popup(m_address->mapToGlobal(QPoint(0, m_address->height())));
    });
    auto *pin = new QShortcut(QKeySequence(QStringLiteral("Ctrl+D")), this);
    pin->setContext(Qt::WidgetWithChildrenShortcut);
    connect(pin, &QShortcut::activated, this, &SftpSessionPage::togglePlace);

    m_copyPath = toolbar->addAction(WorkspaceIcons::icon(Glyph::Copy), tr("复制当前目录路径"));
    m_copyPath->setObjectName(QStringLiteral("sftpCopyDirectoryPath"));
    m_copyPath->setIconText(tr("复制路径"));
    m_copyPath->setEnabled(false);
    if (auto *button = qobject_cast<QToolButton *>(toolbar->widgetForAction(m_copyPath)))
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(m_copyPath, &QAction::triggered, this, [this] {
        const auto path = currentDirectoryPath();
        if (path.isEmpty()) return;
        QApplication::clipboard()->setText(path);
        setStatus(tr("已复制当前目录路径"));
    });
    m_filterAction = toolbar->addAction(WorkspaceIcons::icon(Glyph::Search), tr("筛选"));
    m_filterAction->setObjectName(QStringLiteral("sftpToggleFilter"));
    m_filterAction->setToolTip(tr("按名称筛选当前目录（Ctrl+F）"));
    m_filterAction->setCheckable(true);
    if (auto *button = qobject_cast<QToolButton *>(toolbar->widgetForAction(m_filterAction)))
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    auto *find = new QShortcut(QKeySequence::Find, this);
    find->setContext(Qt::WidgetWithChildrenShortcut);
    connect(find, &QShortcut::activated, this, &SftpSessionPage::showFileFilter);

    auto *filterBar = new QWidget(this);
    auto *filterLayout = new QHBoxLayout(filterBar);
    filterLayout->setContentsMargins(10, 4, 10, 5);
    m_filter = new QLineEdit(filterBar);
    WorkspaceChrome::field(m_filter);
    m_filter->setObjectName(QStringLiteral("sftpNameFilter"));
    m_filter->setAccessibleName(tr("按名称筛选当前目录"));
    m_filter->setPlaceholderText(tr("筛选当前目录中的名称"));
    m_filter->setClearButtonEnabled(true);
    m_filter->setTextMargins(5, 0, 5, 0);
    m_filter->setMinimumHeight(qMax(32, m_filter->fontMetrics().height() + 10));
    m_filter->installEventFilter(this);
    filterLayout->addWidget(m_filter, 1);
    m_filterSummary = new QLabel(filterBar);
    m_filterSummary->setObjectName(QStringLiteral("sftpFilterSummary"));
    m_filterSummary->setToolTip(tr("匹配数 / 当前目录已读取的项目数"));
    filterLayout->addWidget(m_filterSummary);
    auto *closeFilter = new QToolButton(filterBar);
    closeFilter->setAutoRaise(true);
    closeFilter->setIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton));
    closeFilter->setAccessibleName(tr("关闭筛选"));
    closeFilter->setToolTip(tr("清除并关闭筛选（Esc）"));
    filterLayout->addWidget(closeFilter);
    root->addWidget(filterBar);
    filterBar->hide();
    connect(closeFilter, &QToolButton::clicked, this, [this] { m_filterAction->setChecked(false); });
    connect(m_filterAction, &QAction::toggled, this, [this, filterBar](bool visible) {
        filterBar->setVisible(visible);
        if (visible) {
            updateFilterSummary();
            m_filter->setFocus();
        } else {
            m_filter->clear();
            m_view->setFocus();
        }
    });
}

void SftpSessionPage::setupFileDetails(QVBoxLayout *root)
{
    // A selection inspector, not a second file open: use only the listing metadata.
    m_editText = new QAction(WorkspaceIcons::icon(Glyph::Edit), tr("编辑文本…"), this);
    m_editText->setObjectName(QStringLiteral("sftpEditText"));
    m_editText->setShortcut(QKeySequence(Qt::Key_F4));
    m_editText->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_editText->setEnabled(false);
    m_view->addAction(m_editText);
    connect(m_editText, &QAction::triggered, this, &SftpSessionPage::editSelectedText);
    m_detailsAction = new QAction(QIcon::fromTheme("document-properties"), tr("属性"), this);
    m_detailsAction->setObjectName(QStringLiteral("sftpToggleDetails"));
    m_detailsAction->setToolTip(tr("查看所选项目的属性（Alt+Enter）"));
    m_detailsAction->setCheckable(true);
    m_detailsAction->setEnabled(false);
    m_details = new QWidget(this);
    m_details->setObjectName(QStringLiteral("sftpDetails"));
    m_details->setBackgroundRole(QPalette::AlternateBase);
    m_details->setAutoFillBackground(true);
    auto *row = new QHBoxLayout(m_details);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(0);
    auto *accent = new QWidget(m_details);
    accent->setBackgroundRole(QPalette::Highlight);
    accent->setAutoFillBackground(true);
    accent->setFixedWidth(3);
    row->addWidget(accent);
    auto *detailLayout = new QVBoxLayout;
    row->addLayout(detailLayout, 1);
    detailLayout->setContentsMargins(11, 8, 14, 8);
    detailLayout->setSpacing(3);
    m_detailName = new QLabel(m_details);
    m_detailName->setObjectName(QStringLiteral("sftpDetailName"));
    m_detailName->setTextFormat(Qt::PlainText);
    m_detailName->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    m_detailName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto titleFont = m_detailName->font();
    titleFont.setBold(true);
    m_detailName->setFont(titleFont);
    detailLayout->addWidget(m_detailName);
    m_detailSummary = new QLabel(m_details);
    m_detailSummary->setObjectName(QStringLiteral("sftpDetailSummary"));
    m_detailSummary->setTextFormat(Qt::PlainText);
    m_detailSummary->setWordWrap(true);
    m_detailSummary->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    detailLayout->addWidget(m_detailSummary);
    m_detailPath = new QLineEdit(m_details);
    m_detailPath->setObjectName(QStringLiteral("sftpDetailPath"));
    m_detailPath->setAccessibleName(tr("所选项目路径"));
    m_detailPath->setReadOnly(true);
    m_detailPath->setFrame(false);
    m_detailPath->setBackgroundRole(QPalette::AlternateBase);
    detailLayout->addWidget(m_detailPath);
    root->addWidget(m_details);
    m_details->hide();
    connect(m_detailsAction, &QAction::toggled, this, &SftpSessionPage::updateFileDetails);
}

QUrl SftpSessionPage::profileUrl(const RemminaProfile &profile)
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
    }
    QUrl url;
    url.setScheme(profile.protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0
                      ? QStringLiteral("ftp") : QStringLiteral("sftp"));
    url.setHost(host);
    if (!profile.username.isEmpty()) url.setUserName(profile.username);
    if (port > 0) url.setPort(port);
    return url;
}

QByteArray SftpSessionPage::savedPassword() const
{
    // Agent-created tabs only use the checked asynchronous lookup below.
    if (m_agentOrigin || m_passwordLoaded) return m_cachedPassword;
    m_passwordLoaded = true;
    if (m_profile.filePath.isEmpty() || !needsPassword()) return {};

    const QString helper = askpassHelperPath();
    if (!QFileInfo::exists(helper)) return {};

    QProcess process;
    auto env = credentialEnvironment(m_profile.filePath, m_agentOrigin);
    env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QStringLiteral("password"));
    process.setProcessEnvironment(env);
    process.start(helper, {QStringLiteral("--lookup")});
    if (!process.waitForStarted(3000)) return {};
    if (!process.waitForFinished(5000) || process.exitCode() != 0) return {};
    m_cachedPassword = process.readAllStandardOutput();
    return m_cachedPassword;
}

QUrl SftpSessionPage::authenticatedUrl(const QUrl &url) const
{
    QUrl result = url;
    if (result.userName().isEmpty() && !m_profile.username.isEmpty())
        result.setUserName(m_profile.username);
    const QByteArray password = savedPassword();
    if (!password.isEmpty()) result.setPassword(QString::fromUtf8(password));
    return SftpAuthScope::workerUrl(result, m_profile.sshAuth, RemminaQtSshAgent::hasPrivateAgent(), m_profile.proxy, m_routeScope);
}

void SftpSessionPage::setStatus(const QString &status)
{
    emit statusChanged(status);
}

QUrl SftpSessionPage::childUrl(const QString &name) const
{
    QUrl child = m_currentUrl;
    QString path = child.path();
    if (!path.endsWith('/')) path += '/';
    child.setPath(path + name);
    child.setPassword({});
    return child;
}

void SftpSessionPage::showFileFilter()
{
    m_filterAction->setChecked(true);
    m_filter->setFocus();
    m_filter->selectAll();
}

void SftpSessionPage::updateFilterSummary()
{
    if (!m_filterAction->isChecked()) return;
    const auto count = tr("%1 / %2").arg(m_filtered->rowCount()).arg(m_model->rowCount());
    m_filterSummary->setText(m_showingCachedDirectory ? tr("缓存 · %1").arg(count) : count);
}

QString SftpSessionPage::currentDirectoryPath() const
{
    // Do not copy unsubmitted address-bar text, account details or a guessed home.
    if (!m_currentUrl.isValid() || m_currentUrl != m_verifiedListing || m_listingJob) return {};
    const auto path = m_currentUrl.path();
    return path.startsWith(QLatin1Char('/')) ? path : QString();
}

QUrl SftpSessionPage::directoryPreviewRoot() const
{
    const auto path = currentDirectoryPath();
    if (m_address->isModified() || m_showingCachedDirectory || m_profile.username.isEmpty() ||
        m_profile.protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) != 0 ||
        m_currentUrl.adjusted(QUrl::RemovePath) != profileUrl(m_profile) ||
        !SshDirectoryReport::validPath(path))
        return {};
    const auto root = m_currentUrl.adjusted(QUrl::StripTrailingSlash);
    if (agentFileAccessAllowed() && root != m_agentRoot.adjusted(QUrl::StripTrailingSlash))
        return {};
    return root;
}

QString SftpSessionPage::directoryPreviewSummary(const QString &path) const
{
    // Do not turn terminal output into URL navigation, even after a prefix
    // check: a component could be a symlink. Only read fresh successful
    // listings from this tab and walk exact, unambiguous directory entries.
    auto location = directoryPreviewRoot();
    if (!location.isValid() || !SshDirectoryReport::validPath(path)) return {};
    const auto root = location.path();
    if (root.isEmpty() || (path != root && root != QStringLiteral("/") && !path.startsWith(root + u'/')))
        return {};
    const auto parts = path.mid(root.size()).split(u'/', Qt::SkipEmptyParts);
    if (parts.size() > m_directoryCache.size()) return {};
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const auto freshListing = [&](QUrl url) -> const CachedDirectory * {
        auto it = m_directoryCache.constFind(url.toString(QUrl::RemovePassword));
        if (url.path() != QStringLiteral("/")) {
            url.setPath(url.path() + u'/', QUrl::DecodedMode);
            const auto withSlash = m_directoryCache.constFind(url.toString(QUrl::RemovePassword));
            if (it == m_directoryCache.cend()) it = withSlash;
            else if (withSlash != m_directoryCache.cend()) return nullptr; // ambiguous snapshots
        }
        if (it == m_directoryCache.cend() || !it->directListing ||
            it->savedAtMs > now || now - it->savedAtMs >= 15000)
            return nullptr;
        return &it.value();
    };
    for (const auto &part : parts) {
        const auto *parent = freshListing(location);
        if (!parent) return {};
        bool matched = false;
        for (const auto &item : parent->items) {
            if (item.name != part) continue;
            if (matched || !item.verifiedName || item.link || !item.directory) return {};
            matched = true;
        }
        if (!matched) return {};
        auto next = location.path();
        if (!next.endsWith(u'/')) next += u'/';
        location.setPath(next + part, QUrl::DecodedMode);
    }

    const auto *snapshot = freshListing(location);
    if (!snapshot) return {};
    QStringList names;
    for (const auto &item : snapshot->items) {
        if (names.size() >= 4) break;
        if (!item.verifiedName || item.link || item.name.startsWith(u'.') ||
            item.name.contains(u'/') || !SshDirectoryReport::validPath(u'/' + item.name))
            continue;
        names << (item.directory ? item.name + u'/' : item.name);
    }
    const auto count = tr("%1 项").arg(snapshot->items.size());
    return names.isEmpty() ? count : count + QStringLiteral("  ·  ") + names.join(QStringLiteral("   "));
}

void SftpSessionPage::updateFileDetails()
{
    const auto selection = m_view->selectionModel()->selectedRows(0);
    const bool single = selection.size() == 1;
    m_editText->setEnabled(editableTextUrl().isValid());
    m_detailsAction->setEnabled(single);
    if (!single || !m_detailsAction->isChecked()) {
        if (!single) m_detailsAction->setChecked(false);
        m_details->hide();
        m_detailName->clear();
        m_detailSummary->clear();
        m_detailPath->clear();
        return;
    }

    const auto entry = selection.constFirst();
    const auto directory = entry.data(DirectoryRole).toBool();
    const auto bytes = entry.data(SizeRole).toLongLong();
    const auto modified = entry.data(ModifiedRole).toLongLong();
    const auto permissions = entry.data(PermissionsRole).toLongLong();
    const auto unavailable = QStringLiteral("—");
    const auto kind = entry.data(LinkRole).toBool() ? tr("符号链接") : directory ? tr("文件夹") : tr("文件");
    const auto size = directory || bytes < 0 ? unavailable : tr("%1 字节").arg(QLocale().toString(bytes));
    const auto time = modified > 0 ? QDateTime::fromSecsSinceEpoch(modified).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                                   : unavailable;
    const auto mode = permissions < 0 ? unavailable : QStringLiteral("%1").arg(permissions & 07777, 4, 8, QLatin1Char('0'));
    m_detailName->setText(entry.data().toString());
    m_detailSummary->setText(tr("%1  ·  大小 %2  ·  修改 %3  ·  权限 %4").arg(kind, size, time, mode));
    const auto path = currentDirectoryPath().isEmpty() ? QString() : entry.data(UrlRole).toUrl().path();
    m_detailPath->setText(path);
    m_detailPath->setVisible(!path.isEmpty());
    m_details->show();
}

void SftpSessionPage::setListingLoading(bool loading)
{
    m_listingProgress->setVisible(loading);
    auto *view = static_cast<DropTableView *>(m_view);
    if (loading) {
        m_listingNotice->hide();
        view->setListingState(QStringLiteral("loading"));
    } else
        view->setListingState(m_model->rowCount() == 0 ? QStringLiteral("empty")
                                                       : QStringLiteral("ready"));
}

void SftpSessionPage::showListingFailure(const QString &message)
{
    m_listingProgress->hide();
    m_view->setSortingEnabled(true);
    static_cast<DropTableView *>(m_view)->setListingState(
        m_model->rowCount() ? QStringLiteral("ready") : QStringLiteral("error"));
    QString note = message;
    if (m_model->rowCount()) {
        note += m_showingCachedDirectory
            ? tr("。当前显示上次缓存，可能已过时。")
            : tr("。当前仅显示已收到的项目，列表可能不完整。");
    }
    m_listingNoticeText->setText(note);
    m_listingNotice->show();
    setStatus(note);
    updateActions();
}

void SftpSessionPage::appendDirectoryEntries(const QVector<DirectoryEntry> &entries)
{
    static const QIcon folderIcon = WorkspaceIcons::icon(Glyph::Folder);
    static const QIcon fileIcon = WorkspaceIcons::icon(Glyph::Document);
    for (const DirectoryEntry &entry : entries) {
        const QUrl child = childUrl(entry.name);
        auto *nameItem = new QStandardItem(entry.directory ? folderIcon : fileIcon, entry.name);
        nameItem->setData(child, UrlRole);
        nameItem->setData(entry.directory, DirectoryRole);
        nameItem->setData(entry.size, SizeRole);
        nameItem->setData(entry.modified, ModifiedRole);
        nameItem->setData(entry.permissions, PermissionsRole);
        nameItem->setData(entry.link, LinkRole);
        const QString sizeText = entry.directory || entry.size < 0
            ? QStringLiteral("—") : QLocale().formattedDataSize(entry.size);
        auto *sizeItem = new QStandardItem(sizeText);
        const QString modifiedText = entry.modified > 0
            ? QDateTime::fromSecsSinceEpoch(entry.modified).toString(QStringLiteral("yyyy-MM-dd HH:mm"))
            : QString();
        auto *timeItem = new QStandardItem(modifiedText);

        // KIO already supplied this metadata; hovering must not trigger an
        // additional remote stat. Escape untrusted remote names for rich text.
        QString tooltip = QStringLiteral("<b>%1</b><br/>%2")
            .arg(entry.name.toHtmlEscaped(), entry.directory ? tr("文件夹") : tr("文件"));
        // UDS_SIZE on directories is not their total contents size.
        if (!entry.directory && entry.size >= 0)
            tooltip += QStringLiteral("<br/>%1: %2")
                .arg(tr("大小"), sizeText.toHtmlEscaped());
        if (!modifiedText.isEmpty())
            tooltip += QStringLiteral("<br/>%1: %2")
                .arg(tr("修改时间"), modifiedText.toHtmlEscaped());
        for (QStandardItem *item : {nameItem, sizeItem, timeItem})
            item->setToolTip(tooltip);
        m_model->appendRow({nameItem, sizeItem, timeItem});
    }
}

void SftpSessionPage::loadUrl(const QUrl &url, bool addHistory)
{
    m_verifiedListing = QUrl{};
    if (!url.isValid() || (url.host().isEmpty() && !url.isLocalFile())) return;
    QUrl clean = url.adjusted(QUrl::NormalizePathSegments);
    clean.setPassword({});
    if (addHistory && m_currentUrl.isValid() && m_currentUrl != clean) {
        m_history.append(m_currentUrl);
        m_forwardHistory.clear();
    }

    // Kill stale jobs: their late redirections/entries must never replace a
    // newer navigation. An outstanding credential lookup is shared instead.
    ++m_listingGeneration;
    if (m_listingJob) {
        auto *previous = m_listingJob.data();
        m_listingJob.clear();
        previous->kill(KJob::Quietly);
    }
    // Refresh and Retry should probe the normal data connection again.
    if (m_currentUrl == clean) m_preferFtpStat = false;
    else m_filterAction->setChecked(false);
    m_currentUrl = clean;
    m_address->setText(m_homeUrl.isValid() && m_currentUrl == m_homeUrl
        ? QStringLiteral("~/")
        : m_currentUrl.toDisplayString(QUrl::RemovePassword));
    m_view->setSortingEnabled(false);
    m_view->selectionModel()->clear();
    m_model->removeRows(0, m_model->rowCount());
    m_filtered->sort(-1);
    m_receivedDirectoryEntries.clear();
    m_showingCachedDirectory = false;

    auto found = m_directoryCache.find(m_currentUrl.toString(QUrl::RemovePassword));
    if (found != m_directoryCache.end()) found->directListing = false;
    if (found != m_directoryCache.cend() &&
        QDateTime::currentMSecsSinceEpoch() - found->savedAtMs < 15000) {
        appendDirectoryEntries(found->items);
        m_showingCachedDirectory = true;
    }
    setListingLoading(true);
    setStatus(tr("正在读取 %1 …").arg(m_currentUrl.host()));
    updateActions();
    requestDirectoryListing();
}

void SftpSessionPage::promptForPrivateKey()
{
    if (m_keyChoiceDialog) return;
    auto *dialog = new QDialog(window());
    m_keyChoiceDialog = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName(QStringLiteral("flpylinkSftpKeyChoice"));
    dialog->setWindowTitle(tr("FlpyLink · 选择 SFTP 私钥"));
    dialog->setWindowModality(Qt::WindowModal);
    auto *layout = new QVBoxLayout(dialog);
    auto *label = new QLabel(tr("「%1」没有指定 SSH 私钥。请选择此连接使用的本地私钥，而不是 .pub 公钥。")
        .arg(m_profile.name.isEmpty() ? m_profile.server : m_profile.name), dialog);
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    layout->addWidget(label);
    auto *row = new QHBoxLayout;
    auto *path = new QLineEdit(dialog);
    path->setObjectName(QStringLiteral("sftpPrivateKeyPath"));
    path->setPlaceholderText(tr("本地 SSH 私钥路径"));
    row->addWidget(path);
    auto *browse = new QPushButton(tr("浏览…"), dialog);
    row->addWidget(browse);
    layout->addLayout(row);
    connect(browse, &QPushButton::clicked, dialog, [dialog, path] {
        auto *picker = new QFileDialog(dialog, QObject::tr("选择本地 SSH 私钥"),
                                       QDir::homePath() + QStringLiteral("/.ssh"));
        picker->setFileMode(QFileDialog::ExistingFile);
        picker->setAttribute(Qt::WA_DeleteOnClose);
        connect(picker, &QFileDialog::fileSelected, path, &QLineEdit::setText);
        picker->open();
    });
    auto *save = new QCheckBox(tr("将私钥路径保存到这个连接配置"), dialog);
    save->setObjectName(QStringLiteral("saveSftpPrivateKeyPath"));
    save->setEnabled(!m_profile.filePath.isEmpty());
    save->setChecked(save->isEnabled());
    layout->addWidget(save);
    auto *error = new QLabel(dialog);
    error->setWordWrap(true);
    layout->addWidget(error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [dialog, path, error] {
        const QString selected = sftpPrivateKeyPath(path->text());
        if (selected.isEmpty() || selected.endsWith(QStringLiteral(".pub")) ||
            selected.contains(QLatin1Char('\r')) || selected.contains(QLatin1Char('\n'))) {
            error->setText(QObject::tr("请选择一个可读取的本地 SSH 私钥文件。"));
            return;
        }
        dialog->accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(dialog, &QDialog::finished, this, [this, path, save](int result) {
        m_keyChoiceDialog.clear();
        const QString selected = result == QDialog::Accepted ? sftpPrivateKeyPath(path->text()) : QString{};
        if (selected.isEmpty() || selected.endsWith(QStringLiteral(".pub")) ||
            selected.contains(QLatin1Char('\r')) || selected.contains(QLatin1Char('\n'))) {
            showListingFailure(tr("尚未选择 SFTP 私钥"));
            return;
        }
        m_profile.sshPrivateKey = selected;
        m_chosenKeyPending = true;
        m_saveChosenKey = save->isChecked() && save->isEnabled();
        requestDirectoryListing();
    });
    setStatus(tr("等待选择此连接使用的 SSH 私钥…"));
    dialog->open();
}

bool SftpSessionPage::saveChosenPrivateKey()
{
    ProfileDocument document;
    // Do not overwrite another open editor's identity choice, or save to a
    // profile that no longer describes the connection displayed in this tab.
    if (!document.load(m_profile.filePath) ||
        document.value(QStringLiteral("protocol")).compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) != 0 ||
        document.value(QStringLiteral("ssh_auth")).toInt() != 1 ||
        document.value(QStringLiteral("server")) != m_profile.server ||
        document.value(QStringLiteral("username")) != m_profile.username ||
        !document.value(QStringLiteral("ssh_privatekey")).trimmed().isEmpty())
        return false;
    document.setValue(QStringLiteral("ssh_privatekey"), m_profile.sshPrivateKey);
    return document.save();
}

bool SftpSessionPage::preparePrivateKeyForListing()
{
    if (m_currentUrl.scheme() != QStringLiteral("sftp") || m_profile.sshAuth != 1)
        return false;
    if (m_profile.sshPrivateKey.trimmed().isEmpty()) {
        if (m_agentOrigin)
            showListingFailure(tr("请先在连接配置中指定 SFTP 私钥。"));
        else
            promptForPrivateKey();
        return true;
    }
    if (m_keyUnlockProcess) return true;

    const QString keyPath = sftpPrivateKeyPath(m_profile.sshPrivateKey);
    const QByteArray scope = sftpPassphraseStorageKey(keyPath);
    // KIO's worker must inherit the same socket the unlock process uses.
    const QByteArray socket = RemminaQtSshAgent::socketForSshChild(1);
    const QString sshAdd = QStandardPaths::findExecutable(QStringLiteral("ssh-add"));
    if (!RemminaQtSshAgent::hasPrivateAgent() || scope.isEmpty() || socket.isEmpty() || sshAdd.isEmpty()) {
        showListingFailure(tr("无法读取配置的 SSH 私钥，或 FlpyLink 专用 SSH agent 未启动。"));
        return true;
    }
    if (qgetenv("SSH_AUTH_SOCK") != socket) {
        showListingFailure(tr("当前有密码模式的 SFTP 标签页。关闭它后重新打开本私钥标签页。"));
        return true;
    }
    if (!m_chosenKeyPending && m_verifiedKeyScope == scope && m_keyAgentSocket == socket) return false;

    m_verifiedKeyScope.clear();
    m_keyUnlockScope = scope;
    m_keyAgentSocket = socket;
    runKeyCheck(sshAdd, keyPath, true);
    return true;
}

bool SftpSessionPage::keyContextUnchanged() const
{
    return RemminaQtSshAgent::hasPrivateAgent() &&
           RemminaQtSshAgent::socketForSshChild(1) == m_keyAgentSocket &&
           qgetenv("SSH_AUTH_SOCK") == m_keyAgentSocket &&
           sftpPassphraseStorageKey(m_profile.sshPrivateKey) == m_keyUnlockScope;
}

void SftpSessionPage::runKeyCheck(const QString &sshAdd, const QString &keyPath, bool probe)
{
    auto env = credentialEnvironment(m_profile.filePath, m_agentOrigin || probe);
    env.insert(QStringLiteral("SSH_AUTH_SOCK"), QString::fromLocal8Bit(m_keyAgentSocket));
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    if (probe) {
        env.remove(QStringLiteral("SSH_ASKPASS"));
        env.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("never"));
    } else {
        const auto helper = askpassHelperPath();
        if (!QFileInfo::exists(helper) || (!m_agentOrigin && !startKeyUnlockServer())) {
            finishKeyUnlock(false);
            return;
        }
        env.insert(QStringLiteral("SSH_ASKPASS"), helper);
        env.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
        env.insert(QStringLiteral("REMMINA_QT_SFTP_PASSPHRASE_KEY"), QString::fromLatin1(m_keyUnlockScope));
        if (!m_agentOrigin) {
            env.insert(QStringLiteral("REMMINA_QT_ASKPASS_SOCKET"), m_keyUnlockServer->fullServerName());
            env.insert(QStringLiteral("REMMINA_QT_ASKPASS_TOKEN"), QString::fromLatin1(m_keyUnlockToken));
            env.remove(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"));
        }
    }

    auto *process = new QProcess(this);
    m_keyUnlockProcess = process;
    process->setProcessEnvironment(env);
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    const auto done = [this, process, probe, sshAdd, keyPath](bool success) {
        if (m_keyUnlockProcess != process) return;
        if (probe && !success && keyContextUnchanged()) {
            // An absent identity or unsupported key format uses the existing
            // key-scoped unlock path. Never try a generic SSH passphrase here.
            m_keyUnlockProcess.clear();
            process->deleteLater();
            runKeyCheck(sshAdd, keyPath, false);
            return;
        }
        finishKeyUnlock(success);
    };
    connect(process, &QProcess::finished, this, [done](int code, QProcess::ExitStatus status) {
        done(code == 0 && status == QProcess::NormalExit);
    });
    connect(process, &QProcess::errorOccurred, this, [done](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) done(false);
    });
    QTimer::singleShot(probe ? 3000 : 125000, process, [process] {
        if (process->state() != QProcess::NotRunning) process->kill();
    });
    if (probe) {
        // SSH may already have loaded this identity via AddKeysToAgent.
        // Test the public identity embedded in the configured OpenSSH file.
        // Giving -T the original pathname would let a stale .pub take precedence.
        setStatus(tr("正在检查 SSH 会话中已解锁的私钥…"));
        process->setStandardInputFile(keyPath);
        process->start(sshAdd, {QStringLiteral("-T"), QStringLiteral("/dev/stdin")});
    } else {
        setStatus(tr("正在解锁此 SFTP 配置的 SSH 私钥…"));
        process->start(sshAdd, {QStringLiteral("-q"), keyPath});
    }
}

bool SftpSessionPage::startKeyUnlockServer()
{
    auto *server = new QLocalServer(this);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    m_keyUnlockToken = QUuid::createUuid().toByteArray(QUuid::Id128);
    const QString name = QStringLiteral("flpylink-sftp-") + QString::fromLatin1(m_keyUnlockToken);
    if (!server->listen(name)) {
        server->deleteLater();
        m_keyUnlockToken.clear();
        showListingFailure(tr("无法启动 SSH 私钥解锁对话。"));
        return false;
    }
    m_keyUnlockServer = server;
    connect(server, &QLocalServer::newConnection, this, [this, server] {
        while (server->hasPendingConnections()) {
            auto *client = server->nextPendingConnection();
            connect(client, &QLocalSocket::disconnected, client, &QObject::deleteLater);
            connect(client, &QLocalSocket::readyRead, this, [this, client] {
                handleKeyUnlockRequest(client);
            });
            if (client->bytesAvailable()) handleKeyUnlockRequest(client);
        }
    });
    return true;
}

void SftpSessionPage::handleKeyUnlockRequest(QLocalSocket *client)
{
    if (client->property("answered").toBool()) return;
    QByteArray request = client->property("request").toByteArray() + client->readAll();
    if (request.size() > 4096) { client->disconnectFromServer(); return; }
    const auto json = QJsonDocument::fromJson(request);
    if (!json.isObject()) { client->setProperty("request", request); return; }
    client->setProperty("answered", true);
    const auto message = json.object();
    const QString prompt = message.value(QStringLiteral("prompt")).toString();
    if (message.value(QStringLiteral("token")).toString().toLatin1() != m_keyUnlockToken ||
        !prompt.contains(QStringLiteral("passphrase"), Qt::CaseInsensitive) || m_keyUnlockDialog) {
        client->disconnectFromServer();
        return;
    }
    // A cached or previously entered phrase may have failed to unlock this key.
    m_keyUnlockRemember.fill('\0');
    m_keyUnlockRemember.clear();
    auto *dialog = new QDialog(window());
    m_keyUnlockDialog = dialog;
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName(QStringLiteral("flpylinkSftpKeyUnlock"));
    dialog->setWindowTitle(tr("FlpyLink · 解锁 SFTP 私钥"));
    dialog->setWindowModality(Qt::WindowModal);
    auto *layout = new QVBoxLayout(dialog);
    auto *label = new QLabel(prompt.contains(QStringLiteral("bad passphrase"), Qt::CaseInsensitive)
        ? tr("私钥口令不正确，请重试。") : tr("此 SFTP 连接需要解锁本地 SSH 私钥。"), dialog);
    label->setWordWrap(true);
    layout->addWidget(label);
    auto *secret = new QLineEdit(dialog);
    secret->setObjectName(QStringLiteral("sshSecretInput"));
    secret->setEchoMode(QLineEdit::Password);
    secret->setMaxLength(1024);
    layout->addWidget(secret);
    auto *remember = new QCheckBox(tr("记住此私钥口令（存入系统安全凭据库）"), dialog);
    remember->setObjectName(QStringLiteral("rememberKeyPassphrase"));
    remember->setEnabled(!m_profile.filePath.isEmpty() && (!m_chosenKeyPending || m_saveChosenKey));
    layout->addWidget(remember);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(secret, &QLineEdit::returnPressed, dialog, &QDialog::accept);
    QPointer<QLocalSocket> pending(client);
    connect(dialog, &QDialog::finished, this, [this, pending, secret, remember](int result) {
        m_keyUnlockDialog.clear();
        QByteArray value = result == QDialog::Accepted ? secret->text().toUtf8() : QByteArray{};
        const bool ok = pending && !value.isEmpty();
        if (ok && remember->isChecked() && remember->isEnabled()) m_keyUnlockRemember = value;
        if (pending) {
            // The helper must never persist an unverified passphrase. Store
            // only after ssh-add reports that it decrypted the configured key.
            const QJsonObject answer{
                {QStringLiteral("accepted"), ok},
                {QStringLiteral("remember"), false},
                {QStringLiteral("value"), QString::fromLatin1(value.toBase64())},
            };
            pending->write(QJsonDocument(answer).toJson(QJsonDocument::Compact));
            pending->disconnectFromServer();
        }
        value.fill('\0');
        secret->clear();
    });
    connect(client, &QLocalSocket::disconnected, dialog, [dialog] {
        if (dialog->isVisible()) dialog->reject();
    });
    dialog->open();
    secret->setFocus();
}

void SftpSessionPage::rememberUnlockedKey(const QByteArray &value)
{
    if (m_profile.filePath.isEmpty() || value.isEmpty()) return;
    auto *store = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), m_profile.filePath);
    env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QString::fromLatin1(m_keyUnlockScope));
    store->setProcessEnvironment(env);
    store->setStandardOutputFile(QProcess::nullDevice());
    store->setStandardErrorFile(QProcess::nullDevice());
    auto report = [this, store](bool success) {
        if (!success) {
            auto *dialog = new QMessageBox(QMessageBox::Warning, tr("未能记住 SFTP 私钥口令"),
                tr("私钥已解锁，但系统凭据库未确认保存。本次连接可以继续。"),
                QMessageBox::Ok, window());
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->open();
        }
        store->deleteLater();
    };
    connect(store, &QProcess::started, this, [store, secret = value]() mutable {
        store->write(secret);
        store->closeWriteChannel();
        secret.fill('\0');
        secret.clear();
    });
    connect(store, &QProcess::finished, this, [report](int code, QProcess::ExitStatus status) {
        report(code == 0 && status == QProcess::NormalExit);
    });
    connect(store, &QProcess::errorOccurred, this, [report](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) report(false);
    });
    store->start(askpassHelperPath(), {QStringLiteral("--store")});
    QTimer::singleShot(30000, store, [store] {
        if (store->state() != QProcess::NotRunning) store->kill();
    });
}

void SftpSessionPage::finishKeyUnlock(bool success)
{
    if (m_keyUnlockDialog) m_keyUnlockDialog->reject();
    if (m_keyUnlockProcess) m_keyUnlockProcess->deleteLater();
    if (m_keyUnlockServer) m_keyUnlockServer->deleteLater();
    m_keyUnlockProcess.clear();
    m_keyUnlockServer.clear();
    m_keyUnlockToken.clear();
    success = success && keyContextUnchanged();
    if (success) m_verifiedKeyScope = m_keyUnlockScope;
    if (success && !m_agentOrigin) {
        const bool pathSaved = !m_chosenKeyPending || (m_saveChosenKey && saveChosenPrivateKey());
        if (pathSaved) {
            rememberUnlockedKey(m_keyUnlockRemember);
        } else if (m_saveChosenKey) {
            auto *dialog = new QMessageBox(QMessageBox::Warning, tr("未能保存 SFTP 私钥路径"),
                tr("此连接配置无法写入或已被其他窗口修改。本次连接可以继续，下次需重新选择私钥。"),
                QMessageBox::Ok, window());
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->open();
        }
    } else if (m_chosenKeyPending) {
        m_profile.sshPrivateKey.clear();
    }
    m_chosenKeyPending = false;
    m_saveChosenKey = false;
    m_keyUnlockRemember.fill('\0');
    m_keyUnlockRemember.clear();
    m_keyUnlockScope.clear();
    if (success) {
        if (!preparePrivateKeyForListing()) beginDirectoryListing(m_listingGeneration);
    } else {
        showListingFailure(tr("SSH 私钥未解锁"));
    }
}

void SftpSessionPage::requestDirectoryListing()
{
#ifdef Q_OS_LINUX
    if (m_currentUrl.scheme() == QStringLiteral("sftp") && m_profile.sshAuth == 2) {
        const auto socket = RemminaQtSshAgent::hasPrivateAgent()
            ? SftpAuthScope::desktopSocket(RemminaQtSshAgent::g_privateSocket)
            : RemminaQtSshAgent::socketForSshChild(2);
        if (!SftpAuthScope::isSocket(socket)) {
            showListingFailure(tr("此连接使用系统 SSH Agent。请启动它后重新打开 FlpyLink，或在配置中选择私钥文件。"));
            return;
        }
    }
#endif
    if (preparePrivateKeyForListing()) return;
    // Avoid blocking the GUI thread on a locked wallet. Other navigation
    // requests reuse this one lookup; only the latest directory is listed.
    if (!m_passwordLoaded && needsPassword() && !m_profile.filePath.isEmpty()) {
        if (m_passwordLookup) return;
        const QString helper = askpassHelperPath();
        if (QFileInfo::exists(helper)) {
            auto *lookup = new QProcess(this);
            m_passwordLookup = lookup;
            auto env = credentialEnvironment(m_profile.filePath, m_agentOrigin);
            env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QStringLiteral("password"));
            lookup->setProcessEnvironment(env);
            auto finished = [this, lookup](bool success) {
                if (m_passwordLookup != lookup) return;
                if (success) m_cachedPassword = lookup->readAllStandardOutput();
                m_passwordLoaded = true;
                m_passwordLookup.clear();
                lookup->deleteLater();
                beginDirectoryListing(m_listingGeneration);
            };
            connect(lookup, &QProcess::finished, this,
                    [finished, lookup](int code, QProcess::ExitStatus status) {
                finished(code == 0 && status == QProcess::NormalExit);
            });
            connect(lookup, &QProcess::errorOccurred, this,
                    [finished](QProcess::ProcessError error) {
                if (error == QProcess::FailedToStart) finished(false);
            });
            lookup->start(helper, {QStringLiteral("--lookup")});
            QTimer::singleShot(6000, lookup, [lookup] {
                if (lookup->state() != QProcess::NotRunning) lookup->kill();
            });
            return;
        }
        m_passwordLoaded = true;
    }
    beginDirectoryListing(m_listingGeneration);
}

bool SftpSessionPage::tryFtpStatListing(quint64 generation)
{
    // Do not forward a saved login across a redirect, or discard a partial LIST.
    if (!isFtpProtocol() || m_cachedPassword.isEmpty() || !m_receivedDirectoryEntries.isEmpty() ||
        m_currentUrl.adjusted(QUrl::RemovePath) != profileUrl(m_profile)) return false;

    auto *job = new FtpStatJob(m_currentUrl, m_cachedPassword, this, m_profile.proxy);
    m_listingJob = job;
    setStatus(m_preferFtpStat ? tr("正在通过 FTP 控制连接读取目录…")
                              : tr("FTP 目录读取失败，正在通过控制连接重试…"));
    connect(job, &KJob::result, this, [this, job, generation] {
        if (generation != m_listingGeneration || m_listingJob != job) return;
        m_listingJob.clear();
        m_preferFtpStat = !job->error();
        if (job->error()) {
            showListingFailure(tr("无法通过 FTP 控制连接读取目录。请重试并检查被动模式端口和网络代理。"));
            return;
        }
        if (m_currentUrl.path().isEmpty()) {
            m_currentUrl.setPath(job->directory);
            m_homeUrl = m_currentUrl;
            m_address->setText(QStringLiteral("~/"));
        }
        // PWD/CWD and a complete STAT response established this directory.
        // Allow explicit grants, but keep these rows out of the KIO cache.
        m_verifiedListing = m_currentUrl;
        m_agentSessionReady = true;
        m_model->removeRows(0, m_model->rowCount());
        m_showingCachedDirectory = false;
        QVector<DirectoryEntry> entries;
        for (const auto &item : job->items)
            entries.append({item.name, item.directory, item.size, 0, -1, item.link, false});
        appendDirectoryEntries(entries);
        m_view->setSortingEnabled(true);
        updateClipboardVisuals();
        setListingLoading(false);
        const auto note = tr("FTP 已通过控制连接列出 %1 个项目。上传和下载仍需数据连接，请检查被动模式端口和网络代理。")
                              .arg(entries.size());
        m_listingNoticeText->setText(note);
        m_listingNotice->show();
        setStatus(note);
        updateActions();
    });
    job->start();
    return true;
}

void SftpSessionPage::beginDirectoryListing(quint64 generation)
{
    if (generation != m_listingGeneration) return;
    // The wallet can become unavailable between the MCP preflight and the
    // asynchronous lookup. Do not retry with a worker's cached login.
    if (m_agentOrigin && needsPassword() && m_cachedPassword.isEmpty()) {
        m_passwordLoaded = false;
        showListingFailure(tr("无法读取已保存的密码，请检查连接配置和凭据库后重试。"));
        return;
    }
    if (m_preferFtpStat && tryFtpStatListing(generation)) return;
    const QUrl requested = m_currentUrl;
    const QString requestKey = requested.toString(QUrl::RemovePassword);
    auto *job = KIO::listDir(
        authenticatedUrl(requested), KIO::HideProgressInfo,
        KIO::ListJob::ListFlag::IncludeHidden);
    if (m_agentOrigin) configureAgentFileJob(job);
    m_listingJob = job;
    // Guard against KIO workers that emit entries but never finish their job.
    // A cached/partially displayed directory stays usable after the deadline.
    QTimer::singleShot(15000, this, [this, job, generation] {
        if (generation != m_listingGeneration || m_listingJob != job) return;
        m_listingJob.clear();
        job->kill(KJob::Quietly);
        if (!tryFtpStatListing(generation)) showListingFailure(tr("远程目录刷新超时"));
    });
    connect(job, &KIO::ListJob::redirection, this,
            [this, job, generation](KIO::Job *, const QUrl &redirected) {
        if (generation != m_listingGeneration || m_listingJob != job) return;
        const auto resolved = SftpAuthScope::publicUrl(redirected.adjusted(QUrl::NormalizePathSegments));
        if (m_currentUrl.path().isEmpty() && !m_homeUrl.isValid())
            m_homeUrl = resolved;
        if (m_currentUrl != resolved) m_filterAction->setChecked(false);
        m_currentUrl = resolved;
        m_address->setText(m_homeUrl.isValid() && m_currentUrl == m_homeUrl
            ? QStringLiteral("~/")
            : m_currentUrl.toDisplayString(QUrl::RemovePassword));
        updateActions();
    });

    connect(job, &KIO::ListJob::entries, this,
            [this, job, generation](KIO::Job *, const KIO::UDSEntryList &entries) {
        if (generation != m_listingGeneration || m_listingJob != job) return;
        QVector<DirectoryEntry> batch;
        batch.reserve(entries.size());
        for (const KIO::UDSEntry &entry : entries) {
            QString name = entry.stringValue(KIO::UDSEntry::UDS_DISPLAY_NAME);
            if (name.isEmpty()) name = entry.stringValue(KIO::UDSEntry::UDS_NAME);
            if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral(".."))
                continue;
            batch.append({name, entry.isDir(),
                          entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1),
                          entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, 0),
                          entry.numberValue(KIO::UDSEntry::UDS_ACCESS, -1), entry.isLink(),
                          name == entry.stringValue(KIO::UDSEntry::UDS_NAME)
                              && entry.contains(KIO::UDSEntry::UDS_FILE_TYPE)
                              && !entry.contains(KIO::UDSEntry::UDS_LINK_DEST)
                              && !entry.contains(KIO::UDSEntry::UDS_URL)});
        }
        if (batch.isEmpty()) return;
        if (m_showingCachedDirectory) {
            m_model->removeRows(0, m_model->rowCount());
            m_showingCachedDirectory = false;
        }
        m_receivedDirectoryEntries += batch;
        appendDirectoryEntries(batch);
        // Entries are already visible: a small indeterminate progress bar adds
        // no information here and can look stuck during KIO post-list cleanup.
        m_listingProgress->hide();
        updateActions();
    });

    connect(job, &KJob::result, this,
            [this, job, generation, requestKey](KJob *finished) {
        if (generation != m_listingGeneration || m_listingJob != job) return;
        m_listingJob.clear();
        if (finished->error()) {
            // The FTP worker can report a stalled data socket as ERR_UNKNOWN.
            if ((finished->error() == KIO::ERR_SERVER_TIMEOUT || finished->error() == KIO::ERR_UNKNOWN ||
                 finished->error() == KIO::ERR_CANNOT_READ) && tryFtpStatListing(generation)) return;
            if (finished->error() == KIO::ERR_ACCESS_DENIED && !isFtpProtocol() &&
                (m_agentOrigin || !m_profile.proxy.isEmpty()))
                showListingFailure(tr("SFTP 访问被拒绝，请检查目录权限和 ~/.ssh/known_hosts 中的主机密钥。"));
            else
                showListingFailure(tr("读取失败：%1").arg(listingErrorHint(finished->error())));
            return;
        }
        if (m_showingCachedDirectory) {
            // A remote directory may have become empty since the cached view.
            m_model->removeRows(0, m_model->rowCount());
            m_showingCachedDirectory = false;
        }
        m_verifiedListing = m_currentUrl;
        m_agentSessionReady = true;
        CachedDirectory saved{m_receivedDirectoryEntries, QDateTime::currentMSecsSinceEpoch()};
        const QString resolvedKey = m_currentUrl.toString(QUrl::RemovePassword);
        saved.directListing = requestKey == resolvedKey && !job->redirectionUrl().isValid();
        if (m_directoryCache.size() >= 12 && !m_directoryCache.contains(resolvedKey))
            m_directoryCache.erase(m_directoryCache.begin());
        m_directoryCache.insert(resolvedKey, saved);
        if (requestKey != resolvedKey) m_directoryCache.remove(requestKey);
        m_view->setSortingEnabled(true);
        updateClipboardVisuals();
        setListingLoading(false);
        setStatus(m_model->rowCount() == 0
            ? tr("此文件夹为空 — 0 个项目")
            : tr("%1 个项目 — 双击文件会由 FlpyLink 下载后打开")
                  .arg(m_model->rowCount()));
        updateActions();
    });
}

void SftpSessionPage::refresh()
{
    m_directoryCache.remove(m_currentUrl.toString(QUrl::RemovePassword));
    loadUrl(m_currentUrl, false);
}

void SftpSessionPage::goHome()
{
    loadUrl(m_homeUrl.isValid() ? m_homeUrl : profileUrl(m_profile));
}

QUrl SftpSessionPage::currentPlace() const
{
    const auto path = currentDirectoryPath();
    if (path.isEmpty() || m_showingCachedDirectory || m_address->isModified() ||
        m_currentUrl.hasQuery() || m_currentUrl.hasFragment() || !m_currentUrl.password().isEmpty())
        return {};
    return m_currentUrl.adjusted(QUrl::NormalizePathSegments | QUrl::StripTrailingSlash);
}

void SftpSessionPage::togglePlace()
{
    const auto place = currentPlace();
    if (!place.isValid()) {
        setStatus(tr("请先确认要标记的目录，等文件列表载入完成"));
        return;
    }
    if (m_places.removeOne(place)) {
        setStatus(tr("已从当前标签的常用目录移除"));
    } else {
        m_places.prepend(place);
        if (m_places.size() > 16) m_places.removeLast();
        setStatus(tr("已标记到本标签的常用目录，关闭标签后清除"));
    }
}

void SftpSessionPage::populatePlaces(QMenu *menu)
{
    menu->clear();
    const auto current = currentPlace();
    auto *set = menu->addAction(WorkspaceIcons::icon(Glyph::Star), m_places.contains(current)
        ? tr("移除当前目录\tCtrl+D") : tr("标记当前目录\tCtrl+D"));
    set->setObjectName(QStringLiteral("sftpTogglePlace"));
    set->setEnabled(current.isValid());
    connect(set, &QAction::triggered, this, [this, current] {
        if (current.isValid() && current == currentPlace()) togglePlace();
    });
    menu->addSection(tr("本标签常用目录 · 关闭后清除"));
    const auto endpoint = m_currentUrl.adjusted(QUrl::RemovePath);
    const auto source = m_currentUrl;
    auto add = [this, menu, current, source](const QUrl &place) {
        const QString label = menu->fontMetrics().elidedText(place.path(), Qt::ElideMiddle,
            qMax(255, qMin(510, width() - 42)));
        auto *action = menu->addAction(WorkspaceIcons::icon(Glyph::Folder),
            QString(label).replace(QLatin1Char('&'), QStringLiteral("&&")));
        action->setEnabled(place != current && !m_address->isModified());
        action->setStatusTip(place.path());
        connect(action, &QAction::triggered, this, [this, source, place] {
            // A late KIO redirect must not turn a stale selection into an
            // operation on a different endpoint, or alter the AI grant.
            if (source == m_currentUrl && !m_address->isModified()) loadUrl(place);
        });
    };
    bool any = false;
    for (const auto &place : std::as_const(m_places)) {
        if (place.adjusted(QUrl::RemovePath) != endpoint) continue;
        add(place);
        any = true;
    }
    if (!any) menu->addAction(tr("按 Ctrl+D 标记此连接的目录"))->setEnabled(false);
    if (!current.isValid() || current.path() == QStringLiteral("/") || current.path().isEmpty()) return;
    menu->addSection(tr("上级路径"));
    auto parent = current;
    for (int i = 0; i < 8 && parent.path() != QStringLiteral("/"); ++i) {
        const auto path = parent.path();
        parent.setPath(path.left(qMax<qsizetype>(1, path.lastIndexOf(QLatin1Char('/')))));
        add(parent);
    }
}

void SftpSessionPage::goBack()
{
    if (m_history.isEmpty()) return;
    if (m_currentUrl.isValid()) m_forwardHistory.append(m_currentUrl);
    const QUrl target = m_history.takeLast();
    loadUrl(target, false);
    updateActions();
}

void SftpSessionPage::goForward()
{
    if (m_forwardHistory.isEmpty()) return;
    if (m_currentUrl.isValid()) m_history.append(m_currentUrl);
    const QUrl target = m_forwardHistory.takeLast();
    loadUrl(target, false);
    updateActions();
}

void SftpSessionPage::goUp()
{
    QUrl target = m_currentUrl;
    QString path = target.path();
    while (path.size() > 1 && path.endsWith('/')) path.chop(1);
    const qsizetype slash = path.lastIndexOf('/');
    path = slash <= 0 ? QStringLiteral("/") : path.left(slash + 1);
    target.setPath(path);
    if (target != m_currentUrl) loadUrl(target);
}

bool SftpSessionPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_address && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        m_address->setText(m_homeUrl.isValid() && m_currentUrl == m_homeUrl
            ? QStringLiteral("~/") : m_currentUrl.toDisplayString(QUrl::RemovePassword));
        m_view->setFocus();
        return true;
    }
    if (event->type() == QEvent::KeyPress && (watched == m_view || watched == m_view->viewport() || watched == m_filter)) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape && m_filterAction->isChecked()) {
            m_filterAction->setChecked(false);
            return true;
        }
        if (key->key() == Qt::Key_Escape && m_detailsAction->isChecked()) {
            m_detailsAction->setChecked(false);
            return true;
        }
        if (watched != m_filter && (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)) {
            if (key->modifiers().testFlag(Qt::AltModifier))
                m_detailsAction->trigger();
            else
                openSelectedItem();
            return true;
        }
    }
    if (event->type() == QEvent::MouseButtonRelease) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::BackButton) {
            goBack();
            return true;
        }
        if (mouse->button() == Qt::ForwardButton) {
            goForward();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

QList<QUrl> SftpSessionPage::selectedRemoteUrls() const
{
    QList<QUrl> result;
    if (!m_view || !m_view->selectionModel()) return result;
    for (const QModelIndex &index : m_view->selectionModel()->selectedRows(0)) {
        QUrl url = index.data(UrlRole).toUrl();
        url.setPassword({});
        if (url.isValid()) result.append(url);
    }
    return result;
}

QUrl SftpSessionPage::selectedRemoteUrl() const
{
    const QList<QUrl> urls = selectedRemoteUrls();
    return urls.isEmpty() ? QUrl() : urls.constFirst();
}

void SftpSessionPage::openSelected(const QModelIndex &index)
{
    if (!index.isValid() || index.model() != m_filtered) return;
    const QModelIndex nameIndex = index.siblingAtColumn(0);
    QUrl url = nameIndex.data(UrlRole).toUrl();
    url.setPassword({});
    if (!url.isValid()) return;
    if (nameIndex.data(DirectoryRole).toBool()) loadUrl(url);
    else openRemoteFile(url);
}

void SftpSessionPage::openSelectedItem()
{
    if (!m_view || !m_view->currentIndex().isValid()) return;
    openSelected(m_view->currentIndex());
}

QUrl SftpSessionPage::editableTextUrl() const
{
    const auto selected = m_view->selectionModel()->selectedRows(0);
    if (selected.size() != 1 || currentDirectoryPath().isEmpty() || m_showingCachedDirectory) return {};
    const auto &entry = selected.constFirst();
    if (entry.data(DirectoryRole).toBool() || entry.data(LinkRole).toBool()) return {};
    auto url = entry.data(UrlRole).toUrl();
    url.setPassword({});
    const auto name = entry.data().toString();
    if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")
        || name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
        || url.scheme() != remoteScheme() || url.host().isEmpty() || url.hasQuery() || url.hasFragment()
        || url != childUrl(name) || url != url.adjusted(QUrl::NormalizePathSegments)) return {};
    return url;
}

void SftpSessionPage::editSelectedText()
{
    const auto url = editableTextUrl();
    if (!url.isValid()) return;
    if (auto *existing = m_textEditors.value(url).data()) {
        existing->showNormal();
        existing->raise();
        existing->activateWindow();
        return;
    }
    if (m_textJobs.value(url)) return;
    const auto entry = m_view->selectionModel()->selectedRows(0).constFirst();
    if (entry.data(SizeRole).toLongLong() > RemoteTextEditor::MaxBytes) {
        setStatus(tr("内置编辑器仅支持 1 MiB 以内的纯文本。"));
        return;
    }
    setStatus(tr("正在读取文本…"));
    readTextFile(url);
}

bool SftpSessionPage::closeTextEditors()
{
    const auto editors = m_textEditors.values();
    for (auto editor : editors) {
        if (editor && !editor->close()) {
            editor->raise();
            editor->activateWindow();
            return false;
        }
    }
    return m_textEditors.isEmpty();
}

// The URL is captured from a verified listing, never from the address bar.
// Check both type and byte limit again on each read, including the read just
// before upload. A test override for the external editor must not apply here.
void SftpSessionPage::readTextFile(const QUrl &url, RemoteTextEditor *editor,
                                   const QByteArray &confirmedHash)
{
    const auto fail = [this, editor](const QString &message) {
        if (editor) editor->finishUpload(false, message);
        setStatus(message);
    };
    auto *stat = KIO::stat(authenticatedUrl(url), KIO::StatJob::SourceSide,
                           KIO::StatBasic, KIO::HideProgressInfo);
    stat->setRedirectionHandlingEnabled(false);
    m_textJobs.insert(url, stat);
    connect(stat, &KIO::StatJob::redirection, this, [stat] { stat->kill(KJob::EmitResult); });
    connect(stat, &KJob::result, this, [this, stat, url, editor, confirmedHash, fail](KJob *) {
        m_textJobs.remove(url);
        if (stat->error()) return fail(tr("无法确认远端文件，未作更改。"));
        const auto &entry = stat->statResult();
        if (entry.isDir() || entry.isLink() || !S_ISREG(entry.numberValue(KIO::UDSEntry::UDS_FILE_TYPE, 0)))
            return fail(tr("只能编辑普通文件，不支持目录、符号链接或特殊文件。"));
        if (entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1) > RemoteTextEditor::MaxBytes)
            return fail(tr("内置编辑器仅支持 1 MiB 以内的纯文本。"));

        auto *get = KIO::get(authenticatedUrl(url), KIO::Reload, KIO::HideProgressInfo);
        get->setRedirectionHandlingEnabled(false);
        m_textJobs.insert(url, get);
        const auto bytes = QSharedPointer<QByteArray>::create();
        connect(get, &KIO::TransferJob::redirection, this, [get] { get->kill(KJob::EmitResult); });
        connect(get, &KIO::TransferJob::data, this, [get, bytes](KIO::Job *, const QByteArray &chunk) {
            if (chunk.size() > RemoteTextEditor::MaxBytes - bytes->size()) {
                get->kill(KJob::EmitResult);
                return;
            }
            bytes->append(chunk);
        });
        connect(get, &KJob::result, this, [this, url, editor, bytes, confirmedHash, fail](KJob *job) {
            m_textJobs.remove(url);
            if (job->error()) return fail(tr("读取失败、被取消或文件超过 1 MiB，未作更改。"));
            textFileReady(url, editor, *bytes, confirmedHash);
        });
    });
}

void SftpSessionPage::textFileReady(const QUrl &url, RemoteTextEditor *editor, const QByteArray &bytes,
                                    const QByteArray &confirmedHash)
{
    const QString name = QFileInfo(url.path()).fileName();
    if (!editor) {
        if (m_textEditors.value(url)) return;
        auto *draft = new RemoteTextEditor(this);
        QString error;
        if (!draft->load(name, url.toDisplayString(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment),
                         bytes, &error)) {
            draft->deleteLater();
            setStatus(error);
            return;
        }
        m_textEditors.insert(url, draft);
        draft->setAttribute(Qt::WA_DeleteOnClose);
        connect(draft, &QDialog::finished, this, [this, url] { m_textEditors.remove(url); });
        connect(draft, &RemoteTextEditor::uploadRequested, this, [this, url, draft] {
            readTextFile(url, draft);
        });
        draft->show();
        setStatus(tr("已打开内置编辑器；保存草稿不会上传。"));
        return;
    }

    const auto actual = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    if (!confirmedHash.isEmpty() && confirmedHash != actual) {
        editor->finishUpload(false, tr("远端再次变化，已停止上传。"));
        return;
    }
    if (confirmedHash.isEmpty() && editor->remoteHash() != actual) {
        if (editor->confirmChangedFile(name, bytes)) readTextFile(url, editor, actual);
        return;
    }

    // Do not reopen a filesystem path from a queued transfer after confirmation.
    // Send only the exact byte snapshot confirmed in this editor.
    QByteArray payload;
    if (!editor->confirmedBytes(&payload)) {
        editor->finishUpload(false, tr("本地草稿已改变或无法读取，未上传。"));
        return;
    }
    auto *put = KIO::storedPut(payload, authenticatedUrl(url), -1, KIO::Overwrite | KIO::HideProgressInfo);
    put->setRedirectionHandlingEnabled(false);
    m_textJobs.insert(url, put);
    trackTransfer(put, tr("同步文本"), name);
    connect(put, &KIO::TransferJob::redirection, this, [put] { put->kill(KJob::EmitResult); });
    connect(put, &KJob::result, this, [this, url, editor](KJob *job) {
        m_textJobs.remove(url);
        if (job->error()) {
            editor->finishUpload(false, tr("上传失败或已取消，请核对远端内容；草稿仍保留。"));
            return;
        }
        editor->finishUpload(true);
        setStatus(tr("已上传确认过的文本。"));
    });
}

void SftpSessionPage::openRemoteFile(const QUrl &url)
{
    const QString fileName = QFileInfo(url.path()).fileName();
    if (fileName.isEmpty()) return;
    const QByteArray cacheKey = QCryptographicHash::hash(
        (m_profile.filePath + QLatin1Char('\n') + url.toString(QUrl::RemovePassword)).toUtf8(),
        QCryptographicHash::Sha256).toHex().left(16);
    const QString cacheRoot = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/remote-files/") + QString::fromLatin1(cacheKey);
    if (!QDir().mkpath(cacheRoot)) {
        setStatus(tr("无法创建本地缓存目录"));
        return;
    }
    const QString localPath = QDir(cacheRoot).filePath(fileName);
    auto existing = m_openedRemoteFiles.find(localPath);
    if (existing != m_openedRemoteFiles.end()) {
        const QByteArray currentHash = fileSha256(localPath);
        const bool hasUnsyncedLocalChanges = !currentHash.isEmpty() && currentHash != existing->syncedHash;
        if (hasUnsyncedLocalChanges && !qEnvironmentVariableIsSet("REMMINA_QT_TEST_REMOTE_EDIT_DECISION")) {
            const auto answer = QMessageBox::warning(
                this, tr("本地修改尚未同步"),
                tr("%1 的本地缓存还有未上传的修改。重新打开会重新下载远端版本并覆盖这些本地修改。是否继续？")
                    .arg(fileName),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes) {
                setStatus(tr("已保留 %1 的本地修改，没有重新下载。 ").arg(fileName).trimmed());
                return;
            }
        }
        if (m_openFileWatcher && m_openFileWatcher->files().contains(localPath))
            m_openFileWatcher->removePath(localPath);
        m_openedRemoteFiles.erase(existing);
    }
    qint64 remoteSize = -1;
    qint64 remoteModified = 0;
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QModelIndex item = m_model->index(row, 0);
        QUrl itemUrl = item.data(UrlRole).toUrl();
        itemUrl.setPassword({});
        if (itemUrl == url) {
            remoteSize = item.data(SizeRole).toLongLong();
            remoteModified = item.data(ModifiedRole).toLongLong();
            break;
        }
    }
    auto *job = KIO::file_copy(authenticatedUrl(url), QUrl::fromLocalFile(localPath), -1,
                               KIO::Overwrite | KIO::HideProgressInfo);
    trackTransfer(job, tr("打开"), fileName);
    setStatus(tr("正在下载并打开 %1 …").arg(fileName));
    connect(job, &KJob::result, this, [this, url, localPath, fileName, remoteSize, remoteModified](KJob *finished) {
        if (finished->error()) {
            setStatus(tr("打开失败：%1").arg(finished->errorText()));
            return;
        }
        registerOpenedRemoteFile(url, localPath, remoteSize, remoteModified);
        setProperty("remminaLastOpenedLocalPath", localPath);
        setStatus(tr("已下载 %1，正在打开…；本地修改会在返回 FlpyLink 后询问是否同步").arg(fileName));
        if (qEnvironmentVariableIsSet("REMMINA_QT_TEST_NO_OPEN")) return;
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(localPath)))
            setStatus(tr("文件已下载，但没有找到可打开它的本地应用：%1").arg(localPath));
    });
}

QByteArray SftpSessionPage::fileSha256(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file)) return {};
    return hash.result();
}

void SftpSessionPage::registerOpenedRemoteFile(const QUrl &remoteUrl, const QString &localPath,
                                               qint64 remoteSize, qint64 remoteModified)
{
    OpenedRemoteFile state;
    state.remoteUrl = remoteUrl;
    state.remoteUrl.setPassword({});
    state.localPath = localPath;
    state.syncedHash = fileSha256(localPath);
    state.currentHash = state.syncedHash;
    state.remoteSize = remoteSize;
    state.remoteModified = remoteModified;
    m_openedRemoteFiles.insert(localPath, state);

    if (m_openFileWatcher) {
        if (QFileInfo::exists(localPath) && !m_openFileWatcher->files().contains(localPath))
            m_openFileWatcher->addPath(localPath);
        const QString directory = QFileInfo(localPath).absolutePath();
        if (!m_openFileWatcher->directories().contains(directory))
            m_openFileWatcher->addPath(directory);
    }
}

void SftpSessionPage::noteOpenedRemoteFileChanged(const QString &path)
{
    Q_UNUSED(path)
    if (m_openFileWatcher) {
        for (auto it = m_openedRemoteFiles.cbegin(); it != m_openedRemoteFiles.cend(); ++it) {
            if (QFileInfo::exists(it.key()) && !m_openFileWatcher->files().contains(it.key()))
                m_openFileWatcher->addPath(it.key());
        }
    }
    if (m_openFileDebounce)
        m_openFileDebounce->start();
}

void SftpSessionPage::scanOpenedRemoteFiles()
{
    bool newlyDirty = false;
    for (auto it = m_openedRemoteFiles.begin(); it != m_openedRemoteFiles.end(); ++it) {
        if (it->uploading) continue;
        const QByteArray hash = fileSha256(it.key());
        if (hash.isEmpty()) continue;
        it->currentHash = hash;
        const bool dirty = hash != it->syncedHash;
        if (dirty && !it->dirty) newlyDirty = true;
        it->dirty = dirty;
    }
    if (newlyDirty)
        setStatus(tr("检测到已打开的远程文件有本地修改；返回 FlpyLink 后会询问是否上传覆盖。"));

    if (qEnvironmentVariableIsSet("REMMINA_QT_TEST_REMOTE_EDIT_DECISION") ||
        qApp->applicationState() == Qt::ApplicationActive)
        QTimer::singleShot(400, this, &SftpSessionPage::maybePromptChangedRemoteFiles);
}

void SftpSessionPage::maybePromptChangedRemoteFiles()
{
    if (m_openFilePromptActive) return;
    if (!qEnvironmentVariableIsSet("REMMINA_QT_TEST_REMOTE_EDIT_DECISION") &&
        qApp->applicationState() != Qt::ApplicationActive)
        return;
    for (auto it = m_openedRemoteFiles.cbegin(); it != m_openedRemoteFiles.cend(); ++it) {
        if (it->dirty && !it->checkingRemote && !it->uploading) {
            promptChangedRemoteFile(it.key());
            return;
        }
    }
}

void SftpSessionPage::promptChangedRemoteFile(const QString &localPath)
{
    auto it = m_openedRemoteFiles.find(localPath);
    if (it == m_openedRemoteFiles.end() || !it->dirty) return;
    const QString fileName = QFileInfo(localPath).fileName();
    const QByteArray testDecision = qgetenv("REMMINA_QT_TEST_REMOTE_EDIT_DECISION").toLower();
    if (!testDecision.isEmpty()) {
        if (testDecision == "upload") checkRemoteAndUploadOpenedFile(localPath);
        else if (testDecision == "skip") {
            it->syncedHash = it->currentHash;
            it->dirty = false;
            setStatus(tr("保留 %1 的本地修改，本次不上传。 ").arg(fileName).trimmed());
        }
        return;
    }

    m_openFilePromptActive = true;
    QMessageBox box(QMessageBox::Question, tr("远程文件已修改"),
                    tr("%1 的本地缓存内容已经改变。是否将修改上传并覆盖远程文件？")
                        .arg(fileName),
                    QMessageBox::NoButton, this);
    auto *upload = box.addButton(tr("上传并覆盖"), QMessageBox::AcceptRole);
    auto *skip = box.addButton(tr("这次不上传"), QMessageBox::DestructiveRole);
    auto *later = box.addButton(tr("稍后询问"), QMessageBox::RejectRole);
    box.setDefaultButton(upload);
    box.exec();
    m_openFilePromptActive = false;

    bool promptNextDirtyFile = true;
    if (box.clickedButton() == upload) {
        checkRemoteAndUploadOpenedFile(localPath);
    } else if (box.clickedButton() == skip) {
        it = m_openedRemoteFiles.find(localPath);
        if (it != m_openedRemoteFiles.end()) {
            it->syncedHash = it->currentHash;
            it->dirty = false;
        }
        setStatus(tr("保留 %1 的本地修改，本次不上传。").arg(fileName));
    } else if (box.clickedButton() == later) {
        promptNextDirtyFile = false;
        setStatus(tr("%1 的本地修改仍待同步；下次返回 FlpyLink 时会再次询问。").arg(fileName));
    }
    if (promptNextDirtyFile)
        QTimer::singleShot(0, this, &SftpSessionPage::maybePromptChangedRemoteFiles);
}

void SftpSessionPage::checkRemoteAndUploadOpenedFile(const QString &localPath)
{
    auto it = m_openedRemoteFiles.find(localPath);
    if (it == m_openedRemoteFiles.end() || it->checkingRemote || it->uploading) return;
    it->checkingRemote = true;
    const QUrl cleanRemote = it->remoteUrl;
    auto *job = KIO::stat(authenticatedUrl(cleanRemote), KIO::StatJob::SourceSide,
                          KIO::StatBasic | KIO::StatTime, KIO::HideProgressInfo);
    connect(job, &KJob::result, this, [this, localPath](KJob *finished) {
        auto it = m_openedRemoteFiles.find(localPath);
        if (it == m_openedRemoteFiles.end()) return;
        it->checkingRemote = false;

        const bool statFailed = finished->error();
        bool conflict = false;
        if (!statFailed) {
            auto *statJob = qobject_cast<KIO::StatJob *>(finished);
            if (statJob) {
                const KIO::UDSEntry &entry = statJob->statResult();
                const qint64 size = entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1);
                const qint64 modified = entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, 0);
                conflict = (it->remoteSize >= 0 && size >= 0 && it->remoteSize != size) ||
                           (it->remoteModified > 0 && modified > 0 && it->remoteModified != modified);
            }
        }

        if (statFailed && !qEnvironmentVariableIsSet("REMMINA_QT_TEST_REMOTE_EDIT_DECISION")) {
            const auto answer = QMessageBox::warning(
                this, tr("无法确认远端文件状态"),
                tr("覆盖前无法读取远端 %1 的最新状态：%2\n\n仍然继续上传并覆盖吗？")
                    .arg(QFileInfo(localPath).fileName(), finished->errorText()),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes) {
                setStatus(tr("已取消覆盖；本地修改仍保留。"));
                return;
            }
        }

        if (conflict && !qEnvironmentVariableIsSet("REMMINA_QT_TEST_REMOTE_EDIT_DECISION")) {
            const auto answer = QMessageBox::warning(
                this, tr("远端文件也发生了变化"),
                tr("在你编辑本地副本期间，远端的 %1 似乎也被修改过。继续上传会覆盖远端的新版本。是否仍然覆盖？")
                    .arg(QFileInfo(localPath).fileName()),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
            if (answer != QMessageBox::Yes) {
                setStatus(tr("已取消覆盖；本地修改仍保留。"));
                return;
            }
        }
        uploadOpenedFile(localPath);
    });
}

void SftpSessionPage::uploadOpenedFile(const QString &localPath)
{
    auto it = m_openedRemoteFiles.find(localPath);
    if (it == m_openedRemoteFiles.end() || it->uploading) return;
    it->uploading = true;
    const QUrl remote = it->remoteUrl;
    const QString fileName = QFileInfo(localPath).fileName();
    auto *job = KIO::file_copy(QUrl::fromLocalFile(localPath), authenticatedUrl(remote), -1,
                               KIO::Overwrite | KIO::HideProgressInfo);
    trackTransfer(job, tr("同步"), fileName);
    setStatus(tr("正在将 %1 的本地修改上传到远端…").arg(fileName));
    connect(job, &KJob::result, this, [this, localPath, fileName](KJob *finished) {
        auto it = m_openedRemoteFiles.find(localPath);
        if (it == m_openedRemoteFiles.end()) return;
        it->uploading = false;
        if (finished->error()) {
            it->dirty = true;
            setStatus(tr("同步失败：%1").arg(finished->errorText()));
            return;
        }
        it->syncedHash = fileSha256(localPath);
        it->currentHash = it->syncedHash;
        it->dirty = false;
        setStatus(tr("已将 %1 的修改同步到远端。").arg(fileName));
        refreshOpenedRemoteBaseline(localPath);
    });
}

void SftpSessionPage::refreshOpenedRemoteBaseline(const QString &localPath)
{
    auto it = m_openedRemoteFiles.find(localPath);
    if (it == m_openedRemoteFiles.end()) return;
    const QUrl remote = it->remoteUrl;
    auto *job = KIO::stat(authenticatedUrl(remote), KIO::StatJob::SourceSide,
                          KIO::StatBasic | KIO::StatTime, KIO::HideProgressInfo);
    connect(job, &KJob::result, this, [this, localPath](KJob *finished) {
        auto it = m_openedRemoteFiles.find(localPath);
        if (it == m_openedRemoteFiles.end() || finished->error()) return;
        auto *statJob = qobject_cast<KIO::StatJob *>(finished);
        if (!statJob) return;
        const KIO::UDSEntry &entry = statJob->statResult();
        it->remoteSize = entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1);
        it->remoteModified = entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, 0);
    });
}

void SftpSessionPage::uploadFiles()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("选择要上传的文件"));
    QList<QUrl> urls;
    for (const QString &file : files) urls.append(QUrl::fromLocalFile(file));
    uploadUrls(urls);
}

void SftpSessionPage::uploadFolder()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("选择要上传的文件夹"));
    if (!folder.isEmpty()) uploadUrls({QUrl::fromLocalFile(folder)});
}

void SftpSessionPage::downloadSelected()
{
    const QList<QUrl> cleanUrls = selectedRemoteUrls();
    if (cleanUrls.isEmpty()) return;
    const QString folder = QFileDialog::getExistingDirectory(this, tr("选择下载目录"));
    if (folder.isEmpty()) return;

    if (isFtpProtocol()) {
        startKioDownload(cleanUrls, folder);
        setStatus(tr("使用标准 FTP 下载；任务队列、暂停/继续与进度显示保持一致。"));
        return;
    }

    const bool parallelRequested = m_parallelDownloads && m_parallelDownloads->isChecked();
    if (!parallelRequested) {
        startKioDownload(cleanUrls, folder);
        setStatus(tr("并行下载已关闭，使用普通 SFTP 下载。"));
        return;
    }
    if (cleanUrls.size() != 1) {
        startKioDownload(cleanUrls, folder);
        setStatus(tr("并行模式仅用于单文件下载；当前任务已使用普通 SFTP。"));
        return;
    }
    if (QStandardPaths::findExecutable(QStringLiteral("lftp")).isEmpty()) {
        startKioDownload(cleanUrls, folder);
        setStatus(tr("未找到 lftp，已自动回退普通 SFTP 下载。"));
        return;
    }
    if (m_profile.sshTunnelEnabled) {
        startKioDownload(cleanUrls, folder);
        setStatus(tr("当前配置使用 SSH Tunnel，并行后端暂不兼容；已自动回退普通 SFTP。"));
        return;
    }

    const QUrl cleanUrl = cleanUrls.constFirst();
    const QString fileName = QFileInfo(cleanUrl.path()).fileName();
    if (fileName.isEmpty()) {
        startKioDownload(cleanUrls, folder);
        return;
    }
    const QString finalPath = QDir(folder).filePath(fileName);
    if (QFileInfo::exists(finalPath)) {
        if (QMessageBox::question(this, tr("目标文件已存在"),
                tr("%1 已存在。是否删除现有文件并重新下载？").arg(finalPath),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        if (!QFile::remove(finalPath)) {
            setStatus(tr("无法删除已有目标文件：%1").arg(finalPath));
            return;
        }
    }

    setStatus(tr("正在检查远端文件，准备并行 SFTP 下载…"));
    auto *stat = KIO::stat(authenticatedUrl(cleanUrl), KIO::StatJob::SourceSide,
                           KIO::StatDetail::StatDefaultDetails, KIO::HideProgressInfo);
    connect(stat, &KJob::result, this, [this, stat, cleanUrl, finalPath, folder](KJob *finished) {
        if (finished->error()) {
            setStatus(tr("无法读取远端文件信息，回退普通下载：%1").arg(finished->errorText()));
            startKioDownload({cleanUrl}, folder);
            return;
        }
        const KIO::UDSEntry entry = stat->statResult();
        if (entry.isDir()) {
            startKioDownload({cleanUrl}, folder);
            return;
        }
        startParallelDownload(cleanUrl, finalPath,
                              entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1),
                              entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, 0));
    });
}

void SftpSessionPage::startKioDownload(const QList<QUrl> &cleanUrls, const QString &folder)
{
    QList<QUrl> sources;
    for (const QUrl &url : cleanUrls) sources.append(authenticatedUrl(url));
    auto *job = KIO::copy(sources, QUrl::fromLocalFile(folder), KIO::HideProgressInfo);
    trackTransfer(job, tr("下载"), tr("%1 个项目").arg(sources.size()));
    setStatus(tr("正在下载 %1 个项目…").arg(sources.size()));
    connect(job, &KJob::result, this, [this](KJob *finished) {
        setStatus(finished->error() ? tr("下载失败：%1").arg(finished->errorText())
                                    : tr("下载完成"));
    });
}

void SftpSessionPage::startParallelDownload(const QUrl &cleanUrl, const QString &finalPath,
                                            qint64 remoteSize, qint64 remoteModified)
{
    if (isFtpProtocol()) {
        startKioDownload({cleanUrl}, QFileInfo(finalPath).absolutePath());
        return;
    }
    if (remoteSize < 0) {
        setStatus(tr("远端文件大小未知，无法安全分片；已自动回退普通 SFTP。"));
        startKioDownload({cleanUrl}, QFileInfo(finalPath).absolutePath());
        return;
    }

    // KIO may have a password in its in-process wallet/auth cache even when the
    // Remmina profile has no Secret Service credential. Parallel downloads launch
    // an independent OpenSSH process, so password authentication must have a
    // credential that askpass can retrieve. Never pass it in argv/environment.
    if ((m_profile.sshAuth == 0 || m_profile.sshAuth == 5) && savedPassword().isEmpty()) {
        bool ok = false;
        QString password = QInputDialog::getText(
            this, tr("并行 SFTP 需要 SSH 密码"),
            tr("普通 SFTP 当前可能正在使用 KIO 的临时认证缓存。\n"
               "并行下载会启动独立的 SSH 连接，需要把密码安全保存到系统凭据存储。\n\n"
               "请输入 SSH 密码；取消将回退到普通 SFTP 下载："),
            QLineEdit::Password, {}, &ok);
        if (!ok || password.isEmpty()) {
            setStatus(tr("未提供可供并行 SSH 使用的凭据，已回退普通 SFTP 下载。"));
            startKioDownload({cleanUrl}, QFileInfo(finalPath).absolutePath());
            return;
        }

        const QString helper = askpassHelperPath();
        QProcess store;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), m_profile.filePath);
        env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QStringLiteral("password"));
        store.setProcessEnvironment(env);
        store.start(helper, {QStringLiteral("--store")});
        if (!store.waitForStarted(3000)) {
            password.clear();
            setStatus(tr("无法启动凭据存储 helper，已回退普通 SFTP 下载。"));
            startKioDownload({cleanUrl}, QFileInfo(finalPath).absolutePath());
            return;
        }
        const QByteArray encoded = password.toUtf8();
        store.write(encoded);
        store.closeWriteChannel();
        password.clear();
        if (!store.waitForFinished(10000) || store.exitStatus() != QProcess::NormalExit ||
            store.exitCode() != 0) {
            setStatus(tr("SSH 密码未能安全保存到凭据存储，已回退普通 SFTP 下载。"));
            startKioDownload({cleanUrl}, QFileInfo(finalPath).absolutePath());
            return;
        }
        m_cachedPassword = encoded;
        m_passwordLoaded = true;
    }

    const auto state = ParallelSftpDownloadJob::inspectResume(
        cleanUrl, finalPath, remoteSize, remoteModified);
    bool resume = false;
    if (state.canResume) {
        QMessageBox box(this);
        box.setWindowTitle(tr("检测到可验证的断点"));
        box.setIcon(QMessageBox::Question);
        box.setText(tr("发现之前未完成的并行下载。远端文件的大小和修改时间与断点元数据完全一致。"));
        box.setInformativeText(tr("只有在这两个指纹都匹配时 FlpyLink 才允许续传；否则会拒绝续写。"));
        QPushButton *resumeButton = box.addButton(tr("安全续传"), QMessageBox::AcceptRole);
        QPushButton *restartButton = box.addButton(tr("重新下载"), QMessageBox::DestructiveRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(resumeButton);
        box.exec();
        if (box.clickedButton() == resumeButton) {
            resume = true;
        } else if (box.clickedButton() == restartButton) {
            QString error;
            if (!ParallelSftpDownloadJob::discardResumeArtifacts(state, &error)) {
                setStatus(tr("无法清理旧断点：%1").arg(error));
                return;
            }
        } else {
            return;
        }
    } else if (state.partialExists) {
        if (QMessageBox::question(this, tr("断点不可安全恢复"),
                tr("发现旧的部分下载，但缺少可信的 lftp 状态或指纹元数据。为避免写坏文件，FlpyLink 拒绝续传。\n\n是否删除这份不可信断点并从头下载？"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        QString error;
        if (!ParallelSftpDownloadJob::discardResumeArtifacts(state, &error)) {
            setStatus(tr("无法清理旧断点：%1").arg(error));
            return;
        }
    }

    int connections = QSettings().value(QStringLiteral("sftp/parallelConnections"), 8).toInt();
    connections = qBound(2, connections, 16);
    if (remoteSize < 64LL * 1024 * 1024)
        connections = 2;
    else if (remoteSize < 512LL * 1024 * 1024)
        connections = qMin(connections, 4);

    auto *job = new ParallelSftpDownloadJob(m_profile, authenticatedUrl(cleanUrl), finalPath,
                                            remoteSize, remoteModified, connections, resume, this);
    trackTransfer(job, tr("并行 SFTP"), QFileInfo(finalPath).fileName());
    setStatus(resume
        ? tr("正在以 %1 个 SFTP 连接安全续传；完成后会重新检查远端指纹并校验 SHA-256…").arg(connections)
        : tr("正在以 %1 个 SFTP 连接下载；完成后会重新检查远端指纹并校验 SHA-256…").arg(connections));
    connect(job, &KJob::result, this,
            [this, job, cleanUrl, finalPath, remoteSize, remoteModified](KJob *finished) {
        if (finished->error()) {
            const qulonglong done = finished->processedAmount(KJob::Bytes);
            if (done == 0 && !finished->property("remminaCancelled").toBool()) {
                const auto failedState = ParallelSftpDownloadJob::inspectResume(
                    cleanUrl, finalPath, remoteSize, remoteModified);
                QString cleanupError;
                ParallelSftpDownloadJob::discardResumeArtifacts(failedState, &cleanupError);
                setStatus(tr("并行后端未开始传输：%1；已自动回退普通 SFTP。")
                              .arg(finished->errorText()));
                QTimer::singleShot(0, this, [this, cleanUrl, finalPath] {
                    startKioDownload({cleanUrl}, QFileInfo(finalPath).absolutePath());
                });
                return;
            }
            setStatus(tr("并行下载失败：%1；已传输数据保留为断点文件，不会自动切换后端。")
                          .arg(finished->errorText()));
            return;
        }
        if (job->checksumVerified())
            setStatus(tr("并行下载完成，远端与本地 SHA-256 一致。"));
        else
            setStatus(tr("并行下载完成；%1").arg(job->verificationMessage()));
    });
    job->start();
}

void SftpSessionPage::copySelected()
{
    setRemoteClipboard(false);
}

void SftpSessionPage::cutSelected()
{
    setRemoteClipboard(true);
}

void SftpSessionPage::setRemoteClipboard(bool cut)
{
    const QList<QUrl> urls = selectedRemoteUrls();
    if (urls.isEmpty())
        return;
    m_remoteClipboard = urls;
    m_remoteClipboardCut = cut;
    updateClipboardVisuals();
    updateActions();
    setStatus(cut
        ? tr("已剪切 %1 个远端项目；进入目标目录后粘贴即可移动，无需重新上传。")
              .arg(urls.size())
        : tr("已复制 %1 个远端项目；进入目标目录后可粘贴。")
              .arg(urls.size()));
}

void SftpSessionPage::pasteClipboard()
{
    if (m_remoteClipboard.isEmpty() || !m_currentUrl.isValid())
        return;

    const QList<QUrl> cleanSources = m_remoteClipboard;
    if (!m_remoteClipboardCut) {
        copyRemoteItemsServerSide(cleanSources);
        return;
    }

    QList<QUrl> sources;
    sources.reserve(cleanSources.size());
    for (const QUrl &url : cleanSources)
        sources.append(authenticatedUrl(url));

    // Same-endpoint moves stay in KIO: KIO asks the SFTP worker for a remote
    // rename first, so normal cut/paste does not transfer file contents through
    // the local machine.
    auto *job = KIO::move(sources, authenticatedUrl(m_currentUrl), KIO::HideProgressInfo);
    trackTransfer(job, tr("移动"), tr("%1 个项目").arg(sources.size()));
    setStatus(tr("正在服务器端移动 %1 个远端项目…").arg(sources.size()));

    connect(job, &KJob::result, this, [this, cleanSources](KJob *finished) {
        if (finished->error()) {
            setStatus(tr("移动失败：%1").arg(finished->errorText()));
            return;
        }
        if (m_remoteClipboardCut && m_remoteClipboard == cleanSources) {
            m_remoteClipboard.clear();
            m_remoteClipboardCut = false;
        }
        updateClipboardVisuals();
        updateActions();
        setStatus(tr("移动完成（服务器端）"));
        refresh();
    });
}


void SftpSessionPage::copyRemoteItemsServerSide(const QList<QUrl> &cleanSources)
{
    if (cleanSources.isEmpty() || !m_currentUrl.isValid())
        return;
    if (isFtpProtocol()) {
        copyRemoteItemsViaKio(cleanSources);
        return;
    }

    QString error;
    QStringList arguments = sshArgumentsForProfile(m_profile, false, &error);
    if (!error.isEmpty()) {
        setStatus(tr("无法准备服务器端复制：%1").arg(error));
        return;
    }

    QString ssh = qEnvironmentVariable("REMMINA_QT_SSH").trimmed();
    if (ssh.isEmpty())
        ssh = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (ssh.isEmpty()) {
        setStatus(tr("服务器端复制不可用：找不到 OpenSSH 客户端"));
        return;
    }

    const QString destinationPath = m_currentUrl.path();
    QStringList sourcePaths;
    QStringList collisionChecks;
    sourcePaths.reserve(cleanSources.size());
    collisionChecks.reserve(cleanSources.size());
    for (const QUrl &url : cleanSources) {
        const QString path = url.path();
        const QString name = QFileInfo(path).fileName();
        if (path.isEmpty() || name.isEmpty()) {
            setStatus(tr("服务器端复制失败：无效的远端路径"));
            return;
        }
        sourcePaths << path;
        QString targetPath = destinationPath;
        if (!targetPath.endsWith(QLatin1Char('/')))
            targetPath += QLatin1Char('/');
        targetPath += name;
        const QString quotedTarget = shellQuote(targetPath);
        collisionChecks << (QStringLiteral("[ ! -e ") + quotedTarget +
                            QStringLiteral(" ] && [ ! -L ") + quotedTarget + QStringLiteral(" ]"));
    }

    QStringList quotedSources;
    quotedSources.reserve(sourcePaths.size());
    for (const QString &path : sourcePaths)
        quotedSources << shellQuote(path);

    // Never silently overwrite a remote target. Exit 73 is reserved for a
    // destination collision, so it is distinct from shell/auth/cp failures.
    const QString command = QStringLiteral("set -e; if ! ( ") +
        collisionChecks.join(QStringLiteral(" && ")) +
        QStringLiteral(" ); then printf '%s\\n' 'destination already exists' >&2; exit 73; fi; cp -a -- ") +
        quotedSources.join(QLatin1Char(' ')) + QLatin1Char(' ') + shellQuote(destinationPath);
    arguments << command;

    auto *process = new QProcess(this);
    process->setProgram(ssh);
    process->setArguments(arguments);
    process->setProcessEnvironment(sshEnvironmentForProfile(m_profile));
    process->setProcessChannelMode(QProcess::MergedChannels);
    setStatus(tr("正在服务器端复制 %1 个远端项目（不经本机下载/上传）…").arg(cleanSources.size()));

    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError processError) {
        if (processError == QProcess::FailedToStart)
            setStatus(tr("服务器端复制启动失败：%1").arg(process->errorString()));
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, process, cleanSources](int exitCode, QProcess::ExitStatus exitStatus) {
        const QString output = QString::fromLocal8Bit(process->readAll()).trimmed();
        process->deleteLater();
        if (exitStatus == QProcess::NormalExit && exitCode == 0) {
            setStatus(tr("复制完成（服务器端，未经过本机传输）"));
            refresh();
            return;
        }
        if (exitStatus == QProcess::NormalExit && exitCode == 73) {
            setStatus(tr("服务器端复制未执行：目标位置已存在同名项目，未覆盖任何文件。"));
            return;
        }

        const QString detail = output.isEmpty() ? tr("远端 shell/cp 不可用或复制失败") : output;
        const QByteArray testDecision = qgetenv("REMMINA_QT_TEST_REMOTE_COPY_FALLBACK");
        bool useFallback = testDecision == QByteArrayLiteral("yes");
        if (testDecision.isEmpty()) {
            useFallback = QMessageBox::question(
                this, tr("服务器端复制失败"),
                tr("服务器无法直接完成复制：%1\n\n是否回退到 KIO SFTP 复制？回退路径可能会把文件数据下载到本机后再上传。")
                    .arg(detail),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
        }
        if (useFallback)
            copyRemoteItemsViaKio(cleanSources);
        else
            setStatus(tr("服务器端复制失败，已取消本机中转：%1").arg(detail));
    });
    process->start();
}

void SftpSessionPage::copyRemoteItemsViaKio(const QList<QUrl> &cleanSources)
{
    QList<QUrl> sources;
    sources.reserve(cleanSources.size());
    for (const QUrl &url : cleanSources)
        sources.append(authenticatedUrl(url));
    auto *job = KIO::copy(sources, authenticatedUrl(m_currentUrl), KIO::HideProgressInfo);
    const bool ftp = isFtpProtocol();
    trackTransfer(job, ftp ? tr("FTP 复制") : tr("复制（本机中转回退）"),
                  tr("%1 个项目").arg(sources.size()));
    setStatus(ftp
        ? tr("FTP 没有通用的服务器端复制指令，正在通过 KIO 复制 %1 个项目；数据可能经过本机中转…")
              .arg(sources.size())
        : tr("正在通过 KIO 回退复制 %1 个项目；此路径可能经过本机数据中转…")
              .arg(sources.size()));
    connect(job, &KJob::result, this, [this, ftp](KJob *finished) {
        if (finished->error()) {
            setStatus(ftp ? tr("FTP 复制失败：%1").arg(finished->errorText())
                          : tr("回退复制失败：%1").arg(finished->errorText()));
            return;
        }
        setStatus(ftp ? tr("FTP 复制完成") : tr("回退复制完成"));
        refresh();
    });
}

void SftpSessionPage::createFolder()
{
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("新建文件夹"), tr("文件夹名称："),
                                                QLineEdit::Normal, {}, &ok).trimmed();
    if (!ok || name.isEmpty() || name.contains('/')) return;
    auto *job = KIO::mkdir(authenticatedUrl(childUrl(name)));
    setStatus(tr("正在创建文件夹 %1 …").arg(name));
    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) setStatus(tr("创建失败：%1").arg(finished->errorText()));
        else refresh();
    });
}

void SftpSessionPage::renameSelected()
{
    const QUrl source = selectedRemoteUrl();
    if (!source.isValid()) return;
    const QString oldName = QFileInfo(source.path()).fileName();
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("重命名"), tr("新名称："),
                                                QLineEdit::Normal, oldName, &ok).trimmed();
    if (!ok || name.isEmpty() || name == oldName || name.contains('/')) return;
    auto *job = KIO::move(authenticatedUrl(source), authenticatedUrl(childUrl(name)),
                          KIO::HideProgressInfo);
    setStatus(tr("正在重命名 %1 …").arg(oldName));
    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) setStatus(tr("重命名失败：%1").arg(finished->errorText()));
        else refresh();
    });
}

void SftpSessionPage::deleteSelected()
{
    const QList<QUrl> cleanUrls = selectedRemoteUrls();
    if (cleanUrls.isEmpty()) return;
    if (QMessageBox::question(this, tr("删除远端项目"),
        tr("确定永久删除选中的 %1 个远端项目吗？此操作不会进入本地回收站。")
            .arg(cleanUrls.size()), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QList<QUrl> urls;
    for (const QUrl &url : cleanUrls) urls.append(authenticatedUrl(url));
    auto *job = KIO::del(urls, KIO::HideProgressInfo);
    setStatus(tr("正在删除 %1 个项目…").arg(urls.size()));
    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error()) setStatus(tr("删除失败：%1").arg(finished->errorText()));
        else refresh();
    });
}

void SftpSessionPage::showContextMenu(const QPoint &pos)
{
    const QModelIndex hit = m_view->indexAt(pos);
    if (hit.isValid() && !m_view->selectionModel()->isSelected(hit)) {
        m_view->selectionModel()->clearSelection();
        m_view->selectionModel()->select(hit, QItemSelectionModel::Select | QItemSelectionModel::Rows);
        m_view->setCurrentIndex(hit);
    }
    const bool hasSelection = !selectedRemoteUrls().isEmpty();
    const bool singleSelection = selectedRemoteUrls().size() == 1;
    QMenu menu(this);
    QAction *open = menu.addAction(QIcon::fromTheme("document-open"), tr("打开"));
    open->setEnabled(singleSelection);
    connect(open, &QAction::triggered, this, &SftpSessionPage::openSelectedItem);
    menu.addAction(m_editText);
    QAction *download = menu.addAction(WorkspaceIcons::icon(Glyph::Download), tr("下载到…"));
    download->setEnabled(hasSelection);
    connect(download, &QAction::triggered, this, &SftpSessionPage::downloadSelected);
    menu.addAction(m_detailsAction);
    menu.addSeparator();
    updateActions();
    menu.addAction(m_copyAction);
    menu.addAction(m_cutAction);
    menu.addAction(m_pasteAction);
    menu.addSeparator();
    connect(menu.addAction(WorkspaceIcons::icon(Glyph::Upload), tr("上传文件…")),
            &QAction::triggered, this, &SftpSessionPage::uploadFiles);
    connect(menu.addAction(QIcon::fromTheme("folder-new"), tr("上传文件夹…")),
            &QAction::triggered, this, &SftpSessionPage::uploadFolder);
    connect(menu.addAction(QIcon::fromTheme("folder-new"), tr("新建文件夹…")),
            &QAction::triggered, this, &SftpSessionPage::createFolder);
    menu.addSeparator();
    QAction *rename = menu.addAction(QIcon::fromTheme("edit-rename"), tr("重命名…"));
    rename->setEnabled(singleSelection);
    connect(rename, &QAction::triggered, this, &SftpSessionPage::renameSelected);
    QAction *remove = menu.addAction(QIcon::fromTheme("edit-delete"), tr("删除"));
    remove->setEnabled(hasSelection);
    connect(remove, &QAction::triggered, this, &SftpSessionPage::deleteSelected);
    menu.addSeparator();
    menu.addAction(m_copyPath);
    menu.addAction(m_filterAction);
    connect(menu.addAction(WorkspaceIcons::icon(Glyph::Refresh), tr("刷新")),
            &QAction::triggered, this, &SftpSessionPage::refresh);
    menu.exec(m_view->viewport()->mapToGlobal(pos));
}

void SftpSessionPage::uploadUrls(const QList<QUrl> &urls, const QUrl &destination)
{
    QList<QUrl> sources;
    for (const QUrl &url : urls) {
        if (url.isValid()) sources.append(url);
    }
    if (sources.isEmpty()) return;

    QUrl target = destination.isValid() ? destination : m_currentUrl;
    target.setPassword({});
    auto *job = KIO::copy(sources, authenticatedUrl(target), KIO::HideProgressInfo);
    trackTransfer(job, tr("上传"), tr("%1 个项目").arg(sources.size()));
    setStatus(tr("正在上传 %1 个项目…").arg(sources.size()));
    connect(job, &KJob::percentChanged, this,
            [this](KJob *sending, unsigned long percent) {
        if (!sending->property("remminaCancelled").toBool())
            setStatus(tr("正在传输… %1%").arg(percent));
    });
    connect(job, &KJob::result, this, [this](KJob *finished) {
        if (finished->error() == KJob::KilledJobError) {
            setStatus(tr("上传已终止"));
            return;
        }
        if (finished->error()) {
            setStatus(tr("传输失败：%1").arg(finished->errorText()));
            return;
        }
        setStatus(tr("传输完成"));
        refresh();
    });
}

QTreeWidgetItem *SftpSessionPage::trackTransfer(KJob *job, const QString &operation,
                                                   const QString &name)
{
    if (!job || !m_transfers) return nullptr;
    auto *item = new QTreeWidgetItem(m_transfers, {
        operation, name, QStringLiteral("—"), QStringLiteral("0 B"),
        QStringLiteral("—"), QStringLiteral("—"), QStringLiteral("0%"), tr("传输中")
    });
    item->setData(TransferOperation, Qt::UserRole, QStringLiteral("active"));
    m_transferJobs.insert(item, job);
    m_transfers->setCurrentItem(item);

    const auto updateAmounts = [item, job] {
        const qulonglong total = job->totalAmount(KJob::Bytes);
        const qulonglong done = job->processedAmount(KJob::Bytes);
        const qulonglong speed = job->property("remminaTransferSpeed").toULongLong();
        item->setText(TransferSize, total ? formatTransferBytes(total) : QStringLiteral("—"));
        item->setText(TransferDone, formatTransferBytes(done));
        item->setText(TransferEta, formatTransferEta(total, done, speed));
    };

    connect(job, &KJob::totalAmountChanged, this,
            [this, item, updateAmounts](KJob *source, KJob::Unit unit, qulonglong) {
        if (unit == KJob::Bytes && m_transferJobs.value(item) == source) updateAmounts();
    });
    connect(job, &KJob::processedAmountChanged, this,
            [this, item, updateAmounts](KJob *source, KJob::Unit unit, qulonglong) {
        if (unit == KJob::Bytes && m_transferJobs.value(item) == source) updateAmounts();
    });
    connect(job, &KJob::speed, this,
            [this, item, job, updateAmounts](KJob *, unsigned long bytesPerSecond) {
        if (m_transferJobs.value(item) != job) return;
        job->setProperty("remminaTransferSpeed", qulonglong(bytesPerSecond));
        item->setText(TransferSpeed, formatTransferSpeed(bytesPerSecond));
        updateAmounts();
    });
    connect(job, &KJob::percentChanged, this,
            [this, item](KJob *source, unsigned long percent) {
        if (m_transferJobs.value(item) != source) return;
        item->setText(TransferProgress, QStringLiteral("%1%").arg(percent));
    });
    connect(job, &KJob::result, this, [this, item](KJob *finished) {
        if (m_transferJobs.value(item) != finished) return;
        const qulonglong total = finished->totalAmount(KJob::Bytes);
        const qulonglong done = finished->processedAmount(KJob::Bytes);
        if (total) item->setText(TransferSize, formatTransferBytes(total));
        item->setText(TransferDone, formatTransferBytes(done));
        item->setText(TransferSpeed, QStringLiteral("—"));
        if (finished->property("remminaCancelled").toBool()) {
            item->setText(TransferEta, QStringLiteral("—"));
            item->setText(TransferState, tr("已终止"));
            item->setData(TransferOperation, Qt::UserRole, QStringLiteral("cancelled"));
        } else if (finished->error()) {
            item->setText(TransferEta, QStringLiteral("—"));
            item->setText(TransferState, tr("失败：%1").arg(finished->errorText()));
            item->setData(TransferState, Qt::UserRole, finished->errorText());
            item->setData(TransferOperation, Qt::UserRole, QStringLiteral("failed"));
        } else {
            item->setText(TransferProgress, QStringLiteral("100%"));
            if (total) item->setText(TransferDone, formatTransferBytes(total));
            item->setText(TransferEta, QStringLiteral("0 秒"));
            item->setText(TransferState, tr("已完成"));
            item->setData(TransferOperation, Qt::UserRole, QStringLiteral("finished"));
        }
        m_transferJobs[item] = nullptr;
        updateTransferControls();
    });
    updateAmounts();
    updateTransferControls();
    return item;
}

KJob *SftpSessionPage::selectedTransferJob() const
{
    if (!m_transfers) return nullptr;
    QTreeWidgetItem *item = m_transfers->currentItem();
    return item ? m_transferJobs.value(item, nullptr) : nullptr;
}

void SftpSessionPage::updateTransferControls()
{
    const KJob *job = selectedTransferJob();
    const QTreeWidgetItem *item = m_transfers ? m_transfers->currentItem() : nullptr;
    const QString state = item ? item->data(TransferOperation, Qt::UserRole).toString() : QString();
    if (m_pauseTransfer) m_pauseTransfer->setEnabled(job && state == QStringLiteral("active"));
    if (m_resumeTransfer) m_resumeTransfer->setEnabled(job && state == QStringLiteral("paused"));
    if (m_cancelTransfer) m_cancelTransfer->setEnabled(job != nullptr);
    if (m_clearTransfers) m_clearTransfers->setEnabled(m_transfers && m_transfers->topLevelItemCount() > 0);
}

void SftpSessionPage::pauseSelectedTransfer()
{
    KJob *job = selectedTransferJob();
    QTreeWidgetItem *item = m_transfers ? m_transfers->currentItem() : nullptr;
    if (!job || !item) return;
    if (job->suspend()) {
        job->setProperty("remminaTransferSpeed", qulonglong(0));
        item->setText(TransferSpeed, QStringLiteral("—"));
        item->setText(TransferEta, QStringLiteral("—"));
        item->setText(TransferState, tr("已暂停"));
        item->setData(TransferOperation, Qt::UserRole, QStringLiteral("paused"));
    }
    updateTransferControls();
}

void SftpSessionPage::resumeSelectedTransfer()
{
    KJob *job = selectedTransferJob();
    QTreeWidgetItem *item = m_transfers ? m_transfers->currentItem() : nullptr;
    if (!job || !item) return;
    if (job->resume()) {
        job->setProperty("remminaTransferSpeed", qulonglong(0));
        item->setText(TransferSpeed, QStringLiteral("—"));
        item->setText(TransferEta, QStringLiteral("—"));
        item->setText(TransferState, tr("传输中"));
        item->setData(TransferOperation, Qt::UserRole, QStringLiteral("active"));
    }
    updateTransferControls();
}

void SftpSessionPage::cancelSelectedTransfer()
{
    KJob *job = selectedTransferJob();
    if (!job) return;
    job->setProperty("remminaCancelled", true);
    // CopyJob queues its startup on construction (also on an early resume),
    // and kill() leaves that callback queued until deferred deletion.
    // CopyJob checks isSuspended() before starting; suspend first so a
    // cancelled upload cannot start after the user immediately re-submits.
    const bool suspendedForCancel = qobject_cast<KIO::CopyJob *>(job) &&
        !job->isSuspended() && job->suspend();
    if (!job->kill(KJob::EmitResult)) {
        job->setProperty("remminaCancelled", false);
        if (suspendedForCancel) job->resume();
        setStatus(tr("无法终止此任务"));
    }
}

void SftpSessionPage::clearFinishedTransfers()
{
    if (!m_transfers) return;
    for (int i = m_transfers->topLevelItemCount() - 1; i >= 0; --i) {
        QTreeWidgetItem *item = m_transfers->topLevelItem(i);
        if (m_transferJobs.value(item, nullptr)) continue;
        m_transferJobs.remove(item);
        delete m_transfers->takeTopLevelItem(i);
    }
    updateTransferControls();
}

void SftpSessionPage::showTransferContextMenu(const QPoint &pos)
{
    if (!m_transfers) return;
    QTreeWidgetItem *item = m_transfers->itemAt(pos);
    if (!item) return;
    m_transfers->setCurrentItem(item);

    KJob *job = m_transferJobs.value(item, nullptr);
    const QString state = item->data(TransferOperation, Qt::UserRole).toString();
    const QString error = item->data(TransferState, Qt::UserRole).toString();

    QMenu menu(this);
    QAction *pause = menu.addAction(QIcon::fromTheme("media-playback-pause"), tr("暂停任务"));
    QAction *resume = menu.addAction(QIcon::fromTheme("media-playback-start"), tr("继续任务"));
    QAction *cancel = menu.addAction(QIcon::fromTheme("process-stop"), tr("终止任务"));
    pause->setEnabled(job && state == QStringLiteral("active"));
    resume->setEnabled(job && state == QStringLiteral("paused"));
    cancel->setEnabled(job != nullptr);
    connect(pause, &QAction::triggered, this, &SftpSessionPage::pauseSelectedTransfer);
    connect(resume, &QAction::triggered, this, &SftpSessionPage::resumeSelectedTransfer);
    connect(cancel, &QAction::triggered, this, &SftpSessionPage::cancelSelectedTransfer);

    menu.addSeparator();
    QAction *copyError = menu.addAction(WorkspaceIcons::icon(Glyph::Copy), tr("复制错误信息"));
    copyError->setEnabled(!error.isEmpty());
    connect(copyError, &QAction::triggered, this, &SftpSessionPage::copySelectedTransferError);

    QAction *remove = menu.addAction(QIcon::fromTheme("edit-delete"), tr("删除任务记录"));
    remove->setEnabled(job == nullptr);
    connect(remove, &QAction::triggered, this, &SftpSessionPage::removeSelectedTransferRecord);

    menu.exec(m_transfers->viewport()->mapToGlobal(pos));
}

void SftpSessionPage::removeSelectedTransferRecord()
{
    if (!m_transfers) return;
    QTreeWidgetItem *item = m_transfers->currentItem();
    if (!item || m_transferJobs.value(item, nullptr)) return;
    const int index = m_transfers->indexOfTopLevelItem(item);
    if (index < 0) return;
    m_transferJobs.remove(item);
    delete m_transfers->takeTopLevelItem(index);
    updateTransferControls();
}

void SftpSessionPage::copySelectedTransferError()
{
    if (!m_transfers) return;
    QTreeWidgetItem *item = m_transfers->currentItem();
    if (!item) return;
    const QString error = item->data(TransferState, Qt::UserRole).toString();
    if (error.isEmpty()) return;
    QApplication::clipboard()->setText(
        QStringLiteral("%1 %2: %3")
            .arg(item->text(TransferOperation), item->text(TransferName), error));
}

void SftpSessionPage::updateClipboardVisuals()
{
    if (!m_model)
        return;
    for (int row = 0; row < m_model->rowCount(); ++row) {
        const QUrl url = m_model->index(row, 0).data(UrlRole).toUrl();
        const bool cut = m_remoteClipboardCut && m_remoteClipboard.contains(url);
        for (int column = 0; column < m_model->columnCount(); ++column) {
            QStandardItem *item = m_model->item(row, column);
            if (!item) continue;
            QFont font = item->font();
            font.setItalic(cut);
            item->setFont(font);
            if (cut)
                item->setForeground(palette().placeholderText());
            else
                item->setData(QVariant(), Qt::ForegroundRole);
        }
    }
}

void SftpSessionPage::updateActions()
{
    m_backAction->setEnabled(!m_history.isEmpty());
    m_forwardAction->setEnabled(!m_forwardHistory.isEmpty());
    const QString path = m_currentUrl.path();
    m_upAction->setEnabled(!path.isEmpty() && path != QStringLiteral("/"));
    m_homeAction->setEnabled(m_currentUrl.isValid() && (!m_homeUrl.isValid() || m_currentUrl != m_homeUrl));
    m_refreshAction->setEnabled(m_currentUrl.isValid());
    m_copyPath->setEnabled(!currentDirectoryPath().isEmpty());
    updateFilterSummary();
    updateFileDetails();
    const bool hasSelection = !selectedRemoteUrls().isEmpty();
    if (m_copyAction) m_copyAction->setEnabled(hasSelection);
    if (m_cutAction) m_cutAction->setEnabled(hasSelection);
    if (m_pasteAction) m_pasteAction->setEnabled(m_currentUrl.isValid() && !m_remoteClipboard.isEmpty());
}

namespace {
QJsonObject agentFileError(const QString &message, const QString &code = {})
{
    QJsonObject result{{QStringLiteral("ok"), false}, {QStringLiteral("error"), message}};
    if (!code.isEmpty()) result.insert(QStringLiteral("reason_code"), code);
    return result;
}

QJsonObject agentFileEntry(const KIO::UDSEntry &entry)
{
    return {{QStringLiteral("name"), entry.stringValue(KIO::UDSEntry::UDS_NAME)},
            {QStringLiteral("type"), entry.isLink() ? QStringLiteral("symlink") :
                entry.isDir() ? QStringLiteral("directory") : QStringLiteral("file")},
            {QStringLiteral("size_bytes"), entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1)},
            {QStringLiteral("modified_unix"), entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, -1)}};
}

}

#include "agentuploadtreejob.inc"
#include "agentdownloadtreejob.inc"

void SftpSessionPage::reserveAgentFileResult(const QString &id)
{
    // Do not let randomized QHash iteration evict a just-completed transfer
    // or an active listing. Four jobs can run, so a retired slot always exists.
    if (m_agentFileOrder.size() >= 64) {
        for (auto it = m_agentFileOrder.begin(); it != m_agentFileOrder.end(); ++it) {
            if (m_agentFileJobs.contains(*it)) continue;
            m_agentFileListings.remove(*it);
            m_agentFileResults.remove(*it);
            m_agentFileOrder.erase(it);
            break;
        }
    }
    m_agentFileOrder.append(id);
}

void SftpSessionPage::stopAgentFileJobs()
{
    const auto ids = m_agentFileJobs.keys();
    for (const auto &id : ids) {
        updateAgentTreeProgress(id);
        if (const auto job = m_agentFileJobs.value(id)) job->kill(KJob::Quietly);
        finishAgentFileJob(id, QStringLiteral("cancelled"));
    }
    m_treeTransfer->clear();
}

namespace {
QString approvedLocalRoot(const QString &directory, bool allowRoot = false)
{
    const QFileInfo dir(directory);
    const QString canonical = dir.canonicalFilePath();
    if (directory.contains(QChar::Null) || !dir.isAbsolute() || !dir.isDir() ||
        canonical.isEmpty() || canonical != QDir::cleanPath(directory) ||
        (!allowRoot && QDir(canonical).isRoot()) || canonical == QFileInfo(QDir::homePath()).canonicalFilePath()) return {};
    return canonical;
}
}

bool SftpSessionPage::setAgentTransferScope(const QUrl &expectedRemote, const QString &localDirectory)
{
    const QUrl remote = expectedRemote == agentServerRoot() ? expectedRemote : agentTransferCandidate();
    const QString local = approvedLocalRoot(localDirectory, true);
    if (!remote.isValid() || remote != expectedRemote || local.isEmpty()) return false;
    if (m_agentRoot != remote || m_agentLocalRoot != local) {
        m_globalAiAccess = false;
        stopAgentFileJobs();
        m_agentFileResults.clear();
        m_agentFileOrder.clear();
        m_agentFileListings.clear();
        m_agentRoot = remote;
        m_agentLocalRoot = local;
    }
    return true;
}

bool SftpSessionPage::setAgentLocalScope(const QString &directory)
{
    if (directory.isEmpty()) {
        m_agentLocalRoot.clear();
        stopAgentFileJobs();
        return true;
    }
    const QString canonical = approvedLocalRoot(directory, true);
    if (!agentFileAccessAllowed() || canonical.isEmpty()) return false;
    if (canonical != m_agentLocalRoot) {
        m_agentLocalRoot = canonical;
        stopAgentFileJobs();
    }
    return true;
}

namespace {
QString localScopePrefix(const QString &root)
{
    return root.endsWith('/') ? root : root + QLatin1Char('/');
}

QString validateScopedLocalPath(const QString &localRoot, const QString &path, bool upload)
{
    if (localRoot.isEmpty()) return QStringLiteral("In this FlpyLink tab, open File → Allow AI file transfers… and confirm both directories once.");
    // Reject a symlink introduced after the user chose the scope as well as a
    // replaced/substituted directory path. Snapshot checks are not a kernel sandbox.
    if (QFileInfo(localRoot).canonicalFilePath() != localRoot)
        return QStringLiteral("The approved local directory changed. In this tab, reopen File → Allow AI file transfers… and verify both directories.");
    const QFileInfo file(path);
    const QString clean = QDir::cleanPath(path);
    const auto prefix = localScopePrefix(localRoot);
    if (path.isEmpty() || path.size() > 4096 || path.contains(QChar::Null) || !file.isAbsolute() ||
        clean != path || !clean.startsWith(prefix) || file.isSymLink())
        return QStringLiteral("Local path is outside the approved directory or is not a literal file path.");
    const QFileInfo parent(file.absolutePath());
    if (!parent.isDir() || parent.canonicalFilePath() != file.absolutePath())
        return QStringLiteral("Local parent must exist and must not traverse symlinks.");
    if (file.exists() && (file.canonicalFilePath() != clean || !file.isFile()))
        return QStringLiteral("Local destination is not a regular file.");
    if (upload && (!file.isFile() || !file.isReadable()))
        return QStringLiteral("Local source must be a readable regular file.");
    return {};
}
}

QString SftpSessionPage::validateAgentLocalPath(const QString &path, bool upload) const
{
    return validateScopedLocalPath(m_agentLocalRoot, path, upload);
}

#include "directoryuploadreview.inc"

void SftpSessionPage::uploadDirectoryContents()
{
    const auto target = agentTransferCandidate();
    if (!target.isValid() || m_currentUrl.path().isEmpty() || target.hasQuery() || target.hasFragment()) {
        setStatus(tr("请先打开并确认一个远端目录。"));
        return;
    }
    const QPointer<SftpSessionPage> alive(this);
    const auto local = QFileDialog::getExistingDirectory(this, tr("选择要预览内容的本地目录"),
        {}, QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    if (!alive || local.isEmpty()) return;
    if (agentTransferCandidate() != target) {
        setStatus(tr("选择期间远端目录已改变，未上传任何内容。"));
        return;
    }
    previewDirectoryUpload(local, target);
}

void SftpSessionPage::previewDirectoryUpload(const QString &source, const QUrl &target)
{
    if (m_uploadReview) {
        m_uploadReview->raise();
        m_uploadReview->activateWindow();
        return;
    }
    const auto local = approvedLocalRoot(source);
    if (local.isEmpty() || QFileInfo(local).isHidden() || !QFileInfo(local).isReadable() ||
        !QFileInfo(local).isExecutable()) {
        setStatus(tr("请选择可读的普通目录，不能是主目录、根目录或符号链接。"));
        return;
    }
    // Called with the already-confirmed target. Bind the choice to this
    // listing, not a mutable address bar and never an agent's grant roots.
    const auto valid = [this, target, local] {
        const auto clean = QUrl::RemovePassword | QUrl::NormalizePathSegments;
        return !m_listingJob && m_currentUrl.adjusted(clean) == target &&
            m_verifiedListing.adjusted(clean) == target && approvedLocalRoot(local) == local &&
            m_agentFileJobs.isEmpty() && m_textJobs.isEmpty() &&
            std::none_of(m_transferJobs.cbegin(), m_transferJobs.cend(), [](KJob *job) { return job; });
    };
    if (!valid()) {
        setStatus(tr("当前目录未就绪或文件任务尚未完成，请稍后重试。"));
        return;
    }
    auto *review = new DirectoryUploadReview(local, target,
        [this](const QUrl &url) { return authenticatedUrl(url); }, valid, this);
    m_uploadReview = review;
    review->setAttribute(Qt::WA_DeleteOnClose);
    connect(review, &QDialog::finished, this, [this, review, target] {
        m_uploadReview = nullptr;
        if (!review->wroteFiles()) return;
        // A merge can add folders and files in multiple cached subtrees.
        m_directoryCache.clear();
        QTimer::singleShot(0, this, [this, target] {
            if (agentTransferCandidate() == target) refresh();
        });
    });
    review->open();
}

QUrl SftpSessionPage::agentServerRoot() const
{
    auto root = profileUrl(m_profile);
    if (!root.isValid() || root.host().isEmpty()) return {};
    root.setPath(QStringLiteral("/"));
    return root;
}

void SftpSessionPage::setGlobalAiAccess(bool enabled)
{
    if (enabled == m_globalAiAccess) return;
    setAgentFileAccess(false);
    if (!enabled) return;
    m_agentRoot = agentServerRoot();
    if (!m_agentRoot.isValid()) return;
    m_agentLocalRoot = QDir::rootPath();
    m_globalAiAccess = true;
}

bool SftpSessionPage::setAgentFileAccess(bool enabled)
{
    if (!enabled) {
        m_globalAiAccess = false;
        m_agentRoot.clear();
        m_agentLocalRoot.clear();
        stopAgentFileJobs();
        m_agentFileResults.clear();
        m_agentFileOrder.clear();
        m_agentFileListings.clear();
        return true;
    }
    const QUrl remote = agentTransferCandidate();
    if (!remote.isValid()) return false;
    if (m_agentRoot != remote)
        setAgentFileAccess(false); // never carry grants or snapshots to a different root
    m_agentRoot = remote;
    return true;
}

QUrl SftpSessionPage::agentTransferCandidate() const
{
    auto clean = m_currentUrl.adjusted(QUrl::RemovePassword | QUrl::NormalizePathSegments);
    const QUrl verified = m_verifiedListing.adjusted(QUrl::RemovePassword | QUrl::NormalizePathSegments);
    if (!clean.isValid() || clean != verified || m_listingJob ||
        (clean.scheme() != QStringLiteral("ftp") && clean.scheme() != QStringLiteral("sftp")))
        return {};
    if (clean.path().isEmpty()) clean.setPath(QStringLiteral("/"));
    return clean;
}

void SftpSessionPage::updateAgentTreeProgress(const QString &id)
{
    auto *tree = dynamic_cast<AgentTreeJob *>(m_agentFileJobs.value(id).data());
    if (!tree) return;
    auto &result = m_agentFileResults[id];
    const auto progress = tree->snapshot();
    for (auto it = progress.constBegin(); it != progress.constEnd(); ++it)
        result.insert(it.key(), it.value());
}

QJsonObject SftpSessionPage::startAgentTreeTransfer(const QJsonObject &args, const QString &path,
                                                    const QString &resolvedRemotePath, bool download)
{
    const QString source = args.value(QStringLiteral("local_path")).toString();
    const QString prefix = localScopePrefix(m_agentLocalRoot);
    const QFileInfo dir(source);
    if (source.size() > 3500 || source.contains(QChar::Null) || !dir.isAbsolute() ||
        QDir::cleanPath(source) != source ||
        QFileInfo(m_agentLocalRoot).canonicalFilePath() != m_agentLocalRoot ||
        (source != m_agentLocalRoot && !source.startsWith(prefix)))
        return agentFileError(QStringLiteral("Use an absolute local_path inside file_agent_local_root from tab_list."), QStringLiteral("invalid_local_path"));
    if (!download && (!dir.isDir() || !dir.isReadable() || !dir.isExecutable() ||
                      dir.canonicalFilePath() != source))
        return agentFileError(QStringLiteral("Select an existing, readable local source directory."), QStringLiteral("invalid_local_path"));
    const auto localRelative = source == m_agentLocalRoot ? QString() : source.mid(prefix.size());
    if (download) {
        for (const auto &part : localRelative.split(QLatin1Char('/'), Qt::SkipEmptyParts))
            if (!AgentTreeJob::validSegment(part))
                return agentFileError(QStringLiteral("Unsupported local destination path segment."), QStringLiteral("invalid_local_path"));
    }
    const auto parts = path == QStringLiteral(".") ? QStringList{} : path.split(QLatin1Char('/'));
    for (const auto &part : parts) {
        if (!AgentUploadTreeJob::validSegment(part))
            return agentFileError(QStringLiteral("Unsupported target path segment."), QStringLiteral("invalid_remote_path"));
    }
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    reserveAgentFileResult(id);
    m_agentFileResults.insert(id, {{QStringLiteral("ok"), true},
                                  {QStringLiteral("job_id"), id},
                                  {QStringLiteral("state"), QStringLiteral("running")},
                                  {QStringLiteral("remote_path"), path},
                                  {QStringLiteral("preview"), args.value(QStringLiteral("preview")).toBool()},
                                  {QStringLiteral("overwrite"), args.value(QStringLiteral("overwrite")).toBool()}});
    AgentTreeJob *job = nullptr;
    const bool preview = args.value(QStringLiteral("preview")).toBool();
    const bool overwrite = args.value(QStringLiteral("overwrite")).toBool();
    if (preview) {
        auto &result = m_agentFileResults[id];
        result.insert(QStringLiteral("resolved_remote_path"), resolvedRemotePath);
        result.insert(QStringLiteral("local_path"), source);
    }
    const auto authenticate = [this](const QUrl &url) { return authenticatedUrl(url); };
    if (download) {
        job = new AgentDownloadTreeJob(m_agentLocalRoot, localRelative, m_agentRoot, parts,
                                       preview, overwrite, authenticate, this);
    } else {
        job = new AgentUploadTreeJob(source, m_agentRoot, parts, preview, overwrite,
            [this](const QString &file) { return validateAgentLocalPath(file, true); }, authenticate, this);
    }
    m_agentFileJobs.insert(id, job);
    m_treeTransfer->begin(id, download, preview, overwrite, [pending = QPointer<AgentTreeJob>(job)] {
        return pending ? pending->snapshot() : QJsonObject();
    }, [this, id] {
        agentFileOperation(QStringLiteral("file_cancel"), {{QStringLiteral("job_id"), id}});
    });
    emit agentFileActivityChanged(id, true);
    connect(job, &KJob::result, this, [this, id, job](KJob *) {
        if (m_agentFileJobs.value(id) != job) return;
        updateAgentTreeProgress(id);
        finishAgentFileJob(id, job->resultState());
    });
    job->start();
    updateAgentTreeProgress(id);
    // Bulk transfers have a longer envelope than a single file operation.
    QTimer::singleShot(30 * 60 * 1000, this, [this, id] {
        if (!m_agentFileJobs.contains(id)) return;
        updateAgentTreeProgress(id);
        if (const auto job = m_agentFileJobs.value(id)) job->kill(KJob::Quietly);
        finishAgentFileJob(id, QStringLiteral("timed_out"));
    });
    return m_agentFileResults.value(id);
}

QJsonObject SftpSessionPage::agentFileOperation(const QString &operation, const QJsonObject &args)
{
    if (!agentFileAccessAllowed())
        return agentFileError(QStringLiteral("In this FlpyLink tab, open File → Allow AI file transfers… and confirm both directories once."), QStringLiteral("file_access_off"));
    // Even an automatic grant must not race the initial key unlock or login.
    if (m_agentOrigin && !m_agentSessionReady)
        return agentFileError(QStringLiteral("Wait for the first directory listing. If it failed, check the file tab in FlpyLink and retry."),
                              QStringLiteral("file_session_not_ready"));
    const auto idKey = QStringLiteral("job_id");
    const auto okKey = QStringLiteral("ok");
    if (operation == QStringLiteral("file_list_page")) {
        const QString id = args.value(idKey).toString();
        const auto *snapshot = m_agentFileListings.object(id);
        if (!snapshot || !m_agentFileResults.contains(id))
            return agentFileError(QStringLiteral("No completed listing snapshot for this tab. Start file_list again."),
                                  QStringLiteral("listing_expired"));
        const int offset = args.value(QStringLiteral("offset")).toInt(-1);
        if (!snapshot->isContinuation(offset))
            return agentFileError(QStringLiteral("Use the next_offset returned by the previous page."),
                                  QStringLiteral("invalid_offset"));
        return snapshot->page(m_agentFileResults.value(id), offset);
    }
    if (operation == QStringLiteral("file_status") || operation == QStringLiteral("file_cancel")) {
        const QString id = args.value(idKey).toString();
        if (!m_agentFileResults.contains(id)) return agentFileError(QStringLiteral("Unknown file job for this tab."));
        updateAgentTreeProgress(id);
        if (operation == QStringLiteral("file_cancel") && m_agentFileJobs.contains(id)) {
            if (const auto job = m_agentFileJobs.value(id)) job->kill(KJob::Quietly);
            finishAgentFileJob(id, QStringLiteral("cancelled"));
        }
        return m_agentFileResults.value(id);
    }
    const bool treeDownload = operation == QStringLiteral("file_download_tree");
    const bool tree = treeDownload || operation == QStringLiteral("file_upload_tree");
    const bool upload = operation == QStringLiteral("file_upload");
    const bool download = operation == QStringLiteral("file_download");
    const bool mkdir = operation == QStringLiteral("file_mkdir");
    const bool list = operation == QStringLiteral("file_list");
    if (list && args.contains(QStringLiteral("page_size"))) {
        const int size = args.value(QStringLiteral("page_size")).toInt(-1);
        if (size < 1 || size > AgentFileListing::MaxPage)
            return agentFileError(QStringLiteral("page_size must be an integer from 1 to 250."),
                                  QStringLiteral("invalid_page_size"));
    }
    if (!tree && !upload && !download && !mkdir && !list && operation != QStringLiteral("file_stat"))
        return agentFileError(QStringLiteral("Unknown file operation."));
    if (m_uploadReview)
        return agentFileError(QStringLiteral("A user is reviewing a directory upload in this tab."),
                              QStringLiteral("manual_upload_busy"));
    if (tree && !m_agentFileJobs.isEmpty())
        return agentFileError(QStringLiteral("Wait for this tab's active jobs before starting a tree transfer."));
    for (const auto &job : std::as_const(m_agentFileJobs)) {
        if (dynamic_cast<AgentTreeJob *>(job.data()))
            return agentFileError(QStringLiteral("A tree transfer already owns this tab's bounded transfer slots."));
    }
    if (m_agentFileJobs.size() >= 4)
        return agentFileError(QStringLiteral("This tab already has four active file jobs."));
    // Only omission may target the approved directory, never a mistyped JSON value.
    const auto remote = args.value(QStringLiteral("remote_path"));
    const QString path = remote.isUndefined() && (list || tree) ? QStringLiteral(".") : remote.toString();
    if (path.isEmpty() || path.size() > 1024 || path.startsWith(QLatin1Char('/')) ||
        path.contains(QLatin1Char('\\')) || path.contains(QStringLiteral("://")))
        return agentFileError(QStringLiteral("Use a relative remote_path under file_agent_remote_root from tab_list, not an absolute path or URL."), QStringLiteral("invalid_remote_path"));
    for (const QChar ch : path)
        if (ch.category() == QChar::Other_Control)
            return agentFileError(QStringLiteral("Control characters are not valid in remote paths."), QStringLiteral("invalid_remote_path"));
    if ((upload || download || mkdir) && path == QStringLiteral("."))
        return agentFileError(QStringLiteral("A specific file or directory name is required."), QStringLiteral("invalid_remote_path"));
    QUrl target = m_agentRoot;
    QList<QUrl> checkpoints;
    if (path != QStringLiteral(".")) {
        const auto parts = path.split(QLatin1Char('/'));
        if (parts.size() > 32) return agentFileError(QStringLiteral("Remote path is too deep."), QStringLiteral("invalid_remote_path"));
        QString targetPath = m_agentRoot.path();
        for (const auto &part : parts) {
            if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral("..") || part.size() > 255)
                return agentFileError(QStringLiteral("Empty, dot and parent path segments are not allowed."), QStringLiteral("invalid_remote_path"));
            if (!targetPath.endsWith(QLatin1Char('/'))) targetPath += QLatin1Char('/');
            targetPath += part;
            target.setPath(targetPath, QUrl::DecodedMode);
            checkpoints.append(target);
        }
    }
    if ((tree || upload || download) && m_agentLocalRoot.isEmpty())
        return agentFileError(QStringLiteral("This tab has no local transfer grant. Ask the user to confirm both directories in this tab."),
                              QStringLiteral("local_access_off"));
    if (tree) return startAgentTreeTransfer(args, path, target.path(), treeDownload);
    if (upload || download) {
        const QString local = args.value(QStringLiteral("local_path")).toString();
        const QString invalid = validateAgentLocalPath(local, upload);
        if (!invalid.isEmpty()) return agentFileError(invalid, QStringLiteral("invalid_local_path"));
        const QFileInfo f(local);
        if (download && f.exists() && !args.value(QStringLiteral("preview")).toBool() &&
            !args.value(QStringLiteral("overwrite")).toBool())
            return agentFileError(QStringLiteral("Destination exists. Inspect it and explicitly request overwrite if authorized."));
    }
    const auto id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    reserveAgentFileResult(id);
    m_agentFileResults.insert(id, {{okKey, true}, {idKey, id},
                                  {QStringLiteral("state"), QStringLiteral("running")},
                                  {QStringLiteral("remote_path"), target.path()}});
    if (args.value(QStringLiteral("preview")).toBool()) {
        auto &result = m_agentFileResults[id];
        result.insert(QStringLiteral("preview"), true);
        result.insert(QStringLiteral("overwrite"), args.value(QStringLiteral("overwrite")).toBool());
        if (upload || download) result.insert(QStringLiteral("local_path"), args.value(QStringLiteral("local_path")));
    }
    m_agentFileJobs.insert(id, nullptr);
    emit agentFileActivityChanged(id, true);
    checkAgentFilePath(id, operation, args, checkpoints, target);
    QTimer::singleShot(120000, this, [this, id] {
        if (!m_agentFileJobs.contains(id)) return;
        if (const auto job = m_agentFileJobs.value(id)) job->kill(KJob::Quietly);
        finishAgentFileJob(id, QStringLiteral("timed_out"));
    });
    return m_agentFileResults.value(id);
}

void SftpSessionPage::finishAgentFileJob(const QString &id, const QString &state, int errorCode)
{
    if (!m_agentFileJobs.contains(id)) return;
    m_agentFileJobs.remove(id);
    auto &result = m_agentFileResults[id];
    result.insert(QStringLiteral("state"), state);
    result.insert(QStringLiteral("ok"), state == QStringLiteral("completed"));
    if (errorCode) result.insert(QStringLiteral("worker_error_code"), errorCode);
    m_treeTransfer->finish(id, result);
    emit agentFileActivityChanged(id, false);
}

void SftpSessionPage::checkAgentFilePath(const QString &id, const QString &operation,
                                        const QJsonObject &args, QList<QUrl> remaining,
                                        const QUrl &target)
{
    if (!agentFileAccessAllowed() || !m_agentFileJobs.contains(id)) return;
    if (remaining.isEmpty()) { startAgentFileJob(id, operation, args, target); return; }
    const QUrl check = remaining.takeFirst();
    auto *job = KIO::stat(authenticatedUrl(check), KIO::StatJob::SourceSide,
                          KIO::StatBasic, KIO::HideProgressInfo);
    configureAgentFileJob(job);
    m_agentFileJobs[id] = job;
    connect(job, &KJob::result, this, [this, job, id, operation, args, remaining, target](KJob *) {
        if (m_agentFileJobs.value(id) != job) return;
        const bool last = remaining.isEmpty();
        const bool creating = operation == QStringLiteral("file_upload") || operation == QStringLiteral("file_mkdir");
        if (job->error()) {
            if (last && creating && job->error() == KIO::ERR_DOES_NOT_EXIST)
                startAgentFileJob(id, operation, args, target);
            else finishAgentFileJob(id, QStringLiteral("failed"), job->error());
            return;
        }
        const auto entry = job->statResult();
        if (entry.isLink() || (!last && !entry.isDir())) {
            m_agentFileResults[id].insert(QStringLiteral("error"), QStringLiteral("Symbolic links and non-directory parents are not allowed."));
            finishAgentFileJob(id, QStringLiteral("failed"));
            return;
        }
        if (last && creating && args.value(QStringLiteral("preview")).toBool()) {
            auto &result = m_agentFileResults[id];
            result.insert(QStringLiteral("destination_exists"), true);
            result.insert(QStringLiteral("destination_type"), entry.isDir() ? QStringLiteral("directory") : QStringLiteral("file"));
            finishAgentFileJob(id, QStringLiteral("completed"));
            return;
        }
        if (last && creating && (!args.value(QStringLiteral("overwrite")).toBool() ||
            operation == QStringLiteral("file_mkdir") || entry.isDir())) {
            m_agentFileResults[id].insert(QStringLiteral("error"), QStringLiteral("Remote destination already exists."));
            finishAgentFileJob(id, QStringLiteral("failed"));
            return;
        }
        checkAgentFilePath(id, operation, args, remaining, target);
    });
}

void SftpSessionPage::startAgentFileJob(const QString &id, const QString &operation,
                                        const QJsonObject &args, const QUrl &target)
{
    if (!agentFileAccessAllowed() || !m_agentFileJobs.contains(id)) return;
    if (operation == QStringLiteral("file_upload") || operation == QStringLiteral("file_download")) {
        const auto invalid = validateAgentLocalPath(args.value(QStringLiteral("local_path")).toString(),
                                                    operation == QStringLiteral("file_upload"));
        if (!invalid.isEmpty()) {
            m_agentFileResults[id].insert(QStringLiteral("error"), invalid);
            finishAgentFileJob(id, QStringLiteral("failed"));
            return;
        }
    }
    if (args.value(QStringLiteral("preview")).toBool()) {
        m_agentFileResults[id].insert(QStringLiteral("destination_exists"),
            operation == QStringLiteral("file_download") &&
            QFileInfo::exists(args.value(QStringLiteral("local_path")).toString()));
        finishAgentFileJob(id, QStringLiteral("completed"));
        return;
    }
    const auto remote = authenticatedUrl(target);
    KIO::Job *job = nullptr;
    if (operation == QStringLiteral("file_list")) {
        const int size = args.value(QStringLiteral("page_size")).toInt(AgentFileListing::MaxPage);
        const auto snapshot = QSharedPointer<AgentFileListing>::create(size);
        const auto publish = [this, id, snapshot] {
            auto &result = m_agentFileResults[id];
            result = snapshot->page(result, 0);
            if (snapshot->isContinuation(result.value(QStringLiteral("next_offset")).toInt()))
                m_agentFileListings.insert(id, new AgentFileListing(*snapshot));
        };
        // Use the same control-channel listing as the browser on FTP networks
        // where LIST stalls. Re-read the server, never export cached UI rows.
        if (m_preferFtpStat && isFtpProtocol() && target.adjusted(QUrl::RemovePath) == profileUrl(m_profile)) {
            auto *stat = new FtpStatJob(target, m_cachedPassword, this, m_profile.proxy);
            m_agentFileJobs[id] = stat;
            connect(stat, &KJob::result, this, [this, id, stat, snapshot, publish] {
                if (m_agentFileJobs.value(id) != stat || !agentFileAccessAllowed()) return;
                if (stat->error()) {
                    finishAgentFileJob(id, QStringLiteral("failed"), stat->error());
                    return;
                }
                for (const auto &item : stat->items) {
                    snapshot->append({{"name", item.name},
                                      {"type", item.link ? "symlink" : item.directory ? "directory" : "file"},
                                      {"size_bytes", item.size}, {"modified_unix", -1}});
                }
                publish();
                finishAgentFileJob(id, QStringLiteral("completed"));
            });
            stat->start();
            return;
        }
        auto *listing = KIO::listDir(remote, KIO::HideProgressInfo);
        connect(listing, &KIO::ListJob::entries, this,
                [this, id, listing, snapshot](KIO::Job *, const KIO::UDSEntryList &entries) {
            if (m_agentFileJobs.value(id) != listing) return;
            for (const auto &entry : entries) {
                const auto name = entry.stringValue(KIO::UDSEntry::UDS_NAME);
                if (name.isEmpty() || name == QStringLiteral(".") || name == QStringLiteral("..")) continue;
                snapshot->append(agentFileEntry(entry));
            }
        });
        // Register before the common completion handler: neither failures nor
        // cancelled or revoked jobs may expose partial pages as a valid list.
        connect(listing, &KJob::result, this, [this, id, listing, publish](KJob *) {
            if (m_agentFileJobs.value(id) == listing && !listing->error() && agentFileAccessAllowed())
                publish();
        });
        job = listing;
    } else if (operation == QStringLiteral("file_stat")) {
        auto *stat = KIO::stat(remote, KIO::StatJob::SourceSide, KIO::StatBasic | KIO::StatTime,
                              KIO::HideProgressInfo);
        connect(stat, &KJob::result, this, [this, stat, id](KJob *) {
            if (m_agentFileJobs.value(id) == stat && !stat->error())
                m_agentFileResults[id].insert(QStringLiteral("entry"), agentFileEntry(stat->statResult()));
        });
        job = stat;
    } else if (operation == QStringLiteral("file_mkdir")) {
        job = KIO::mkdir(remote);
    } else {
        const auto local = QUrl::fromLocalFile(args.value(QStringLiteral("local_path")).toString());
        const bool upload = operation == QStringLiteral("file_upload");
        auto flags = KIO::JobFlags(KIO::HideProgressInfo);
        if (args.value(QStringLiteral("overwrite")).toBool()) flags |= KIO::Overwrite;
        job = KIO::file_copy(upload ? local : remote, upload ? remote : local, -1, flags);
    }
    configureAgentFileJob(job);
    m_agentFileJobs[id] = job;
    connect(job, &KJob::result, this, [this, id, job](KJob *) {
        if (m_agentFileJobs.value(id) != job) return;
        finishAgentFileJob(id, job->error() ? QStringLiteral("failed") : QStringLiteral("completed"), job->error());
    });
}
