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
