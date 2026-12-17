// Explicit file routes are private to the application. Each request carries
// its non-secret route, so KIO can reuse a worker without reusing a tunnel.
#include "profileproxy.h"
#include "sftpauthscope.h"
#include <KIO/WorkerBase>
#include <KIO/UDSEntry>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QTimeZone>
#include <QFileInfo>
#include <QUrlQuery>
#include <curl/curl.h>
#include <libssh/libssh.h>
#include <libssh/sftp.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <memory>

class RoutedPlugin final : public QObject {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "uk.flpy.FlpyLink.RoutedFiles" FILE "routedfileworker.json")
};

namespace {
using Result = KIO::WorkerResult;
using Entry = KIO::UDSEntry;

Entry fileEntry(const QString &name, int mode, qint64 size, qint64 modified)
{
    Entry e;
    e.fastInsert(Entry::UDS_NAME, name);
    e.fastInsert(Entry::UDS_FILE_TYPE, mode & S_IFMT);
    e.fastInsert(Entry::UDS_ACCESS, mode & 07777);
    e.fastInsert(Entry::UDS_SIZE, size);
    if (modified > 0) e.fastInsert(Entry::UDS_MODIFICATION_TIME, modified);
    if (S_ISLNK(mode)) e.fastInsert(Entry::UDS_LINK_DEST, QStringLiteral("?"));
    return e;
}

bool safeName(const QString &name)
{
    return !name.isEmpty() && !name.contains('/') && !name.contains(QChar::Null)
        && !name.contains('\r') && !name.contains('\n');
}

class RoutedWorker final : public KIO::WorkerBase {
public:
    RoutedWorker(char **args) : WorkerBase(args[1], args[2], args[3]), ftp(QByteArray(args[1]) == "flpy-ftp") {}
    void setHost(const QString &h, quint16 p, const QString &u, const QString &pw) override
    {
        const int effectivePort = p ? p : (ftp ? 21 : 22);
        if (host != h || port != effectivePort || user != u || password != pw) closeConnection();
        host = h;
        port = effectivePort;
        user = u;
        password = pw;
    }
    void closeConnection() override
    {
        channel.reset();
        session.reset();
        handle.reset();
        scope.clear();
    }
    Result listDir(const QUrl &u) override { return run(u, List); }
    Result stat(const QUrl &u) override { return run(u, Stat); }
    Result get(const QUrl &u) override { return run(u, Get); }
    Result put(const QUrl &u, int, KIO::JobFlags f) override { return run(u, Put, f); }
    Result mkdir(const QUrl &u, int) override { return run(u, Mkdir); }
    Result del(const QUrl &u, bool file) override { return run(u, file ? Remove : Rmdir); }
    Result rename(const QUrl &src, const QUrl &dst, KIO::JobFlags f) override
    {
        if (src.adjusted(QUrl::RemovePath) != dst.adjusted(QUrl::RemovePath) || !validPath(dst.path()))
            return Result::fail(KIO::ERR_UNSUPPORTED_ACTION);
        return run(src, Rename, f, dst.path());
    }

private:
    enum Op { List, Stat, Get, Put, Mkdir, Remove, Rmdir, Rename };
    bool ftp;
    QString host, user, password;
    int port = 0;
    ProfileProxy proxy;
    QString scope;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle{nullptr, curl_easy_cleanup};
    std::unique_ptr<ssh_session_struct, decltype(&ssh_free)> session{nullptr, ssh_free};
    std::unique_ptr<sftp_session_struct, decltype(&sftp_free)> channel{nullptr, sftp_free};
    QByteArray pending;
    int inputOffset = 0;
    quint64 transferred = 0;

    static bool validPath(const QString &path)
    {
        return path.startsWith('/') && !path.contains('\r') && !path.contains('\n') &&
            !path.contains(QChar::Null) && !path.split('/').contains(QStringLiteral(".."));
    }

