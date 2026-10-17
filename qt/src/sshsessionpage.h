#pragma once

#include <QWidget>

#include "profilemodel.h"

class QTermWidget;
class QLocalServer;
class QLocalSocket;

class SshSessionPage final : public QWidget {
    Q_OBJECT

public:
    explicit SshSessionPage(RemminaProfile profile, QWidget *parent = nullptr);
    const RemminaProfile &profile() const { return m_profile; }
    QString displayName() const;
    QString agentSessionId() const { return m_agentSessionId; }
    QString visibleTerminalText() const;
    bool sendAgentText(const QString &text);
    bool agentSessionRunning() const;
    bool sendAgentKey(const QString &key);

public slots:
    void reconnect();
    void openSftp();
    void copy();
    void paste();
    void find();
    void zoomIn();
    void zoomOut();
    void focusTerminal();

signals:
    void displayTitleChanged(const QString &title);
    void statusChanged(const QString &status);
    void sessionEnded();
    void sftpRequested(const RemminaProfile &profile);
    void duplicateRequested(const RemminaProfile &profile);

private slots:
    void onFinished();

private:
    void startSession();
    void acceptAskpassConnections();
    void readAskpassRequest(QLocalSocket *socket);
    void configureTerminalInteraction();
    void showTerminalContextMenu(QWidget *target, const QPoint &localPos);
    QStringList sshArguments() const;
    QStringList sshEnvironment() const;
    static void splitServer(const QString &server, QString *host, QString *port);

    RemminaProfile m_profile;
    QTermWidget *m_terminal = nullptr;
    QLocalServer *m_askpassServer = nullptr;
    QString m_askpassToken;
    bool m_askpassDialogOpen = false;
    bool m_running = false;
    QString m_agentSessionId;
};
