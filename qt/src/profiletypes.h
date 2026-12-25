#pragma once

#include <QString>

struct RemminaProfile {
    bool operator==(const RemminaProfile &) const = default;

    QString filePath;
    QString name;
    QString group;
    QString labels;
    QString server;
    QString protocol;
    QString username;
    int sshAuth = 0;
    QString sshPrivateKey;
    QString sshCertFile;
    QString sshProxyCommand;
    bool sshCompression = false;
    bool sshStrictHostKeyCheck = false;
    bool sshForwardX11 = false;
    bool sshTunnelEnabled = false;
    QString lastUsed;
    QString proxy;
};
