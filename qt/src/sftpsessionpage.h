#pragma once

#include "agentfilelisting.h"
#include <QCache>
#include <QUrl>
#include <QHash>
#include <QJsonObject>
#include <QPointer>
#include <QVector>
#include <QWidget>

#include "profilemodel.h"

class QAction;
class QCheckBox;
class QLabel;
class QLineEdit;
class QFileSystemWatcher;
class QStandardItemModel;
class QSortFilterProxyModel;
class QTableView;
class QMenu;
class QPushButton;
class QToolBar;
class QVBoxLayout;
class QTreeWidget;
class QTreeWidgetItem;
class QTimer;
class QProgressBar;
class QProcess;
class QLocalServer;
class QLocalSocket;
class QDialog;
class KJob;
class RemoteTextEditor;
class AgentTransferCard;

class SftpSessionPage final : public QWidget {
    Q_OBJECT

public:
    explicit SftpSessionPage(const RemminaProfile &profile, QWidget *parent = nullptr,
                             bool agentOrigin = false);
    ~SftpSessionPage() override;
    QString displayName() const;
    const RemminaProfile &profile() const { return m_profile; }
    bool agentOrigin() const { return m_agentOrigin; }
    // A grant can predate the first authenticated directory listing.
    bool agentSessionReady() const { return m_agentSessionReady; }
    void refresh();
    void goHome();
    void goForward();
    void uploadFiles();
    void uploadFolder();
    void uploadDirectoryContents();
    void downloadSelected();
    void copySelected();
    void cutSelected();
    void pasteClipboard();
    void openSelectedItem();
    void editSelectedText();
    bool closeTextEditors();
    bool hasTextEditors() const { return !m_textEditors.isEmpty(); }
    Q_INVOKABLE void showFileFilter();
    // Read-only, memory-only views for an explicitly paired SSH terminal.
    QUrl directoryPreviewRoot() const;
    QString directoryPreviewSummary(const QString &path) const;
    void createFolder();
    void renameSelected();
    void deleteSelected();
    QUrl agentTransferCandidate() const;
    QUrl agentServerRoot() const;
    void setGlobalAiAccess(bool enabled);
    bool hasGlobalAiAccess() const { return m_globalAiAccess; }
    bool setAgentTransferScope(const QUrl &expectedRemote, const QString &localDirectory);
    bool setAgentFileAccess(bool enabled);
    bool agentFileAccessAllowed() const { return m_agentRoot.isValid(); }
    QString agentFileScope() const { return m_agentRoot.path(); }
    bool setAgentLocalScope(const QString &directory);
    QString agentLocalScope() const { return m_agentLocalRoot; }
    QJsonObject agentFileOperation(const QString &operation, const QJsonObject &args);

signals:
    void statusChanged(const QString &status);
    void agentFileActivityChanged(const QString &token, bool active);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    friend class SftpPageListingTest; // hermetic file:// KIO navigation smoke tests
    bool usesSshTransport() const;
    bool isFtpProtocol() const;
    bool needsPassword() const;
    QString protocolLabel() const;
    QString remoteScheme() const;
    void setupUi();
    void setupDirectoryTools(QToolBar *toolbar, QVBoxLayout *root);
    void setupFileDetails(QVBoxLayout *root);
    void updateFilterSummary();
    void updateFileDetails();
    QString currentDirectoryPath() const;
    struct DirectoryEntry {
        QString name;
        bool directory = false;
        qint64 size = -1;
        qint64 modified = 0;
        qint64 permissions = -1;
        bool link = false;
        bool verifiedName = false;
    };
    struct CachedDirectory {
        QVector<DirectoryEntry> items;
        qint64 savedAtMs = 0;
        bool directListing = false;
    };
    void loadUrl(const QUrl &url, bool addHistory = true);
    void requestDirectoryListing();
    bool tryFtpStatListing(quint64 generation);
    bool preparePrivateKeyForListing();
    bool keyContextUnchanged() const;
    void runKeyCheck(const QString &sshAdd, const QString &keyPath, bool probe);
    bool startKeyUnlockServer();
    void promptForPrivateKey();
    bool saveChosenPrivateKey();
    void handleKeyUnlockRequest(QLocalSocket *socket);
    void finishKeyUnlock(bool success);
    void rememberUnlockedKey(const QByteArray &value);