    Result run(const QUrl &url, Op op, KIO::JobFlags flags = {}, const QString &dest = {})
    {
        QUrlQuery query(url);
        proxy.value = query.queryItemValue(QStringLiteral("route"), QUrl::FullyDecoded);
        if (proxy.value.isEmpty() || !proxy.valid() || host.isEmpty() || url.host() != host ||
            (!validPath(url.path()) && !(url.path().isEmpty() && op == List)))
            return Result::fail(KIO::ERR_MALFORMED_URL);
        if (flags.testFlag(KIO::Resume)) return Result::fail(KIO::ERR_CANNOT_RESUME);
        // The entire route, including the per-tab token and auth mode, is
        // part of the connection identity even when KIO keeps the same host.
        if (scope != url.query() || query.queryItemValue("scope").isEmpty()) closeConnection();
        scope = url.query();
        pending.clear();
        inputOffset = 0;
        transferred = 0;
        const bool overwrite = flags.testFlag(KIO::Overwrite);
        if (ftp) return ftpRequest(url, op, overwrite, dest);
        return sftpRequest(url, op, overwrite, dest);
    }

    Result home(QUrl url, const QString &path)
    {
        if (!validPath(path)) return Result::fail(KIO::ERR_CANNOT_ENTER_DIRECTORY);
        url.setPath(path, QUrl::DecodedMode);
        redirection(url);
        return Result::pass();
    }

    Result connectSftp(const QUrl &url)
    {
        channel.reset();
        session.reset(ssh_new());
        auto s = session.get();
        const long timeout = 15;
        const bool parse = false;
        if (!s || ssh_options_set(s, SSH_OPTIONS_PROCESS_CONFIG, &parse) ||
            ssh_options_set(s, SSH_OPTIONS_HOST, host.toUtf8().constData()) ||
            ssh_options_set(s, SSH_OPTIONS_PORT, &port) ||
            ssh_options_set(s, SSH_OPTIONS_TIMEOUT, &timeout) ||
            (!user.isEmpty() && ssh_options_set(s, SSH_OPTIONS_USER, user.toUtf8().constData())))
            return Result::fail(KIO::ERR_CANNOT_CONNECT);
        if (proxy.custom()) {
            const QString tunnel = proxy.tunnel(host, port);
            if (tunnel.isEmpty() || ssh_options_set(s, SSH_OPTIONS_PROXYCOMMAND,
                (QStringLiteral("/usr/bin/socat STDIO ") + tunnel).toUtf8().constData()))
                return Result::fail(KIO::ERR_CANNOT_CONNECT);
        }
        const auto auth = QUrlQuery(url).queryItemValue(QStringLiteral("auth"));
        if (auth == "desktop") {
            const auto socket = SftpAuthScope::desktopSocket(qgetenv("SSH_AUTH_SOCK"));
            if (socket.isEmpty() || ssh_options_set(s, SSH_OPTIONS_IDENTITY_AGENT, socket.constData()))
                return Result::fail(KIO::ERR_CANNOT_AUTHENTICATE);
        }
        const auto knownHosts = QFile::encodeName(QDir::home().filePath(QStringLiteral(".ssh/known_hosts")));
        if (ssh_options_set(s, SSH_OPTIONS_KNOWNHOSTS, knownHosts.constData()) != SSH_OK)
            return Result::fail(KIO::ERR_ACCESS_DENIED);
        if (ssh_connect(s) != SSH_OK) return Result::fail(KIO::ERR_CANNOT_CONNECT);
        // Never learn a key through an untrusted proxy or prompt an MCP caller.
        if (ssh_session_is_known_server(s) != SSH_KNOWN_HOSTS_OK)
            return Result::fail(KIO::ERR_ACCESS_DENIED);
        int rc = SSH_AUTH_DENIED;
        if (auth == "password" && !password.isEmpty())
            rc = ssh_userauth_password(s, nullptr, password.toUtf8().constData());
        else if (auth == "interactive" && !password.isEmpty()) {
            rc = ssh_userauth_kbdint(s, nullptr, nullptr);
            if (rc == SSH_AUTH_INFO && ssh_userauth_kbdint_getnprompts(s) == 1) {
                char echo = 1;
                ssh_userauth_kbdint_getprompt(s, 0, &echo);
                if (!echo && !ssh_userauth_kbdint_setanswer(s, 0, password.toUtf8().constData()))
                    rc = ssh_userauth_kbdint(s, nullptr, nullptr);
            }
        } else if (auth == "desktop" || auth == "agent") rc = ssh_userauth_agent(s, nullptr);
        else if (auth == "auto") rc = ssh_userauth_publickey_auto(s, nullptr, nullptr);
        else if (auth == "gss") rc = ssh_userauth_gssapi(s);
        if (rc != SSH_AUTH_SUCCESS) return Result::fail(KIO::ERR_CANNOT_AUTHENTICATE);
        channel.reset(sftp_new(s));
        if (!channel || sftp_init(channel.get())) {
            channel.reset();
            return Result::fail(KIO::ERR_CANNOT_CONNECT);
        }
        return Result::pass();
    }

