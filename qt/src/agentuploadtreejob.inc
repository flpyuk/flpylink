// Included after configureAgentFileJob() in sftpsessionpage.cpp. Private to
// the desktop tab: external clients see only one job ID and progress object.
namespace {
class AgentTreeJob : public KJob {
public:
    using KJob::KJob;
    virtual QJsonObject snapshot() const = 0;
    virtual QString resultState() const = 0;
    static bool validSegment(const QString &segment)
    {
        if (segment.isEmpty() || segment == QStringLiteral(".") || segment == QStringLiteral("..") ||
            segment.contains(QLatin1Char('\\')) || segment.toUtf8().size() > 255) return false;
        for (const auto c : segment)
            if (c.category() == QChar::Other_Control || c == QChar::ReplacementCharacter) return false;
        return true;
    }
};

class AgentUploadTreeJob final : public AgentTreeJob {
public:
    using VerifyFile = std::function<QString(const QString &)>;
    using Authenticate = std::function<QUrl(const QUrl &)>;
    AgentUploadTreeJob(QString source, QUrl remoteRoot, QStringList destination,
                       bool preview, bool overwrite, VerifyFile verify,
                       Authenticate authenticate, QObject *parent)
        : AgentTreeJob(parent), source(std::move(source)), remoteRoot(std::move(remoteRoot)),
          destination(std::move(destination)), dryRun(preview), overwrite(overwrite),
          verify(std::move(verify)), authenticate(std::move(authenticate))
    {
        setCapabilities(KJob::Killable);
    }

    // Human reviews are in-memory only, never registered with the agent.
    // Relative paths and metadata are compared independent of listing order.
    struct ReviewEntry {
        bool directory;
        bool existing;
        qint64 size;
        qint64 modified;
        qint64 priorSize;
        qint64 priorModified;
        bool operator==(const ReviewEntry &) const = default;
    };
    using Review = QMap<QString, ReviewEntry>;

    void requireReview(const Review &approved, std::function<bool()> currentScope)
    {
        manual = true;
        expected = approved;
        stillCurrent = std::move(currentScope);
    }
    const Review &review() const { return observed; }
    bool changedSinceReview() const { return changed; }

    void start() override
    {
        auto filters = QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot;
        if (!manual) filters |= QDir::Hidden; // keep the existing MCP contract
        iter = std::make_unique<QDirIterator>(source, filters,
            QDirIterator::Subdirectories); // deliberately no FollowSymlinks
        later(&AgentUploadTreeJob::scan);
    }

    QJsonObject snapshot() const override
    {
        qint64 activeBytes = 0;
        for (auto it = uploading.cbegin(); it != uploading.cend(); ++it) {
            activeBytes += qMin(it.value(), qint64(it.key()->processedAmount(KJob::Bytes)));
        }
        return {{QStringLiteral("phase"), phase},
            {QStringLiteral("files_total"), totalFiles}, {QStringLiteral("folders_total"), totalDirs},
            {QStringLiteral("bytes_total"), totalBytes}, {QStringLiteral("files_planned"), int(files.size())},
            {QStringLiteral("folders_planned"), int(folders.size())},
            {QStringLiteral("files_uploaded"), uploaded}, {QStringLiteral("folders_created"), created},
            {QStringLiteral("files_skipped_existing"), skipped}, {QStringLiteral("errors_total"), errors},
            {QStringLiteral("bytes_uploaded"), bytes}, {QStringLiteral("bytes_in_flight"), activeBytes},
            {QStringLiteral("files_in_flight"), int(uploading.size())},
            {QStringLiteral("directory_listings"), listings}, {QStringLiteral("error_samples"), samples}};
    }

    QString resultState() const override
    {
        if (errors > 0) return uploaded || created ? QStringLiteral("partial") : QStringLiteral("failed");
        if (skipped > 0) return QStringLiteral("partial");
        return QStringLiteral("completed");
    }


protected:
    bool doKill() override
    {
        stopped = true;
        const auto jobs = workers;
        workers.clear();
        uploading.clear();
        for (auto *job : jobs) job->kill(KJob::Quietly);
        iter.reset();
        phase = QStringLiteral("stopped");
        return true;
    }

private:
    struct Entry { QString name; QString relative; bool directory; qint64 size; QDateTime modified; };
    struct Dir { QString remote; QString local; int prefix; bool missing; };
    struct File { QString remote; Entry local; bool replace; };
    struct RemoteEntry { bool directory; bool link; qint64 size; qint64 modified; };
    Review expected, observed;
    std::function<bool()> stillCurrent;
    bool manual = false, changed = false;

