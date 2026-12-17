#pragma once

#include "profileproxy.h"
#include <QNetworkProxy>
#include <KJob>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

// Some FTP networks pass the control connection but drop the separate LIST
// socket. Only accept the multiline Unix listing form of STAT, never a
// single-line file status or server status as an empty directory.
class FtpStatJob final : public KJob
{
public:
    struct Item {
        QString name;
        bool directory;
        qint64 size;
        bool link;
    };

    FtpStatJob(const QUrl &endpoint, const QByteArray &password, QObject *parent, const QString &route = {})
        : KJob(parent), url(endpoint), secret(password)
    {
        const ProfileProxy proxy{route};
        if (!proxy.valid()) url.clear();
        else if (proxy.custom()) {
            const auto u = proxy.url();
            socket.setProxy(QNetworkProxy(u.scheme() == "http" ? QNetworkProxy::HttpProxy :
                                          QNetworkProxy::Socks5Proxy, u.host(), u.port()));
        } else if (route == "direct") socket.setProxy(QNetworkProxy::NoProxy);
    }

    QVector<Item> items;
    QString directory;

    void start() override
    {
        if (url.scheme() != QStringLiteral("ftp") || url.userName().isEmpty() ||
            secret.isEmpty() || unsafe(url.userName().toUtf8()) || unsafe(secret) ||
            unsafe(url.path().toUtf8())) {
            finish(false);
            return;
        }
        socket.setReadBufferSize(65536);
        connect(&socket, &QTcpSocket::errorOccurred, this, [this] { finish(false); });
        connect(&socket, &QTcpSocket::readyRead, this, [this] {
            while (!done && socket.canReadLine()) {
                auto line = socket.readLine();
                bytes += line.size();
                if (bytes > 4 * 1024 * 1024 || !line.endsWith("\r\n")) {
                    finish(false);
                    return;
                }
                line.chop(2);
                receive(line);
            }
        });
        QTimer::singleShot(8000, this, [this] { finish(false); });
        socket.connectToHost(url.host(), url.port(21));
    }

private:
    enum Step { Welcome, User, Password, Pwd, Cwd, Stat };
    Step step = Welcome;
    QTcpSocket socket;
    QUrl url;
    QByteArray secret, multiline;
    qsizetype bytes = 0;
    bool done = false;
    bool sawSelf = false;

    static bool unsafe(const QByteArray &value)
    {
        return value.contains('\r') || value.contains('\n') || value.contains('\0');
    }

    bool doKill() override
    {
        done = true;
        socket.abort();
        secret.fill('\0');
        return true;
    }

    void finish(bool success)
    {
        if (done) return;
        doKill();
        if (!success) setError(KJob::UserDefinedError);
        emitResult();
    }

    void send(Step next, const QByteArray &command)
    {
        step = next;
        socket.write(command + "\r\n");
    }

    void receive(const QByteArray &line)
    {
        if (!multiline.isEmpty()) {
            if (!line.startsWith(multiline + ' ')) {
                if (step == Stat && !addItem(line)) finish(false);
                return;
            }
            multiline.clear();
            if (step == Stat) {
                finish(sawSelf);
                return;
            }
        } else if (line.size() >= 4 && line[3] == '-') {
            multiline = line.left(3);
            if (step == Stat && multiline != "213") finish(false);
            return;
        }
        const int code = line.left(3).toInt();
        if (step == Welcome && code == 220) {
            send(User, "USER " + url.userName().toUtf8());
        } else if (step == User && code == 331) {
            send(Password, "PASS " + secret);
            secret.fill('\0');
        } else if ((step == User || step == Password) && code == 230) {
            if (url.path().isEmpty()) send(Pwd, "PWD");
            else send(Cwd, "CWD " + url.path().toUtf8());
        } else if (step == Pwd && code == 257 && line.startsWith("257 \"/")) {
            const auto end = line.indexOf('"', 5);
            if (end < 0 || line.mid(end, 2) == "\"\"" || unsafe(line)) return finish(false);
            directory = QString::fromUtf8(line.mid(5, end - 5));
            send(Stat, "STAT -la");
        } else if (step == Cwd && code == 250) {
            directory = url.path();
            send(Stat, "STAT -la");
        } else {
            finish(false);
        }
    }

    bool addItem(const QByteArray &line)
    {
        static const QRegularExpression row(QStringLiteral(
            R"(^([-dl])[rwxstST-]{9} +\d+ +\S+ +\S+ +(\d+) +\S+ +\d+ +[\d:]+ (.+)$)"));
        const auto text = QString::fromUtf8(line);
        if (unsafe(line) || text.toUtf8() != line || items.size() >= 20000) return false;
        const auto match = row.match(text);
        if (!match.hasMatch()) return false;
        const bool link = match.captured(1) == QStringLiteral("l");
        const bool dir = match.captured(1) == QStringLiteral("d");
        QString name = match.captured(3);
        if (link) name = name.section(QStringLiteral(" -> "), 0, 0);
        if (name.isEmpty() || name.contains('/')) return false;
        if (name == QStringLiteral(".")) sawSelf = dir;
        else if (name != QStringLiteral(".."))
            items.append({name, dir, match.captured(2).toLongLong(), link});
        return true;
    }
};
