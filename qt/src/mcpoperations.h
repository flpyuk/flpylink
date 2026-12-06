#pragma once

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>

class QSocketNotifier;

// Local SSH/SFTP operations reachable exclusively through an explicitly
// configured MCP stdio process. Never forwards saved secrets to the agent.
class McpOperations : public QObject {
public:
    explicit McpOperations(QObject *parent = nullptr);
    ~McpOperations() override;

    static bool supports(const QString &name);
    QJsonObject call(const QString &name, const QJsonObject &args);
    QJsonObject listPtys();

private:
    struct PtySession {
        QString profile;
        int master = -1;
        qint64 pid = -1;
        QSocketNotifier *reader = nullptr;
        QByteArray pending;
        bool lostOutput = false;
        bool ended = false;
        int exitCode = -1;
    };

    QHash<QString, PtySession *> ptys;
    QJsonObject execute(const QString &name, const QJsonObject &args);
    QJsonObject startPty(const QJsonObject &args);
    QJsonObject readPty(const QJsonObject &args);
    QJsonObject writePty(const QJsonObject &args);
    QJsonObject closePty(const QJsonObject &args);
    void drainPty(PtySession *session);
    void updatePty(PtySession *session);
    void destroyPty(PtySession *session);
};
