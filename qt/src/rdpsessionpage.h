#pragma once

#include <QPointer>
#include <QWidget>

#include "profilemodel.h"

class RdpDisplayWidget;
class RdpWorker;
class QThread;

class RdpSessionPage final : public QWidget {
    Q_OBJECT

public:
    explicit RdpSessionPage(const RemminaProfile &profile, QWidget *parent = nullptr,
                            bool agentOrigin = false);
    ~RdpSessionPage() override;

    QString displayName() const;
    const RemminaProfile &profile() const { return m_profile; }
    bool agentOrigin() const { return m_agentOrigin; }
    void reconnect();

    bool confirmCertificate(const QString &host, quint16 port,
                            const QString &subject, const QString &issuer,
                            const QString &fingerprint);
    QByteArray requestPassword(const QString &prompt);

signals:
    void statusChanged(const QString &status);
    void frameReceived(const QSize &size);

private:
    void startConnection();
    void stopConnection();

    RemminaProfile m_profile;
    const bool m_agentOrigin;
    RdpDisplayWidget *m_display = nullptr;
    QThread *m_thread = nullptr;
    QPointer<RdpWorker> m_worker;
};
