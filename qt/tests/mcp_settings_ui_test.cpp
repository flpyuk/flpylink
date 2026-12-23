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
enum class Layout { Linux, Arch, Bundle };

int checkInstallLayout(const QString &dir, Layout layout)
{
    // Use this test binary in place of a GUI; no helper is ever started.
    QDir stage(dir);
    const bool bundle = layout == Layout::Bundle;
    const QString base = layout == Layout::Arch ? QStringLiteral("flpylink") : QStringLiteral("remmina-qt");
    const QString parent = bundle ? QStringLiteral("Relocated App/FlpyLink.app/Contents/MacOS/")
                                  : QStringLiteral("libexec/") + base + QLatin1Char('/');
    if (!stage.mkpath(QStringLiteral("bin")) || !stage.mkpath(parent)) return 10;
    const auto gui = stage.filePath(parent + base);
    const auto launcher = stage.filePath(bundle ? parent + QStringLiteral("flpylink") : QStringLiteral("bin/flpylink"));
    const auto helper = gui + QStringLiteral("-mcp");
    const auto unrelated = stage.filePath(QStringLiteral("bin/") + base + QStringLiteral("-mcp"));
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
        if (const int code = checkInstallLayout(scratch.filePath(QStringLiteral("linux")), Layout::Linux)) return code;
        if (const int code = checkInstallLayout(scratch.filePath(QStringLiteral("arch")), Layout::Arch)) return code;
        return checkInstallLayout(scratch.filePath(QStringLiteral("bundle")), Layout::Bundle);
    }
    DialogFixture::setStyle(app, qEnvironmentVariableIntValue("FLPYLINK_TEST_SETTINGS_FONT_PT"),
                           qEnvironmentVariableIntValue("FLPYLINK_TEST_SETTINGS_DARK"));
    PreferencesDialog dialog;
    auto *tabs = dialog.findChild<QTabWidget *>();
    auto *config = dialog.findChild<QPlainTextEdit *>(QStringLiteral("remminaMcpConfig"));
    auto *copy = dialog.findChild<QPushButton *>(QStringLiteral("copyMcpConfiguration"));
    auto *path = dialog.findChild<QPushButton *>(QStringLiteral("copyMcpPath"));
    auto *status = dialog.findChild<QLabel *>(QStringLiteral("mcpServerStatus"));
    if (!tabs || !config || !copy || !path || !status || !config->isReadOnly() || !config->tabChangesFocus()) return 1;
    const int width = qEnvironmentVariableIntValue("FLPYLINK_TEST_SETTINGS_WIDTH");
    const int height = qEnvironmentVariableIntValue("FLPYLINK_TEST_SETTINGS_HEIGHT");
    if (width > 0) dialog.resize(width, height > 0 ? height : 548);
    dialog.showMcpPage();
    dialog.show();
    if (tabs->currentIndex() != 3 || !status->isVisible()) return 28;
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
        path->click();
        return !copy->isEnabled() && !path->isEnabled() && config->isHidden() && config->toPlainText().isEmpty()
            && app.clipboard()->text().isEmpty() && status->text().contains(QStringLiteral("未找到")) ? 0 : 21;
    }
    if (!copy->isEnabled() || !path->isEnabled() || !config->isVisible()) return 22;
    const QJsonDocument settings = QJsonDocument::fromJson(config->toPlainText().toUtf8());
    const QJsonObject entry = settings.object().value(QStringLiteral("mcpServers")).toObject()
        .value(QStringLiteral("flpylink")).toObject();
    const auto command = entry.value(QStringLiteral("command")).toString();
    const auto suffix = app.arguments().contains(QStringLiteral("--bundle"))
        ? QStringLiteral("/Relocated App/FlpyLink.app/Contents/MacOS/flpylink") : QStringLiteral("/bin/flpylink");
    if (!command.endsWith(suffix)
        || QFileInfo(command).canonicalFilePath() != QFileInfo(app.applicationFilePath()).canonicalFilePath()
        || entry.value(QStringLiteral("args")).toArray() != QJsonArray{QStringLiteral("mcp")}) return 3;
    path->click();
    if (app.clipboard()->text() != command || !path->text().contains(QStringLiteral("已复制"))) return 29;
    copy->click();
    if (app.clipboard()->text() != config->toPlainText() || !copy->text().contains(QStringLiteral("已复制")))
        return 4;
    auto *access = dialog.findChild<QCheckBox *>("globalAiAccess");
    if (!access || access->isChecked()) return 23;
    auto *policy = dialog.findChild<QLabel *>("mcpFilePolicy");
    auto *scope = dialog.findChild<QLabel *>("mcpFileScope");
    auto *notice = dialog.findChild<QLabel *>("preferenceSaveNotice");
    if (!policy || !scope || !notice || !policy->text().contains(QStringLiteral("逐页授权"))
        || !scope->text().contains(QStringLiteral("允许 AI 传输文件"))) return 30;
    const auto originalNotice = notice->text();
    const auto originalScope = scope->text();
    const auto originalPolicy = policy->text();
    // Exercise a short, narrow viewport unless a specific display size was requested.
    if (width <= 0) dialog.resize(440, 400);
    app.processEvents();
    auto *mcp = qobject_cast<QScrollArea *>(tabs->currentWidget());
    if (!mcp || mcp->horizontalScrollBar()->isVisible()) return 31;
    int changed = 0;
    QObject::connect(&dialog, &PreferencesDialog::globalAiAccessChanged, [&](bool on) { if (on) ++changed; });
    access->click();
    if (QSettings().value("ai/globalAccess", false).toBool() || changed || policy->text() != originalPolicy
        || !scope->text().contains(QStringLiteral("根目录 /")) || !scope->text().contains(QStringLiteral("隐藏文件"))
        || access->accessibleDescription() != scope->text()) return 24;
    tabs->setCurrentIndex(0);
    if (!notice->isVisible() || !notice->text().contains(QStringLiteral("保存后将全局授权"))) return 32;
    dialog.showMcpPage();
    access->click();
    if (scope->text() != originalScope || notice->text() != originalNotice || changed) return 33;
    access->click();
    if (!QMetaObject::invokeMethod(&dialog, "savePreferences") || changed != 1) return 25;
    PreferencesDialog reopened;
    auto *saved = reopened.findChild<QCheckBox *>("globalAiAccess");
    auto *savedPolicy = reopened.findChild<QLabel *>("mcpFilePolicy");
    auto *savedScope = reopened.findChild<QLabel *>("mcpFileScope");
    if (!saved || !saved->isChecked() || !savedPolicy || !savedScope
        || !savedPolicy->text().contains(QStringLiteral("全局授权"))
        || !savedScope->text().contains(QStringLiteral("根目录 /"))) return 26;
    saved->click();
    if (!QSettings().value("ai/globalAccess", false).toBool()
        || !savedScope->text().contains(QStringLiteral("停止相关任务"))) return 34;
    if (!QMetaObject::invokeMethod(&reopened, "savePreferences") ||
        QSettings().value("ai/globalAccess", true).toBool()) return 27;
    return 0;
}
