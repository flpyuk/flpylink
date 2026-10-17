#pragma once

#include <QByteArray>
#include <QString>

struct RemoteEndpoint {
    QString host;
    quint16 port = 0;
    bool valid = false;
};

RemoteEndpoint parseRemoteEndpoint(const QString &server, quint16 defaultPort);
QString askpassHelperPath();
QByteArray lookupProfileSecret(const QString &profilePath,
                               const QByteArray &key = QByteArrayLiteral("password"));