    static constexpr int maxEntries = 30000;
    static constexpr qint64 maxBytes = qint64(512) * 1024 * 1024 * 1024;
    static constexpr int maxWorkers = 4;
    QString source;
    QUrl remoteRoot;
    QStringList destination;
    bool dryRun;
    bool overwrite;
    VerifyFile verify;
    Authenticate authenticate;
    std::unique_ptr<QDirIterator> iter;
    QHash<QString, QVector<Entry>> manifest;
    QQueue<Dir> pendingDirectories;
    QVector<QString> folders;
    QVector<File> files;
    QSet<KJob *> workers;
    QHash<KJob *, qint64> uploading;
    qsizetype nextFolder = 0, nextFile = 0;
    int totalFiles = 0, totalDirs = 1, uploaded = 0, created = 0, skipped = 0, errors = 0, listings = 0;
    qint64 totalBytes = 0, bytes = 0;
    bool stopped = false;
    QString phase = QStringLiteral("scanning");
    QJsonArray samples;

    static QString child(const QString &parent, const QString &name)
    {
        return parent.isEmpty() ? name : parent + QLatin1Char('/') + name;
    }

    QUrl remoteUrl(const QString &path) const
    {
        QUrl target = remoteRoot;
        if (!path.isEmpty()) {
            auto base = remoteRoot.path();
            if (!base.endsWith(QLatin1Char('/'))) base += QLatin1Char('/');
            target.setPath(base + path, QUrl::DecodedMode);
        }
        return authenticate(target);
    }

    void report(const QString &path, const QString &reason, int workerCode = 0, bool existing = false)
    {
        if (!existing) ++errors;
        if (samples.size() >= 20) return;
        QJsonObject issue{{QStringLiteral("path"), path.left(1024)},
                           {QStringLiteral("reason"), reason}};
        if (workerCode) issue.insert(QStringLiteral("worker_error_code"), workerCode);
        samples.append(issue);
    }

    void complete()
    {
        if (stopped) return;
        stopped = true;
        iter.reset();
        phase = QStringLiteral("finished");
        emitResult();
    }

    void later(void (AgentUploadTreeJob::*step)())
    {
        QTimer::singleShot(0, this, [this, step] {
            if (!stopped) (this->*step)();
        });
    }

    void scan()
    {
        constexpr int perTurn = 128;
        for (int count = 0; count < perTurn && iter->hasNext(); ++count) {
            const QString absolute = iter->next();
            const auto info = iter->fileInfo();
            const QString relative = QDir(source).relativeFilePath(absolute);
            const auto name = info.fileName();
            const auto slash = relative.lastIndexOf(QLatin1Char('/'));
            if (manual && (info.isHidden() || relative.startsWith(QLatin1Char('.')) ||
                           relative.contains(QStringLiteral("/.")))) continue;
            if (!validSegment(name) || relative.size() > 1024 ||
                relative.count(QLatin1Char('/')) + destination.size() >= 32 ||
                info.isSymLink() || (!info.isDir() && !info.isFile()) ||
                info.canonicalFilePath() != absolute || !info.isReadable() ||
                (info.isDir() && !info.isExecutable())) {
                report(relative, QStringLiteral("Unsupported, inaccessible, or symbolic-link source entry; no files transferred."));
                complete();
                return;
            }
            if (totalDirs + totalFiles >= maxEntries ||
                (info.isFile() && info.size() > maxBytes - totalBytes)) {
                report(relative, QStringLiteral("Tree exceeds the job limit of 30,000 entries or 512 GiB; no files transferred."));
                complete();
                return;
            }
            manifest[slash < 0 ? QString() : relative.left(slash)].append(
                {name, relative, info.isDir(), info.isDir() ? 0 : info.size(), info.lastModified()});
            if (info.isDir()) ++totalDirs;
            else { ++totalFiles; totalBytes += info.size(); }
        }
        if (iter->hasNext()) { later(&AgentUploadTreeJob::scan); return; }
        iter.reset();
        phase = QStringLiteral("preflighting");
        // Verify that the approved directory itself has not become a symlink.
        auto *stat = KIO::stat(remoteUrl({}), KIO::StatJob::SourceSide, KIO::StatBasic, KIO::HideProgressInfo);
        stat->setRedirectionHandlingEnabled(false);
        configureAgentFileJob(stat);
        workers.insert(stat);
        connect(stat, &KIO::StatJob::redirection, this, [stat](KIO::Job *, const QUrl &) {
            stat->setProperty("flpyTreeRedirected", true);
        });
        connect(stat, &KJob::result, this, [this, stat](KJob *) {
            if (!workers.remove(stat) || stopped) return;
            const auto root = stat->statResult();
            if (stat->error() || stat->property("flpyTreeRedirected").toBool() || root.isLink() || !root.isDir()) {
                report(QStringLiteral("."), QStringLiteral("Approved remote directory is no longer a safe directory."), stat->error());
                complete();
                return;
            }
            pendingDirectories.enqueue({{}, {}, 0, false});
            later(&AgentUploadTreeJob::preflight);
        });
    }

