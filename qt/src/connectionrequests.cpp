#include "connectionrequests.h"
#include "connectionapprovaldialog.h"
#include "profileconnection.h"

#include <QSettings>
#include <QTimer>
#include <QUuid>

namespace {
QJsonObject failure(const QString &code, const QString &message)
{
    return {{QStringLiteral("ok"), false}, {QStringLiteral("reason_code"), code},
            {QStringLiteral("error"), message}};
}

bool globalFileAccess(const RemminaProfile &profile)
{
    const auto protocol = profile.protocol.toUpper();
    return (protocol == QStringLiteral("SFTP") || protocol == QStringLiteral("FTP")) &&
           QSettings().value(QStringLiteral("ai/globalAccess"), false).toBool();
}
}

ConnectionRequests::ConnectionRequests(QWidget *owner) : QObject(owner), m_owner(owner) {}

QJsonObject ConnectionRequests::pendingFor(const QString &path) const
{
    return path == m_pendingPath ? m_pending : QJsonObject{};
}

QJsonObject ConnectionRequests::status(const QString &id) const
{
    if (!m_pending.isEmpty() && id == m_pending.value(QStringLiteral("request_id")).toString())
        return m_pending;
    for (const auto &result : m_results)
        if (result.id == id && !result.expiry.hasExpired()) return result.data;
    return failure(QStringLiteral("request_not_found"),
                   QStringLiteral("Unknown or expired connection request. Check tab_list before starting another."));
}

QJsonObject ConnectionRequests::request(const RemminaProfile &profile, const QString &reason, Open open)
{
    if (!m_pending.isEmpty()) {
        if (profile.filePath == m_pendingPath) return m_pending;
        return failure(QStringLiteral("confirmation_busy"),
                       QStringLiteral("Another connection is awaiting a decision in FlpyLink."));
    }

    const auto id = QStringLiteral("open-") + QUuid::createUuid().toString(QUuid::Id128);
    const bool global = globalFileAccess(profile);
    auto *dialog = new ConnectionApprovalDialog(profile, global, m_owner);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_pendingPath = profile.filePath;
    m_pending = {{QStringLiteral("ok"), true}, {QStringLiteral("state"), QStringLiteral("awaiting_confirmation")},
                 {QStringLiteral("request_id"), id}, {QStringLiteral("protocol"), profile.protocol.toUpper()},
                 {QStringLiteral("reason_code"), reason},
                 {QStringLiteral("hint"), QStringLiteral("Ask the user to confirm in FlpyLink within two minutes. Poll session_open_status with request_id. Never request a password.")}};

    // No nested event loop on the desktop D-Bus call. Only this local dialog
    // can trigger the interactive connection path, never a status read.
    constexpr int timeoutMs = 120000;
    const QDeadlineTimer deadline(timeoutMs, Qt::PreciseTimer);
    connect(dialog, &QDialog::finished, this, [this, profile, global, id, deadline, open = std::move(open)](int choice) {
        if (id != m_pending.value(QStringLiteral("request_id")).toString()) return;
        QJsonObject result;
        if (deadline.hasExpired()) {
            result = failure(QStringLiteral("confirmation_expired"), QStringLiteral("Connection request expired."));
        } else if (choice != QDialog::Accepted) {
            result = failure(QStringLiteral("connection_declined"), QStringLiteral("User declined the connection. Do not retry."));
        } else {
            // Profile or file scope may have changed during the review. Only
            // open the exact saved entry and scope the person just saw.
            result = failure(QStringLiteral("profile_changed"),
                             QStringLiteral("Saved profile or access settings changed. Review them before reconnecting."));
            if (global == globalFileAccess(profile)) {
                const auto current = discoverRemminaProfiles();
                for (const auto &candidate : current) {
                    if (candidate != profile) continue;
                    result = open(candidate);
                    break;
                }
            }
        }
        m_pending = {};
        m_pendingPath.clear();
        if (m_results.size() >= 16) m_results.removeFirst();
        m_results.append({id, result, QDeadlineTimer(300000)});
    });
    QTimer::singleShot(timeoutMs, Qt::PreciseTimer, dialog, &QDialog::reject);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
    return m_pending;
}
