#include "profileeditor.h"
#include "dialogfixture.h"
#include <QClipboard>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QEventLoop>
#include <QTimer>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTabWidget>

int main(int argc, char **argv)
{
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 15;
    DialogFixture::isolate(scratch);
    QApplication app(argc, argv);
    const QString prefix = qEnvironmentVariable("FLPYLINK_TEST_PROFILE_SHOT_PREFIX");
    const int pt = qEnvironmentVariableIntValue("FLPYLINK_TEST_PROFILE_FONT_PT");
    DialogFixture::setStyle(app, pt, qEnvironmentVariableIntValue("FLPYLINK_TEST_PROFILE_DARK"));
    ProfileEditor editor(QString(), {QStringLiteral("开发")});
    const int width = qEnvironmentVariableIntValue("FLPYLINK_TEST_PROFILE_WIDTH");
    const int height = qEnvironmentVariableIntValue("FLPYLINK_TEST_PROFILE_HEIGHT");
    if (width > 0) editor.resize(width, height > 0 ? height : 600);
    editor.show();
    editor.activateWindow();
    app.processEvents();
    const auto capture = [&](const QString &name) {
        app.processEvents();
        if (prefix.isEmpty()) return true;
        QEventLoop frame;
        QTimer::singleShot(240, &frame, &QEventLoop::quit);
        frame.exec(); // Let the desktop style finish animating the checked state.
        return editor.grab().save(prefix + name + QStringLiteral(".png"));
    };

    auto *tabs = editor.findChild<QTabWidget *>();
    if (!tabs || tabs->count() != 3)
        return 1;
    auto *password = editor.findChild<QLineEdit *>(QStringLiteral("passwordField"));
    auto *labels = editor.findChild<QLineEdit *>(QStringLiteral("labelsField"));
    if (!password || password->echoMode() != QLineEdit::Password)
        return 7;
    if (!labels || !labels->placeholderText().contains(QStringLiteral("生产")))
        return 8;
    auto *keyPassphrase = editor.findChild<QLineEdit *>(QStringLiteral("keyPassphraseField"));
    auto *rememberKey = editor.findChild<QCheckBox *>(QStringLiteral("rememberKeyPassphrase"));
    if (!keyPassphrase || keyPassphrase->echoMode() != QLineEdit::Password || !rememberKey)
        return 9;
    if (keyPassphrase->isEnabled() || rememberKey->isEnabled())
        return 10;
    if (tabs->tabText(0) != QStringLiteral("基本") ||
        tabs->tabText(1) != QStringLiteral("SSH") ||
        tabs->tabText(2) != QStringLiteral("RDP"))
        return 2;
    if (!tabs->isTabVisible(1) || tabs->isTabVisible(2))
        return 3;

    QComboBox *protocol = nullptr;
    for (auto *combo : editor.findChildren<QComboBox *>()) {
        if (combo->findText(QStringLiteral("SSH")) >= 0 &&
            combo->findText(QStringLiteral("RDP")) >= 0) {
            protocol = combo;
            break;
        }
    }
    if (!protocol)
        return 4;

    QComboBox *authentication = nullptr;
    for (auto *combo : editor.findChildren<QComboBox *>()) {
        if (combo->findText(QStringLiteral("SSH 私钥文件")) >= 0) {
            authentication = combo;
            break;
        }
    }
    if (!authentication) return 11;
    auto *server = editor.findChild<QLineEdit *>(QStringLiteral("connectionServer"));
    auto *name = editor.findChild<QLineEdit *>(QStringLiteral("connectionName"));
    auto *user = editor.findChild<QLineEdit *>(QStringLiteral("connectionUsername"));
    auto *privateKey = editor.findChild<QLineEdit *>(QStringLiteral("connectionPrivateKey"));
    auto *hint = editor.findChild<QLabel *>(QStringLiteral("connectionProtocolHint"));
    auto *error = editor.findChild<QLabel *>(QStringLiteral("connectionFieldError"));
    auto *buttons = editor.findChild<QDialogButtonBox *>();
    if (!server || !name || !user || !privateKey || !error || !hint || !buttons ||
        privateKey->isVisible() || rememberKey->isVisible() || !password->isVisible()) return 16;
    auto *paste = editor.findChild<QPushButton *>(QStringLiteral("pasteProfileAddress"));
    if (!paste || !paste->isVisible() || !paste->isEnabled()
        || app.platformName() != QStringLiteral("offscreen")) return 36;
    for (const auto &invalid : {QStringLiteral("ssh://demo:fixture-secret@host.invalid"),
                                QStringLiteral("demo@host.invalid:65536"),
                                QStringLiteral("demo@host.invalid:0"),
                                QStringLiteral("ssh demo@host.invalid"),
                                QStringLiteral("ssh://demo@host.invalid/path"),
                                QStringLiteral("demo@host.invalid\npwd"),
                                QStringLiteral("demo@host.invalid?x=y"),
                                QStringLiteral("demo%40test@host.invalid"),
                                QStringLiteral("ftp://demo@host.invalid"), QString()}) {
        app.clipboard()->setText(invalid);
        paste->click();
        if (editor.result() == QDialog::Accepted || !error->isVisible()
            || error->text().contains(QStringLiteral("fixture-secret")) || !server->text().isEmpty()
            || !name->text().isEmpty() || !user->text().isEmpty() || !password->text().isEmpty()
            || protocol->currentData().toString() != QStringLiteral("SSH")) return 37;
    }
    app.clipboard()->setText(QStringLiteral("sftp://demo@[2001:db8::1]:2222"));
    password->setText(QStringLiteral("test-only"));
    if (paste->isEnabled()) return 38;
    password->clear();
    paste->click();
    if (error->isVisible() || paste->isEnabled() || editor.result() == QDialog::Accepted
        || server->text() != QStringLiteral("[2001:db8::1]:2222")
        || user->text() != QStringLiteral("demo") || name->text() != QStringLiteral("2001:db8::1")
        || protocol->currentData().toString() != QStringLiteral("SFTP")) return 39;
    server->clear();
    user->clear();
    name->setText(QStringLiteral("保留名称"));
    app.clipboard()->setText(QStringLiteral("tester@host.invalid:65535"));
    paste->click();
    if (server->text() != QStringLiteral("host.invalid:65535") || user->text() != QStringLiteral("tester")
        || name->text() != QStringLiteral("保留名称")
        || protocol->currentData().toString() != QStringLiteral("SFTP")) return 40;
    protocol->setCurrentIndex(protocol->findData(QStringLiteral("SSH")));
    server->clear();
    user->clear();
    name->clear();
    app.clipboard()->clear();
    tabs->setCurrentIndex(1);
    buttons->button(QDialogButtonBox::Save)->click();
    app.processEvents();
    if (tabs->currentIndex() != 0 || !error->isVisible() || !server->hasFocus()) return 17;
    server->setText(QStringLiteral("dev.example.invalid:99999"));
    name->setText(QStringLiteral("DevBox"));
    buttons->button(QDialogButtonBox::Save)->click();
    if (editor.result() == QDialog::Accepted || !error->isVisible() || !server->hasFocus()) return 18;
    if (!error->text().contains(QStringLiteral("65535")) || !capture(QStringLiteral("-error"))) return 19;
    auto *basic = qobject_cast<QScrollArea *>(tabs->widget(0));
    if (!basic || basic->viewport()->height() < server->height()) return 34;
    for (const auto &invalid : {QStringLiteral("dev.example.invalid:"), QStringLiteral("host:0"),
                                QStringLiteral("user@host"), QStringLiteral("host/path"),
                                QStringLiteral("ssh://host:22")}) {
        server->setText(invalid);
        buttons->button(QDialogButtonBox::Save)->click();
        if (editor.result() == QDialog::Accepted || !error->isVisible()) return 29;
    }
    server->setText(QStringLiteral("dev.example.invalid:2222"));
    user->setText(QStringLiteral("developer"));
    labels->setText(QStringLiteral("Linux, 开发环境"));
    password->setText(QStringLiteral("discard-this-test-input"));
    authentication->setCurrentIndex(authentication->findData(1));
    QApplication::processEvents();
    if (!rememberKey->isEnabled() || keyPassphrase->isEnabled() || !privateKey->isVisible()
        || !password->isHidden() || !password->text().isEmpty()) return 12;
    rememberKey->setChecked(true);
    QApplication::processEvents();
    if (!keyPassphrase->isEnabled() || !keyPassphrase->isVisible()) return 13;
    if (!capture(QStringLiteral("-ssh-key"))) return 20;
    if (basic->horizontalScrollBar()->isVisible()) return 35;
    keyPassphrase->setText(QStringLiteral("discard-this-test-input"));
    rememberKey->setChecked(false);
    rememberKey->setChecked(true);
    if (!keyPassphrase->text().isEmpty()) return 28;
    keyPassphrase->setText(QStringLiteral("discard-this-test-input"));
    protocol->setCurrentIndex(protocol->findData(QStringLiteral("SFTP")));
    app.processEvents();
    if (!keyPassphrase->text().isEmpty() || !hint->text().contains(QStringLiteral("仅浏览"))
        || !tabs->isTabVisible(1) || password->isVisible()) return 21;
    rememberKey->setChecked(false);
    QApplication::processEvents();
    if (keyPassphrase->isEnabled()) return 14;
    authentication->setCurrentIndex(authentication->findData(0));
    server->setText(QStringLiteral("assets.example.invalid"));
    name->setText(QStringLiteral("静态站点发布"));
    labels->setText(QStringLiteral("预发布, 网页"));
    if (!capture(QStringLiteral("-sftp"))) return 22;
    if (!password->isVisible() || privateKey->isVisible()) return 23;

    protocol->setCurrentText(QStringLiteral("RDP"));
    QApplication::processEvents();
    if (tabs->isTabVisible(1) || !tabs->isTabVisible(2))
        return 5;

    protocol->setCurrentText(QStringLiteral("VNC"));
    QApplication::processEvents();
    if (tabs->isTabVisible(1) || tabs->isTabVisible(2))
        return 6;

    // A name/endpoint edit in password mode must preserve inactive key
    // options and opaque fields. Only markers are used, never a real helper.
    editor.hide();
    QFile fixture(scratch.filePath(QStringLiteral("existing.remmina")));
    if (!fixture.open(QIODevice::WriteOnly)) return 24;
    fixture.write("[remmina]\nname=Keep\nprotocol=SSH\nserver=host.invalid\nssh_auth=0\n"
                  "ssh_privatekey=/fixture/key\nremmina_qt_remember_passphrase=1\n"
                  "ssh_passphrase=.\npassword=.\nunknown_setting=keep-me\n");
    fixture.close();
    ProfileEditor existing(fixture.fileName(), {});
    auto *endpoint = existing.findChild<QLineEdit *>(QStringLiteral("connectionServer"));
    if (!endpoint || existing.findChild<QPushButton *>(QStringLiteral("pasteProfileAddress"))) return 25;
    auto *mode = existing.findChild<QComboBox *>("connectionProxyMode");
    auto *proxy = existing.findChild<QLineEdit *>("connectionProxyAddress");
    if (!mode || !proxy || mode->currentIndex() != 0 || !proxy->isHidden()) return 50;
    mode->setCurrentIndex(mode->findData(QStringLiteral("socks5")));
    proxy->setText(QStringLiteral("user@host:123"));
    QMetaObject::invokeMethod(&existing, "saveProfile");
    if (existing.result() == QDialog::Accepted || proxy->isHidden()) return 51;
    proxy->setText(QStringLiteral("127.0.0.1:7897"));
    endpoint->setText(QStringLiteral("[::1]:2200"));
    QMetaObject::invokeMethod(&existing, "saveProfile");
    if (existing.result() != QDialog::Accepted || !fixture.open(QIODevice::ReadOnly)) return 26;
    const auto saved = fixture.readAll();
    if (!saved.contains("flpylink_proxy=socks5://127.0.0.1:7897")) return 52;
    ProfileEditor reopened(fixture.fileName(), {});
    if (reopened.findChild<QComboBox *>("connectionProxyMode")->currentData() != "socks5" ||
        reopened.findChild<QLineEdit *>("connectionProxyAddress")->text() != "127.0.0.1:7897") return 53;
    if (!saved.contains("server=[::1]:2200") || !saved.contains("unknown_setting=keep-me")
        || !saved.contains("ssh_privatekey=/fixture/key") || !saved.contains("ssh_passphrase=.")
        || !saved.contains("remmina_qt_remember_passphrase=1") || !saved.contains("password=."))
        return 27;
    fixture.close();
    if (!fixture.open(QIODevice::WriteOnly | QIODevice::Truncate)) return 30;
    fixture.write("[remmina]\nname=Quick\nprotocol=SSH\nserver=host.invalid\nssh_auth=0\n");
    fixture.close();
    ProfileEditor changed(fixture.fileName(), {});
    auto *method = changed.findChild<QComboBox *>(QStringLiteral("connectionAuthentication"));
    auto *address = changed.findChild<QLineEdit *>(QStringLiteral("connectionServer"));
    if (!address || !method) return 31;
    method->setCurrentIndex(method->findData(1));
    address->setText(QStringLiteral("2001:db8::1"));
    // The checkbox was never checked: switching modes cannot request a
    // helper deletion. No helper, private key or network is needed here.
    QMetaObject::invokeMethod(&changed, "saveProfile");
    if (changed.result() != QDialog::Accepted || !fixture.open(QIODevice::ReadOnly)) return 32;
    if (!fixture.readAll().contains("server=2001:db8::1")) return 33;
    return 0;
}