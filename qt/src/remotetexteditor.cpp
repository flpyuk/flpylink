#include "remotetexteditor.h"
#include "workspaceicons.h"
#include "workspacechrome.h"

#include <QDialogButtonBox>
#include <QInputDialog>
#include <QSplitter>
#include <QTimer>
#include <QResizeEvent>

#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollBar>
#include <QShortcut>
#include <QStandardPaths>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

using WorkspaceIcons::Glyph;

namespace {
QString draftTemplate()
{
    const auto cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const auto base = cache + QStringLiteral("/remote-files");
    if (cache.isEmpty() || !QDir().mkpath(base)) return QDir::tempPath() + QStringLiteral("/flpylink-XXXXXX");
    return base + QStringLiteral("/draft-XXXXXX");
}

bool suitableText(const QString &text)
{
    int columns = 0;
    int rows = 1;
    for (QChar c : text) {
        if (c == QLatin1Char('\n')) {
            if (++rows > 50000) return false;
            columns = 0;
        } else if (++columns > 16384 || c == QChar::LineSeparator || c == QChar::ParagraphSeparator ||
                   (c.category() == QChar::Other_Control && c != QLatin1Char('\t'))) {
            return false;
        }
    }
    return true;
}

class EditorToolbar final : public QToolBar {
public:
    using QToolBar::QToolBar;
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        const auto mode = event->size().width() < qMax(650, fontMetrics().height() * 40)
            ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon;
        if (mode != toolButtonStyle()) setToolButtonStyle(mode);
        QToolBar::resizeEvent(event);
    }
};

class FileTitle final : public QLabel {
public:
    using QLabel::QLabel;
protected:
    void paintEvent(QPaintEvent *) override
    {
        const auto area = contentsRect().adjusted(margin(), 0, -margin(), 0);
        QPainter p(this);
        p.setPen(palette().color(QPalette::Text));
        p.drawText(area, Qt::AlignVCenter | Qt::AlignLeading,
                   fontMetrics().elidedText(text(), Qt::ElideMiddle, area.width()));
    }
};

class NumberedText final : public QPlainTextEdit {
public:
    explicit NumberedText(QWidget *parent) : QPlainTextEdit(parent), m_gutter(new QWidget(this))
    {
        setObjectName(QStringLiteral("remoteText"));
        WorkspaceChrome::scrollBar(verticalScrollBar());
        WorkspaceChrome::scrollBar(horizontalScrollBar());
        setFrameShape(QFrame::NoFrame);
        setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        auto codeFont = font();
        if (parent->font().pointSizeF() > 0) codeFont.setPointSizeF(parent->font().pointSizeF());
        setFont(codeFont);
        setLineWrapMode(QPlainTextEdit::NoWrap);
        setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
        setAcceptDrops(false);
        viewport()->setAcceptDrops(false);
        m_gutter->setObjectName(QStringLiteral("remoteLineNumbers"));
        m_gutter->installEventFilter(this);
        connect(this, &QPlainTextEdit::blockCountChanged, this, [this] { alignGutter(); });
        connect(this, &QPlainTextEdit::updateRequest, this, [this] { m_gutter->update(); });
        connect(this, &QPlainTextEdit::cursorPositionChanged, this, [this] {
            QTextEdit::ExtraSelection line;
            line.format.setBackground(palette().brush(QPalette::AlternateBase));
            line.format.setProperty(QTextFormat::FullWidthSelection, true);
            line.cursor = textCursor();
            line.cursor.clearSelection();
            setExtraSelections({line});
            m_gutter->update();
        });
        alignGutter();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QPlainTextEdit::resizeEvent(event);
        alignGutter();
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != m_gutter || event->type() != QEvent::Paint)
            return QPlainTextEdit::eventFilter(watched, event);
        QPainter painter(m_gutter);
        painter.fillRect(m_gutter->rect(), palette().brush(QPalette::Base));
        auto block = firstVisibleBlock();
        const int current = textCursor().blockNumber();
        while (block.isValid()) {
            const int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
            if (top >= m_gutter->height()) break;
            painter.setPen(palette().color(block.blockNumber() == current ? QPalette::Highlight : QPalette::Text));
            painter.setOpacity(block.blockNumber() == current ? 1.0 : 0.72);
            painter.drawText(0, top, m_gutter->width() - 12, fontMetrics().height(),
                             Qt::AlignRight | Qt::AlignVCenter, QString::number(block.blockNumber() + 1));
            block = block.next();
        }
        return true;
    }

