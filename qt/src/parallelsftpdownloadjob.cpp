#include "parallelsftpdownloadjob.h"

#include "profileconnection.h"
#include "protocolhelpers.h"
#include "sftpauthscope.h"

#include <KIO/StatJob>
#include <KIO/UDSEntry>

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QVector>

#include <algorithm>
#include <csignal>

namespace {
constexpr int MetadataVersion = 1;
constexpr int DefaultPollMs = 1000;

QString cleanRemoteIdentity(const QUrl &url)
{
    const QUrl clean = SftpAuthScope::publicUrl(url);
    return clean.toString(QUrl::FullyEncoded | QUrl::RemovePassword);
}

bool removeIfPresent(const QString &path, QString *error)
{
    if (path.isEmpty() || !QFileInfo::exists(path))
        return true;
    if (QFile::remove(path))
        return true;
    if (error)
        *error = QStringLiteral("Unable to remove partial transfer file: %1").arg(path);
    return false;
}
} // namespace

ParallelSftpDownloadJob::ParallelSftpDownloadJob(const RemminaProfile &profile,
                                                 const QUrl &authenticatedRemoteUrl,
                                                 const QString &finalPath,
                                                 qint64 remoteSize,
                                                 qint64 remoteModified,
                                                 int connections,
                                                 bool resume,
                                                 QObject *parent)
    : KJob(parent),
      m_profile(profile),
      m_remoteUrl(authenticatedRemoteUrl),
      m_state(inspectResume(authenticatedRemoteUrl, finalPath, remoteSize, remoteModified)),
      m_remoteSize(remoteSize),
      m_remoteModified(remoteModified),
      m_connections(std::clamp(connections, 1, 16)),
      m_resume(resume)
{
    setCapabilities(Killable | Suspendable);
    if (m_remoteSize >= 0)
        setTotalAmount(KJob::Bytes, static_cast<qulonglong>(m_remoteSize));
}

ParallelSftpDownloadJob::~ParallelSftpDownloadJob()
{
    if (m_lftp && m_lftp->state() != QProcess::NotRunning)
        m_lftp->kill();
}

QString ParallelSftpDownloadJob::fingerprintToken(const QUrl &remoteUrl, qint64 size,
                                                  qint64 modified)
{
    const QByteArray input = cleanRemoteIdentity(remoteUrl).toUtf8() + '\n' +
                             QByteArray::number(size) + '\n' + QByteArray::number(modified);
    return QString::fromLatin1(QCryptographicHash::hash(input, QCryptographicHash::Sha256).toHex().left(12));
}

