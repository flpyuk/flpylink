#include "vncsessionpage.h"
#include "proxysocket.h"
#include "protocolhelpers.h"

#include <rfb/rfbclient.h>
#include <rfb/keysym.h>

#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <atomic>
#include <cstdlib>
#include <cstring>

namespace {
void *kVncWorkerTag = &kVncWorkerTag;

uint32_t qtKeyToKeysym(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Backspace: return XK_BackSpace;
    case Qt::Key_Tab: return XK_Tab;
    case Qt::Key_Return: case Qt::Key_Enter: return XK_Return;
    case Qt::Key_Escape: return XK_Escape;
    case Qt::Key_Insert: return XK_Insert;
    case Qt::Key_Delete: return XK_Delete;
    case Qt::Key_Home: return XK_Home;
    case Qt::Key_End: return XK_End;
    case Qt::Key_PageUp: return XK_Page_Up;
    case Qt::Key_PageDown: return XK_Page_Down;
    case Qt::Key_Left: return XK_Left;
    case Qt::Key_Up: return XK_Up;
    case Qt::Key_Right: return XK_Right;
    case Qt::Key_Down: return XK_Down;
    case Qt::Key_Shift: return XK_Shift_L;
    case Qt::Key_Control: return XK_Control_L;
    case Qt::Key_Alt: return XK_Alt_L;
    case Qt::Key_Meta: return XK_Super_L;
    case Qt::Key_CapsLock: return XK_Caps_Lock;
    case Qt::Key_NumLock: return XK_Num_Lock;
    case Qt::Key_F1: return XK_F1; case Qt::Key_F2: return XK_F2;
    case Qt::Key_F3: return XK_F3; case Qt::Key_F4: return XK_F4;
    case Qt::Key_F5: return XK_F5; case Qt::Key_F6: return XK_F6;
    case Qt::Key_F7: return XK_F7; case Qt::Key_F8: return XK_F8;
    case Qt::Key_F9: return XK_F9; case Qt::Key_F10: return XK_F10;
    case Qt::Key_F11: return XK_F11; case Qt::Key_F12: return XK_F12;
    default: break;
    }
    const QString text = event->text();
    if (text.isEmpty())
        return 0;
    const uint codepoint = text.at(0).unicode();
    return codepoint <= 0xff ? codepoint : (0x01000000u | codepoint);
}
}

class VncWorker final : public QObject {
    Q_OBJECT
public:
    VncWorker(QString host, quint16 port, QByteArray password, QString proxy)
        : m_host(std::move(host)), m_port(port), m_password(std::move(password)), m_proxy{std::move(proxy)} {}

public slots:
    void run()
    {
        m_stop = false;
        rfbClient *client = rfbGetClient(8, 3, 4);
        if (!client) {
            emit failed(tr("无法创建 LibVNCClient 实例"));
            emit finished();
            return;
        }
        m_client = client;
        rfbClientSetClientData(client, kVncWorkerTag, this);
        client->canHandleNewFBSize = TRUE;
        client->GetPassword = [](rfbClient *c) -> char * {
            auto *self = static_cast<VncWorker *>(rfbClientGetClientData(c, kVncWorkerTag));
            if (!self || self->m_password.isEmpty()) return nullptr;
            return strdup(self->m_password.constData());
        };
        client->MallocFrameBuffer = [](rfbClient *c) -> rfbBool {
            free(c->frameBuffer);
            const size_t bytes = size_t(c->width) * size_t(c->height) * 4u;
            c->frameBuffer = static_cast<uint8_t *>(calloc(bytes, 1));
            return c->frameBuffer ? TRUE : FALSE;
        };
        client->GotFrameBufferUpdate = [](rfbClient *c, int, int, int, int) {
            auto *self = static_cast<VncWorker *>(rfbClientGetClientData(c, kVncWorkerTag));
            if (!self || !c->frameBuffer || c->width <= 0 || c->height <= 0) return;
            QImage view(c->frameBuffer, c->width, c->height, c->width * 4,
                        QImage::Format_RGB32);
            emit self->frameReady(view.copy());
        };

        QByteArray endpoint = m_host.toUtf8() + ':' + QByteArray::number(m_port);
        QByteArray program("remmina-qt-vnc");
        char *argv[] = {program.data(), endpoint.data(), nullptr};
        int argc = 2;
        ProxySocket tunnel;
        if (m_proxy.custom()) {
            client->sock = tunnel.open(m_proxy, m_host, m_port);
            if (client->sock == RFB_INVALID_SOCKET) {
                emit failed(tr("无法通过指定代理连接 VNC 服务器"));
                cleanup();
                emit finished();
                return;
            }
            client->listenSpecified = TRUE;
        }
        if (!rfbInitClient(client, &argc, argv)) {
            // rfbInitClient consumes and frees the client on failure.
            m_client = nullptr;
            emit failed(tr("VNC 连接或身份验证失败"));
            emit finished();
            return;
        }
        emit connected(client->width, client->height);
        if (client->frameBuffer) {
            QImage view(client->frameBuffer, client->width, client->height,
                        client->width * 4, QImage::Format_RGB32);
            emit frameReady(view.copy());
        }

        while (!m_stop.load()) {
            const int ready = WaitForMessage(client, 50000);
            if (ready < 0)
                break;
            if (ready > 0) {
                QMutexLocker locker(&m_ioMutex);
                if (!HandleRFBServerMessage(client))
                    break;
            }
        }
        cleanup();
        emit disconnected();
        emit finished();
    }

