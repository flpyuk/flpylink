#pragma once

#include <QMainWindow>
#include <QHash>
#include <QSet>
#include <QStringList>
#include <QJsonObject>

#include "profilemodel.h"

class QAction;
class QToolBar;
class QSplitter;
class QTabWidget;
class QMenu;
class QEvent;
class SshSessionPage;
class SftpSessionPage;
class VncSessionPage;
class RdpSessionPage;

class SessionWindow final : public QMainWindow {
    Q_OBJECT

public:
    // Snapshot the real QTabWidgets in window creation order and tab order.
    static QStringList agentTabs();
    static void applyGlobalAiAccess(bool enabled);
    static bool attachTab(const QString &tabId);
    static bool closeTabById(const QString &tabId);
    // Native UI only: this action can revoke, never create, a grant.
    static bool revokeTabFileAccess(const QString &tabId);
    static QString agentFileTabOperation(const QString &tabId, const QString &operation,
                                         const QString &argumentsJson);
    static void openSshSession(const RemminaProfile &profile);
    static void openSftpSession(const RemminaProfile &profile);
    static void openVncSession(const RemminaProfile &profile);
    static void openRdpSession(const RemminaProfile &profile);
    static int agentSessionCount();
    static QString existingFileTab(const RemminaProfile &profile, bool *agentOrigin);
    static QString openRequestedTab(const RemminaProfile &profile, bool userConfirmed);
    static QStringList agentSshSessions();
    static QString openAgentSshSession(const RemminaProfile &profile, const QStringList &arguments,
                                       const QStringList &environment, const QString &executable);
    static QString agentSshRead(const QString &id, qint64 offset);
    static bool agentSshClose(const QString &id, bool userInitiated = false);
    static bool agentSshAttach(const QString &id);
    static bool agentSshControl(const QString &id, const QString &owner);
    static QString agentSshVisibleText(const QString &sessionId);
    static bool agentSshSendText(const QString &sessionId, const QString &text);
    static bool agentSshSendKey(const QString &sessionId, const QString &key);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    explicit SessionWindow(QString registryKey, QWidget *parent = nullptr);
    static SessionWindow *windowForProfile(const RemminaProfile &profile);
    void setupMenus();
    void showPalette(const QList<QAction *> &localActions);
    void updateWorkspace();
    QWidget *matchingPage(QWidget *source) const;
    void rememberPair(QWidget *ssh, QWidget *files);
    QWidget *tabPage(int index) const;
    int tabIndex(QWidget *page) const;
    int activePaneIndex() const;
    void toggleSplit();
    void applySplitLayout();
    void rememberSplitLayout();
    bool canPreviewDirectory() const;
    void endSplit();
    void swapFileTab(QWidget *from, QWidget *to);
    void focusSplitPane(bool files);
    void removeTab(int index);
    QString addSshSession(const RemminaProfile &profile, QStringList arguments = {},
                          QStringList environment = {}, QString executable = {}, bool select = true,
                          bool requestedByAgent = false);
    QString addSftpSession(const RemminaProfile &profile, bool allowDuplicate = false,
                           const QString &directorySource = {}, bool agentOrigin = false);
    QString addVncSession(const RemminaProfile &profile, bool agentOrigin = false);
    QString addRdpSession(const RemminaProfile &profile, bool agentOrigin = false);
    SshSessionPage *currentSshPage() const;
    SftpSessionPage *currentSftpPage() const;
    VncSessionPage *currentVncPage() const;
    RdpSessionPage *currentRdpPage() const;
    void updateWindowTitle();
    void registerRemoteTab(QWidget *page, const QString &protocol, bool agentOrigin, QString id = {});
    void setTabActivity(QWidget *page, const QString &token, bool active);
    void pulseTabActivity(QWidget *page);
    void updateTabBadge(QWidget *page);
    static SessionWindow *findTab(const QString &id, QWidget **pageOut);

    static QString registryKeyFor(const RemminaProfile &profile, int tabMode);

private slots:
    void closeCurrentTab();
    void closeTab(int index);
    void nextTab();
    void previousTab();
    void showConnectionManager();
    void cloneCurrentSession();
    void reconnectCurrent();
    void openCurrentSftp();
    void copyCurrent();
    void cutCurrent();
    void pasteCurrent();
    void findCurrent();
    void zoomInCurrent();
    void zoomOutCurrent();
    void toggleFullscreen();
    void sftpOpenCurrent();
    void sftpUploadFiles();
    void sftpUploadFolder();
    void sftpDownloadSelected();
    void sftpCreateFolder();
    void sftpRenameSelected();
    void sftpDeleteSelected();

private:
    struct TabState {
        QString id;
        QString protocol;
        QString title;
        QSet<QString> active;
        quint64 activitySerial = 0;
        QString directorySource; // only set on a file tab created by this exact live SSH session
        bool agentOrigin = false;
        bool userConfirmed = false;
    };
    QHash<QWidget *, TabState> m_remoteTabs;
    QString m_windowId;
    QString m_registryKey;
    QTabWidget *m_tabs = nullptr;
    QMenu *m_fileMenu = nullptr;
    QToolBar *m_workspace = nullptr;
    QAction *m_input = nullptr;
    QAction *m_transfer = nullptr;
    QAction *m_switchPane = nullptr;
    QAction *m_find = nullptr;
    QAction *m_appearance = nullptr;
    QAction *m_resetZoom = nullptr;
    QAction *m_reconnect = nullptr;
    QAction *m_paste = nullptr;
    QHash<QWidget *, QWidget *> m_companions;
    QAction *m_splitAction = nullptr;
    QAction *m_directoryPreview = nullptr;
    QSplitter *m_workspaceSplit = nullptr;
    QWidget *m_splitTerminal = nullptr;
    QWidget *m_splitFiles = nullptr;
    QWidget *m_fileSlot = nullptr;
    QAction *m_sideBySide = nullptr;
    QAction *m_splitAccessStatus = nullptr;
    QAction *m_performance = nullptr;
    QAction *m_processes = nullptr;
    QAction *m_forwarding = nullptr;
    QAction *m_collapsePanels = nullptr;
    bool m_filesFocused = false;
    bool m_changingSplit = false;
};
