#pragma once

#include "profileproxy.h"
#include <curl/curl.h>
#include <fcntl.h>
#include <memory>

// Both desktop clients need a native stream descriptor. Keep curl's original
// socket alive for the lifetime of the transport, and give the client its own
// descriptor. CONNECT_ONLY performs the proxy handshake without sending HTTP
// to the remote desktop or changing the hostname used for TLS validation.
class ProxySocket {
public:
    int open(const ProfileProxy &route, const QString &host, int port, long timeoutMs = 12000)
    {
        if (!route.custom() || !route.valid() || host.isEmpty() || port < 1 || port > 65535) return -1;
        handle.reset(curl_easy_init());
        auto *c = handle.get();
        if (!c) return -1;
        auto proxy = route.url();
        if (proxy.scheme() == "socks5") proxy.setScheme(QStringLiteral("socks5h"));
        QUrl target;
        target.setScheme(QStringLiteral("http"));
        target.setHost(host);
        target.setPort(port);
        curl_socket_t socket = CURL_SOCKET_BAD;
        if (!target.isValid() || target.host().isEmpty() ||
            curl_easy_setopt(c, CURLOPT_URL, target.toEncoded().constData()) ||
            curl_easy_setopt(c, CURLOPT_CONNECT_ONLY, 1L) ||
            curl_easy_setopt(c, CURLOPT_PROXY, proxy.toEncoded().constData()) ||
            curl_easy_setopt(c, CURLOPT_NOPROXY, "") ||
            curl_easy_setopt(c, CURLOPT_HTTPPROXYTUNNEL, 1L) ||
            curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L) ||
            curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, timeoutMs) ||
            curl_easy_perform(c) || curl_easy_getinfo(c, CURLINFO_ACTIVESOCKET, &socket) ||
            socket == CURL_SOCKET_BAD) return -1;
        return fcntl(socket, F_DUPFD_CLOEXEC, 3);
    }
private:
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle{nullptr, curl_easy_cleanup};
};