ParallelSftpDownloadJob::ResumeState ParallelSftpDownloadJob::inspectResume(
    const QUrl &remoteUrl, const QString &finalPath, qint64 remoteSize, qint64 remoteModified)
{
    ResumeState state;
    state.finalPath = finalPath;
    const QString token = fingerprintToken(remoteUrl, remoteSize, remoteModified);
    state.tempPath = finalPath + QStringLiteral(".remmina-part-") + token;
    state.statusPath = state.tempPath + QStringLiteral(".lftp-pget-status");
    state.metadataPath = state.tempPath + QStringLiteral(".remmina.json");
    state.partialExists = QFileInfo::exists(state.tempPath) || QFileInfo::exists(state.statusPath) ||
                          QFileInfo::exists(state.metadataPath);
    if (!state.partialExists) {
        state.reason = QStringLiteral("No partial transfer exists");
        return state;
    }

    QFile metadata(state.metadataPath);
    if (!metadata.open(QIODevice::ReadOnly)) {
        state.reason = QStringLiteral("Partial data exists without trusted transfer metadata");
        return state;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(metadata.readAll());
    if (!doc.isObject()) {
        state.reason = QStringLiteral("Partial transfer metadata is invalid");
        return state;
    }
    const QJsonObject obj = doc.object();
    const bool fingerprintMatches =
        obj.value(QStringLiteral("version")).toInt() == MetadataVersion &&
        obj.value(QStringLiteral("remote")).toString() == cleanRemoteIdentity(remoteUrl) &&
        obj.value(QStringLiteral("size")).toVariant().toLongLong() == remoteSize &&
        obj.value(QStringLiteral("mtime")).toVariant().toLongLong() == remoteModified;
    if (!fingerprintMatches) {
        state.reason = QStringLiteral("Remote fingerprint does not match the saved partial transfer");
        return state;
    }
    if (!QFileInfo::exists(state.tempPath) || !QFileInfo::exists(state.statusPath)) {
        state.reason = QStringLiteral("lftp resume state is incomplete; unsafe resume refused");
        return state;
    }
    state.canResume = true;
    state.reason = QStringLiteral("Remote size and modification time match the saved partial transfer");
    return state;
}

bool ParallelSftpDownloadJob::discardResumeArtifacts(const ResumeState &state, QString *error)
{
    return removeIfPresent(state.statusPath, error) &&
           removeIfPresent(state.metadataPath, error) &&
           removeIfPresent(state.tempPath, error);
}

void ParallelSftpDownloadJob::start()
{
    if (m_phase != Phase::Idle)
        return;
    if (m_remoteSize < 0) {
        fail(QStringLiteral("Remote file size is unavailable; parallel download was not started"));
        return;
    }
    if (QFileInfo::exists(m_state.finalPath)) {
        fail(QStringLiteral("Destination already exists; refusing to overwrite it implicitly"));
        return;
    }
    if (m_resume && !m_state.canResume) {
        fail(QStringLiteral("Unsafe resume refused: %1").arg(m_state.reason));
        return;
    }
    if (!m_resume && m_state.partialExists) {
        QString error;
        if (!discardResumeArtifacts(m_state, &error)) {
            fail(error);
            return;
        }
    }
    if (!writeMetadata())
        return;
    startLftp();
}

bool ParallelSftpDownloadJob::writeMetadata()
{
    QJsonObject obj;
    obj.insert(QStringLiteral("version"), MetadataVersion);
    obj.insert(QStringLiteral("remote"), cleanRemoteIdentity(m_remoteUrl));
    obj.insert(QStringLiteral("size"), m_remoteSize);
    obj.insert(QStringLiteral("mtime"), m_remoteModified);
    obj.insert(QStringLiteral("connections"), m_connections);
    obj.insert(QStringLiteral("createdUtc"), QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QSaveFile file(m_state.metadataPath);
    if (!file.open(QIODevice::WriteOnly)) {
        fail(QStringLiteral("Unable to create transfer metadata: %1").arg(file.errorString()));
        return false;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        fail(QStringLiteral("Unable to commit transfer metadata: %1").arg(file.errorString()));
        return false;
    }
    return true;
}

QString ParallelSftpDownloadJob::lftpQuote(const QString &value)
{
    QString escaped = value;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    escaped.replace(QLatin1Char('$'), QStringLiteral("\\$"));
    escaped.replace(QLatin1Char('`'), QStringLiteral("\\`"));
    escaped.replace(QLatin1Char('\n'), QStringLiteral("\\n"));
    escaped.replace(QLatin1Char('\r'), QStringLiteral("\\r"));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString ParallelSftpDownloadJob::sshConnectProgram(QString *error) const
{
    QString ssh = qEnvironmentVariable("REMMINA_QT_SSH").trimmed();
    if (ssh.isEmpty())
        ssh = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (ssh.isEmpty()) {
        if (error)
            *error = QStringLiteral("OpenSSH client was not found");
        return {};
    }

    QStringList args = sshArgumentsForProfile(m_profile, false, error);
    if (error && !error->isEmpty())
        return {};
    const RemoteEndpoint endpoint = parseRemoteEndpoint(m_profile.server, 22);
    if (!args.isEmpty() && endpoint.valid && args.constLast() == endpoint.host)
        args.removeLast();

    QStringList filtered;
    for (qsizetype i = 0; i < args.size(); ++i) {
        if ((args.at(i) == QStringLiteral("-l") || args.at(i) == QStringLiteral("-p")) &&
            i + 1 < args.size()) {
            ++i;
            continue;
        }
        filtered << args.at(i);
    }

    QStringList words;
    words << shellQuote(ssh) << QStringLiteral("-a") << QStringLiteral("-x");
    for (const QString &arg : filtered)
        words << shellQuote(arg);
    return words.join(QLatin1Char(' '));
}

QString ParallelSftpDownloadJob::lftpScript() const
{
    QString error;
    const QString connectProgram = sshConnectProgram(&error);
    if (!error.isEmpty())
        return {};
    const RemoteEndpoint endpoint = parseRemoteEndpoint(m_profile.server, 22);
    if (!endpoint.valid)
        return {};

    QUrl site;
    site.setScheme(QStringLiteral("sftp"));
    site.setHost(endpoint.host);
    site.setPort(endpoint.port);

    QStringList commands;
    commands << QStringLiteral("set cmd:fail-exit yes")
             << QStringLiteral("set net:max-retries 1")
             << QStringLiteral("set net:timeout 12")
             << QStringLiteral("set net:reconnect-interval-base 1")
             << QStringLiteral("set sftp:auto-confirm no")
             << QStringLiteral("set sftp:max-packets-in-flight 64")
             << QStringLiteral("set pget:save-status 1s")
             << (QStringLiteral("set sftp:connect-program ") + lftpQuote(connectProgram));
    QString open = QStringLiteral("open ");
    if (!m_profile.username.trimmed().isEmpty()) {
        // lftp otherwise calls GetPass() before spawning the external SSH transport.
        // An explicit empty lftp password keeps the configured username and suppresses
        // that prompt; OpenSSH still performs the real authentication through askpass.
        open += QStringLiteral("--user ") + lftpQuote(m_profile.username.trimmed()) +
                QStringLiteral(" --password ") + lftpQuote(QString()) + QLatin1Char(' ');
    }
    open += lftpQuote(site.toString(QUrl::FullyEncoded));
    commands << open;
    QString pget = QStringLiteral("pget ");
    if (m_resume)
        pget += QStringLiteral("-c ");
    pget += QStringLiteral("-n %1 ").arg(m_connections) + lftpQuote(m_remoteUrl.path()) +
            QStringLiteral(" -o ") + lftpQuote(m_state.tempPath);
    commands << pget << QStringLiteral("bye");
    return commands.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

void ParallelSftpDownloadJob::startLftp()
{
    const QString lftp = QStandardPaths::findExecutable(QStringLiteral("lftp"));
    if (lftp.isEmpty()) {
        fail(QStringLiteral("Parallel SFTP requires lftp, but lftp was not found"));
        return;
    }
    const QString script = lftpScript();
    if (script.isEmpty()) {
        fail(QStringLiteral("Unable to prepare the parallel SFTP connection"));
        return;
    }

    m_phase = Phase::Downloading;
    m_lftp = new QProcess(this);
    m_lftp->setProgram(lftp);
    m_lftp->setArguments({QStringLiteral("--norc")});
    m_lftp->setProcessEnvironment(sshEnvironmentForProfile(m_profile));
    m_lftp->setProcessChannelMode(QProcess::SeparateChannels);
    connect(m_lftp, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            fail(QStringLiteral("Unable to start lftp: %1").arg(m_lftp->errorString()));
    });
    connect(m_lftp, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this](int exitCode, QProcess::ExitStatus exitStatus) {
        if (m_phase != Phase::Downloading)
            return;
        if (m_ioTimer)
            m_ioTimer->stop();
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            QString detail = QString::fromLocal8Bit(m_lftp->readAllStandardError()).trimmed();
            if (detail.isEmpty())
                detail = QString::fromLocal8Bit(m_lftp->readAllStandardOutput()).trimmed();
            if (detail.size() > 600)
                detail = detail.right(600);
            fail(detail.isEmpty() ? QStringLiteral("Parallel SFTP transfer failed")
                                  : QStringLiteral("Parallel SFTP transfer failed: %1").arg(detail));
            return;
        }
        setProcessedAmount(KJob::Bytes, static_cast<qulonglong>(m_remoteSize));
        emitSpeed(0);
        verifyRemoteUnchanged();
    });

    m_ioTimer = new QTimer(this);
    m_ioTimer->setInterval(DefaultPollMs);
    connect(m_ioTimer, &QTimer::timeout, this, &ParallelSftpDownloadJob::pollTransferIo);
    m_lastIoBytes = 0;
    m_lastIoMsec = 0;
    m_lftp->start();
    if (!m_lftp->waitForStarted(3000)) {
        fail(QStringLiteral("Unable to start lftp: %1").arg(m_lftp->errorString()));
        return;
    }
    m_lftp->write(script.toUtf8());
    m_lftp->closeWriteChannel();
    m_ioTimer->start();
}

void ParallelSftpDownloadJob::pollTransferIo()
{
    QFile status(m_state.statusPath);
    if (!status.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    QVector<qulonglong> positions(m_connections, 0);
    QVector<qulonglong> limits(m_connections, 0);
    QVector<bool> hasPosition(m_connections, false);
    QVector<bool> hasLimit(m_connections, false);

    while (!status.atEnd()) {
        const QByteArray line = status.readLine().trimmed();
        const int dot = line.indexOf('.');
        const int equals = line.indexOf('=');
        if (dot <= 0 || equals <= dot + 1)
            continue;
        bool indexOk = false;
        const int index = line.left(dot).toInt(&indexOk);
        if (!indexOk || index < 0 || index >= m_connections)
            continue;
        const QByteArray field = line.mid(dot + 1, equals - dot - 1);
        bool valueOk = false;
        const qulonglong value = line.mid(equals + 1).toULongLong(&valueOk);
        if (!valueOk)
            continue;
        if (field == "pos") {
            positions[index] = value;
            hasPosition[index] = true;
        } else if (field == "limit") {
            limits[index] = value;
            hasLimit[index] = true;
        }
    }

    qulonglong done = 0;
    for (int index = 0; index < m_connections; ++index) {
        if (!hasPosition[index])
            continue;
        const qulonglong segmentStart = index == 0
            ? 0
            : (hasLimit[index - 1] ? limits[index - 1] : positions[index]);
        if (positions[index] >= segmentStart)
            done += positions[index] - segmentStart;
    }
    if (m_remoteSize > 0)
        done = std::min<qulonglong>(done, static_cast<qulonglong>(m_remoteSize));

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_lastIoMsec > 0 && now > m_lastIoMsec && done >= m_lastIoBytes) {
        const qulonglong delta = done - m_lastIoBytes;
        const unsigned long speed = static_cast<unsigned long>(
            std::min<qulonglong>((delta * 1000ULL) / static_cast<qulonglong>(now - m_lastIoMsec),
                                 std::numeric_limits<unsigned long>::max()));
        emitSpeed(speed);
    }
    m_lastIoBytes = done;
    m_lastIoMsec = now;
    setProcessedAmount(KJob::Bytes, done);
}

void ParallelSftpDownloadJob::verifyRemoteUnchanged()
{
    m_phase = Phase::StatChecking;
    auto *stat = KIO::stat(m_remoteUrl, KIO::StatJob::SourceSide, KIO::StatDetail::StatDefaultDetails,
                           KIO::HideProgressInfo);
    connect(stat, &KJob::result, this, [this, stat](KJob *job) {
        if (m_phase != Phase::StatChecking)
            return;
        if (job->error()) {
            fail(QStringLiteral("Download finished, but the remote file could not be re-checked: %1")
                     .arg(job->errorText()));
            return;
        }
        const KIO::UDSEntry entry = stat->statResult();
        const qint64 size = entry.numberValue(KIO::UDSEntry::UDS_SIZE, -1);
        const qint64 modified = entry.numberValue(KIO::UDSEntry::UDS_MODIFICATION_TIME, 0);
        if (size != m_remoteSize || modified != m_remoteModified) {
            fail(QStringLiteral("Remote file changed during download; the partial file was kept and was not promoted to the destination"));
            return;
        }
        const QFileInfo local(m_state.tempPath);
        if (!local.exists() || local.size() != m_remoteSize) {
            fail(QStringLiteral("Downloaded byte count does not match the remote file size"));
            return;
        }
        startChecksums();
    });
}

QByteArray ParallelSftpDownloadJob::parseSha256(const QByteArray &output)
{
    const QByteArray candidate = output.trimmed().left(64).toLower();
    if (candidate.size() != 64)
        return {};
    for (char ch : candidate) {
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f')))
            return {};
    }
    return candidate;
}

void ParallelSftpDownloadJob::startChecksums()
{
    m_phase = Phase::Hashing;
    m_localHashDone = false;
    m_remoteHashDone = false;

    QString hasher = QStandardPaths::findExecutable(QStringLiteral("sha256sum"));
    QStringList hashArguments{QStringLiteral("--"), m_state.tempPath};
#if defined(Q_OS_MACOS)
    if (hasher.isEmpty()) {
        hasher = QStandardPaths::findExecutable(QStringLiteral("shasum"));
        hashArguments.prepend(QStringLiteral("256"));
        hashArguments.prepend(QStringLiteral("-a"));
    }
#endif
    if (hasher.isEmpty()) {
        m_localHashDone = true;
    } else {
        m_localHash = new QProcess(this);
        m_localHash->setProgram(hasher);
        m_localHash->setArguments(hashArguments);
        connect(m_localHash, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                m_localHashDone = true;
                maybeFinishChecksums();
            }
        });
        connect(m_localHash, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus status) {
            if (status == QProcess::NormalExit && code == 0)
                m_localSha256 = parseSha256(m_localHash->readAllStandardOutput());
            m_localHashDone = true;
            maybeFinishChecksums();
        });
        m_localHash->start();
    }

    QString error;
    QString ssh = qEnvironmentVariable("REMMINA_QT_SSH").trimmed();
    if (ssh.isEmpty())
        ssh = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    QStringList args = sshArgumentsForProfile(m_profile, false, &error);
    if (ssh.isEmpty() || !error.isEmpty()) {
        m_remoteHashDone = true;
    } else {
        args << (QStringLiteral("sha256sum -- ") + shellQuote(m_remoteUrl.path()));
        m_remoteHash = new QProcess(this);
        m_remoteHash->setProgram(ssh);
        m_remoteHash->setArguments(args);
        m_remoteHash->setProcessEnvironment(sshEnvironmentForProfile(m_profile));
        connect(m_remoteHash, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
            if (e == QProcess::FailedToStart) {
                m_remoteHashDone = true;
                maybeFinishChecksums();
            }
        });
        connect(m_remoteHash, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
                [this](int code, QProcess::ExitStatus status) {
            if (status == QProcess::NormalExit && code == 0)
                m_remoteSha256 = parseSha256(m_remoteHash->readAllStandardOutput());
            m_remoteHashDone = true;
            maybeFinishChecksums();
        });
        m_remoteHash->start();
    }
    maybeFinishChecksums();
}

