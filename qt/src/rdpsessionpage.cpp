#include "rdpsessionpage.h"
#include "proxysocket.h"
#include <freerdp/transport_io.h>
#include "profiledocument.h"
#include "protocolhelpers.h"

#include <freerdp/client/cmdline.h>
#include <freerdp/freerdp.h>
#include <freerdp/gdi/gdi.h>
#include <freerdp/input.h>
#include <freerdp/scancode.h>
#include <freerdp/settings.h>
#include <winpr/synch.h>

#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMessageBox>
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
struct QtRdpContext {
    rdpContext context;
    RdpWorker *worker = nullptr;
};

UINT32 qtKeyToScancode(int key)
{
    switch (key) {
    case Qt::Key_Escape: return RDP_SCANCODE_ESCAPE;
    case Qt::Key_1: return RDP_SCANCODE_KEY_1; case Qt::Key_2: return RDP_SCANCODE_KEY_2;
    case Qt::Key_3: return RDP_SCANCODE_KEY_3; case Qt::Key_4: return RDP_SCANCODE_KEY_4;
    case Qt::Key_5: return RDP_SCANCODE_KEY_5; case Qt::Key_6: return RDP_SCANCODE_KEY_6;
    case Qt::Key_7: return RDP_SCANCODE_KEY_7; case Qt::Key_8: return RDP_SCANCODE_KEY_8;
    case Qt::Key_9: return RDP_SCANCODE_KEY_9; case Qt::Key_0: return RDP_SCANCODE_KEY_0;
    case Qt::Key_Minus: return RDP_SCANCODE_OEM_MINUS;
    case Qt::Key_Equal: return RDP_SCANCODE_OEM_PLUS;
    case Qt::Key_Backspace: return RDP_SCANCODE_BACKSPACE;
    case Qt::Key_Tab: return RDP_SCANCODE_TAB;
    case Qt::Key_Q: return RDP_SCANCODE_KEY_Q; case Qt::Key_W: return RDP_SCANCODE_KEY_W;
    case Qt::Key_E: return RDP_SCANCODE_KEY_E; case Qt::Key_R: return RDP_SCANCODE_KEY_R;
    case Qt::Key_T: return RDP_SCANCODE_KEY_T; case Qt::Key_Y: return RDP_SCANCODE_KEY_Y;
    case Qt::Key_U: return RDP_SCANCODE_KEY_U; case Qt::Key_I: return RDP_SCANCODE_KEY_I;
    case Qt::Key_O: return RDP_SCANCODE_KEY_O; case Qt::Key_P: return RDP_SCANCODE_KEY_P;
    case Qt::Key_BracketLeft: return RDP_SCANCODE_OEM_4;
    case Qt::Key_BracketRight: return RDP_SCANCODE_OEM_6;
    case Qt::Key_Return: case Qt::Key_Enter: return RDP_SCANCODE_RETURN;
    case Qt::Key_Control: return RDP_SCANCODE_LCONTROL;
    case Qt::Key_A: return RDP_SCANCODE_KEY_A; case Qt::Key_S: return RDP_SCANCODE_KEY_S;
    case Qt::Key_D: return RDP_SCANCODE_KEY_D; case Qt::Key_F: return RDP_SCANCODE_KEY_F;
    case Qt::Key_G: return RDP_SCANCODE_KEY_G; case Qt::Key_H: return RDP_SCANCODE_KEY_H;
    case Qt::Key_J: return RDP_SCANCODE_KEY_J; case Qt::Key_K: return RDP_SCANCODE_KEY_K;
    case Qt::Key_L: return RDP_SCANCODE_KEY_L;
    case Qt::Key_Semicolon: return RDP_SCANCODE_OEM_1;
    case Qt::Key_Apostrophe: return RDP_SCANCODE_OEM_7;
    case Qt::Key_QuoteLeft: return RDP_SCANCODE_OEM_3;
    case Qt::Key_Shift: return RDP_SCANCODE_LSHIFT;
    case Qt::Key_Backslash: return RDP_SCANCODE_OEM_5;
    case Qt::Key_Z: return RDP_SCANCODE_KEY_Z; case Qt::Key_X: return RDP_SCANCODE_KEY_X;
    case Qt::Key_C: return RDP_SCANCODE_KEY_C; case Qt::Key_V: return RDP_SCANCODE_KEY_V;
    case Qt::Key_B: return RDP_SCANCODE_KEY_B; case Qt::Key_N: return RDP_SCANCODE_KEY_N;
    case Qt::Key_M: return RDP_SCANCODE_KEY_M;
    case Qt::Key_Comma: return RDP_SCANCODE_OEM_COMMA;
    case Qt::Key_Period: return RDP_SCANCODE_OEM_PERIOD;
    case Qt::Key_Slash: return RDP_SCANCODE_OEM_2;
    case Qt::Key_Alt: return RDP_SCANCODE_LMENU;
    case Qt::Key_Space: return RDP_SCANCODE_SPACE;
    case Qt::Key_CapsLock: return RDP_SCANCODE_CAPSLOCK;
    case Qt::Key_F1: return RDP_SCANCODE_F1; case Qt::Key_F2: return RDP_SCANCODE_F2;
    case Qt::Key_F3: return RDP_SCANCODE_F3; case Qt::Key_F4: return RDP_SCANCODE_F4;
    case Qt::Key_F5: return RDP_SCANCODE_F5; case Qt::Key_F6: return RDP_SCANCODE_F6;
    case Qt::Key_F7: return RDP_SCANCODE_F7; case Qt::Key_F8: return RDP_SCANCODE_F8;
    case Qt::Key_F9: return RDP_SCANCODE_F9; case Qt::Key_F10: return RDP_SCANCODE_F10;
    case Qt::Key_F11: return RDP_SCANCODE_F11; case Qt::Key_F12: return RDP_SCANCODE_F12;
    case Qt::Key_Insert: return RDP_SCANCODE_INSERT;
    case Qt::Key_Delete: return RDP_SCANCODE_DELETE;
    case Qt::Key_Home: return RDP_SCANCODE_HOME;
    case Qt::Key_End: return RDP_SCANCODE_END;
    case Qt::Key_PageUp: return RDP_SCANCODE_PRIOR;
    case Qt::Key_PageDown: return RDP_SCANCODE_NEXT;
    case Qt::Key_Left: return RDP_SCANCODE_LEFT;
    case Qt::Key_Right: return RDP_SCANCODE_RIGHT;
    case Qt::Key_Up: return RDP_SCANCODE_UP;
    case Qt::Key_Down: return RDP_SCANCODE_DOWN;
    case Qt::Key_Meta: return RDP_SCANCODE_LWIN;
    default: return RDP_SCANCODE_UNKNOWN;
    }
}

