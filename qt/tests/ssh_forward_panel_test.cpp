#include "sshforwardpanel.h"
#include "dialogfixture.h"
#include "profiletypes.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>
#include <QToolButton>

static QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QFile::ReadOnly)) return {};
    return file.readAll();
}

template <class Predicate> static bool waitUntil(Predicate done)
{
    QElapsedTimer clock;
    clock.start();
    while (!done() && clock.elapsed() < 3000) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    return done();
}

int main(int argc, char **argv)
{
    QTemporaryDir home;
    if (!home.isValid()) return 1;
    DialogFixture::isolate(home);
    QApplication app(argc, argv);
    app.setOrganizationName("FlpyLink Test");
    app.setApplicationName("Port forwarding");
    DialogFixture::setStyle(app, 10, qEnvironmentVariableIntValue("FLPYLINK_TEST_FORWARD_DARK"));
    const auto shots = qEnvironmentVariable("FLPYLINK_TEST_FORWARD_SHOT_PREFIX");
    auto save = [&](QWidget *widget, const QString &suffix) {
        app.processEvents();
        if (!shots.isEmpty()) widget->grab().save(shots + suffix + ".png");
    };

    const auto log = home.filePath("log");
    const auto socket = home.filePath("socket");
    if (!QFile(socket).open(QFile::WriteOnly)) return 2;
    QFile ssh(home.filePath("ssh"));
    if (!ssh.open(QFile::WriteOnly)) return 3;
    ssh.write(R"(#!/bin/sh
echo "$*" >>"$FORWARD_LOG"
[ "$REMMINA_ASKPASS_NO_PROMPT" = 1 ] || exit 11
[ "$SSH_ASKPASS_REQUIRE" = never ] || exit 12
case "$*" in
    *:8888:*) echo "Address already in use PRIVATE_TEST_ERROR" >&2; exit 255;;
    *"cancel"*) [ -z "$REJECT_CANCEL" ] || exit 255;;
