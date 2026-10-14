#include "profiledocument.h"

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

static bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

static QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    if (!dir.isValid())
        return 1;

    const QString path = dir.filePath(QStringLiteral("fixture.remmina"));
    const QByteArray original =
        "[remmina]\nname=Old\nserver=old.example\nprotocol=SSH\n"
        "password=encrypted-secret\nssh_passphrase=private-secret\n"
        "custom_plugin_key=keep-me\n\n[other]\nx=y\n";
    if (!writeFile(path, original))
        return 2;

    ProfileDocument doc;
    QString error;
    if (!doc.load(path, &error))
        return 3;
    if (doc.secretMarkerStored(QStringLiteral("password")))
        return 24;
    doc.setValue(QStringLiteral("name"), QStringLiteral("New Name"));
    doc.setValue(QStringLiteral("server"), QStringLiteral("new.example:2222"));
    doc.setValue(QStringLiteral("group"), QStringLiteral("Test Group"));
    doc.setValue(QStringLiteral("labels"), QStringLiteral("生产,ARM,重要"));
    doc.setValue(QStringLiteral("ssh_compression"), QStringLiteral("1"));
    doc.setValue(QStringLiteral("gateway_server"), QStringLiteral("gateway.example"));
    doc.setValue(QStringLiteral("multimon"), QStringLiteral("1"));
    doc.setValue(QStringLiteral("disableclipboard"), QStringLiteral("1"));
    doc.setValue(QStringLiteral("remmina_qt_remember_passphrase"), QStringLiteral("1"));
    doc.setValue(QStringLiteral("password"), QStringLiteral("must-not-write"));
    doc.setValue(QStringLiteral("ssh_passphrase"), QStringLiteral("must-not-write"));
    if (!doc.save(&error))
        return 4;

    const QByteArray saved = readFile(path);
    if (!saved.contains("name=New Name\n") ||
        !saved.contains("server=new.example:2222\n") ||
        !saved.contains("group=Test Group\n") ||
        !saved.contains("labels=生产,ARM,重要\n") ||
        !saved.contains("ssh_compression=1\n") ||
        !saved.contains("gateway_server=gateway.example\n") ||
        !saved.contains("multimon=1\n") ||
        !saved.contains("disableclipboard=1\n") ||
        !saved.contains("remmina_qt_remember_passphrase=1\n"))
        return 5;
    if (!saved.contains("password=encrypted-secret\n")) return 21;
    if (!saved.contains("ssh_passphrase=private-secret\n")) return 22;
    if (!saved.contains("custom_plugin_key=keep-me\n")) return 23;
    if (saved.contains("must-not-write"))
        return 11;
    if (!saved.contains("[other]\nx=y\n"))
        return 7;
    if (readFile(path + QStringLiteral(".bak")) != original)
        return 8;

    ProfileDocument fresh;
    fresh.setValue(QStringLiteral("name"), QStringLiteral("Fresh"));
    fresh.setValue(QStringLiteral("server"), QStringLiteral("host"));
    fresh.setValue(QStringLiteral("protocol"), QStringLiteral("SSH"));
    fresh.setValue(QStringLiteral("password"), QStringLiteral("still-blocked"));
    fresh.setSecretMarker(QStringLiteral("password"), true);
    const QString freshPath = dir.filePath(QStringLiteral("fresh.remmina"));
    if (!fresh.saveAs(freshPath, &error))
        return 9;
    const QByteArray freshBytes = readFile(freshPath);
    ProfileDocument freshCheck;
    if (!freshCheck.load(freshPath, &error) ||
        !freshCheck.secretMarkerStored(QStringLiteral("password")))
        return 25;
    if (!freshBytes.startsWith("[remmina]\n") ||
        !freshBytes.contains("name=Fresh\n") ||
        !freshBytes.contains("server=host\n") ||
        !freshBytes.contains("protocol=SSH\n") ||
        !freshBytes.contains("password=.\n") ||
        freshBytes.contains("still-blocked"))
        return 10;

    return 0;
}