QSize parseResolution(const QString &value)
{
    const QStringList parts = value.trimmed().toLower().split('x');
    if (parts.size() != 2) return {1280, 800};
    bool okW = false, okH = false;
    const int w = parts.at(0).toInt(&okW);
    const int h = parts.at(1).toInt(&okH);
    if (!okW || !okH || w < 320 || h < 200) return {1280, 800};
    return {w, h};
}
}

class RdpWorker final : public QObject {
    Q_OBJECT
public:
    RdpWorker(RdpSessionPage *page, QString host, quint16 port,
              QString username, QString domain, QByteArray password,
              QSize resolution, bool ignoreCertificate)
        : m_promptPage(page->agentOrigin() ? nullptr : page), m_host(std::move(host)), m_port(port),
          m_username(std::move(username)), m_domain(std::move(domain)),
          m_password(std::move(password)), m_resolution(resolution),
          m_ignoreCertificate(!page->agentOrigin() && ignoreCertificate), m_proxy{page->profile().proxy} {}

public slots:
    void run()
    {
        m_stop = false;
        freerdp *instance = freerdp_new();
        if (!instance) {
            emit failed(tr("无法创建 FreeRDP 实例"));
            emit finished();
            return;
        }
        m_instance = instance;
        instance->ContextSize = sizeof(QtRdpContext);
        instance->ContextNew = [](freerdp *, rdpContext *) -> BOOL { return TRUE; };
        instance->ContextFree = [](freerdp *, rdpContext *) {};
        instance->PreConnect = [](freerdp *) -> BOOL { return TRUE; };
        instance->PostConnect = [](freerdp *i) -> BOOL {
            auto *ctx = reinterpret_cast<QtRdpContext *>(i->context);
            if (!ctx || !ctx->worker) return FALSE;
            if (!gdi_init(i, PIXEL_FORMAT_BGRA32)) return FALSE;
            i->context->update->BeginPaint = [](rdpContext *) -> BOOL { return TRUE; };
            i->context->update->EndPaint = [](rdpContext *context) -> BOOL {
                auto *qctx = reinterpret_cast<QtRdpContext *>(context);
                if (!qctx || !qctx->worker) return FALSE;
                qctx->worker->publishFrame();
                return TRUE;
            };
            i->context->update->DesktopResize = [](rdpContext *context) -> BOOL {
                auto *qctx = reinterpret_cast<QtRdpContext *>(context);
                if (!qctx || !qctx->worker || !context->gdi) return FALSE;
                const UINT32 w = freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopWidth);
                const UINT32 h = freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopHeight);
                if (!gdi_resize(context->gdi, w, h)) return FALSE;
                qctx->worker->publishFrame();
                return TRUE;
            };
            ctx->worker->publishFrame();
            return TRUE;
        };
        instance->VerifyCertificateEx = [](freerdp *i, const char *host, UINT16 port,
                                           const char *, const char *subject,
                                           const char *issuer, const char *fingerprint,
                                           DWORD) -> DWORD {
            auto *ctx = reinterpret_cast<QtRdpContext *>(i->context);
            if (!ctx || !ctx->worker) return 0;
            if (ctx->worker->m_ignoreCertificate) return 2;
            bool accepted = false;
            RdpSessionPage *page = ctx->worker->m_promptPage;
            if (page) {
                QMetaObject::invokeMethod(page, [&] {
                    accepted = page->confirmCertificate(QString::fromUtf8(host), port,
                        QString::fromUtf8(subject ? subject : ""),
                        QString::fromUtf8(issuer ? issuer : ""),
                        QString::fromUtf8(fingerprint ? fingerprint : ""));
                }, Qt::BlockingQueuedConnection);
            }
            return accepted ? 2 : 0;
        };
        instance->AuthenticateEx = [](freerdp *i, char **username, char **password,
                                      char **domain, rdp_auth_reason) -> BOOL {
            auto *ctx = reinterpret_cast<QtRdpContext *>(i->context);
            if (!ctx || !ctx->worker) return FALSE;
            auto *self = ctx->worker;
            if (password && *password && **password) return TRUE;
            QByteArray entered;
            if (self->m_promptPage) {
                QMetaObject::invokeMethod(self->m_promptPage, [&] {
                    entered = self->m_promptPage->requestPassword(QObject::tr("RDP 密码："));
                }, Qt::BlockingQueuedConnection);
            }
            if (entered.isEmpty()) return FALSE;
            if (username && (!*username || !**username) && !self->m_username.isEmpty()) {
                free(*username); *username = _strdup(self->m_username.toUtf8().constData());
            }
            if (domain && (!*domain || !**domain) && !self->m_domain.isEmpty()) {
                free(*domain); *domain = _strdup(self->m_domain.toUtf8().constData());
            }
            if (password) { free(*password); *password = _strdup(entered.constData()); }
            return TRUE;
        };

        if (!freerdp_context_new(instance)) {
            emit failed(tr("无法初始化 FreeRDP context"));
            cleanup();
            emit finished();
            return;
        }
        auto *qctx = reinterpret_cast<QtRdpContext *>(instance->context);
        qctx->worker = this;
        rdpSettings *settings = instance->context->settings;
        const QByteArray host = m_host.toUtf8();
        const QByteArray username = m_username.toUtf8();
        const QByteArray domain = m_domain.toUtf8();
        freerdp_settings_set_string(settings, FreeRDP_ServerHostname, host.constData());
        freerdp_settings_set_uint32(settings, FreeRDP_ServerPort, m_port);
        if (!m_proxy.value.isEmpty()) {
            // FreeRDP's built-in proxy honors NO_PROXY even when a profile
            // explicitly requests a tunnel. Override only this context's TCP
            // connection and let FreeRDP handle the original TLS peer.
            const auto *defaults = freerdp_get_io_callbacks(instance->context);
            rdpTransportIo io = defaults ? *defaults : rdpTransportIo{};
            if (m_proxy.custom()) {
                io.TCPConnect = [](rdpContext *context, rdpSettings *, const char *target,
                                   int port, DWORD timeout) -> int {
                    auto *self = reinterpret_cast<QtRdpContext *>(context)->worker;
                    return self->m_tunnel.open(self->m_proxy, QString::fromUtf8(target), port,
                                               timeout > 0 && timeout < 12000 ? timeout : 12000);
                };
            }
            if (!m_proxy.valid() || !defaults ||
                !freerdp_settings_set_uint32(settings, FreeRDP_ProxyType, PROXY_TYPE_IGNORE) ||
                (m_proxy.custom() && !freerdp_set_io_callbacks(instance->context, &io))) {
                emit failed(tr("无法设置 RDP 代理服务器"));
                cleanup();
                emit finished();
                return;
            }
        }
        if (!username.isEmpty()) freerdp_settings_set_string(settings, FreeRDP_Username, username.constData());
        if (!domain.isEmpty()) freerdp_settings_set_string(settings, FreeRDP_Domain, domain.constData());
        if (!m_password.isEmpty()) {
            freerdp_settings_set_string(settings, FreeRDP_Password, m_password.constData());
            freerdp_settings_set_bool(settings, FreeRDP_AutoLogonEnabled, TRUE);
        }
        freerdp_settings_set_uint32(settings, FreeRDP_DesktopWidth, m_resolution.width());
        freerdp_settings_set_uint32(settings, FreeRDP_DesktopHeight, m_resolution.height());
        freerdp_settings_set_uint32(settings, FreeRDP_ColorDepth, 32);
        freerdp_settings_set_bool(settings, FreeRDP_SoftwareGdi, TRUE);
        if (!freerdp_settings_set_bool(settings, FreeRDP_IgnoreCertificate, m_ignoreCertificate ? TRUE : FALSE) ||
            (!m_promptPage && (!freerdp_settings_set_bool(settings, FreeRDP_AutoAcceptCertificate, FALSE) ||
                               !freerdp_settings_set_bool(settings, FreeRDP_AutoDenyCertificate, TRUE)))) {
            emit failed(tr("无法设置 RDP 证书验证策略"));
            cleanup();
            emit finished();
            return;
        }

        if (!freerdp_connect(instance)) {
            const UINT32 error = freerdp_get_last_error(instance->context);
            emit failed(tr("RDP 连接失败：%1").arg(QString::fromUtf8(freerdp_get_last_error_string(error))));
            cleanup();
            emit finished();
            return;
        }
        emit connected(freerdp_settings_get_uint32(settings, FreeRDP_DesktopWidth),
                       freerdp_settings_get_uint32(settings, FreeRDP_DesktopHeight));

        while (!m_stop.load() && !freerdp_shall_disconnect_context(instance->context)) {
            HANDLE handles[64] = {};
            const DWORD count = freerdp_get_event_handles(instance->context, handles, 64);
            if (count == 0) break;
            const DWORD wait = WaitForMultipleObjects(count, handles, FALSE, 100);
            if (wait == WAIT_FAILED) break;
            QMutexLocker locker(&m_ioMutex);
            if (!freerdp_check_event_handles(instance->context)) break;
        }
        cleanup();
        emit disconnected();
        emit finished();
    }

    void stop()
    {
        m_stop = true;
        QMutexLocker locker(&m_ioMutex);
        if (m_instance && m_instance->context)
            freerdp_abort_connect_context(m_instance->context);
    }

    void mouseEvent(quint16 flags, int x, int y)
    {
        QMutexLocker locker(&m_ioMutex);
        if (m_instance && m_instance->context && m_instance->context->input)
            freerdp_input_send_mouse_event(m_instance->context->input, flags,
                                           quint16(qMax(0, x)), quint16(qMax(0, y)));
    }

    void keyEvent(quint32 scancode, bool down, bool repeat)
    {
        QMutexLocker locker(&m_ioMutex);
        if (m_instance && m_instance->context && m_instance->context->input &&
            scancode != RDP_SCANCODE_UNKNOWN)
            freerdp_input_send_keyboard_event_ex(m_instance->context->input,
                                                 down ? TRUE : FALSE,
                                                 repeat ? TRUE : FALSE, scancode);
    }

    void unicodeEvent(quint16 code, bool down)
    {
        QMutexLocker locker(&m_ioMutex);
        if (m_instance && m_instance->context && m_instance->context->input)
            freerdp_input_send_unicode_keyboard_event(m_instance->context->input,
                down ? 0 : KBD_FLAGS_RELEASE, code);
    }

    void publishFrame()
    {
        freerdp *instance = m_instance;
        if (!instance || !instance->context || !instance->context->gdi) return;
        rdpGdi *gdi = instance->context->gdi;
        if (!gdi->primary_buffer || gdi->width <= 0 || gdi->height <= 0) return;
        QImage image(gdi->primary_buffer, gdi->width, gdi->height, int(gdi->stride),
                     QImage::Format_ARGB32);
        emit frameReady(image.copy());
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
        freerdp *instance = m_instance;
        m_instance = nullptr;
        if (!instance) return;
        if (instance->context) {
            if (!freerdp_shall_disconnect_context(instance->context))
                freerdp_disconnect(instance);
            if (instance->context->gdi)
                gdi_free(instance);
            freerdp_context_free(instance);
        }
        freerdp_free(instance);
    }

    // MCP workers must never queue a blocking GUI prompt, including on an authentication retry.
    RdpSessionPage *const m_promptPage;
    QString m_host;
    quint16 m_port = 3389;
    QString m_username;
    QString m_domain;
    QByteArray m_password;
    QSize m_resolution;
    bool m_ignoreCertificate = false;
    ProfileProxy m_proxy;
    ProxySocket m_tunnel;
    std::atomic_bool m_stop{false};
    QMutex m_ioMutex;
    freerdp *m_instance = nullptr;
};