private:
    void alignGutter()
    {
        const int digits = qMax(2, int(QString::number(blockCount()).size()));
        const int width = fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits + 26;
        if (viewportMargins().left() != width) setViewportMargins(width, 0, 0, 0);
        m_gutter->setGeometry(0, viewport()->y(), width, viewport()->height());
    }
    QWidget *m_gutter;
};

// Deliberately lexical, not a parser. No plugins or code execution.
class ConfigColors final : public QSyntaxHighlighter {
public:
    explicit ConfigColors(QPlainTextEdit *edit) : QSyntaxHighlighter(edit->document()), m_edit(edit) {}
protected:
    void highlightBlock(const QString &line) override
    {
        if (line.size() > 4096) return;
        static const QRegularExpression token(QStringLiteral(
            R"rx("(?:[^"\\]|\\.)*"|#[^\n]*|//[^\n]*|\b(?:true|false|null|yes|no|on|off)\b|\b[0-9]+(?:\.[0-9]+)?\b|[A-Za-z_][\w.-]*(?=\s*[:=]))rx"));
        auto it = token.globalMatch(line);
        while (it.hasNext()) {
            const auto part = it.next();
            const auto value = part.capturedView();
            const bool dark = m_edit->palette().color(QPalette::Base).lightnessF() < 0.5;
            QTextCharFormat format;
            if (value.startsWith('#') || value.startsWith(QStringLiteral("//"))) {
                format.setFontItalic(true);
                format.setForeground(QColor(dark ? "#a5b4c5" : "#59697c"));
            } else if (value.startsWith('"')) {
                int next = part.capturedEnd();
                while (next < line.size() && line.at(next).isSpace()) ++next;
                const bool key = next < line.size() && line.at(next) == QLatin1Char(':');
                format.setForeground(key ? QColor(dark ? "#9dbdff" : "#244ead")
                                         : QColor(dark ? "#71debc" : "#006d51"));
            } else {
                format.setForeground(QColor(dark ? "#e5afff" : "#763ca8"));
                format.setFontWeight(QFont::DemiBold);
            }
            setFormat(part.capturedStart(), part.capturedLength(), format);
        }
    }
private:
    QPlainTextEdit *m_edit;
};
}

RemoteTextEditor::RemoteTextEditor(QWidget *parent)
    : QDialog(parent, Qt::Window), m_directory(draftTemplate())
{
    setObjectName(QStringLiteral("remoteTextEditor"));
    resize(850, 580);
    setMinimumSize(360, 260);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto *bar = new EditorToolbar(this);
    WorkspaceChrome::toolbar(bar);
    bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    bar->setIconSize(QSize(18, 18));
    bar->setContentsMargins(6, 3, 6, 3);
    root->addWidget(bar);
    auto *title = new FileTitle(this);
    title->setObjectName(QStringLiteral("remoteTextTitle"));
    title->setTextFormat(Qt::PlainText);
    title->setMargin(8);
    auto font = title->font();
    font.setWeight(QFont::DemiBold);
    title->setFont(font);
    title->setMinimumWidth(54);
    title->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(title);
    auto *search = bar->addAction(WorkspaceIcons::icon(Glyph::Search), tr("查找"));
    search->setShortcut(QKeySequence::Find);
    connect(search, &QAction::triggered, this, &RemoteTextEditor::showFind);
    auto *replace = bar->addAction(WorkspaceIcons::icon(Glyph::Replace), tr("替换"));
    replace->setObjectName(QStringLiteral("remoteShowReplace"));
    replace->setShortcut(QKeySequence(QStringLiteral("Ctrl+H")));
    connect(replace, &QAction::triggered, this, [this] {
        showFind();
        m_replaceBar->show();
        if (!m_search->text().isEmpty()) {
            m_replacement->setFocus();
            m_replacement->selectAll();
        }
    });
    auto *line = new QShortcut(QKeySequence(QStringLiteral("Ctrl+G")), this);
    connect(line, &QShortcut::activated, this, &RemoteTextEditor::goToLine);
    m_compare = bar->addAction(WorkspaceIcons::icon(Glyph::Columns), tr("对比"));
    m_compare->setObjectName(QStringLiteral("compareRemoteDraft"));
    m_compare->setToolTip(tr("与上次同步的快照对比，不访问网络 (Ctrl+Shift+D)"));
    m_compare->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+D")));
    connect(m_compare, &QAction::triggered, this, &RemoteTextEditor::compareDraft);
    m_save = bar->addAction(WorkspaceIcons::icon(Glyph::Save), tr("保存草稿"));
    m_save->setObjectName(QStringLiteral("saveRemoteDraft"));
    m_save->setShortcut(QKeySequence::Save);
    m_save->setToolTip(tr("保存到本地临时缓存，不上传 (Ctrl+S)"));
    connect(m_save, &QAction::triggered, this, &RemoteTextEditor::saveDraft);
    m_upload = bar->addAction(WorkspaceIcons::icon(Glyph::Upload), tr("上传…"));
    m_upload->setObjectName(QStringLiteral("uploadRemoteDraft"));
    connect(m_upload, &QAction::triggered, this, &RemoteTextEditor::requestUpload);

    m_findBar = new QWidget(this);
    auto *findRow = new QHBoxLayout(m_findBar);
    findRow->setContentsMargins(12, 4, 12, 8);
    m_search = new QLineEdit(m_findBar);
    m_search->setObjectName(QStringLiteral("remoteTextSearch"));
    WorkspaceChrome::field(m_search);
    m_search->setPlaceholderText(tr("查找文本"));
    m_search->setAccessibleName(tr("查找文本"));
    m_search->setClearButtonEnabled(true);
    findRow->addWidget(m_search, 1);
    m_match = new QLabel(m_findBar);
    findRow->addWidget(m_match);
    m_case = new QToolButton(m_findBar);
    m_case->setCheckable(true);
    m_case->setObjectName(QStringLiteral("remoteCaseSensitive"));
    m_case->setText(QStringLiteral("Aa"));
    m_case->setAccessibleName(tr("区分大小写"));
    m_case->setToolTip(m_case->accessibleName());
    m_case->setAutoRaise(true);
    findRow->addWidget(m_case);
    connect(m_case, &QToolButton::toggled, m_match, &QLabel::clear);
    const auto button = [this, findRow](const QString &text, Glyph icon) {
        auto *item = new QToolButton(m_findBar);
        item->setText(text);
        item->setToolTip(text);
        item->setAccessibleName(text);
        item->setIcon(WorkspaceIcons::icon(icon));
        if (item->icon().isNull()) item->setToolButtonStyle(Qt::ToolButtonTextOnly);
        item->setAutoRaise(true);
        findRow->addWidget(item);
        return item;
    };
    connect(button(tr("上一处"), Glyph::Back), &QToolButton::clicked,
            this, [this] { findText(true); });
    connect(button(tr("下一处"), Glyph::Forward), &QToolButton::clicked,
            this, [this] { findText(false); });
    connect(button(tr("关闭"), Glyph::Close), &QToolButton::clicked,
            this, &RemoteTextEditor::hideFind);
    connect(m_search, &QLineEdit::returnPressed, this, [this] { findText(false); });
    connect(m_search, &QLineEdit::textChanged, m_match, &QLabel::clear);
    root->addWidget(m_findBar);
    m_findBar->hide();
    m_replaceBar = new QWidget(this);
    auto *replaceRow = new QHBoxLayout(m_replaceBar);
    replaceRow->setContentsMargins(12, 0, 12, 8);
    m_replacement = new QLineEdit(m_replaceBar);
    m_replacement->setObjectName(QStringLiteral("remoteReplacement"));
    m_replacement->setAccessibleName(tr("替换为"));
    m_replacement->setPlaceholderText(tr("替换为，留空即删除匹配文本"));
    m_replacement->setClearButtonEnabled(true);
    WorkspaceChrome::field(m_replacement);
    replaceRow->addWidget(m_replacement, 1);
    auto *one = new QPushButton(tr("替换当前"), m_replaceBar);
    auto *all = new QPushButton(tr("全部替换"), m_replaceBar);
    one->setObjectName(QStringLiteral("remoteReplaceOne"));
    all->setObjectName(QStringLiteral("remoteReplaceAll"));
    for (auto *button : {one, all}) {
        button->setAutoDefault(false);
        replaceRow->addWidget(button);
    }
    connect(one, &QPushButton::clicked, this, [this] { replaceText(false); });
    connect(all, &QPushButton::clicked, this, [this] { replaceText(true); });
    connect(m_replacement, &QLineEdit::returnPressed, this, [this] { replaceText(false); });
    connect(m_replacement, &QLineEdit::textChanged, m_match, &QLabel::clear);
    root->addWidget(m_replaceBar);
    m_replaceBar->hide();
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), m_findBar);
    connect(escape, &QShortcut::activated, this, &RemoteTextEditor::hideFind);
    auto *next = new QShortcut(QKeySequence(Qt::Key_F3), this);
    connect(next, &QShortcut::activated, this, [this] { findText(false); });
    auto *prev = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F3), this);
    connect(prev, &QShortcut::activated, this, [this] { findText(true); });
    auto *closeKey = new QShortcut(QKeySequence::Close, this);
    connect(closeKey, &QShortcut::activated, this, &QWidget::close);

    m_text = new NumberedText(this);
    m_text->setAccessibleName(tr("远程文件纯文本"));
    root->addWidget(m_text, 1);
    auto *status = new QHBoxLayout;
    status->setContentsMargins(12, 6, 12, 6);
    m_state = new QLabel(this);
    m_state->setObjectName(QStringLiteral("remoteTextState"));
    m_state->setTextFormat(Qt::PlainText);
    m_state->setWordWrap(true);
    status->addWidget(m_state, 1);
    m_position = new QLabel(this);
    m_position->setToolTip(tr("转到行 (Ctrl+G)"));
    status->addWidget(m_position);
    root->addLayout(status);
    connect(m_text, &QPlainTextEdit::modificationChanged, this, [this] { updateState(); });
    connect(m_text, &QPlainTextEdit::cursorPositionChanged, this, [this] {
        const auto cursor = m_text->textCursor();
        m_position->setText(tr("行 %1 · 列 %2").arg(cursor.blockNumber() + 1).arg(cursor.positionInBlock() + 1));
    });
    m_text->setFocus();
}

