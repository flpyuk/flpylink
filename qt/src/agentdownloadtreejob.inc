// Private native download planner, included after AgentTreeJob.
namespace {
class DownloadFd final {
public:
    explicit DownloadFd(int value = -1) : fd(value) {}
    ~DownloadFd() { if (fd >= 0) ::close(fd); }
    DownloadFd(DownloadFd &&other) noexcept : fd(std::exchange(other.fd, -1)) {}
    DownloadFd &operator=(DownloadFd &&other) noexcept {
        if (fd >= 0) ::close(fd);
        fd = std::exchange(other.fd, -1);
        return *this;
    }
    int get() const { return fd; }
    explicit operator bool() const { return fd >= 0; }
private:
    int fd;
};

constexpr int downloadDirFlags = O_RDONLY | O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC;

DownloadFd openDownloadDirectory(const QString &absolute)
{
    DownloadFd fd(::open("/", downloadDirFlags));
    for (const auto &part : absolute.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (!AgentTreeJob::validSegment(part) || !fd) return DownloadFd();
        fd = DownloadFd(::openat(fd.get(), QFile::encodeName(part).constData(), downloadDirFlags));
    }
    return fd;
}

class AgentDownloadTreeJob final : public AgentTreeJob {
public:
    using Authenticate = std::function<QUrl(const QUrl &)>;
    AgentDownloadTreeJob(QString scope, QString target, QUrl remote,
                         QStringList parts, bool preview, bool overwrite,
                         Authenticate auth, QObject *parent)
        : AgentTreeJob(parent), scope(std::move(scope)), target(std::move(target)),
          base(std::move(remote)), prefix(std::move(parts)), dryRun(preview),
          overwrite(overwrite), authenticate(std::move(auth))
    {
        setCapabilities(KJob::Killable);
    }

    void start() override
    {
        later([this] {
            auto root = openDownloadDirectory(scope);
            struct stat st {};
            if (!root || ::fstat(root.get(), &st) != 0) {
                issue(QStringLiteral("."), QStringLiteral("Approved local directory is unavailable."));
                done();
                return;
            }
            scopeDevice = st.st_dev;
            scopeInode = st.st_ino;
            pending.enqueue({{}, {}, 0});
            scanNext();
        });
    }

    QJsonObject snapshot() const override
    {
        qint64 inFlight = 0;
        for (const auto &t : std::as_const(transfers)) inFlight += t->written;
        return {{QStringLiteral("phase"), phase},
            {QStringLiteral("files_total"), totalFiles}, {QStringLiteral("folders_total"), totalDirs},
            {QStringLiteral("bytes_total"), totalBytes}, {QStringLiteral("files_planned"), int(files.size())},
            {QStringLiteral("folders_planned"), int(folders.size())},
            {QStringLiteral("files_downloaded"), downloaded}, {QStringLiteral("folders_created"), created},
            {QStringLiteral("files_skipped_existing"), skipped}, {QStringLiteral("errors_total"), errors},
            {QStringLiteral("bytes_downloaded"), bytes}, {QStringLiteral("bytes_in_flight"), inFlight},
            {QStringLiteral("files_in_flight"), int(transfers.size())},
            {QStringLiteral("directory_listings"), listings}, {QStringLiteral("error_samples"), samples}};
    }

    QString resultState() const override
    {
        if (errors) return downloaded || created ? QStringLiteral("partial") : QStringLiteral("failed");
        if (skipped) return QStringLiteral("partial");
        return QStringLiteral("completed");
    }

protected:
    bool doKill() override
    {
        stopped = true;
        const auto active = workers;
        workers.clear();
        for (auto *job : active) job->kill(KJob::Quietly);
        transfers.clear();
        phase = QStringLiteral("stopped");
        return true;
    }

private:
    struct Dir { QString remote; QString relative; int selectedParts; };
    struct File { QString remote; QString local; qint64 size; };
    struct Transfer {
        DownloadFd parent;
        QFile file;
        QByteArray stagingName, leaf;
        qint64 written = 0;
        bool failed = false;
        ~Transfer() {
            if (file.isOpen()) file.close();
            if (parent && !stagingName.isEmpty()) ::unlinkat(parent.get(), stagingName.constData(), 0);
        }
    };
    static constexpr int maxEntries = 30000;
    static constexpr qint64 maxBytes = qint64(512) * 1024 * 1024 * 1024;
    QString scope, target;
    QUrl base;
    QStringList prefix;
    bool dryRun, overwrite, stopped = false;
    Authenticate authenticate;
    dev_t scopeDevice = 0;
    ino_t scopeInode = 0;
    QQueue<Dir> pending;
    QVector<QString> folders;
    QVector<File> files;
    QSet<KJob *> workers;
    QHash<KJob *, std::shared_ptr<Transfer>> transfers;
    qsizetype nextFolder = 0, nextFile = 0;
    int observed = 0, totalFiles = 0, totalDirs = 1, created = 0, downloaded = 0, errors = 0, skipped = 0, listings = 0;
    qint64 totalBytes = 0, bytes = 0;
    QString phase = QStringLiteral("scanning");
    QJsonArray samples;