class RdpDisplayWidget final : public QWidget {
    Q_OBJECT
public:
    explicit RdpDisplayWidget(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setAutoFillBackground(true);
    }
    void setFrame(const QImage &image) { m_frame = image; update(); }

signals:
    void mouseEvent(quint16 flags, int x, int y);
    void keyEvent(quint32 scancode, bool down, bool repeat);
    void unicodeEvent(quint16 code, bool down);

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), palette().window());
        if (m_frame.isNull()) {
            painter.drawText(rect(), Qt::AlignCenter, tr("正在等待 RDP 画面…"));
            return;
        }
        const QSize scaled = m_frame.size().scaled(size(), Qt::KeepAspectRatio);
        m_target = QRect(QPoint((width() - scaled.width()) / 2,
                               (height() - scaled.height()) / 2), scaled);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(m_target, m_frame);
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        const QPoint p = remotePoint(e->position().toPoint());
        if (p.x() >= 0) emit mouseEvent(PTR_FLAGS_MOVE, p.x(), p.y());
        e->accept();
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        setFocus();
        const QPoint p = remotePoint(e->position().toPoint());
        if (p.x() < 0) return;
        quint16 button = 0;
        if (e->button() == Qt::LeftButton) button = PTR_FLAGS_BUTTON1;
        else if (e->button() == Qt::RightButton) button = PTR_FLAGS_BUTTON2;
        else if (e->button() == Qt::MiddleButton) button = PTR_FLAGS_BUTTON3;
        if (button) emit mouseEvent(PTR_FLAGS_DOWN | button, p.x(), p.y());
        e->accept();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        const QPoint p = remotePoint(e->position().toPoint());
        if (p.x() < 0) return;
        quint16 button = 0;
        if (e->button() == Qt::LeftButton) button = PTR_FLAGS_BUTTON1;
        else if (e->button() == Qt::RightButton) button = PTR_FLAGS_BUTTON2;
        else if (e->button() == Qt::MiddleButton) button = PTR_FLAGS_BUTTON3;
        if (button) emit mouseEvent(button, p.x(), p.y());
        e->accept();
    }
    void wheelEvent(QWheelEvent *e) override
    {
        const QPoint p = remotePoint(e->position().toPoint());
        if (p.x() < 0) return;
        quint16 flags = PTR_FLAGS_WHEEL | 120;
        if (e->angleDelta().y() < 0) flags |= PTR_FLAGS_WHEEL_NEGATIVE;
        emit mouseEvent(flags, p.x(), p.y());
        e->accept();
    }
    void keyPressEvent(QKeyEvent *e) override { sendKey(e, true); }
    void keyReleaseEvent(QKeyEvent *e) override { sendKey(e, false); }