bool RemoteTextEditor::load(const QString &name, const QString &destination, const QByteArray &bytes, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (!m_remoteHash.isEmpty()) return fail(tr("此编辑器已打开文件。"));
    if (bytes.size() > MaxBytes) return fail(tr("内置编辑器仅支持 1 MiB 以内的纯文本。"));
    m_bom = bytes.startsWith("\xef\xbb\xbf");
    const QByteArray raw = bytes.mid(m_bom ? 3 : 0);
    QString text = QString::fromUtf8(raw);
    if (text.toUtf8() != raw) return fail(tr("不是有效的 UTF-8 文件；请下载后用合适的应用查看。"));
    m_crlf = text.contains(QStringLiteral("\r\n"));
    if (m_crlf) {
        if (text.count('\n') != text.count(QStringLiteral("\r\n")))
            return fail(tr("文件包含混合换行符，已停止以保留原格式。"));
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    }
    if (!suitableText(text)) return fail(tr("文件含二进制数据、特殊换行或超长文本，无法安全编辑。"));
    if (!m_directory.isValid() || !writeDraft(bytes)) return fail(tr("无法创建本地临时草稿。"));
    m_remoteHash = m_draftHash;
    m_destination = destination;
    auto *title = findChild<QLabel *>(QStringLiteral("remoteTextTitle"));
    title->setText(name);
    title->setToolTip(destination.toHtmlEscaped());
    setWindowTitle(tr("%1[*] · 远程文本 · FlpyLink").arg(name));
    m_syncedText = text;
    m_text->setPlainText(text);
    const auto suffix = QFileInfo(name).suffix().toLower();
    const QStringList configurations{QStringLiteral("conf"), QStringLiteral("ini"), QStringLiteral("json"),
        QStringLiteral("jsonc"), QStringLiteral("toml"), QStringLiteral("yaml"), QStringLiteral("yml"),
        QStringLiteral("env"), QStringLiteral("properties")};
    if (bytes.size() <= 256 * 1024 && configurations.contains(suffix))
        new ConfigColors(m_text);
    m_text->document()->setModified(false);
    m_position->setText(tr("行 1 · 列 1"));
    updateState();
    return true;
}