    void stop() { m_stop = true; }
    void pointerEvent(int x, int y, int mask)
    {
        QMutexLocker locker(&m_ioMutex);
        if (m_client) SendPointerEvent(m_client, x, y, mask);
    }
    void keyEvent(quint32 keysym, bool down)
    {
        QMutexLocker locker(&m_ioMutex);
        if (m_client && keysym) SendKeyEvent(m_client, keysym, down ? TRUE : FALSE);
    }

signals:
    void connected(int width, int height);
    void disconnected();
    void failed(const QString &message);
    void frameReady(const QImage &image);
    void finished();

private:
    void cleanup()
    {
        QMutexLocker locker(&m_ioMutex);
        rfbClient *client = m_client;
        m_client = nullptr;
        if (!client) return;
        uint8_t *fb = client->frameBuffer;
        client->frameBuffer = nullptr;
        rfbClientCleanup(client);
        free(fb);
    }

    QString m_host;
    quint16 m_port = 5900;
    QByteArray m_password;
    ProfileProxy m_proxy;
    std::atomic_bool m_stop{false};
    QMutex m_ioMutex;
    rfbClient *m_client = nullptr;
};

class VncDisplayWidget final : public QWidget {
    Q_OBJECT
public:
    explicit VncDisplayWidget(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setAutoFillBackground(true);
    }

    void setFrame(const QImage &image) { m_frame = image; update(); }

signals:
    void pointerEvent(int x, int y, int mask);
    void keyEvent(quint32 keysym, bool down);

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().window());
        if (m_frame.isNull()) {
            painter.drawText(rect(), Qt::AlignCenter, tr("正在等待 VNC 画面…"));
            return;
        }
        const QSize scaled = m_frame.size().scaled(size(), Qt::KeepAspectRatio);
        m_target = QRect(QPoint((width() - scaled.width()) / 2,
                               (height() - scaled.height()) / 2), scaled);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(m_target, m_frame);
    }
    void mousePressEvent(QMouseEvent *e) override { setFocus(); updatePointer(e); }
    void mouseReleaseEvent(QMouseEvent *e) override { updatePointer(e); }
    void mouseMoveEvent(QMouseEvent *e) override { updatePointer(e); }
    void wheelEvent(QWheelEvent *e) override
    {
        const QPoint remote = remotePoint(e->position().toPoint());
        if (remote.x() < 0) return;
        const int wheelMask = e->angleDelta().y() > 0 ? 8 : 16;
        emit pointerEvent(remote.x(), remote.y(), m_buttons | wheelMask);
        emit pointerEvent(remote.x(), remote.y(), m_buttons);
        e->accept();
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (!e->isAutoRepeat()) emit keyEvent(qtKeyToKeysym(e), true);
        e->accept();
    }
    void keyReleaseEvent(QKeyEvent *e) override
    {
        if (!e->isAutoRepeat()) emit keyEvent(qtKeyToKeysym(e), false);
        e->accept();
    }