    static QString child(const QString &parent, const QString &name)
    {
        return parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
    }

    void later(std::function<void()> step)
    {
        QTimer::singleShot(0, this, [this, step = std::move(step)] { if (!stopped) step(); });
    }

    void issue(const QString &path, const QString &reason, int code = 0, bool existing = false)
    {
        if (existing) ++skipped; else ++errors;
        if (samples.size() >= 20) return;
        QJsonObject sample{{QStringLiteral("path"), path.isEmpty() ? QStringLiteral(".") : path.left(1024)},
                           {QStringLiteral("reason"), reason}};
        if (code) sample.insert(QStringLiteral("worker_error_code"), code);
        samples.append(sample);
    }

    void done()
    {
        if (stopped) return;
        stopped = true;
        phase = QStringLiteral("finished");
        emitResult();
    }

    QUrl url(const QString &part) const
    {
        auto result = base;
        if (!part.isEmpty()) {
            auto path = base.path();
            if (!path.endsWith(QLatin1Char('/'))) path += QLatin1Char('/');
            result.setPath(path + part, QUrl::DecodedMode);
        }
        return authenticate(result);
    }

    DownloadFd localDir(const QString &relative, bool create, bool *missing = nullptr)
    {
        auto fd = openDownloadDirectory(scope);
        struct stat st {};
        if (!fd || ::fstat(fd.get(), &st) != 0 || st.st_dev != scopeDevice || st.st_ino != scopeInode)
            return DownloadFd();
        for (const auto &p : relative.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
            const auto part = QFile::encodeName(p);
            if (!validSegment(p)) return DownloadFd();
            auto next = DownloadFd(::openat(fd.get(), part.constData(), downloadDirFlags));
            if (!next && errno == ENOENT && create) {
                if (::mkdirat(fd.get(), part.constData(), 0755) == 0) ++created;
                else if (errno != EEXIST) return DownloadFd();
                next = DownloadFd(::openat(fd.get(), part.constData(), downloadDirFlags));
            }
            if (!next) {
                if (missing) *missing = errno == ENOENT;
                return DownloadFd();
            }
            fd = std::move(next);
        }
        return fd;
    }