QString RemoteTextEditor::draftPath() const
{
    return m_directory.filePath(QStringLiteral("text"));
}

bool RemoteTextEditor::writeDraft(const QByteArray &bytes)
{
    QSaveFile file(draftPath());
    if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
        || file.write(bytes) != bytes.size() || !file.commit()) return false;
    m_draftHash = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    return true;
}

bool RemoteTextEditor::saveDraft()
{
    if (m_busy || m_draftHash.isEmpty()) return false;
    // toPlainText() converts non-breaking spaces. Use raw blocks and only
    // transform Qt's internal paragraph delimiters back to the original EOL.
    auto text = m_text->document()->toRawText();
    text.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    if (text.size() > MaxBytes || !suitableText(text)) {
        m_state->setText(tr("无法保存：内容过大、超长行或包含非文本字符。"));
        return false;
    }
    if (m_crlf) text.replace(QStringLiteral("\n"), QStringLiteral("\r\n"));
    QByteArray bytes = text.toUtf8();
    if (m_bom) bytes.prepend("\xef\xbb\xbf");
    if (bytes.size() > MaxBytes) {
        m_state->setText(tr("无法保存：UTF-8 文件超过 1 MiB。"));
        return false;
    }
    QFile draft(draftPath());
    if (QFileInfo(draft).isSymLink() || !draft.open(QIODevice::ReadOnly)
        || QCryptographicHash::hash(draft.read(MaxBytes + 1), QCryptographicHash::Sha256) != m_draftHash) {
        m_state->setText(tr("本地草稿已被其他程序修改；未覆盖。"));
        return false;
    }
    draft.close();
    if (!writeDraft(bytes)) {
        m_state->setText(tr("草稿保存失败，编辑内容已保留。"));
        return false;
    }
    m_text->document()->setModified(false);
    updateState();
    return true;
}