private:
    QPoint remotePoint(const QPoint &point) const
    {
        if (m_frame.isNull() || !m_target.contains(point) || m_target.width() <= 0 || m_target.height() <= 0)
            return {-1, -1};
        const int x = qBound(0, (point.x() - m_target.x()) * m_frame.width() / m_target.width(), m_frame.width() - 1);
        const int y = qBound(0, (point.y() - m_target.y()) * m_frame.height() / m_target.height(), m_frame.height() - 1);
        return {x, y};
    }
    void updatePointer(QMouseEvent *e)
    {
        m_buttons = 0;
        if (e->buttons() & Qt::LeftButton) m_buttons |= 1;
        if (e->buttons() & Qt::MiddleButton) m_buttons |= 2;
        if (e->buttons() & Qt::RightButton) m_buttons |= 4;
        const QPoint remote = remotePoint(e->position().toPoint());
        if (remote.x() >= 0) emit pointerEvent(remote.x(), remote.y(), m_buttons);
        e->accept();
    }

    QImage m_frame;
    QRect m_target;
    int m_buttons = 0;
};

VncSessionPage::VncSessionPage(const RemminaProfile &profile, QWidget *parent, bool agentOrigin)
    : QWidget(parent), m_profile(profile), m_agentOrigin(agentOrigin)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_display = new VncDisplayWidget(this);
    layout->addWidget(m_display, 1);
    QTimer::singleShot(0, this, &VncSessionPage::startConnection);
}

VncSessionPage::~VncSessionPage()
{
    stopConnection();
}

QString VncSessionPage::displayName() const
{
    return tr("VNC — %1").arg(m_profile.name.isEmpty() ? m_profile.server : m_profile.name);
}

void VncSessionPage::reconnect()
{
    stopConnection();
    startConnection();
}

void VncSessionPage::startConnection()
{
    const RemoteEndpoint endpoint = parseRemoteEndpoint(m_profile.server, 5900);
    if (!endpoint.valid) {
        emit statusChanged(tr("无效的 VNC 服务器地址：%1").arg(m_profile.server));
        return;
    }
    if (m_agentOrigin && m_profile.sshTunnelEnabled) {
        emit statusChanged(tr("VNC 连接失败，无法使用此配置的 SSH 隧道。"));
        return;
    }
    const QByteArray password = lookupProfileSecret(m_profile.filePath, QByteArrayLiteral("password"), m_agentOrigin);
    if (m_agentOrigin && password.isEmpty()) {
        emit statusChanged(tr("VNC 连接失败，无法读取已保存的密码。"));
        return;
    }
    m_thread = new QThread(this);
    m_worker = new VncWorker(endpoint.host, endpoint.port, password, m_profile.proxy);
    m_worker->moveToThread(m_thread);

    connect(m_thread, &QThread::started, m_worker, &VncWorker::run);
    connect(m_worker, &VncWorker::frameReady, m_display, &VncDisplayWidget::setFrame, Qt::QueuedConnection);
    connect(m_worker, &VncWorker::frameReady, this, [this](const QImage &image) {
        emit frameReceived(image.size());
    }, Qt::QueuedConnection);
    connect(m_worker, &VncWorker::connected, this, [this](int w, int h) {
        emit statusChanged(tr("VNC 已连接 — %1×%2").arg(w).arg(h));
    });
    connect(m_worker, &VncWorker::failed, this, &VncSessionPage::statusChanged);
    connect(m_worker, &VncWorker::disconnected, this, [this] {
        emit statusChanged(tr("VNC 已断开"));
    });
    connect(m_worker, &VncWorker::finished, m_thread, &QThread::quit, Qt::DirectConnection);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_display, &VncDisplayWidget::pointerEvent, m_worker, &VncWorker::pointerEvent, Qt::DirectConnection);
    connect(m_display, &VncDisplayWidget::keyEvent, m_worker, &VncWorker::keyEvent, Qt::DirectConnection);
    emit statusChanged(tr("正在连接 VNC %1:%2 …").arg(endpoint.host).arg(endpoint.port));
    m_thread->start();
}

void VncSessionPage::stopConnection()
{
    if (!m_thread) return;
    if (m_worker)
        m_worker->stop();
    if (!m_thread->wait(1500)) {
        m_thread->requestInterruption();
        m_thread->quit();
        m_thread->wait(500);
    }
    m_thread->deleteLater();
    m_worker = nullptr;
    m_thread = nullptr;
}

#include "vncsessionpage.moc"