    void beginDirectoryListing(quint64 generation);
    void setListingLoading(bool loading);
    void showListingFailure(const QString &message);
    void appendDirectoryEntries(const QVector<DirectoryEntry> &entries);
    QUrl currentPlace() const;
    void togglePlace();
    void populatePlaces(QMenu *menu);
    void goBack();
    void goUp();
    void openSelected(const QModelIndex &index);
    void openRemoteFile(const QUrl &url);
    QUrl editableTextUrl() const;
    void readTextFile(const QUrl &url, RemoteTextEditor *editor = nullptr,
                      const QByteArray &confirmedHash = {});
    void textFileReady(const QUrl &url, RemoteTextEditor *editor, const QByteArray &bytes,
                       const QByteArray &confirmedHash);
    void registerOpenedRemoteFile(const QUrl &remoteUrl, const QString &localPath,
                                  qint64 remoteSize, qint64 remoteModified);
    void noteOpenedRemoteFileChanged(const QString &path);
    void scanOpenedRemoteFiles();
    void maybePromptChangedRemoteFiles();
    void promptChangedRemoteFile(const QString &localPath);
    void checkRemoteAndUploadOpenedFile(const QString &localPath);
    void uploadOpenedFile(const QString &localPath);
    void refreshOpenedRemoteBaseline(const QString &localPath);
    static QByteArray fileSha256(const QString &path);
    void showContextMenu(const QPoint &pos);
    QList<QUrl> selectedRemoteUrls() const;
    QUrl selectedRemoteUrl() const;
    QUrl childUrl(const QString &name) const;
    void setStatus(const QString &status);
    void uploadUrls(const QList<QUrl> &urls, const QUrl &destination = {});
    void previewDirectoryUpload(const QString &source, const QUrl &target);
    QPointer<QDialog> m_uploadReview;
    void startKioDownload(const QList<QUrl> &cleanUrls, const QString &folder);
    void startParallelDownload(const QUrl &cleanUrl, const QString &finalPath,
                               qint64 remoteSize, qint64 remoteModified);
    void setRemoteClipboard(bool cut);
    void copyRemoteItemsServerSide(const QList<QUrl> &sources);
    void copyRemoteItemsViaKio(const QList<QUrl> &sources);
    void updateClipboardVisuals();
    void updateActions();
    QTreeWidgetItem *trackTransfer(KJob *job, const QString &operation, const QString &name);
    KJob *selectedTransferJob() const;
    void updateTransferControls();
    void pauseSelectedTransfer();
    void resumeSelectedTransfer();
    void cancelSelectedTransfer();
    void clearFinishedTransfers();
    void showTransferContextMenu(const QPoint &pos);
    void removeSelectedTransferRecord();
    void copySelectedTransferError();
    QUrl authenticatedUrl(const QUrl &url) const;
    QByteArray savedPassword() const;
    static QUrl profileUrl(const RemminaProfile &profile);

    struct OpenedRemoteFile {
        QUrl remoteUrl;
        QString localPath;
        QByteArray syncedHash;
        QByteArray currentHash;
        qint64 remoteSize = -1;
        qint64 remoteModified = 0;
        bool dirty = false;
        bool checkingRemote = false;
        bool uploading = false;
    };