    void scanNext()
    {
        if (pending.isEmpty()) {
            phase = dryRun ? QStringLiteral("preflighting") : QStringLiteral("creating_folders");
            later([this] { createNext(); });
            return;
        }
        const Dir dir = pending.dequeue();
        const bool selecting = dir.selectedParts < prefix.size();
        auto seen = std::make_shared<QSet<QString>>();
        auto selected = std::make_shared<bool>(false);
        auto invalid = std::make_shared<bool>(false);
        auto limit = std::make_shared<bool>(false);
        // Stat the directory itself before listing; some workers include the
        // directory's link only in its parent's response, checked below.
        auto *stat = KIO::stat(url(dir.remote), KIO::StatJob::SourceSide, KIO::StatBasic, KIO::HideProgressInfo);
        stat->setRedirectionHandlingEnabled(false);
        configureAgentFileJob(stat);
        workers.insert(stat);
        connect(stat, &KIO::StatJob::redirection, this, [stat](KIO::Job *, const QUrl &) {
            stat->setProperty("downloadRedirected", true);
        });
        connect(stat, &KJob::result, this, [=, this](KJob *) {
            if (!workers.remove(stat) || stopped) return;
            if (stat->error() || stat->property("downloadRedirected").toBool() ||
                !stat->statResult().isDir() || stat->statResult().isLink()) {
                issue(dir.remote, QStringLiteral("Cannot enter this source directory safely."), stat->error());
                if (selecting) done(); else later([this] { scanNext(); });
                return;
            }
            auto *job = KIO::listDir(url(dir.remote), KIO::HideProgressInfo, KIO::ListJob::ListFlag::IncludeHidden);
            job->setRedirectionHandlingEnabled(false);
            configureAgentFileJob(job);
            workers.insert(job);
            ++listings;
            connect(job, &KIO::ListJob::entries, this, [=, this](KIO::Job *, const KIO::UDSEntryList &list) {
                if (stopped || *limit) return;
                for (const auto &e : list) {
                    const QString name = e.stringValue(KIO::UDSEntry::UDS_NAME);
                    if (name == QStringLiteral(".") || name == QStringLiteral("..")) continue;
                    if (selecting && name != prefix.at(dir.selectedParts)) continue;
                    const QString remote = child(dir.remote, name);
                    if (++observed > maxEntries) { *limit = true; return; }
                    const bool regular = S_ISREG(e.numberValue(KIO::UDSEntry::UDS_FILE_TYPE, 0));
                    const bool duplicate = seen->contains(name);
                    if (validSegment(name) && !name.contains(QLatin1Char('/'))) seen->insert(name);
                    if (!validSegment(name) || name.contains(QLatin1Char('/')) || remote.size() > 1024 ||
                        remote.count(QLatin1Char('/')) >= 32 || duplicate ||
                        e.isLink() || (!e.isDir() && !regular) ||
                        !e.stringValue(KIO::UDSEntry::UDS_URL).isEmpty()) {
                        issue(remote, QStringLiteral("Rejected symbolic link, duplicate name, alias, or unsupported entry."));
                        if (selecting || duplicate) *invalid = true;
                        continue;
                    }
                    if (selecting) {
                        if (e.isDir()) *selected = true;
                        else *invalid = true;
                        continue;
                    }
                    const auto size = e.numberValue(KIO::UDSEntry::UDS_SIZE, -1);
                    if (totalDirs + totalFiles >= maxEntries || (!e.isDir() && (size < 0 || size > maxBytes - totalBytes))) {
                        *limit = true;
                        return;
                    }
                    const QString rel = child(dir.relative, name);
                    if (e.isDir()) { ++totalDirs; pending.enqueue({remote, rel, dir.selectedParts}); }
                    else { ++totalFiles; totalBytes += size; files.append({remote, child(target, rel), size}); }
                }
            });
            connect(job, &KJob::result, this, [=, this](KJob *) {
                if (!workers.remove(job) || stopped) return;
                if (*limit || *invalid || job->error() || job->redirectionUrl().isValid() || (selecting && !*selected)) {
                    issue(dir.remote, *limit ? QStringLiteral("Entry or size limit exceeded; nothing downloaded.")
                        : QStringLiteral("Source listing was incomplete, unavailable, or unsafe; nothing downloaded."), job->error());
                    done();
                    return;
                }
                if (selecting) {
                    pending.prepend({child(dir.remote, prefix.at(dir.selectedParts)), {}, dir.selectedParts + 1});
                } else {
                    folders.append(child(target, dir.relative));
                }
                later([this] { scanNext(); });
            });
        });
    }

    void createNext()
    {
        if (nextFolder >= folders.size()) {
            phase = QStringLiteral("downloading");
            later([this] { pump(); });
            return;
        }
        const QString path = folders.at(nextFolder++);
        bool missing = false;
        if (!localDir(path, !dryRun, &missing) && !(dryRun && missing))
            issue(path, QStringLiteral("Destination directory is unsafe or cannot be created."));
        later([this] { createNext(); });
    }