private:
    QPoint remotePoint(const QPoint &point) const
    {
        if (m_frame.isNull() || !m_target.contains(point) || m_target.width() <= 0 || m_target.height() <= 0)
            return {-1, -1};
        const int x = qBound(0, (point.x() - m_target.x()) * m_frame.width() / m_target.width(), m_frame.width() - 1);
        const int y = qBound(0, (point.y() - m_target.y()) * m_frame.height() / m_target.height(), m_frame.height() - 1);
        return {x, y};
    }
    void sendKey(QKeyEvent *e, bool down)
    {
        const UINT32 scan = qtKeyToScancode(e->key());
        if (scan != RDP_SCANCODE_UNKNOWN) {
            emit keyEvent(scan, down, e->isAutoRepeat());
        } else if (!e->text().isEmpty()) {
            emit unicodeEvent(e->text().at(0).unicode(), down);
        }
        e->accept();
    }

    QImage m_frame;
    QRect m_target;
};

RdpSessionPage::RdpSessionPage(const RemminaProfile &profile, QWidget *parent, bool agentOrigin)
    : QWidget(parent), m_profile(profile), m_agentOrigin(agentOrigin)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_display = new RdpDisplayWidget(this);
    layout->addWidget(m_display, 1);
    QTimer::singleShot(0, this, &RdpSessionPage::startConnection);
}

