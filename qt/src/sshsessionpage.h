#pragma once

#include <QWidget>
#include <QByteArray>
#include <QStringList>
#include <QJsonObject>

#include "profilemodel.h"
#include "terminalappearance.h"

class QTermWidget;
class QLocalServer;
class QLocalSocket;
class SshWorkspace;

class SshSessionPage final : public QWidget {
    Q_OBJECT

public:
    explicit SshSessionPage(RemminaProfile profile, QWidget *parent = nullptr,
                            QStringList agentArguments = {}, QStringList agentEnvironment = {},
                            QString agentExecutable = {}, bool requestedByAgent = false);
    SshWorkspace *workspace() const { return m_workspace; }
    bool agentOrigin() const { return !m_agentExecutable.isEmpty(); }
    QString inputOwner() const { return m_inputOwner; }
    void setInputOwner(const QString &owner);
    QJsonObject agentOutputSince(qint64 offset) const;
    const RemminaProfile &profile() const { return m_profile; }
    QString displayName() const;
    QString agentSessionId() const { return m_agentSessionId; }
    QString visibleTerminalText() const;
    bool sendAgentText(const QString &text);
    bool agentSessionRunning() const;
    QString directorySourceId() const { return m_directorySourceId; }
    void watchDirectoryReports(bool enabled);
    bool sendAgentKey(const QString &key);
    void closeSessionAsync();

public slots:
    void reconnect();
    void openSftp();
    void copy();
    void paste();
    void find();
    void zoomIn();
    void zoomOut();
    void resetZoom();
    void editAppearance();
    void focusTerminal();

signals:
    void displayTitleChanged(const QString &title);
    void statusChanged(const QString &status);
    void sessionEnded();
    void directoryReported(const QString &path);
    void directoryReportsStopped();
    void sftpRequested(const RemminaProfile &profile);
    void duplicateRequested(const RemminaProfile &profile);

private slots:
    void onFinished();

protected:
    void showEvent(QShowEvent *event) override;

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
    SshWorkspace *m_workspace = nullptr;
    TerminalAppearance m_appearance;
    QLocalServer *m_askpassServer = nullptr;
    QString m_askpassToken;
    bool m_askpassDialogOpen = false;
    bool m_running = false;
    QString m_directorySourceId;
    QMetaObject::Connection m_directoryReports;
    QString m_agentSessionId;
    QStringList m_agentArguments, m_agentEnvironment;
    QString m_agentExecutable;
    QString m_inputOwner = QStringLiteral("shared");
    QByteArray m_agentOutput;
    qint64 m_agentOutputEnd = 0;
};