void ParallelSftpDownloadJob::maybeFinishChecksums()
{
    if (m_phase != Phase::Hashing || !m_localHashDone || !m_remoteHashDone)
        return;
    if (!m_localSha256.isEmpty() && !m_remoteSha256.isEmpty()) {
        if (m_localSha256 != m_remoteSha256) {
            fail(QStringLiteral("SHA-256 verification failed; the downloaded partial file was kept and the destination was not replaced"));
            return;
        }
        m_checksumVerified = true;
        m_verificationMessage = QStringLiteral("SHA-256 verified against the remote file");
    } else {
        m_weakVerification = true;
        m_verificationMessage = QStringLiteral("Remote SHA-256 was unavailable; size and modification time were verified instead");
    }
    finalizeVerifiedDownload();
}

void ParallelSftpDownloadJob::finalizeVerifiedDownload()
{
    if (QFileInfo::exists(m_state.finalPath)) {
        fail(QStringLiteral("Destination appeared while the download was running; refusing to overwrite it"));
        return;
    }
    if (!QFile::rename(m_state.tempPath, m_state.finalPath)) {
        fail(QStringLiteral("Verification succeeded, but the temporary file could not be renamed to the destination"));
        return;
    }
    QFile::remove(m_state.statusPath);
    QFile::remove(m_state.metadataPath);
    m_phase = Phase::Finished;
    emitResult();
}