RdpSessionPage::~RdpSessionPage()
{
    stopConnection();
}

QString RdpSessionPage::displayName() const
{
    return tr("RDP — %1").arg(m_profile.name.isEmpty() ? m_profile.server : m_profile.name);
}

void RdpSessionPage::reconnect()
{
    stopConnection();
    startConnection();
}

bool RdpSessionPage::confirmCertificate(const QString &host, quint16 port,
                                        const QString &subject, const QString &issuer,
                                        const QString &fingerprint)
{
    if (m_agentOrigin) return false;
    const QString details = tr("服务器：%1:%2\n主题：%3\n颁发者：%4\n指纹：%5\n\n仅在你信任此服务器时继续。")
        .arg(host).arg(port).arg(subject, issuer, fingerprint);
    return QMessageBox::question(this, tr("确认 RDP 证书"), details,
                                 QMessageBox::Yes | QMessageBox::No,
                                 QMessageBox::No) == QMessageBox::Yes;
}

QByteArray RdpSessionPage::requestPassword(const QString &prompt)
{
    if (m_agentOrigin) return {};
    if (qEnvironmentVariableIsSet("REMMINA_QT_TEST_NO_PROMPT"))
        qFatal("Interactive RDP password prompt attempted in no-prompt test mode");
    bool ok = false;
    const QString password = QInputDialog::getText(this, tr("RDP 身份验证"), prompt,
                                                   QLineEdit::Password, {}, &ok);
    return ok ? password.toUtf8() : QByteArray{};
}