bool RemoteTextEditor::pending() const
{
    return m_text->document()->isModified() || m_remoteHash != m_draftHash;
}

void RemoteTextEditor::requestUpload()
{
    if (!saveDraft() || !pending()) return;
    m_busy = true;
    updateState();
    QMessageBox confirm(QMessageBox::Question, tr("确认上传"),
        tr("将本地草稿上传到以下位置并覆盖远程文件？\n\n%1").arg(m_destination),
        QMessageBox::NoButton, this);
    confirm.setObjectName(QStringLiteral("confirmRemoteTextUpload"));
    confirm.setTextFormat(Qt::PlainText);
    auto *upload = confirm.addButton(tr("上传并覆盖"), QMessageBox::AcceptRole);
    auto *cancel = confirm.addButton(tr("取消"), QMessageBox::RejectRole);
    confirm.setDefaultButton(cancel);
    confirm.exec();
    if (confirm.clickedButton() != upload) {
        finishUpload(false);
        return;
    }
    emit uploadRequested();
}

bool RemoteTextEditor::confirmedBytes(QByteArray *out) const
{
    if (!m_busy || !out) return false;
    QFile file(draftPath());
    if (QFileInfo(file).isSymLink() || !file.open(QIODevice::ReadOnly)) return false;
    const auto data = file.read(MaxBytes + 1);
    if (file.error() != QFileDevice::NoError || data.size() > MaxBytes
        || QCryptographicHash::hash(data, QCryptographicHash::Sha256) != m_draftHash) return false;
    *out = data;
    return true;
}

void RemoteTextEditor::finishUpload(bool success, const QString &reason)
{
    if (success) {
        m_remoteHash = m_draftHash;
        m_syncedText = currentText();
    }
    m_busy = false;
    updateState();
    if (!reason.isEmpty()) m_state->setText(reason);
}

void RemoteTextEditor::updateState()
{
    const bool modified = m_text->document()->isModified();
    m_save->setEnabled(!m_busy && modified);
    m_upload->setEnabled(!m_busy && pending());
    m_text->setReadOnly(m_busy);
    m_compare->setEnabled(!m_busy && pending());
    m_replaceBar->setEnabled(!m_busy);
    setWindowModified(pending());
    const QString state = m_busy ? tr("正在确认或同步…") : modified ? tr("未保存 · 尚未上传")
        : pending() ? tr("临时草稿 · 尚未上传") : tr("已同步");
    m_state->setText(tr("%1   ·   %2   ·   %3")
        .arg(m_bom ? QStringLiteral("UTF-8 BOM") : QStringLiteral("UTF-8"),
             m_crlf ? QStringLiteral("CRLF") : QStringLiteral("LF"), state));
}

void RemoteTextEditor::showFind()
{
    const auto selection = m_text->textCursor().selectedText();
    if (!selection.isEmpty() && selection.length() <= 128 && !selection.contains(QChar::ParagraphSeparator))
        m_search->setText(selection);
    m_findBar->show();
    m_search->setFocus();
    m_search->selectAll();
}