void ParallelSftpDownloadJob::fail(const QString &message, int code)
{
    if (m_phase == Phase::Finished)
        return;
    if (m_ioTimer)
        m_ioTimer->stop();
    m_phase = Phase::Finished;
    setError(code);
    setErrorText(message);
    emitResult();
}

bool ParallelSftpDownloadJob::doKill()
{
    if (m_ioTimer)
        m_ioTimer->stop();
    if (m_lftp && m_lftp->state() != QProcess::NotRunning)
        m_lftp->kill();
    if (m_localHash && m_localHash->state() != QProcess::NotRunning)
        m_localHash->kill();
    if (m_remoteHash && m_remoteHash->state() != QProcess::NotRunning)
        m_remoteHash->kill();
    m_phase = Phase::Finished;
    return true;
}

bool ParallelSftpDownloadJob::doSuspend()
{
#ifdef Q_OS_UNIX
    if (m_phase == Phase::Downloading && m_lftp && m_lftp->processId() > 0 &&
        ::kill(static_cast<pid_t>(m_lftp->processId()), SIGSTOP) == 0) {
        m_suspended = true;
        if (m_ioTimer)
            m_ioTimer->stop();
        return true;
    }
#endif
    return false;
}

bool ParallelSftpDownloadJob::doResume()
{
#ifdef Q_OS_UNIX
    if (m_suspended && m_lftp && m_lftp->processId() > 0 &&
        ::kill(static_cast<pid_t>(m_lftp->processId()), SIGCONT) == 0) {
        m_suspended = false;
        m_lastIoMsec = QDateTime::currentMSecsSinceEpoch();
        if (m_ioTimer)
            m_ioTimer->start();
        return true;
    }
#endif
    return false;
}
