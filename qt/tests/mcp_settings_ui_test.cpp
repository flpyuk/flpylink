#include "preferencesdialog.h"
#include "dialogfixture.h"
#include <QApplication>
#include <QCheckBox>
#include <QSettings>
#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabWidget>

namespace {
int checkInstallLayout(const QString &dir, bool bundle)
{
    // Use this test binary in place of a GUI; no helper is ever started.
    QDir stage(dir);
    const QString parent = bundle ? QStringLiteral("Relocated App/FlpyLink.app/Contents/MacOS/")
                                  : QStringLiteral("libexec/remmina-qt/");
    if (!stage.mkpath(QStringLiteral("bin")) || !stage.mkpath(parent)) return 10;
    const auto gui = stage.filePath(parent + QStringLiteral("remmina-qt"));
    const auto launcher = stage.filePath(bundle ? parent + QStringLiteral("flpylink") : QStringLiteral("bin/flpylink"));
    const auto helper = stage.filePath(parent + QStringLiteral("remmina-qt-mcp"));
    const auto unrelated = stage.filePath(QStringLiteral("bin/remmina-qt-mcp"));
    if (!QFile::copy(QCoreApplication::applicationFilePath(), gui)
        || !QFile::link(gui, launcher) || !QFile::link(gui, unrelated)) return 11;
    qputenv("PATH", stage.filePath(QStringLiteral("bin")).toUtf8() + ":" + qgetenv("PATH"));
    const auto run = [&gui, bundle](const QString &mode) {
        QProcess child;
        child.setProcessChannelMode(QProcess::ForwardedChannels);
        child.start(gui, {mode, bundle ? QStringLiteral("--bundle") : QStringLiteral("--linux")});
        return child.waitForFinished(15000) && child.exitStatus() == QProcess::NormalExit
            ? child.exitCode() : 12;
    };
    // A PATH helper from a different installation must not enable copying.
    if (const int code = run(QStringLiteral("--missing"))) return code;
    if (!QFile::copy(gui, helper)) return 13;
    return run(QStringLiteral("--paired"));
}
} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 14;
    DialogFixture::isolate(scratch);
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("FlpyLinkTest"));
    if (app.platformName() != QStringLiteral("offscreen")) return 15;
    if (argc == 1) {
        if (const int code = checkInstallLayout(scratch.filePath(QStringLiteral("linux")), false)) return code;
        return checkInstallLayout(scratch.filePath(QStringLiteral("bundle")), true);
    }
    DialogFixture::setStyle(app, qEnvironmentVariableIntValue("FLPYLINK_TEST_SETTINGS_FONT_PT"),
                           qEnvironmentVariableIntValue("FLPYLINK_TEST_SETTINGS_DARK"));
    PreferencesDialog dialog;
    auto *tabs = dialog.findChild<QTabWidget *>();
    auto *config = dialog.findChild<QPlainTextEdit *>(QStringLiteral("remminaMcpConfig"));
    auto *copy = dialog.findChild<QPushButton *>(QStringLiteral("copyMcpConfiguration"));
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("mcpServerStatus"));
    if (!tabs || !config || !copy || !status || !config->isReadOnly()) return 1;
    const int width = qEnvironmentVariableIntValue("FLPYLINK_TEST_SETTINGS_WIDTH");
    const int height = qEnvironmentVariableIntValue("FLPYLINK_TEST_SETTINGS_HEIGHT");
    if (width > 0) dialog.resize(width, height > 0 ? height : 548);
    dialog.show();
    const auto prefix = qEnvironmentVariable("FLPYLINK_TEST_SETTINGS_SHOT_PREFIX");
    const bool missing = app.arguments().contains(QStringLiteral("--missing"));
    const QStringList pages = {QStringLiteral("appearance"), QStringLiteral("sessions"),
                               QStringLiteral("credentials"), QStringLiteral("mcp")};
    if (tabs->count() != pages.size() || !tabs->tabText(3).contains(QStringLiteral("MCP"))) return 2;
    for (int i = 0; i < tabs->count(); ++i) {
        tabs->setCurrentIndex(i);
        app.processEvents();
        auto *page = qobject_cast<QScrollArea *>(tabs->widget(i));
        if (!page || page->horizontalScrollBar()->isVisible()) return 16 + i;
        if (prefix.isEmpty() || (missing && i != 3)) continue;
        const auto suffix = missing ? QStringLiteral("missing") : pages.at(i);
        if (!dialog.grab().save(prefix + QLatin1Char('-') + suffix + QStringLiteral(".png"))) return 20;
    }
    if (missing) {
        copy->click();
        return !copy->isEnabled() && config->isHidden() && config->toPlainText().isEmpty()
            && app.clipboard()->text().isEmpty() && status->text().contains(QStringLiteral("未找到")) ? 0 : 21;
    }
    if (!copy->isEnabled() || !config->isVisible()) return 22;
    const QJsonDocument settings = QJsonDocument::fromJson(config->toPlainText().toUtf8());
    const QJsonObject entry = settings.object().value(QStringLiteral("mcpServers")).toObject()
        .value(QStringLiteral("flpylink")).toObject();
    const auto command = entry.value(QStringLiteral("command")).toString();
    const auto suffix = app.arguments().contains(QStringLiteral("--bundle"))
        ? QStringLiteral("/Relocated App/FlpyLink.app/Contents/MacOS/flpylink") : QStringLiteral("/bin/flpylink");
    if (!command.endsWith(suffix)
        || QFileInfo(command).canonicalFilePath() != QFileInfo(app.applicationFilePath()).canonicalFilePath()
        || entry.value(QStringLiteral("args")).toArray() != QJsonArray{QStringLiteral("mcp")}) return 3;
    copy->click();
    if (app.clipboard()->text() != config->toPlainText() || !copy->text().contains(QStringLiteral("已复制")))
        return 4;
    auto *access = dialog.findChild<QCheckBox *>("globalAiAccess");
    if (!access || access->isChecked()) return 23;
    int changed = 0;
    QObject::connect(&dialog, &PreferencesDialog::globalAiAccessChanged, [&](bool on) { if (on) ++changed; });
    access->click();
    if (QSettings().value("ai/globalAccess", false).toBool()) return 24;
    if (!QMetaObject::invokeMethod(&dialog, "savePreferences") || changed != 1) return 25;
    PreferencesDialog reopened;
    auto *saved = reopened.findChild<QCheckBox *>("globalAiAccess");
    if (!saved || !saved->isChecked()) return 26;
    saved->click();
    if (!QMetaObject::invokeMethod(&reopened, "savePreferences") ||
        QSettings().value("ai/globalAccess", true).toBool()) return 27;
    return 0;
}