    Result sftpRequest(const QUrl &url, Op op, bool overwrite, const QString &dest)
    {
        if (!channel || !ssh_is_connected(session.get())) {
            const auto connected = connectSftp(url);
            if (!connected.success()) return connected;
        }
        auto fs = channel.get();
        int rc = SSH_ERROR;
        if (url.path().isEmpty()) {
            auto *path = sftp_canonicalize_path(fs, ".");
            const auto resolved = QString::fromUtf8(path);
            ssh_string_free_char(path);
            return home(url, resolved);
        }
        const auto path = url.path().toUtf8();
        const auto *p = path.constData();
        auto failure = [&] {
            const int error = sftp_get_error(fs);
            return Result::fail(error == SSH_FX_NO_SUCH_FILE ? KIO::ERR_DOES_NOT_EXIST :
                error == SSH_FX_PERMISSION_DENIED ? KIO::ERR_ACCESS_DENIED :
                op == Get || op == List || op == Stat ? KIO::ERR_CANNOT_READ : KIO::ERR_CANNOT_WRITE);
        };
        auto entry = [](const QString &name, sftp_attributes a) {
            return fileEntry(name, a->permissions, a->size, a->mtime);
        };
        if (op == List) {
            auto dir = sftp_opendir(fs, p);
            if (!dir) return failure();
            while (!wasKilled()) {
                auto a = sftp_readdir(fs, dir);
                if (!a) break;
                const auto name = QString::fromUtf8(a->name);
                if (safeName(name) && name.toUtf8() == a->name) listEntry(entry(name, a));
                sftp_attributes_free(a);
            }
            const bool ok = sftp_dir_eof(dir);
            sftp_closedir(dir);
            return ok ? Result::pass() : failure();
        }
        if (op == Stat) {
            auto a = sftp_lstat(fs, p);
            if (!a) return failure();
            statEntry(entry(url.fileName().isEmpty() ? QStringLiteral(".") : url.fileName(), a));
            sftp_attributes_free(a);
            return Result::pass();
        }
        if (op == Rename) rc = sftp_rename(fs, p, dest.toUtf8().constData());
        else if (op == Mkdir) rc = sftp_mkdir(fs, p, 0755);
        else if (op == Rmdir) rc = sftp_rmdir(fs, p);
        else if (op == Remove) rc = sftp_unlink(fs, p);
        else {
            auto file = sftp_open(fs, p, op == Get ? O_RDONLY : O_WRONLY | O_CREAT |
                                  (overwrite ? O_TRUNC : O_EXCL), 0644);
            if (!file) return failure();
            QByteArray buf(32768, Qt::Uninitialized);
            if (op == Get) mimeType(QStringLiteral("application/octet-stream"));
            bool ok = false;
            while (!wasKilled()) {
                if (op == Get) {
                    const auto n = sftp_read(file, buf.data(), buf.size());
                    if (n <= 0) { ok = n == 0; break; }
                    data(buf.left(n));
                    transferred += n;
                } else {
                    dataReq();
                    const auto n = readData(buf);
                    if (n <= 0) { ok = n == 0; break; }
                    int off = 0;
                    while (off < n) {
                        auto wrote = sftp_write(file, buf.constData() + off, qMin(32768, n - off));
                        if (wrote <= 0) break;
                        off += wrote;
                    }
                    if (off != n) break;
                    transferred += n;
                }
                processedSize(transferred);
            }
            if (sftp_close(file) || !ok) return failure();
            if (op == Get) data({});
            return Result::pass();
        }
        return rc ? failure() : Result::pass();
    }

