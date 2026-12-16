#include "preferencesdocument.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

static bool writeFile(const QString &path, const QByteArray &data)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(data) == data.size();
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
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;
    qputenv("HOME", temp.path().toUtf8());
    qputenv("CFFIXED_USER_HOME", temp.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", temp.path().toUtf8());
    QCoreApplication app(argc, argv);

    // Cocoa may use Library/Preferences regardless of XDG_CONFIG_HOME.
    // Refuse to read or create anything outside the disposable home.
    const QString path = PreferencesDocument::defaultPath();
    const QString relative = QDir(temp.path()).relativeFilePath(path);
    if (QDir::isAbsolutePath(relative) || relative.startsWith(QStringLiteral("../"))
        || !relative.endsWith(QStringLiteral("remmina/remmina.pref")) || QFileInfo::exists(path))
        return 12;
    const QByteArray original =
        "[remmina_pref]\nsecret=opaque-secret\nunlock_password=opaque-unlock\n"
        "hide_searchbar=false\ndark_theme=true\ntab_mode=0\n"
        "hostkey=opaque-host-key\n\n[ssh_colors]\nbackground=#000000\n";    if (!writeFile(path, original))
        return 2;

    PreferencesDocument document;
    QString error;
    if (!document.load(&error))
        return 3;
    if (!document.booleanValue(QStringLiteral("dark_theme"), false))
        return 4;
    if (document.value(QStringLiteral("secret")) != QString())
        return 5;
    if (document.value(QStringLiteral("unlock_password")) != QString())
        return 6;

    document.setBoolean(QStringLiteral("hide_searchbar"), true);
    document.setBoolean(QStringLiteral("dark_theme_auto"), true);
    document.setInteger(QStringLiteral("tab_mode"), 3);
    document.setValue(QStringLiteral("secret"), QStringLiteral("must-not-write"));
    if (!document.save(&error))
        return 7;

    const QByteArray saved = readFile(path);
    if (!saved.contains("hide_searchbar=true\n") ||
        !saved.contains("dark_theme_auto=true\n") ||
        !saved.contains("tab_mode=3\n"))
        return 8;    if (!saved.contains("secret=opaque-secret\n") ||
        !saved.contains("unlock_password=opaque-unlock\n") ||
        !saved.contains("hostkey=opaque-host-key\n") ||
        !saved.contains("[ssh_colors]\nbackground=#000000\n"))
        return 9;
    if (saved.contains("must-not-write"))
        return 10;
    if (readFile(path + QStringLiteral(".qt.bak")) != original)
        return 11;

    return 0;
}