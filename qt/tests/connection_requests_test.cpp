#include "connectionrequests.h"
#include "connectionapprovaldialog.h"
#include "dialogfixture.h"
#include "profileconnection.h"

#include <QDir>
#include <QFile>
#include <QPushButton>
#include <QSettings>

int main(int argc, char **argv)
{
    QTemporaryDir home;
    if (!home.isValid()) return 1;
    DialogFixture::isolate(home);
    QApplication app(argc, argv);
    app.setOrganizationName("FlpyLink Test");
    app.setApplicationName("Requests");
    const auto folder = home.filePath(".local/share/remmina");
    if (!QDir().mkpath(folder)) return 2;
    QFile file(folder + "/fixture.remmina");
    if (!file.open(QFile::WriteOnly)) return 3;
    file.write("[remmina]\nprotocol=SFTP\nserver=example.invalid\nname=Test\ngroup=Sites\nlabels=Customer\n");
    file.close();
    RemminaProfile profile;
    if (!findRemminaProfile(file.fileName(), &profile)) return 4;

    QWidget owner;
    ConnectionRequests requests(&owner);
    int opens = 0;
    auto ask = [&](const RemminaProfile &entry) {
        return requests.request(entry, "credential_unavailable", [&](const RemminaProfile &approved) {
            ++opens;
            return QJsonObject{{"ok", approved == profile}, {"tab_id", "new-tab"}};
        });
    };
    auto decide = [&](const char *name) {
        for (auto *dialog : owner.findChildren<ConnectionApprovalDialog *>()) {
            if (!dialog->isVisible()) continue;
            if (auto *button = dialog->findChild<QPushButton *>(name)) {
                button->click();
                return true;
            }
        }
        return false;
    };
    auto pending = ask(profile);
    const auto firstId = pending.value("request_id").toString();
    if (firstId.isEmpty() || pending.value("state") != "awaiting_confirmation" ||
        requests.status(firstId) != pending || ask(profile) != pending || opens) return 5;
    auto other = profile;
    other.filePath += "-other";
    if (requests.pendingFor(profile.filePath) != pending || !requests.pendingFor(other.filePath).isEmpty() ||
        ask(other).value("reason_code") != "confirmation_busy") return 6;
    if (!decide("rejectConnection") || !requests.pendingFor(profile.filePath).isEmpty() ||
        requests.status(firstId).value("reason_code") != "connection_declined" || opens)
        return 7;
    const auto changed = ask(profile).value("request_id").toString();
    QSettings().setValue("ai/globalAccess", true);
    if (!decide("approveConnection") || requests.status(changed).value("reason_code") != "profile_changed" || opens)
        return 8;
    const auto approved = ask(profile).value("request_id").toString();
    if (!decide("approveConnection") || !requests.status(approved).value("ok").toBool() ||
        requests.status(approved).value("tab_id") != "new-tab" || opens != 1) return 9;
    const auto replaced = ask(profile).value("request_id").toString();
    if (!file.open(QFile::WriteOnly)) return 10;
    file.write("[remmina]\nprotocol=SFTP\nserver=changed.invalid\nname=Test\n");
    file.close();
    if (!decide("approveConnection") || requests.status(replaced).value("reason_code") != "profile_changed" ||
        requests.status("unknown").value("reason_code") != "request_not_found" || opens != 1) return 11;
}