    void preflight()
    {
        if (pendingDirectories.isEmpty()) {
            if (dryRun) { complete(); return; }
            if (manual) {
                // A fresh pass must exactly match what was displayed. Do not
                // create even the first directory on a stale or unsafe review.
                if (!stillCurrent() || observed != expected) {
                    changed = true;
                    report(QStringLiteral("."), QStringLiteral("Directory contents changed since preview."));
                }
                if (errors || expected.isEmpty()) { complete(); return; }
            }
            phase = QStringLiteral("creating_folders");
            later(&AgentUploadTreeJob::createNext);
            return;
        }
        const Dir dir = pendingDirectories.dequeue();
        if (dir.missing) {
            folders.append(dir.remote);
            planChildren(dir, {});
            return;
        }
        // Keep only names that the local tree could touch. Existing extra
        // remote content, even a huge directory, never expands our plan.
        auto wanted = std::make_shared<QSet<QString>>();
        if (dir.prefix < destination.size()) wanted->insert(destination.at(dir.prefix));
        else {
            for (const auto &entry : manifest.value(dir.local)) wanted->insert(entry.name);
        }
        auto seen = std::make_shared<QHash<QString, RemoteEntry>>();
        auto *job = KIO::listDir(remoteUrl(dir.remote), KIO::HideProgressInfo,
                                 KIO::ListJob::ListFlag::IncludeHidden);
        job->setRedirectionHandlingEnabled(false);
        configureAgentFileJob(job);
        ++listings;
        workers.insert(job);
        connect(job, &KIO::ListJob::entries, this,
                [this, wanted, seen](KIO::Job *, const KIO::UDSEntryList &entries) {
            if (stopped) return;
            for (const auto &e : entries) {
                const auto n = e.stringValue(KIO::UDSEntry::UDS_NAME);
                if (wanted->contains(n)) {
                    const auto previous = seen->constFind(n);
                    // An inconsistent listing is not a trusted file identity.
                    const bool unsupported = manual && !e.isDir() &&
                        !S_ISREG(e.numberValue(KIO::UDSEntry::UDS_FILE_TYPE, 0));
                    const bool link = e.isLink() || unsupported || (previous != seen->cend() &&
                        (previous->link || previous->directory != e.isDir()));
                    seen->insert(n, {e.isDir(), link,
                        e.numberValue(KIO::UDSEntry::UDS_SIZE, -1),
                        e.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, -1)});
                }
            }
        });
        connect(job, &KJob::result, this, [this, job, dir, seen](KJob *) {
            if (!workers.remove(job) || stopped) return;
            if (job->error() || job->redirectionUrl().isValid()) {
                report(dir.remote.isEmpty() ? QStringLiteral(".") : dir.remote,
                       QStringLiteral("Cannot list a target directory; no files transferred."), job->error());
                complete();
                return;
            }
            planChildren(dir, *seen);
        });
    }

