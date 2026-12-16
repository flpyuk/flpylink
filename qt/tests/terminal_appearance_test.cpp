#include "terminalappearance.h"

#include <qtermwidget.h>

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFontDatabase>
#include <QFontInfo>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>

static bool displayed(QTermWidget *terminal)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 1500) {
        QCoreApplication::processEvents();
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        terminal->saveHistory(&buffer);
        // The emulated buffer can update before the next asynchronous paint.
        // Confirm visible ink, not just scrollback or the block cursor.
        if (buffer.data().contains("index.html")) {
            const auto image = terminal->grab().toImage();
            const auto background = image.pixel(0, 0);
            int visible = 0;
            for (int y = 0; y < image.height(); ++y)
                for (int x = 0; x < image.width(); ++x)
                    if (image.pixel(x, y) != background && ++visible > 350) return true;
        }
        QThread::msleep(10);
    }
    return false;
}

int main(int argc, char **argv)
{
    QTemporaryDir storage;
    if (!storage.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", storage.path().toUtf8());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, storage.path());
    QApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("FlpyLink-tests"));
    app.setApplicationName(QStringLiteral("terminal-appearance"));
    QTermWidget::addCustomColorSchemeDir(app.applicationDirPath() + QStringLiteral("/color-schemes"));
    const auto defaults = TerminalAppearance::load();
    if (defaults.scheme != QStringLiteral("BreezeModified") || defaults.points != 10 ||
        !defaults.blink || !defaults.family.isEmpty()) return 2;

    // Never use arbitrary paths, fonts or extreme sizes from the settings file.
    TerminalAppearance{QStringLiteral("../../example"), QStringLiteral("No such font"), 220, false}.save();
    const auto valid = TerminalAppearance::load();
    if (valid.scheme != defaults.scheme || valid.points != 10 || !valid.family.isEmpty() || valid.blink)
        return 3;
    defaults.save();
    const auto chosen = defaults.font();
    const QFontMetricsF metrics(chosen);
    qInfo("Resolved terminal face: %s (%s); widths i/W: %.2f / %.2f", qPrintable(chosen.family()),
          qPrintable(QFontInfo(chosen).family()), metrics.horizontalAdvance(QLatin1Char('i')),
          metrics.horizontalAdvance(QLatin1Char('W')));
    if (qEnvironmentVariableIsSet("FLPYLINK_TEST_REQUIRE_MONO") &&
        (chosen.family() == QStringLiteral("Hack") ||
         qAbs(metrics.horizontalAdvance(QLatin1Char('i')) - metrics.horizontalAdvance(QLatin1Char('W'))) >= .1))
        return 4;

    if (qEnvironmentVariableIntValue("FLPYLINK_TEST_LOOK_DARK")) {
        QPalette dark(QColor(48, 51, 56));
        dark.setColor(QPalette::Base, QColor(35, 38, 42));
        dark.setColor(QPalette::AlternateBase, QColor(56, 61, 68));
        dark.setColor(QPalette::Highlight, QColor(82, 166, 218));
        dark.setColor(QPalette::HighlightedText, Qt::black);
        app.setPalette(dark);
    }
    const auto points = qEnvironmentVariableIntValue("FLPYLINK_TEST_LOOK_POINTS");
    if (points > 0) {
        auto font = app.font();
        font.setPointSize(points);
        app.setFont(font);
    }
    TerminalAppearanceDialog dialog(defaults, nullptr);
    const auto width = qEnvironmentVariableIntValue("FLPYLINK_TEST_LOOK_WIDTH");
    if (width > 0) dialog.resize(width, dialog.height());
    dialog.show();
    auto *scheme = dialog.findChild<QComboBox *>(QStringLiteral("terminalScheme"));
    auto *size = dialog.findChild<QComboBox *>(QStringLiteral("terminalPoints"));
    auto *font = dialog.findChild<QComboBox *>(QStringLiteral("terminalFamily"));
    auto *sample = dialog.findChild<QTermWidget *>(QStringLiteral("terminalSample"));
    auto *blink = dialog.findChild<QCheckBox *>(QStringLiteral("terminalBlink"));
    auto *persist = dialog.findChild<QCheckBox *>(QStringLiteral("terminalDefault"));
    auto *reset = dialog.findChild<QPushButton *>(QStringLiteral("resetTerminalLook"));
    if (!scheme || !size || !font || !blink || !reset || !persist || !sample ||
        dialog.useAsDefault() || scheme->count() < 2) return 5;
    if (!displayed(sample) || !sample->isVisible() || sample->getShellPID() > 0) return 6;
    if (!sample->testAttribute(Qt::WA_TransparentForMouseEvents) || sample->focusPolicy() != Qt::NoFocus)
        return 7;
    const auto prefix = qEnvironmentVariable("FLPYLINK_TEST_LOOK_SHOT");
    const auto shot = [&](const QString &suffix) {
        QCoreApplication::processEvents();
        return prefix.isEmpty() || dialog.grab().save(prefix + suffix + QStringLiteral(".png"));
    };
    if (!shot(QStringLiteral("-auto"))) return 8;
    const int nord = scheme->findData(QStringLiteral("Nord"));
    scheme->setCurrentIndex(nord >= 0 ? nord : 1);
    size->setCurrentIndex(size->findData(13));
    blink->setChecked(false);
    if (font->count() > 1) font->setCurrentIndex(1);
    if (sample->getTerminalFont().pointSize() != 13 || !displayed(sample) ||
        dialog.selection().scheme == defaults.scheme || dialog.selection().blink ||
        !shot(QStringLiteral("-selected"))) return 9;
    if (TerminalAppearance::load().points != 10 || TerminalAppearance::load().scheme != defaults.scheme)
        return 10;
    persist->click();
    if (!dialog.useAsDefault()) return 11;
    const auto configured = dialog.selection();
    reset->click();
    if (dialog.selection().scheme != defaults.scheme || dialog.selection().points != 10 ||
        !dialog.selection().family.isEmpty() || !dialog.selection().blink) return 12;
    dialog.reject();
    if (TerminalAppearance::load().points != 10) return 13;
    configured.save();
    const auto stored = TerminalAppearance::load();
    if (stored.scheme != configured.scheme || stored.points != 13 ||
        stored.family != configured.family || stored.blink) return 14;
    qInfo("No shell; sample rendered, reset/reject, safe names and explicit persistence verified.");
    return 0;
}
