#pragma once

#include <QMainWindow>

#include "profilemodel.h"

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
    static void openSshSession(const RemminaProfile &profile);
    static void openSftpSession(const RemminaProfile &profile);
    static void openVncSession(const RemminaProfile &profile);
    static void openRdpSession(const RemminaProfile &profile);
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

private:
    explicit SessionWindow(QString registryKey, QWidget *parent = nullptr);
    void setupMenus();
    QString addSshSession(const RemminaProfile &profile, QStringList arguments = {},
                          QStringList environment = {}, QString executable = {}, bool select = true);
    void addSftpSession(const RemminaProfile &profile, bool allowDuplicate = false);
    void addVncSession(const RemminaProfile &profile);
    void addRdpSession(const RemminaProfile &profile);
    SshSessionPage *currentSshPage() const;
    SftpSessionPage *currentSftpPage() const;
    VncSessionPage *currentVncPage() const;
    RdpSessionPage *currentRdpPage() const;
    void updateWindowTitle();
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
    QString m_registryKey;
    QTabWidget *m_tabs = nullptr;
    QMenu *m_fileMenu = nullptr;
};