    void startAgentFileJob(const QString &id, const QString &operation,
                           const QJsonObject &args, const QUrl &target);
    void checkAgentFilePath(const QString &id, const QString &operation,
                            const QJsonObject &args, QList<QUrl> remaining,
                            const QUrl &target);
    void finishAgentFileJob(const QString &id, const QString &state, int errorCode = 0);
    QString validateAgentLocalPath(const QString &path, bool upload) const;
    void updateAgentTreeProgress(const QString &id);
    QJsonObject startAgentTreeTransfer(const QJsonObject &args, const QString &path,
                                       const QString &resolvedRemotePath, bool download);
    void stopAgentFileJobs();
    bool m_globalAiAccess = false;
    QString m_agentLocalRoot;
    QUrl m_agentRoot;
    QUrl m_verifiedListing;
    void reserveAgentFileResult(const QString &id);
    QStringList m_agentFileOrder;
    QHash<QString, QJsonObject> m_agentFileResults;
    QCache<QString, AgentFileListing> m_agentFileListings{4}; // bounded per-tab LRU
    QHash<QString, QPointer<KJob>> m_agentFileJobs;
    RemminaProfile m_profile;
    const bool m_agentOrigin;
    bool m_agentSessionReady = false;
    const QString m_routeScope;
    QUrl m_currentUrl;
    QVector<QUrl> m_places; // per-tab, never serialized or shared through MCP
    QVector<QUrl> m_history;
    QVector<QUrl> m_forwardHistory;
    QUrl m_homeUrl;
    QWidget *m_listingNotice = nullptr;
    QLabel *m_listingNoticeText = nullptr;
    QLineEdit *m_address = nullptr;
    QTableView *m_view = nullptr;
    QStandardItemModel *m_model = nullptr;
    QSortFilterProxyModel *m_filtered = nullptr;
    QAction *m_copyPath = nullptr;
    QAction *m_filterAction = nullptr;
    QLineEdit *m_filter = nullptr;
    QLabel *m_filterSummary = nullptr;
    QAction *m_detailsAction = nullptr;
    QAction *m_editText = nullptr;
    QHash<QUrl, QPointer<RemoteTextEditor>> m_textEditors;
    QHash<QUrl, QPointer<KJob>> m_textJobs;
    QWidget *m_details = nullptr;
    QLabel *m_detailName = nullptr;
    QLabel *m_detailSummary = nullptr;
    QLineEdit *m_detailPath = nullptr;
    QProgressBar *m_listingProgress = nullptr;
    QPointer<KJob> m_listingJob;
    QPointer<QProcess> m_passwordLookup;
    QPointer<QProcess> m_keyUnlockProcess;
    QPointer<QLocalServer> m_keyUnlockServer;
    QPointer<QDialog> m_keyUnlockDialog;
    QPointer<QDialog> m_keyChoiceDialog;
    bool m_chosenKeyPending = false;
    bool m_saveChosenKey = false;
    QByteArray m_keyUnlockToken;
    QByteArray m_keyUnlockScope;
    QByteArray m_keyAgentSocket;
    QByteArray m_verifiedKeyScope;
    QByteArray m_keyUnlockRemember;

    quint64 m_listingGeneration = 0;
    QHash<QString, CachedDirectory> m_directoryCache;
    QVector<DirectoryEntry> m_receivedDirectoryEntries;
    bool m_showingCachedDirectory = false;
    QAction *m_backAction = nullptr;
    QAction *m_upAction = nullptr;
    QAction *m_forwardAction = nullptr;
    QAction *m_homeAction = nullptr;
    QAction *m_uploadAction = nullptr;
    QAction *m_refreshAction = nullptr;
    QAction *m_copyAction = nullptr;
    QAction *m_cutAction = nullptr;
    QAction *m_pasteAction = nullptr;
    QTreeWidget *m_transfers = nullptr;
    AgentTransferCard *m_treeTransfer = nullptr;
    QFileSystemWatcher *m_openFileWatcher = nullptr;
    QTimer *m_openFileDebounce = nullptr;
    QHash<QString, OpenedRemoteFile> m_openedRemoteFiles;
    bool m_openFilePromptActive = false;
    QPushButton *m_pauseTransfer = nullptr;
    QPushButton *m_resumeTransfer = nullptr;
    QPushButton *m_cancelTransfer = nullptr;
    QCheckBox *m_parallelDownloads = nullptr;
    QPushButton *m_clearTransfers = nullptr;
    QHash<QTreeWidgetItem *, KJob *> m_transferJobs;
    QList<QUrl> m_remoteClipboard;
    bool m_remoteClipboardCut = false;
    bool m_suppressesSshAgent = false;
    mutable QByteArray m_cachedPassword;
    bool m_preferFtpStat = false;
    mutable bool m_passwordLoaded = false;
};
