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
        "custom_plugin_key=keep-me\n\n[other]\nx=y\n";    if (!writeFile(path, original))
        return 2;

    ProfileDocument doc;
    QString error;
    if (!doc.load(path, &error))
        return 3;
    doc.setValue(QStringLiteral("name"), QStringLiteral("New Name"));
    doc.setValue(QStringLiteral("server"), QStringLiteral("new.example:2222"));
    doc.setValue(QStringLiteral("group"), QStringLiteral("Test Group"));
    if (!doc.save(&error))
        return 4;

    const QByteArray saved = readFile(path);
    if (!saved.contains("name=New Name\n") ||
        !saved.contains("server=new.example:2222\n") ||
        !saved.contains("group=Test Group\n"))
        return 5;
    if (!saved.contains("password=encrypted-secret\n") ||
        !saved.contains("ssh_passphrase=private-secret\n") ||
        !saved.contains("custom_plugin_key=keep-me\n"))
        return 6;
    if (!saved.contains("[other]\nx=y\n"))
        return 7;
    if (readFile(path + QStringLiteral(".bak")) != original)
        return 8;    ProfileDocument fresh;
    fresh.setValue(QStringLiteral("name"), QStringLiteral("Fresh"));
    fresh.setValue(QStringLiteral("server"), QStringLiteral("host"));
    fresh.setValue(QStringLiteral("protocol"), QStringLiteral("SSH"));
    const QString freshPath = dir.filePath(QStringLiteral("fresh.remmina"));
    if (!fresh.saveAs(freshPath, &error))
        return 9;
    const QByteArray freshBytes = readFile(freshPath);
    if (!freshBytes.startsWith("[remmina]\n") ||
        !freshBytes.contains("name=Fresh\n") ||
        !freshBytes.contains("server=host\n") ||
        !freshBytes.contains("protocol=SSH\n"))
        return 10;

    return 0;
}