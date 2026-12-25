#pragma once

#include <QDeadlineTimer>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <functional>

struct RemminaProfile;
class QWidget;

// The desktop owns the decision. An MCP process can disappear while the user
// reviews the request, and another client can read the result by its opaque ID.
class ConnectionRequests final : public QObject {
public:
    explicit ConnectionRequests(QWidget *owner);
    using Open = std::function<QJsonObject(const RemminaProfile &)>;
    QJsonObject request(const RemminaProfile &profile, const QString &reason, Open open);
    QJsonObject pendingFor(const QString &path) const;
    QJsonObject status(const QString &id) const;

private:
    struct Result {
        QString id;
        QJsonObject data;
        QDeadlineTimer expiry;
    };
    QWidget *m_owner;
    QString m_pendingPath;
    QJsonObject m_pending;
    QList<Result> m_results;
};