esac
exit 0
)");
    ssh.close();
    if (!ssh.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return 4;
    qputenv("REMMINA_QT_SSH", ssh.fileName().toUtf8());
    qputenv("FORWARD_LOG", log.toUtf8());
    RemminaProfile profile;
    profile.filePath = home.filePath("profile.remmina");
    profile.server = "fixture.invalid";
    profile.username = "PRIVATE_USER";
    profile.sshPrivateKey = "PRIVATE_KEY";
    profile.protocol = "SSH";
    SshForwardPanel panel(profile);
    panel.resize(740, 240);
    panel.setControlPath(socket);
    panel.show();
    int count = 0;
    bool collapsed = false;
    QObject::connect(&panel, &SshForwardPanel::runningCountChanged, [&](int n) { count = n; });
    QObject::connect(&panel, &SshForwardPanel::collapseRequested, [&] { collapsed = true; });
    auto *table = panel.findChild<QTableWidget *>("forwardRules");
    auto *toggle = panel.findChild<QToolButton *>("forwardToggle");
    auto *add = panel.findChild<QToolButton *>("forwardAdd");
    auto *edit = panel.findChild<QToolButton *>("forwardEdit");
    auto *remove = panel.findChild<QToolButton *>("forwardDelete");
    if (!table || !toggle || !add || !edit || !remove || table->rowCount()) return 5;
    auto create = [&](int type, int port, const QString &host, bool automatic) {
        add->click();
        auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
        if (!dialog) return false;
        dialog->findChild<QComboBox *>("forwardKind")->setCurrentIndex(type);
        dialog->findChild<QSpinBox *>("forwardPort")->setValue(port);
        dialog->findChild<QLineEdit *>("forwardTarget")->setText(host);
        dialog->findChild<QSpinBox *>("forwardDestination")->setValue(5432);
        dialog->findChild<QCheckBox *>("forwardAuto")->setChecked(automatic);
        if (type == 0 && automatic) save(dialog, "-dialog");
        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        if (dialog->isVisible()) {
            dialog->reject();
            return false;
        }
        return true;
    };
    if (create(0, 1234, "user:secret@host", false) || create(0, 1234, "host /tmp/socket", false) ||
        create(0, 1234, "bad:host:23", false))
        return 6;
    if (!create(0, 15432, "db.internal", true) || create(2, 15432, "", false) ||
        !create(1, 15432, "::1", false) || !create(2, 1080, "", false) ||
        !create(0, 8888, "localhost", false) || table->rowCount() != 4 || toggle->isEnabled())
        return 7;
    panel.setConnected(true, false);
    app.processEvents();
    if (QFileInfo::exists(log) || count) return 8;
    panel.stopAll();
    panel.setConnected(true, true);
    panel.setConnected(true, true);
    if (!waitUntil([&] { return count == 1; })) return 9;
    if (readFile(log).count("-O forward") != 1) return 25;
    if (!readFile(log).contains(
            "-F /dev/null -S " + socket.toUtf8() +
            " -O forward -o ExitOnForwardFailure=yes -L 127.0.0.1:15432:db.internal:5432 flpylink-session"))
        return 10;
    for (int i = 1; i <= 2; ++i) {
        table->selectRow(i);
        toggle->click();
        toggle->click();
        if (!waitUntil([&] { return count == i + 1; }) || edit->isEnabled() || remove->isEnabled()) return 11;
    }
    if (!readFile(log).contains("-R 127.0.0.1:15432:[::1]:5432") ||
        !readFile(log).contains("-D 127.0.0.1:1080"))
        return 12;
    panel.findChild<QToolButton *>("forwardCollapse")->click();
    panel.hide();
    if (!collapsed || count != 3) return 13;
    panel.show();
    if (readFile(log).count("-O forward") != 3) return 26;
    // A failed cancellation keeps the listener active and retryable.
    qputenv("REJECT_CANCEL", "1");
    toggle->click();
    if (!waitUntil([&] { return toggle->isEnabled(); }) || count != 3 || edit->isEnabled()) return 27;
    qunsetenv("REJECT_CANCEL");
    toggle->click();
    if (!waitUntil([&] { return count == 2; }) || !readFile(log).contains("-O cancel")) return 14;
    table->selectRow(3);
    toggle->click();
    if (!waitUntil([&] { return toggle->isEnabled(); }) || count != 2) return 15;
    auto *hint = panel.findChild<QLabel *>("forwardHint");
    if (!hint->text().contains("占用") || hint->text().contains("PRIVATE")) return 16;
    save(&panel, "-panel");
    edit->click();
    auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
    if (!dialog) return 17;
    dialog->findChild<QSpinBox *>("forwardPort")->setValue(8899);
    dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
    if (!table->item(3, 1)->text().endsWith(":8899")) return 18;
    remove->click();
    auto *box = qobject_cast<QMessageBox *>(app.activeModalWidget());
    if (!box) return 19;
    box->button(QMessageBox::Yes)->click();
    if (table->rowCount() != 3) return 20;
    panel.stopAll();
    if (count || toggle->isEnabled()) return 21;
    const auto prior = readFile(log);
    if (!QFile::remove(socket)) return 28;
    panel.setConnected(true, true);
    table->selectRow(0);
    toggle->click();
    if (count || readFile(log) != prior || !hint->text().contains("尚未就绪")) return 29;
    panel.stopAll();
    SshForwardPanel reopened(profile);
    if (reopened.findChild<QTableWidget *>("forwardRules")->rowCount() != 3) return 22;
    profile.server = "other.invalid";
    SshForwardPanel unrelated(profile);
    if (unrelated.findChild<QTableWidget *>("forwardRules")->rowCount() != 0) return 23;
    QSettings settings;
    for (const auto &key : settings.allKeys()) {
        const auto value = settings.value(key).toByteArray();
        if (value.contains("PRIVATE") || value.contains("secret") || value.contains("fixture.invalid"))
            return 24;
    }
}