void RemoteTextEditor::hideFind()
{
    m_findBar->hide();
    m_replaceBar->hide();
    m_text->setFocus();
}

void RemoteTextEditor::findText(bool backwards)
{
    const auto needle = m_search->text();
    if (needle.isEmpty()) return showFind();
    auto flags = backwards ? QTextDocument::FindBackward : QTextDocument::FindFlags{};
    if (m_case->isChecked()) flags |= QTextDocument::FindCaseSensitively;
    auto found = m_text->document()->find(needle, m_text->textCursor(), flags);
    const bool wrapped = found.isNull();
    if (wrapped)
        found = m_text->document()->find(needle, backwards ? m_text->document()->characterCount() - 1 : 0, flags);
    if (found.isNull()) {
        m_match->setText(tr("无匹配"));
        return;
    }
    m_text->setTextCursor(found);
    m_text->ensureCursorVisible();
    m_match->setText(wrapped ? tr("已循环") : QString());
}

QString RemoteTextEditor::currentText() const
{
    auto text = m_text->document()->toRawText();
    text.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    return text;
}

void RemoteTextEditor::replaceText(bool all)
{
    if (m_busy || m_text->isReadOnly()) return;
    const auto needle = m_search->text();
    const auto replacement = m_replacement->text();
    if (needle.isEmpty()) {
        m_match->setText(tr("输入查找内容"));
        m_search->setFocus();
        return;
    }
    const auto mode = m_case->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    auto cursor = m_text->textCursor();
    if (!all && (!cursor.hasSelection() || cursor.selectedText().compare(needle, mode) != 0)) {
        findText(false);
        return;
    }
    const auto original = currentText();
    if (original.size() > MaxBytes || !suitableText(replacement)) {
        m_match->setText(tr("内容超限"));
        return;
    }
    // Compute a bounded edit before mutating anything. Never rescan newly
    // inserted text (e.g. replacing "a" with "aa"). Never use a regex.
    const QStringView source(original);
    QString output;
    output.reserve(original.size());
    qsizetype start = 0;
    int count = 0;
    int focus = 0;
    while (start < source.size()) {
        const auto pos = all ? source.indexOf(needle, start, mode) : cursor.selectionStart();
        if (pos < 0) break;
        if (output.size() + (pos - start) + replacement.size() > MaxBytes) {
            m_match->setText(tr("替换后超限"));
            return;
        }
        output.append(source.mid(start, pos - start));
        output.append(replacement);
        if (!count) focus = output.size();
        ++count;
        start = pos + needle.size();
        if (!all) break;
    }
    if (!count) {
        m_match->setText(tr("无匹配"));
        return;
    }
    output.append(source.mid(start));
    const auto byteCount = output.toUtf8().size() + (m_bom ? 3 : 0) + (m_crlf ? output.count('\n') : 0);
    if (byteCount > MaxBytes || !suitableText(output)) {
        m_match->setText(tr("替换后超限"));
        return;
    }
    if (output == original) {
        m_match->setText(tr("内容未变"));
        return;
    }
    cursor.beginEditBlock();
    if (all) {
        cursor.select(QTextCursor::Document);
        cursor.insertText(output);
        cursor.setPosition(focus);
    } else {
        cursor.insertText(replacement);
    }
    cursor.endEditBlock();
    m_text->setTextCursor(cursor);
    m_text->ensureCursorVisible();
    m_match->setText(tr("已替换 %1 处").arg(count));
}

void RemoteTextEditor::goToLine()
{
    bool ok = false;
    const int line = QInputDialog::getInt(this, tr("转到行"), tr("行号"),
        m_text->textCursor().blockNumber() + 1, 1, m_text->document()->blockCount(), 1, &ok);
    if (!ok) return;
    m_text->setTextCursor(QTextCursor(m_text->document()->findBlockByNumber(line - 1)));
    m_text->centerCursor();
    m_text->setFocus();
}

