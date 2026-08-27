#pragma once

#include "profiletypes.h"

#include <KJob>
#include <QByteArray>
#include <QProcess>
#include <QString>
#include <QUrl>

class QTimer;

class ParallelSftpDownloadJob final : public KJob {
    Q_OBJECT

public:
    struct ResumeState {
        QString finalPath;
        QString tempPath;
        QString statusPath;
        QString metadataPath;
        bool partialExists = false;
        bool canResume = false;
        QString reason;
    };

    ParallelSftpDownloadJob(const RemminaProfile &profile,
                            const QUrl &authenticatedRemoteUrl,
                            const QString &finalPath,
                            qint64 remoteSize,
                            qint64 remoteModified,
                            int connections,
                            bool resume,
                            QObject *parent = nullptr);
    ~ParallelSftpDownloadJob() override;

    void start();
    QString finalPath() const { return m_state.finalPath; }
    QString tempPath() const { return m_state.tempPath; }
    bool checksumVerified() const { return m_checksumVerified; }
    bool weakVerification() const { return m_weakVerification; }
    QString verificationMessage() const { return m_verificationMessage; }

    static ResumeState inspectResume(const QUrl &remoteUrl,
                                     const QString &finalPath,
                                     qint64 remoteSize,
                                     qint64 remoteModified);
    static bool discardResumeArtifacts(const ResumeState &state, QString *error = nullptr);

protected:
    bool doKill() override;
    bool doSuspend() override;
    bool doResume() override;

private:
    enum class Phase { Idle, Downloading, StatChecking, Hashing, Finished };

    void fail(const QString &message, int code = KJob::UserDefinedError);
    bool writeMetadata();
    void startLftp();
    void pollTransferIo();
    void verifyRemoteUnchanged();
    void startChecksums();
    void maybeFinishChecksums();
    void finalizeVerifiedDownload();
    QString lftpScript() const;
    QString sshConnectProgram(QString *error) const;
    static QString lftpQuote(const QString &value);
    static QString fingerprintToken(const QUrl &remoteUrl, qint64 size, qint64 modified);
    static QByteArray parseSha256(const QByteArray &output);

    RemminaProfile m_profile;
    QUrl m_remoteUrl;
    ResumeState m_state;
    qint64 m_remoteSize = -1;
    qint64 m_remoteModified = 0;
    int m_connections = 1;
    bool m_resume = false;
    bool m_suspended = false;
    bool m_checksumVerified = false;
    bool m_weakVerification = false;
    QString m_verificationMessage;
    Phase m_phase = Phase::Idle;

    QProcess *m_lftp = nullptr;
    QProcess *m_localHash = nullptr;
    QProcess *m_remoteHash = nullptr;
    QTimer *m_ioTimer = nullptr;
    qulonglong m_lastIoBytes = 0;
    qint64 m_lastIoMsec = 0;
    QByteArray m_localSha256;
    QByteArray m_remoteSha256;
    bool m_localHashDone = false;
    bool m_remoteHashDone = false;
};
