#pragma once

#include "profiletypes.h"

#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QVector>

QVector<RemminaProfile> discoverRemminaProfiles();
bool findRemminaProfile(const QString &selector, RemminaProfile *profile,
                        QString *error = nullptr);

bool profileSupportsSsh(const RemminaProfile &profile);
QString profileAuthenticationName(int sshAuth);
QString askpassHelperPath();

struct CredentialStoreStatus {
    QString selected;
    QString active;
    QString kwallet;
    QString secretService;
    bool usable = false;
    bool helperAvailable = false;
};

CredentialStoreStatus credentialStoreStatus(const QString &backendOverride = {});
QString credentialStoreStatusText(const CredentialStoreStatus &status);
bool profileSecretStored(const RemminaProfile &profile, const QByteArray &key);

QStringList sshArgumentsForProfile(const RemminaProfile &profile,
                                   bool forceTty = false,
                                   QString *error = nullptr);
QStringList scpArgumentsForProfile(const RemminaProfile &profile,
                                   QString *error = nullptr);
QStringList sftpArgumentsForProfile(const RemminaProfile &profile,
                                    QString *error = nullptr);
QProcessEnvironment sshEnvironmentForProfile(const RemminaProfile &profile);
QString scpRemoteTarget(const RemminaProfile &profile, const QString &path,
                        QString *error = nullptr);
QString shellQuote(const QString &value);