    Result ftpRequest(const QUrl &url, Op op, bool overwrite, const QString &dest);
};

Result RoutedWorker::ftpRequest(const QUrl &url, Op op, bool overwrite, const QString &dest)
{
    if (!handle) handle.reset(curl_easy_init());
    else curl_easy_reset(handle.get());
    auto c = handle.get();
    if (!c) return Result::fail(KIO::ERR_CANNOT_CONNECT);
    auto route = proxy.url();
    if (route.scheme() == "socks5") route.setScheme(QStringLiteral("socks5h"));
    curl_easy_setopt(c, CURLOPT_PROXY, proxy.custom() ? route.toEncoded().constData() : "");
    curl_easy_setopt(c, CURLOPT_NOPROXY, "");
    curl_easy_setopt(c, CURLOPT_HTTPPROXYTUNNEL, 1L);
    curl_easy_setopt(c, CURLOPT_FTP_SKIP_PASV_IP, 1L);
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 12L);
    curl_easy_setopt(c, CURLOPT_FTP_RESPONSE_TIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
    if (!user.isEmpty()) curl_easy_setopt(c, CURLOPT_USERNAME, user.toUtf8().constData());
    curl_easy_setopt(c, CURLOPT_PASSWORD, password.toUtf8().constData());
    QUrl remote;
    remote.setScheme(QStringLiteral("ftp"));
    remote.setHost(host);
    remote.setPort(port);
    const auto setPath = [&](const QString &path) {
        // A second slash selects an absolute FTP path in libcurl.
        remote.setPath(QStringLiteral("/") + path, QUrl::DecodedMode);
        curl_easy_setopt(c, CURLOPT_URL, remote.toEncoded().constData());
    };
    const auto failure = [](CURLcode code) {
        switch (code) {
        case CURLE_LOGIN_DENIED: return Result::fail(KIO::ERR_CANNOT_LOGIN);
        case CURLE_COULDNT_RESOLVE_PROXY:
        case CURLE_COULDNT_CONNECT: return Result::fail(KIO::ERR_CANNOT_CONNECT);
        case CURLE_OPERATION_TIMEDOUT: return Result::fail(KIO::ERR_SERVER_TIMEOUT);
        case CURLE_REMOTE_ACCESS_DENIED: return Result::fail(KIO::ERR_ACCESS_DENIED);
        case CURLE_REMOTE_FILE_NOT_FOUND: return Result::fail(KIO::ERR_DOES_NOT_EXIST);
        default: return Result::fail(KIO::ERR_CANNOT_READ);
        }
    };
    curl_easy_setopt(c, CURLOPT_WRITEDATA, this);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, +[](char *buf, size_t n, size_t count, void *ctx) -> size_t {
        auto *w = static_cast<RoutedWorker *>(ctx);
        if (w->wasKilled() || w->pending.size() + n * count > 16 * 1024 * 1024) return 0;
        w->pending.append(buf, n * count);
        return n * count;
    });
    if (url.path().isEmpty()) {
        setPath({});
        curl_easy_setopt(c, CURLOPT_NOBODY, 1L);
        const auto rc = curl_easy_perform(c);
        if (rc) return failure(rc);
        char *initial = nullptr;
        curl_easy_getinfo(c, CURLINFO_FTP_ENTRY_PATH, &initial);
        return home(url, QString::fromUtf8(initial));
    }
    const auto path = QDir::cleanPath(url.path());
    if (op == List || op == Stat || (!overwrite && (op == Put || op == Rename))) {
        const auto check = op == Rename ? dest : path;
        auto dir = op == List ? path : QFileInfo(check).path();
        if (!dir.endsWith('/')) dir += '/';
        setPath(dir);
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, "MLSD");
        auto rc = curl_easy_perform(c);
        bool unixList = false;
        if (rc == CURLE_FTP_COULDNT_RETR_FILE || rc == CURLE_QUOTE_ERROR) {
            pending.clear();
            unixList = true;
            curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, "LIST -la");
            rc = curl_easy_perform(c);
        }
        if (rc) return failure(rc);
        if (op == Stat && path == "/") {
            statEntry(fileEntry(QStringLiteral("."), S_IFDIR | 0755, 0, 0));
            return Result::pass();
        }
        static const QRegularExpression row(QStringLiteral(
            R"(^([-dl])[rwxstST-]{9} +\d+ +\S+ +\S+ +(\d+) +\S+ +\d+ +[\d:]+ (.+)$)"));
        for (auto line : pending.split('\n')) {
            if (line.endsWith('\r')) line.chop(1);
            if (line.isEmpty()) continue;
            const auto text = QString::fromUtf8(line);
            if (text.toUtf8() != line) return Result::fail(KIO::ERR_CANNOT_READ);
            QString name;
            int mode = 0;
            qint64 size = -1, modified = 0;
            if (unixList) {
                if (line.startsWith("total ")) continue;
                const auto match = row.match(text);
                if (!match.hasMatch()) return Result::fail(KIO::ERR_CANNOT_READ);
                mode = line[0] == 'd' ? S_IFDIR : line[0] == 'l' ? S_IFLNK : S_IFREG;
                name = match.captured(3);
                if (S_ISLNK(mode)) name = name.section(QStringLiteral(" -> "), 0, 0);
                size = match.captured(2).toLongLong();
            } else {
                const auto split = text.indexOf(' ');
                if (split < 1) return Result::fail(KIO::ERR_CANNOT_READ);
                name = text.mid(split + 1);
                const auto facts = text.left(split).toLower().split(';');
                if (facts.contains("type=cdir") || facts.contains("type=pdir")) continue;
                mode = facts.contains("type=dir") ? S_IFDIR : facts.contains("type=file") ? S_IFREG : S_IFLNK;
                for (const auto &fact : facts) {
                    if (fact.startsWith("size=")) size = fact.mid(5).toLongLong();
                    if (fact.startsWith("modify=")) {
                        auto dt = QDateTime::fromString(fact.mid(7, 14), QStringLiteral("yyyyMMddHHmmss"));
                        dt.setTimeZone(QTimeZone::UTC);
                        modified = dt.toSecsSinceEpoch();
                    }
                }
            }
            if (name == "." || name == "..") continue;
            if (!safeName(name)) return Result::fail(KIO::ERR_CANNOT_READ);
            const auto e = fileEntry(name, mode | (S_ISDIR(mode) ? 0755 : 0644), size, modified);
            if (op == List) listEntry(e);
            else if (name == QFileInfo(check).fileName()) {
                if (op != Stat) return Result::fail(KIO::ERR_FILE_ALREADY_EXIST);
                statEntry(e);
                return Result::pass();
            }
        }
        if (op == List) return Result::pass();
        if (op == Stat) return Result::fail(KIO::ERR_DOES_NOT_EXIST);
        pending.clear();
        curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, nullptr);
    }
    if (op == Get || op == Put) {
        setPath(path);
        if (op == Get) {
            mimeType(QStringLiteral("application/octet-stream"));
            curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, +[](char *buf, size_t n, size_t count, void *ctx) -> size_t {
                auto *w = static_cast<RoutedWorker *>(ctx);
                if (w->wasKilled()) return 0;
                w->data(QByteArray(buf, n * count));
                w->processedSize(w->transferred += n * count);
                return n * count;
            });
        } else {
            curl_easy_setopt(c, CURLOPT_UPLOAD, 1L);
            curl_easy_setopt(c, CURLOPT_READDATA, this);
            curl_easy_setopt(c, CURLOPT_READFUNCTION, +[](char *buf, size_t n, size_t count, void *ctx) -> size_t {
                auto *w = static_cast<RoutedWorker *>(ctx);
                if (w->wasKilled()) return CURL_READFUNC_ABORT;
                if (w->inputOffset == w->pending.size()) {
                    w->dataReq();
                    const auto got = w->readData(w->pending);
                    if (got <= 0) return got ? CURL_READFUNC_ABORT : 0;
                    w->inputOffset = 0;
                }
                const auto len = qMin<size_t>(n * count, w->pending.size() - w->inputOffset);
                memcpy(buf, w->pending.constData() + w->inputOffset, len);
                w->inputOffset += len;
                w->processedSize(w->transferred += len);
                return len;
            });
        }
        const auto rc = curl_easy_perform(c);
        if (rc) return failure(rc);
        if (op == Get) data({});
        return Result::pass();
    }
    setPath({});
    const auto cmd = op == Rename ? "RNFR " : op == Mkdir ? "MKD " : op == Rmdir ? "RMD " : "DELE ";
    auto *commands = curl_slist_append(nullptr, (cmd + path).toUtf8().constData());
    if (op == Rename) commands = curl_slist_append(commands, ("RNTO " + dest).toUtf8().constData());
    curl_easy_setopt(c, CURLOPT_NOBODY, 1L);
    curl_easy_setopt(c, CURLOPT_QUOTE, commands);
    const auto rc = curl_easy_perform(c);
    curl_slist_free_all(commands);
    return rc ? failure(rc) : Result::pass();
}
}

extern "C" Q_DECL_EXPORT int kdemain(int argc, char **argv)
{
    if (argc != 4) return 1;
    QCoreApplication app(argc, argv);
    RoutedWorker worker(argv);
    worker.dispatchLoop();
    return 0;
}

#include "routedfileworker.moc"