void RemoteTextEditor::compareDraft()
{
    if (m_busy) return;
    const QString current = currentText();
    if (current.size() > MaxBytes || !suitableText(current)) {
        m_state->setText(tr("无法对比：文本过大或包含超长行。"));
        return;
    }
    const auto before = QStringView(m_syncedText).split(QLatin1Char('\n'));
    const auto after = QStringView(current).split(QLatin1Char('\n'));
    int commonHead = 0, commonTail = 0;
    const int common = qMin(before.size(), after.size());
    while (commonHead < common && before.at(commonHead) == after.at(commonHead)) ++commonHead;
    while (commonHead + commonTail < common &&
           before.at(before.size() - commonTail - 1) == after.at(after.size() - commonTail - 1))
        ++commonTail;
    QDialog preview(this);
    preview.setObjectName(QStringLiteral("remoteDraftComparison"));
    preview.setWindowTitle(tr("对比草稿 · FlpyLink"));
    preview.resize(qBound(420, width(), 1220), qMax(340, height()));
    auto *layout = new QVBoxLayout(&preview);
    auto *note = new QLabel(current == m_syncedText ? tr("内容相同。未重新读取远程文件。")
        : tr("第 %1 行起有变化。左侧是上次同步的本地快照，不代表远程文件当前内容。").arg(commonHead + 1), &preview);
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *columns = new QSplitter(preview.width() >= 700 ? Qt::Horizontal : Qt::Vertical, &preview);
    columns->setChildrenCollapsible(false);
    layout->addWidget(columns, 1);
    const auto panel = [&](const QString &heading, const QString &content, int count, const QColor &color) {
        auto *pane = new QWidget(columns);
        auto *stack = new QVBoxLayout(pane);
        stack->setContentsMargins(0, 0, 0, 0);
        auto *header = new QLabel(tr("%1  ·  %2 行").arg(heading).arg(count), pane);
        auto font = header->font();
        font.setBold(true);
        header->setFont(font);
        stack->addWidget(header);
        auto *view = new QPlainTextEdit(pane);
        WorkspaceChrome::scrollBar(view->verticalScrollBar());
        WorkspaceChrome::scrollBar(view->horizontalScrollBar());
        view->setAccessibleName(heading);
        view->setReadOnly(true);
        view->setAcceptDrops(false);
        view->setLineWrapMode(QPlainTextEdit::NoWrap);
        view->setFont(m_text->font());
        view->setPlainText(content);
        view->setMinimumSize(120, 80);
        stack->addWidget(view, 1);
        // Highlight the changed range (including intervening lines). A
        // linear prefix/suffix scan avoids quadratic diff cost on 50k lines.
        auto *doc = view->document();
        const int end = count - commonTail;
        if (commonHead < end) {
            QTextEdit::ExtraSelection change;
            change.format.setBackground(color);
            change.format.setProperty(QTextFormat::FullWidthSelection, true);
            change.cursor = QTextCursor(doc->findBlockByNumber(commonHead));
            change.cursor.setPosition(end == count ? doc->characterCount() - 1
                                                   : doc->findBlockByNumber(end).position() - 1,
                                      QTextCursor::KeepAnchor);
            view->setExtraSelections({change});
        }
        const int target = current == m_syncedText ? 0 : qMin(commonHead, count - 1);
        view->setTextCursor(QTextCursor(doc->findBlockByNumber(target)));
        columns->addWidget(pane);
        return view;
    };
    auto *left = panel(tr("上次同步"), m_syncedText, before.size(), QColor(221, 78, 76, 36));
    auto *right = panel(tr("当前编辑"), current, after.size(), QColor(31, 181, 133, 38));
    auto *close = new QDialogButtonBox(QDialogButtonBox::Close, &preview);
    close->button(QDialogButtonBox::Close)->setText(tr("关闭"));
    connect(close, &QDialogButtonBox::rejected, &preview, &QDialog::reject);
    layout->addWidget(close);
    QTimer::singleShot(0, &preview, [left, right] {
        left->centerCursor();
        right->centerCursor();
    });
    preview.exec();
}

void RemoteTextEditor::done(int result)
{
    if (m_busy || m_closing) return;
    if (pending()) {
        m_closing = true;
        QMessageBox confirm(QMessageBox::Warning, tr("保留修改？"),
            tr("关闭后会删除未上传的临时草稿。要放弃这些修改吗？"),
            QMessageBox::NoButton, this);
        confirm.setObjectName(QStringLiteral("confirmDiscardRemoteText"));
        auto *discard = confirm.addButton(tr("放弃修改"), QMessageBox::DestructiveRole);
        auto *cancel = confirm.addButton(tr("返回编辑"), QMessageBox::RejectRole);
        confirm.setDefaultButton(cancel);
        confirm.exec();
        m_closing = false;
        if (confirm.clickedButton() != discard) return;
    }
    QDialog::done(result);
}