void RdpSessionPage::startConnection()
{
    const RemoteEndpoint endpoint = parseRemoteEndpoint(m_profile.server, 3389);
    if (!endpoint.valid) {
        emit statusChanged(tr("无效的 RDP 服务器地址：%1").arg(m_profile.server));
        return;
    }
    ProfileDocument document;
    if (!document.load(m_profile.filePath) && m_agentOrigin) {
        emit statusChanged(tr("RDP 连接失败，无法读取已保存的配置。"));
        return;
    }
    if (m_profile.sshTunnelEnabled) {
        emit statusChanged(tr("此 RDP 配置启用了 Remmina SSH 隧道；当前原生 RDP MVP 不会绕过隧道直接连接。"));
        return;
    }
    if (!document.value(QStringLiteral("gateway_server")).trimmed().isEmpty()) {
        emit statusChanged(tr("此 RDP 配置使用 RD Gateway；当前原生 RDP MVP 尚未实现 Gateway，因此不会改为直接连接。"));
        return;
    }
    const QString domain = document.value(QStringLiteral("domain"));
    const QSize resolution = parseResolution(document.value(QStringLiteral("resolution")));
    const bool certIgnore = document.value(QStringLiteral("cert_ignore")).toInt() != 0;
    const QByteArray password = lookupProfileSecret(m_profile.filePath, QByteArrayLiteral("password"), m_agentOrigin);
    if (m_agentOrigin && password.isEmpty()) {
        emit statusChanged(tr("RDP 连接失败，无法读取已保存的密码。"));
        return;
    }

    m_thread = new QThread(this);
    m_worker = new RdpWorker(this, endpoint.host, endpoint.port, m_profile.username,
                             domain, password, resolution, certIgnore);
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::started, m_worker, &RdpWorker::run);
    connect(m_worker, &RdpWorker::frameReady, m_display, &RdpDisplayWidget::setFrame, Qt::QueuedConnection);
    connect(m_worker, &RdpWorker::frameReady, this, [this](const QImage &image) {
        emit frameReceived(image.size());
    }, Qt::QueuedConnection);
    connect(m_worker, &RdpWorker::connected, this, [this](int w, int h) {
        emit statusChanged(tr("RDP 已连接 — %1×%2").arg(w).arg(h));
    });
    connect(m_worker, &RdpWorker::failed, this, &RdpSessionPage::statusChanged);
    connect(m_worker, &RdpWorker::disconnected, this, [this] {
        emit statusChanged(tr("RDP 已断开"));
    });
    connect(m_worker, &RdpWorker::finished, m_thread, &QThread::quit, Qt::DirectConnection);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_display, &RdpDisplayWidget::mouseEvent, m_worker, &RdpWorker::mouseEvent, Qt::DirectConnection);
    connect(m_display, &RdpDisplayWidget::keyEvent, m_worker, &RdpWorker::keyEvent, Qt::DirectConnection);
    connect(m_display, &RdpDisplayWidget::unicodeEvent, m_worker, &RdpWorker::unicodeEvent, Qt::DirectConnection);
    emit statusChanged(tr("正在连接 RDP %1:%2 …").arg(endpoint.host).arg(endpoint.port));
    m_thread->start();
}

void RdpSessionPage::stopConnection()
{
    if (!m_thread) return;
    if (m_worker) m_worker->stop();
    if (!m_thread->wait(2500)) {
        m_thread->quit();
        m_thread->wait(500);
    }
    m_thread->deleteLater();
    m_worker = nullptr;
    m_thread = nullptr;
}

#include "rdpsessionpage.moc"
