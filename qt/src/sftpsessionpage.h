#pragma once

#include <QUrl>
#include <QHash>
#include <QVector>
#include <QWidget>

#include "profilemodel.h"

class QAction;
class QCheckBox;
class QLineEdit;
class QFileSystemWatcher;
class QStandardItemModel;
class QTableView;
class QMenu;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;
class QTimer;
class KJob;

class SftpSessionPage final : public QWidget {
    Q_OBJECT

public:
    explicit SftpSessionPage(const RemminaProfile &profile, QWidget *parent = nullptr);
    ~SftpSessionPage() override;
    QString displayName() const;
    const RemminaProfile &profile() const { return m_profile; }
    void refresh();
    void goHome();
    void goForward();
    void uploadFiles();
    void uploadFolder();
    void downloadSelected();
    void copySelected();
    void cutSelected();
    void pasteClipboard();
    void openSelectedItem();
    void createFolder();
    void renameSelected();
    void deleteSelected();

signals:
    void statusChanged(const QString &status);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool usesSshTransport() const;
    bool isFtpProtocol() const;
    QString protocolLabel() const;
    QString remoteScheme() const;
    void setupUi();
    void loadUrl(const QUrl &url, bool addHistory = true);
    void goBack();
    void goUp();
    void openSelected(const QModelIndex &index);
    void openRemoteFile(const QUrl &url);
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
    void startSshfsMount();
    void stopSshfsMount();
    bool isSshfsMounted() const;
    QUrl sshfsLocalUrl(const QUrl &remoteUrl) const;
    void updateDragAvailability();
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

    RemminaProfile m_profile;
    QUrl m_currentUrl;
    QVector<QUrl> m_history;
    QVector<QUrl> m_forwardHistory;
    QUrl m_homeUrl;
    QLineEdit *m_address = nullptr;
    QTableView *m_view = nullptr;
    QStandardItemModel *m_model = nullptr;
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
    QTimer *m_sshfsPollTimer = nullptr;
    QString m_sshfsMountDir;
    QString m_sshfsUnitName;
    bool m_sshfsReady = false;
    bool m_suppressesSshAgent = false;
    bool m_sshfsStarting = false;
    int m_sshfsPollCount = 0;
    mutable QByteArray m_cachedPassword;
    mutable bool m_passwordLoaded = false;
};
