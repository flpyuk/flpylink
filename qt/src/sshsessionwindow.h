#pragma once

#include <QMainWindow>

#include "profilemodel.h"

class QAction;
class QTermWidget;

class SshSessionWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit SshSessionWindow(RemminaProfile profile, QWidget *parent = nullptr);

private slots:
    void startSession();
    void openSftp();
    void toggleFullscreen();
    void sessionFinished();

private:
    void setupMenus();
    QStringList sshArguments() const;
    static void splitServer(const QString &server, QString *host, QString *port);

    RemminaProfile m_profile;
    QTermWidget *m_terminal = nullptr;
    QAction *m_reconnectAction = nullptr;
};