    void planChildren(const Dir &dir, const QHash<QString, RemoteEntry> &seen)
    {
        const auto queueDir = [this, &seen](const QString &parent, const QString &name,
                                           const QString &relative, int prefix) {
            const QString remote = child(parent, name);
            const auto existing = seen.constFind(name);
            if (existing != seen.cend() && (existing->link || !existing->directory)) {
                report(remote, QStringLiteral("A target directory is a symbolic link or non-directory; no files transferred."));
                complete();
                return false;
            }
            pendingDirectories.enqueue({remote, relative, prefix, existing == seen.cend()});
            return true;
        };
        if (dir.prefix < destination.size()) {
            if (!queueDir(dir.remote, destination.at(dir.prefix), {}, dir.prefix + 1)) return;
        } else {
            for (const auto &entry : manifest.value(dir.local)) {
                const auto existing = seen.constFind(entry.name);
                const bool present = existing != seen.cend();
                if (manual) {
                    const bool regular = present && !entry.directory && !existing->link && !existing->directory;
                    observed.insert(entry.relative, {entry.directory, present, entry.size,
                        entry.directory ? 0 : entry.modified.toMSecsSinceEpoch(),
                        regular ? existing->size : -1, regular ? existing->modified : -1});
                    if (overwrite && regular && (existing->size < 0 || existing->modified < 0))
                        report(entry.relative, QStringLiteral("Remote file metadata unavailable."));
                }
                if (entry.directory) {
                    if (!queueDir(dir.remote, entry.name, entry.relative, dir.prefix)) return;
                    continue;
                }
                const QString remote = child(dir.remote, entry.name);
                if (present) {
                    if (existing->link || existing->directory) {
                        report(remote, QStringLiteral("Refused to replace a symbolic link or directory."));
                        continue;
                    }
                    if (!overwrite) {
                        ++skipped;
                        // Human review already lists each skipped file. Keep its
                        // error samples reserved for actual problems.
                        if (!manual) report(remote, QStringLiteral("Existing file left unchanged."), 0, true);
                        continue;
                    }
                }
                // A new name appearing after a human review must not be
                // silently overwritten, even if other rows were approved.
                files.append({remote, entry, overwrite && (!manual || present)});
            }
        }
        later(&AgentUploadTreeJob::preflight);
    }

    void createNext()
    {
        if (nextFolder >= folders.size()) {
            phase = QStringLiteral("uploading");
            later(&AgentUploadTreeJob::pump);
            return;
        }
        const QString path = folders.at(nextFolder++);
        auto *job = KIO::mkdir(remoteUrl(path));
        job->setRedirectionHandlingEnabled(false);
        configureAgentFileJob(job);
        workers.insert(job);
        connect(job, &KIO::MkdirJob::redirection, this, [job](KIO::Job *, const QUrl &) {
            job->setProperty("flpyTreeRedirected", true);
        });
        connect(job, &KJob::result, this, [this, job, path](KJob *) {
            if (!workers.remove(job) || stopped) return;
            if (job->error() || job->property("flpyTreeRedirected").toBool()) {
                // Refuse to follow an alias/race that appeared since preflight.
                report(path, QStringLiteral("Target directory creation failed; no files transferred."), job->error());
                complete();
                return;
            }
            ++created;
            later(&AgentUploadTreeJob::createNext);
        });
    }

    void pump()
    {
        // Bound each turn, even if a large number of sources fail validation.
        int checked = 0;
        while (!stopped && uploading.size() < maxWorkers && nextFile < files.size() && checked++ < 32) {
            const auto file = files.at(nextFile++);
            const auto absolute = child(source, file.local.relative);
            const QFileInfo info(absolute);
            if (!verify(absolute).isEmpty() || info.size() != file.local.size ||
                info.lastModified() != file.local.modified) {
                report(file.remote, QStringLiteral("Source changed, became inaccessible, or left the approved local directory."));
                continue;
            }
            auto flags = KIO::JobFlags(KIO::HideProgressInfo);
            if (file.replace) flags |= KIO::Overwrite;
            auto *job = KIO::file_copy(QUrl::fromLocalFile(absolute), remoteUrl(file.remote), -1, flags);
            configureAgentFileJob(job);
            workers.insert(job);
            uploading.insert(job, file.local.size);
            connect(job, &KJob::result, this, [this, job, path = file.remote](KJob *) {
                if (!workers.remove(job) || stopped) return;
                const auto size = uploading.take(job);
                if (job->error()) report(path, QStringLiteral("Upload failed."), job->error());
                else { ++uploaded; bytes += size; }
                later(&AgentUploadTreeJob::pump);
            });
        }
        if (nextFile == files.size() && uploading.isEmpty()) complete();
        else if (uploading.size() < maxWorkers && nextFile < files.size()) later(&AgentUploadTreeJob::pump);
    }
};
}