    void pump()
    {
        int checked = 0;
        while (!stopped && transfers.size() < 4 && nextFile < files.size() && checked++ < 32) {
            const auto planned = files.at(nextFile++);
            const auto split = planned.local.lastIndexOf(QLatin1Char('/'));
            const QString parent = split < 0 ? QString() : planned.local.left(split);
            const auto leaf = QFile::encodeName(planned.local.mid(split + 1));
            auto t = std::make_shared<Transfer>();
            bool missingParent = false;
            t->parent = localDir(parent, false, &missingParent);
            if (!t->parent) {
                if (!(dryRun && missingParent))
                    issue(planned.local, QStringLiteral("Destination parent is unavailable or unsafe."));
                continue;
            }
            t->leaf = leaf;
            struct stat existing {};
            if (::fstatat(t->parent.get(), leaf.constData(), &existing, AT_SYMLINK_NOFOLLOW) == 0) {
                if (!S_ISREG(existing.st_mode)) {
                    issue(planned.local, QStringLiteral("Refused to replace a symbolic link or non-regular file."));
                    continue;
                }
                if (!overwrite) {
                    issue(planned.local, QStringLiteral("Existing file left unchanged."), 0, true);
                    continue;
                }
            } else if (errno != ENOENT) {
                issue(planned.local, QStringLiteral("Cannot inspect the destination safely."));
                continue;
            }
            if (dryRun) continue;
            const auto temp = QByteArrayLiteral(".flpylink-") + QUuid::createUuid().toByteArray(QUuid::Id128) + QByteArrayLiteral(".part");
            const int fd = ::openat(t->parent.get(), temp.constData(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW | O_CLOEXEC, 0600);
            if (fd < 0) {
                issue(planned.local, QStringLiteral("Cannot create a private staging file."));
                continue;
            }
            t->stagingName = temp;
            if (!t->file.open(fd, QIODevice::WriteOnly, QFileDevice::AutoCloseHandle)) {
                ::close(fd);
                issue(planned.local, QStringLiteral("Cannot open a private staging file."));
                continue;
            }
            auto *job = KIO::get(url(planned.remote), KIO::NoReload, KIO::HideProgressInfo);
            job->setRedirectionHandlingEnabled(false);
            configureAgentFileJob(job);
            workers.insert(job);
            transfers.insert(job, t);
            connect(job, &KIO::TransferJob::data, this, [this, job, planned](KIO::Job *, const QByteArray &data) {
                auto sink = transfers.value(job);
                if (stopped || !sink || sink->failed || data.isEmpty()) return;
                const auto n = sink->written;
                if (data.size() > planned.size - n || sink->file.write(data) != data.size()) {
                    sink->failed = true;
                    // Defer killing out of KIO's data handler.
                    later([this, pending = QPointer<KIO::TransferJob>(job)] {
                        if (pending && workers.contains(pending.data())) pending->kill(KJob::EmitResult);
                    });
                    return;
                }
                sink->written += data.size();
            });
            connect(job, &KJob::result, this, [this, job, planned, parent](KJob *) {
                if (!workers.remove(job) || stopped) return;
                auto sink = transfers.take(job);
                if (job->error() || job->redirectUrl().isValid() || sink->failed ||
                    sink->written != planned.size || !sink->file.flush()) {
                    issue(planned.local, QStringLiteral("Transfer failed, changed size, or could not be written."), job->error());
                } else {
                    sink->file.close();
                    auto currentParent = localDir(parent, false);
                    struct stat before {}, now {};
                    const bool sameDirectory = currentParent && ::fstat(currentParent.get(), &now) == 0 &&
                        ::fstat(sink->parent.get(), &before) == 0 && before.st_ino == now.st_ino && before.st_dev == now.st_dev;
                    const auto leaf = sink->leaf.constData();
                    const auto tmp = sink->stagingName.constData();
                    bool committed = false;
                    bool kept = false;
                    if (sameDirectory && overwrite) {
                        struct stat existing {};
                        const int found = ::fstatat(currentParent.get(), leaf, &existing, AT_SYMLINK_NOFOLLOW);
                        if ((found < 0 && errno == ENOENT) || (found == 0 && S_ISREG(existing.st_mode))) {
                            committed = ::renameat(sink->parent.get(), tmp, currentParent.get(), leaf) == 0;
                        }
                    } else if (sameDirectory) {
                        // Atomic no-overwrite publication, without following an
                        // existing leaf. The staging link is removed on cleanup.
                        int publish = -1;
#if defined(SYS_renameat2)
                        publish = int(::syscall(SYS_renameat2, sink->parent.get(), tmp,
                                               currentParent.get(), leaf, RENAME_NOREPLACE));
                        if (publish != 0 && (errno == ENOSYS || errno == EINVAL || errno == EOPNOTSUPP))
#endif
                            publish = ::linkat(sink->parent.get(), tmp, currentParent.get(), leaf, 0);
                        committed = publish == 0;
                        kept = !committed && errno == EEXIST;
                    }
                    if (committed) { ++downloaded; bytes += sink->written; }
                    else issue(planned.local, kept ? QStringLiteral("Existing file left unchanged.")
                        : QStringLiteral("Destination changed or could not be safely published."), 0, kept);
                }
                later([this] { pump(); });
            });
        }
        if (nextFile >= files.size() && transfers.isEmpty()) done();
        else if (nextFile < files.size() && transfers.size() < 4) later([this] { pump(); });
    }
};
}
