#pragma once

#include <QUrl>
#include <QHash>
#include <QVector>
#include <QWidget>

#include "profilemodel.h"

class QAction;
class QLineEdit;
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
    void setupUi();
    void loadUrl(const QUrl &url, bool addHistory = true);
    void goBack();
    void goUp();
    void openSelected(const QModelIndex &index);
    void openRemoteFile(const QUrl &url);
    void showContextMenu(const QPoint &pos);
    QList<QUrl> selectedRemoteUrls() const;
    QUrl selectedRemoteUrl() const;
    QUrl childUrl(const QString &name) const;
    void setStatus(const QString &status);
    void uploadUrls(const QList<QUrl> &urls, const QUrl &destination = {});
    void setRemoteClipboard(bool cut);
    void updateClipboardVisuals();
    void updateActions();
    QTreeWidgetItem *trackTransfer(KJob *job, const QString &operation, const QString &name);
    KJob *selectedTransferJob() const;
    void updateTransferControls();
    void pauseSelectedTransfer();
    void resumeSelectedTransfer();
    void cancelSelectedTransfer();
    void clearFinishedTransfers();
    void startSshfsMount();
    void stopSshfsMount();
    bool isSshfsMounted() const;
    QUrl sshfsLocalUrl(const QUrl &remoteUrl) const;
    void updateDragAvailability();
    QUrl authenticatedUrl(const QUrl &url) const;
    QByteArray savedPassword() const;
    static QUrl profileUrl(const RemminaProfile &profile);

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
    QPushButton *m_pauseTransfer = nullptr;
    QPushButton *m_resumeTransfer = nullptr;
    QPushButton *m_cancelTransfer = nullptr;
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
