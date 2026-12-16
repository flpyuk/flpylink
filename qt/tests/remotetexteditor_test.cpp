#include "remotetexteditor.h"

#include <QAction>
#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLabel>
#include <QSplitter>
#include <QTextBlock>
#include <QInputDialog>
#include <QToolButton>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QWindow>

// Wayland sends the keyboard enter event asynchronously. A single
// processEvents() after show() is not an activation barrier. Wait for the
// compositor to grant focus; do not make a synthetic click or skip the test.
static void activateForKeys(QWidget &target)
{
    if (!QGuiApplication::platformName().startsWith(QStringLiteral("wayland"))) {
        target.activateWindow();
        return;
    }
    const auto focused = [&] {
        return target.windowHandle() && QGuiApplication::focusWindow() == target.windowHandle();
    };
    if (focused()) return;
    QEventLoop loop;
    QObject::connect(qApp, &QGuiApplication::focusWindowChanged, &loop,
                     [&](QWindow *) { if (focused()) loop.quit(); });
    QTimer::singleShot(1500, &loop, &QEventLoop::quit);
    loop.exec();
    if (!focused()) qFatal("Wayland compositor did not grant keyboard focus");
}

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
    if (qEnvironmentVariableIntValue("FLPYLINK_TEST_WORKSPACE_DARK")) {
        QPalette dark(QColor(48, 51, 56));
        dark.setColor(QPalette::Base, QColor(35, 38, 42));
        dark.setColor(QPalette::AlternateBase, QColor(56, 61, 68));
        dark.setColor(QPalette::Highlight, QColor(82, 166, 218));
        dark.setColor(QPalette::HighlightedText, Qt::black);
        app.setPalette(dark);
    }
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
    if (width > 0) editor.resize(width, 620);
    editor.show();
    activateForKeys(editor);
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
    auto *replace = editor.findChild<QAction *>(QStringLiteral("remoteShowReplace"));
    auto *replacement = editor.findChild<QLineEdit *>(QStringLiteral("remoteReplacement"));
    auto *one = editor.findChild<QPushButton *>(QStringLiteral("remoteReplaceOne"));
    auto *all = editor.findChild<QPushButton *>(QStringLiteral("remoteReplaceAll"));
    auto *caseButton = editor.findChild<QToolButton *>(QStringLiteral("remoteCaseSensitive"));
    auto *compare = editor.findChild<QAction *>(QStringLiteral("compareRemoteDraft"));
    if (!replace || !replacement || !one || !all || !caseButton || !compare || compare->isEnabled()) return 18;
    const auto original = text->document()->toRawText();
    replace->trigger();
    if (!replacement->isVisible()) return 19;
    replacement->setText(QStringLiteral("root"));
    one->click();
    if (!text->document()->toRawText().contains(QStringLiteral("\"root\"")) ||
        !editor.pending() || !compare->isEnabled() || uploads) return 20;
    text->undo();
    if (editor.pending() || text->document()->toRawText() != original) return 21;
    search->setText(QStringLiteral("NAME"));
    caseButton->setChecked(true);
    replacement->setText(QStringLiteral("Name + name"));
    all->click();
    if (editor.pending() || text->document()->toRawText() != original) return 22;
    caseButton->setChecked(false);
    all->click();
    if (text->document()->toRawText().count(QStringLiteral("Name + name")) != 2 || uploads) return 23;
    text->undo();
    if (editor.pending() || text->document()->toRawText() != original) return 24;
    search->setText(QStringLiteral("preview"));
    replacement->setText(QStringLiteral("待发布"));
    all->click();
    if (!text->document()->toRawText().contains(QStringLiteral("待发布"))) return 25;
    const auto replaceShot = qEnvironmentVariable("FLPYLINK_TEST_TEXT_REPLACE_SHOT");
    app.processEvents();
    if (!replaceShot.isEmpty() && !editor.grab().save(replaceShot)) return 26;
    bool compared = false;
    QTimer::singleShot(40, &editor, [&] {
        auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
        if (!dialog || dialog->objectName() != "remoteDraftComparison") qFatal("missing comparison");
        const auto panes = dialog->findChildren<QPlainTextEdit *>();
        bool before = false, after = false;
        for (auto *pane : panes) {
            if (!pane->isReadOnly() || pane->extraSelections().size() != 1) qFatal("editable comparison");
            before |= pane->document()->toRawText() == original;
            after |= pane->document()->toRawText() == text->document()->toRawText();
        }
        const auto screenshot = qEnvironmentVariable("FLPYLINK_TEST_TEXT_COMPARE_SHOT");
        compared = panes.size() == 2 && before && after &&
            (screenshot.isEmpty() || dialog->grab().save(screenshot));
        dialog->reject();
    });
    compare->trigger();
    if (!compared || uploads || !editor.pending()) return 27;
    text->undo();
    // Three separated changes must not tint all the unchanged lines between
    // them. Merely reviewing the current buffer must not save it or upload.
    auto amended = original;
    amended.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    amended.replace(QStringLiteral("\"preview\""), QStringLiteral("\"待发布\""));
    amended.remove(QStringLiteral("    \"showHidden\": false,\n"));
    amended.replace(QStringLiteral("    \"tabWidth\": 4,"),
                    QStringLiteral("    \"wordWrap\": true,\n    \"tabWidth\": 4,"));
    const auto setBuffer = [&](const QString &copy) {
        QTextCursor edit(text->document());
        edit.select(QTextCursor::Document);
        edit.insertText(copy);
    };
    setBuffer(amended);
    const auto amendedRaw = text->document()->toRawText();
    QTimer::singleShot(45, &editor, [&] {
        auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
        if (!dialog || dialog->objectName() != "remoteDraftComparison") qFatal("missing change review");
        auto *status = dialog->findChild<QLabel *>("comparisonPosition");
        auto *split = dialog->findChild<QSplitter *>("comparisonPanes");
        auto *left = dialog->findChild<QPlainTextEdit *>("comparisonSnapshot");
        auto *right = dialog->findChild<QPlainTextEdit *>("comparisonDraft");
        auto *go = dialog->findChild<QPushButton *>("locateDraftChange");
        auto *next = dialog->findChild<QAction *>("nextDraftChange");
        auto *previous = dialog->findChild<QAction *>("previousDraftChange");
        if (!status || !split || !go || !left || !right || !next || !previous ||
            left->document()->toRawText() != original || right->document()->toRawText() != amendedRaw ||
            !left->isReadOnly() || !right->isReadOnly() || left->acceptDrops() || right->acceptDrops() ||
            !left->findChild<QWidget *>("remoteLineNumbers") || !right->findChild<QWidget *>("remoteLineNumbers") ||
            !status->text().contains("1 / 3") || left->extraSelections().size() != 2 ||
            right->extraSelections().size() != 2) qFatal("invalid change ranges or controls");
        const auto ranges = [](QPlainTextEdit *view, int last) {
            const auto marks = view->extraSelections();
            return marks[0].cursor.blockNumber() == 3 && marks[1].cursor.blockNumber() == last &&
                   marks[0].cursor.selectionEnd() < marks[1].cursor.selectionStart();
        };
        if (!ranges(left, 6) || !ranges(right, 11)) qFatal("unchanged lines included");
        const auto press = [&](Qt::KeyboardModifiers modifiers) {
            QKeyEvent down(QEvent::KeyPress, Qt::Key_F7, modifiers);
            QKeyEvent up(QEvent::KeyRelease, Qt::Key_F7, modifiers);
            app.sendEvent(right, &down);
            app.sendEvent(right, &up);
            app.processEvents();
        };
        activateForKeys(*dialog);
        right->setFocus();
        app.processEvents();
        const auto shot = qEnvironmentVariable("FLPYLINK_TEST_TEXT_HUNKS_SHOT");
        if (!shot.isEmpty() && !dialog->grab().save(shot)) qFatal("hunk screenshot");
        press(Qt::NoModifier);
        if (!status->text().contains("2 / 3") || !status->text().contains("删除") ||
            left->textCursor().blockNumber() != 6 || right->textCursor().blockNumber() != 6)
            qFatal("F7 did not select the deletion");
        press(Qt::ShiftModifier);
        if (!status->text().contains("1 / 3")) qFatal("Shift+F7 did not move backwards");
        previous->trigger();
        if (!status->text().contains("3 / 3") || !status->text().contains("新增") ||
            right->textCursor().blockNumber() != 11) qFatal("previous did not wrap to the insertion");
        next->trigger();
        if (!status->text().contains("1 / 3")) qFatal("next did not wrap");
        previous->trigger();
        dialog->resize(490, 650);
        app.processEvents();
        if (split->orientation() != Qt::Vertical) qFatal("narrow review did not stack");
        const auto narrow = qEnvironmentVariable("FLPYLINK_TEST_TEXT_HUNKS_NARROW");
        if (!narrow.isEmpty() && !dialog->grab().save(narrow)) qFatal("narrow screenshot");
        dialog->resize(1100, 620);
        app.processEvents();
        if (split->orientation() != Qt::Horizontal || !status->text().contains("3 / 3"))
            qFatal("wide review did not retain the selected change");
        go->click();
    });
    compare->trigger();
    QFile unchanged(editor.draftPath());
    if (text->textCursor().blockNumber() != 11 || !editor.pending() || uploads ||
        text->document()->toRawText() != amendedRaw || !unchanged.open(QIODevice::ReadOnly) ||
        unchanged.readAll() != bytes) return 32;
    unchanged.close();
    text->undo();
    if (text->document()->toRawText() != original || editor.pending()) return 33;
    text->moveCursor(QTextCursor::End);
    auto last = text->textCursor();
    last.deletePreviousChar();  // Remove only the final newline.
    QTimer::singleShot(30, &editor, [&] {
        auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
        if (!dialog) qFatal("missing EOF review");
        auto *range = dialog->findChild<QLabel *>("comparisonDraftRange");
        auto *go = dialog->findChild<QPushButton *>("locateDraftChange");
        if (!range || range->text() != "文件末尾" || !go) qFatal("invalid EOF insertion point");
        go->click();
    });
    compare->trigger();
    if (!text->textCursor().atEnd() || uploads) return 34;
    text->undo();
    setBuffer(QStringLiteral("replacement\n").repeated(500));
    QTimer::singleShot(35, &editor, [&] {
        auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
        if (!dialog) qFatal("missing grouped review");
        auto *note = dialog->findChild<QLabel *>("comparisonNote");
        if (!note || !note->text().contains("合并")) qFatal("large comparison needs an explicit note");
        dialog->reject();
    });
    compare->trigger();
    text->undo();
    if (editor.pending() || uploads || text->document()->toRawText() != original) return 35;
    search->setText(QStringLiteral(" "));
    replacement->setText(QString(20000, QLatin1Char('a')));
    all->click();
    if (editor.pending() || text->document()->toRawText() != original) return 28;
    search->setText(QStringLiteral("name"));
    replacement->clear();
    all->click();
    if (text->document()->toRawText().contains(QStringLiteral("name"))) return 29;
    text->undo();
    if (editor.pending() || text->document()->toRawText() != original || uploads) return 30;
    activateForKeys(editor);
    text->setFocus();
    app.processEvents();
    QKeyEvent jump(QEvent::KeyPress, Qt::Key_G, Qt::ControlModifier);
    QTimer::singleShot(20, &editor, [&] {
        auto *dialog = qobject_cast<QInputDialog *>(app.activeModalWidget());
        if (!dialog || dialog->intMaximum() != text->blockCount()) qFatal("missing line control");
        dialog->setIntValue(5);
        dialog->accept();
    });
    app.sendEvent(text, &jump);
    if (text->textCursor().blockNumber() != 4) return 31;
    activateForKeys(editor);
    replacement->setFocus();
    app.processEvents();
    QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    app.sendEvent(replacement, &escape);
    if (search->isVisible() || replacement->isVisible() || !editor.isVisible()) return 9;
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
    bool reviewed = false;
    QTimer::singleShot(0, &editor, [&] {
        auto *box = qobject_cast<QMessageBox *>(app.activeModalWidget());
        if (!box || box->buttonRole(box->defaultButton()) != QMessageBox::RejectRole)
            qFatal("review must not become the upload default");
        auto *review = box->findChild<QPushButton *>("reviewBeforeUpload");
        if (!review || box->buttonRole(review) != QMessageBox::ActionRole) qFatal("no review action");
        QTimer::singleShot(20, &editor, [&] {
            auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
            if (!dialog || dialog->objectName() != "remoteDraftComparison" || editor.busy() || uploads)
                qFatal("review started an upload");
            reviewed = true;
            dialog->reject();
        });
        review->click();
    });
    send->trigger();
    if (!reviewed || uploads || editor.busy() || !editor.pending() || !send->isEnabled() ||
        !draft.open(QIODevice::ReadOnly) || draft.readAll() != bytes + "\r\n") return 36;
    draft.close();
    answer(QMessageBox::AcceptRole);
    send->trigger();
    if (uploads != 1 || !editor.busy() || !text->isReadOnly() || editor.close() || all->isEnabled() ||
        compare->isEnabled()) return 14;
    const auto syncedHash = editor.remoteHash();
    QByteArray formatOnly = bytes.mid(3) + "\r\n";
    formatOnly.replace("\r\n", "\n");
    bool inspected = false;
    QTimer::singleShot(0, &editor, [&] {
        auto *box = qobject_cast<QMessageBox *>(app.activeModalWidget());
        auto *button = box ? box->findChild<QPushButton *>("reviewRemoteConflict") : nullptr;
        if (!button || box->defaultButton() != box->button(QMessageBox::No)) qFatal("unsafe conflict dialog");
        QTimer::singleShot(10, &editor, [&] {
            auto *dialog = qobject_cast<QDialog *>(app.activeModalWidget());
            if (!dialog || editor.busy() || uploads != 1) qFatal("unexpected upload");
            auto *position = dialog->findChild<QLabel *>("comparisonPosition");
            auto *note = dialog->findChild<QLabel *>("comparisonNote");
            if (!position || position->text() != "仅格式不同" || !note ||
                !note->text().contains("UTF-8 / LF") || !note->text().contains("UTF-8 BOM / CRLF"))
                qFatal("format-only conflict was hidden");
            inspected = true;
            dialog->reject();
        });
        button->click();
    });
    if (editor.confirmChangedFile(name, formatOnly) || !inspected || editor.remoteHash() != syncedHash ||
        editor.busy() || !editor.pending() || text->isReadOnly() || !send->isEnabled()) return 15;
    answer(QMessageBox::AcceptRole);
    send->trigger();
    editor.finishUpload(true);
    if (editor.pending() || send->isEnabled() || uploads != 2) return 16;
    text->insertPlainText(QStringLiteral("modified"));
    answer(QMessageBox::DestructiveRole);
    if (!editor.close() || editor.isVisible()) return 17;
    return 0;
}
