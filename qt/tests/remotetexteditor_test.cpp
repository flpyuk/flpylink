#include "remotetexteditor.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>

static void answer(QMessageBox::ButtonRole role)
{
    QTimer::singleShot(0, [role] {
        auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!box || box->buttonRole(box->defaultButton()) != QMessageBox::RejectRole) qFatal("unsafe default");
        for (auto *button : box->buttons())
            if (box->buttonRole(button) == role) return button->click();
        qFatal("missing role");
    });
}

int main(int argc, char **argv)
{
    QTemporaryDir root;
    if (!root.isValid()) return 1;
    qputenv("HOME", root.path().toUtf8());
    qputenv("XDG_CACHE_HOME", root.path().toUtf8());
    QDir().mkpath(root.filePath(QStringLiteral("config")));
    qputenv("XDG_CONFIG_HOME", root.filePath(QStringLiteral("config")).toUtf8());
    const auto kde = qEnvironmentVariable("FLPYLINK_TEST_WORKSPACE_KDEGLOBALS");
    if (!kde.isEmpty() && !QFile::copy(kde, root.filePath(QStringLiteral("config/kdeglobals")))) return 2;
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    const int pt = qEnvironmentVariableIntValue("FLPYLINK_TEST_WORKSPACE_FONT_PT");
    if (pt > 0) {
        auto font = app.font();
        font.setPointSize(pt);
        app.setFont(font);
    }
    RemoteTextEditor editor;
    const auto name = QStringLiteral("workspace.json");
    const auto target = QStringLiteral("sftp://demo.invalid/www/workspace.json");
    QString error;
    for (const auto &invalid : {QByteArray("\xff"), QByteArray("a\0b",3), QByteArray("a\r\nb\n"),
             QByteArray(RemoteTextEditor::MaxBytes + 1, 'a'), QByteArray(16500, 'a'), QByteArray(50000, '\n')})
        if (editor.load(name, target, invalid, &error) || error.isEmpty()) return 3;
    const auto bytes = QStringLiteral("\ufeff{\r\n"
        "  \"workspace\": \"FlpyLink\",\r\n"
        "  \"title\": \"工作区\u00A0预览\",\r\n"
        "  \"status\": \"preview\",\r\n"
        "  \"files\": {\r\n"
        "    \"directory\": \"/www/\",\r\n"
        "    \"showHidden\": false,\r\n"
        "    \"sort\": \"name\",\r\n"
        "    \"columns\": [\"name\", \"size\", \"modified\"]\r\n"
        "  },\r\n"
        "  \"editor\": {\r\n"
        "    \"lineNumbers\": true,\r\n"
        "    \"tabWidth\": 4,\r\n"
        "    \"encoding\": \"UTF-8\"\r\n"
        "  }\r\n"
        "}\r\n").toUtf8();
    if (!editor.load(name, target, bytes, &error) || editor.pending()) return 4;
    int uploads = 0;
    QObject::connect(&editor, &RemoteTextEditor::uploadRequested, [&] { ++uploads; });
    auto *text = editor.findChild<QPlainTextEdit *>(QStringLiteral("remoteText"));
    auto *search = editor.findChild<QLineEdit *>(QStringLiteral("remoteTextSearch"));
    auto *save = editor.findChild<QAction *>(QStringLiteral("saveRemoteDraft"));
    auto *send = editor.findChild<QAction *>(QStringLiteral("uploadRemoteDraft"));
    if (!text || !search || !save || !send || save->isEnabled() || send->isEnabled()) return 5;
    const int width = qEnvironmentVariableIntValue("FLPYLINK_TEST_WORKSPACE_WIDTH");
    if (width > 0) editor.resize(width, 550);
    editor.show();
    editor.activateWindow();
    app.processEvents();
    QKeyEvent find(QEvent::KeyPress, Qt::Key_F, Qt::ControlModifier);
    app.sendEvent(text, &find);
    if (!search->isVisible()) return 6;
    search->setText(QStringLiteral("directory"));
    search->returnPressed();
    if (text->textCursor().selectedText() != search->text()) return 7;
    app.processEvents();
    const auto shot = qEnvironmentVariable("FLPYLINK_TEST_TEXT_EDITOR_SHOT");
    if (!shot.isEmpty() && !editor.grab().save(shot)) return 8;
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    app.sendEvent(search, &escape);
    if (search->isVisible() || !editor.isVisible()) return 9;
    text->moveCursor(QTextCursor::End);
    text->insertPlainText(QStringLiteral("\n"));
    if (!editor.pending() || !save->isEnabled()) return 10;
    save->trigger();
    QFile draft(editor.draftPath());
    if (!draft.open(QIODevice::ReadOnly) || draft.readAll() != bytes + "\r\n"
        || !editor.pending() || uploads || !send->isEnabled() || save->isEnabled()) return 11;
    draft.close();
    answer(QMessageBox::RejectRole);
    if (editor.close() || !editor.isVisible()) return 12;
    answer(QMessageBox::RejectRole);
    send->trigger();
    if (uploads || editor.busy() || !editor.pending()) return 13;
    answer(QMessageBox::AcceptRole);
    send->trigger();
    if (uploads != 1 || !editor.busy() || !text->isReadOnly() || editor.close()) return 14;
    editor.finishUpload(false);
    if (!editor.pending() || text->isReadOnly()) return 15;
    answer(QMessageBox::AcceptRole);
    send->trigger();
    editor.finishUpload(true);
    if (editor.pending() || send->isEnabled() || uploads != 2) return 16;
    text->insertPlainText(QStringLiteral("modified"));
    answer(QMessageBox::DestructiveRole);
    if (!editor.close() || editor.isVisible()) return 17;
    return 0;
}
