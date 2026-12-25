#pragma once

#include <QByteArray>
#include <QString>

struct RemoteEndpoint {
    QString host;
    quint16 port = 0;
    bool valid = false;
};

RemoteEndpoint parseRemoteEndpoint(const QString &server, quint16 defaultPort);
// A saved passphrase is scoped to both the profile path and the exact local key.
QString sftpPrivateKeyPath(const QString &privateKey);
QByteArray sftpPassphraseStorageKey(const QString &privateKey);
QString askpassHelperPath();
QByteArray lookupProfileSecret(const QString &profilePath,
                               const QByteArray &key = QByteArrayLiteral("password"),
                               bool noPrompt = false);
