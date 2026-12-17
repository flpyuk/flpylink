#pragma once

#include <QUrl>
#include <QRegularExpression>

// A single non-secret profile field. Empty preserves the transport's existing
// settings. Never interpret malformed custom settings as a direct connection.
struct ProfileProxy {
    QString value;
    bool custom() const { return !value.isEmpty() && value != QStringLiteral("direct"); }
    QUrl url() const { return QUrl(value, QUrl::StrictMode); }
    bool valid() const
    {
        if (!custom()) return true;
        const auto u = url();
        return u.isValid() && (u.scheme() == "socks5" || u.scheme() == "http") &&
            !u.host().isEmpty() && u.port() > 0 && u.path().isEmpty() &&
            !u.hasQuery() && !u.hasFragment() && !value.contains('@') && !value.contains('%');
    }

    // Only canonical hosts and numeric ports may reach a ProxyCommand shell.
    static QString hostToken(const QString &host)
    {
        const auto ace = QString::fromLatin1(QUrl::toAce(host));
        static const QRegularExpression dns(QStringLiteral("^[a-zA-Z0-9._-]+$"));
        if (!ace.isEmpty() && dns.match(ace).hasMatch()) return ace;
        static const QRegularExpression ipv6(QStringLiteral("^[a-fA-F0-9:.]+$"));
        if (host.contains(':') && ipv6.match(host).hasMatch()) return "[" + host + "]";
        return {};
    }

    QString tunnel(const QString &host, int port) const
    {
        const auto u = url();
        const auto proxy = hostToken(u.host()), target = hostToken(host);
        if (!custom() || !valid() || proxy.isEmpty() || target.isEmpty() || port < 1 || port > 65535)
            return {};
        if (u.scheme() == "socks5")
            return QStringLiteral("SOCKS5-CONNECT:%1:%2:%3:%4,connect-timeout=12")
                .arg(proxy).arg(u.port()).arg(target).arg(port);
        return QStringLiteral("PROXY:%1:%2:%3,proxyport=%4,connect-timeout=12")
            .arg(proxy, target).arg(port).arg(u.port());
    }

    QString sshCommand(const QString &server, const QString &legacy) const
    {
        if (value.isEmpty()) return legacy.trimmed();
        if (!custom()) return QStringLiteral("none");
        const auto target = QUrl(QStringLiteral("tcp://") + server.trimmed(), QUrl::StrictMode);
        const auto address = tunnel(target.host(), target.port(22));
        if (!target.isValid() || address.isEmpty()) return QStringLiteral("false");
        return QStringLiteral("/usr/bin/socat STDIO ") + address;
    }
};
