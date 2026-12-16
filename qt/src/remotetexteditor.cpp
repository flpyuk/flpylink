#include "remotetexteditor.h"
#include "draftchanges.h"
#include "dialogchrome.h"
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

class ComparisonPanes final : public QSplitter {
public:
    explicit ComparisonPanes(QWidget *parent) : QSplitter(Qt::Horizontal, parent)
    {
        setChildrenCollapsible(false);
        setHandleWidth(10);
        setObjectName(QStringLiteral("comparisonPanes"));
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        const auto direction = event->size().width() < qMax(690, fontMetrics().height() * 37)
            ? Qt::Vertical : Qt::Horizontal;
        if (direction != orientation()) {
            setOrientation(direction);
            setSizes({1, 1});
        }
        QSplitter::resizeEvent(event);
    }
};

QTextCursor lineCursor(QTextDocument *document, int line)
{
    if (line < document->blockCount()) return QTextCursor(document->findBlockByNumber(line));
    // A deletion at EOF has no following line in the draft.
    QTextCursor cursor(document);
    cursor.movePosition(QTextCursor::End);
    return cursor;
}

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
            if (isReadOnly()) {
                // In side-by-side review the ranges, not the caret, own the backgrounds.
                m_gutter->update();
                return;
            }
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

    void markReview(const DraftChanges::Report &report, bool original)
    {
        m_original = original;
        m_reviewLines.fill(-1, blockCount());
        for (int i = 0; i < report.changes.size(); ++i) {
            const auto part = report.changes.at(i);
            const auto range = original ? part.original : part.draft;
            for (int row = range.start; row < range.end(); ++row) m_reviewLines[row] = i;
        }
        alignGutter();
    }

    void focusRange(int index)
    {
        m_activeRange = index;
        m_gutter->update();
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
            const int change = m_reviewLines.value(block.blockNumber(), -1);
            if (change >= 0) {
                painter.setOpacity(change == m_activeRange ? 1.0 : 0.75);
                const bool dark = palette().color(QPalette::Base).lightnessF() < 0.5;
                const auto tint = m_original ? QColor(dark ? "#ffaaa4" : "#b23732")
                                             : QColor(dark ? "#7ee2bd" : "#087652");
                if (change == m_activeRange)
                    painter.fillRect(0, top, 3, fontMetrics().height(), tint);
                painter.setPen(QPen(tint, 1.55, Qt::SolidLine, Qt::RoundCap));
                const int y = top + fontMetrics().height() / 2;
                painter.drawLine(9, y, 17, y);
                if (!m_original) painter.drawLine(13, y - 4, 13, y + 4);
            }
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
        const int width = fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits
            + (m_reviewLines.isEmpty() ? 26 : 38);
        if (viewportMargins().left() != width) setViewportMargins(width, 0, 0, 0);
        m_gutter->setGeometry(0, viewport()->y(), width, viewport()->height());
    }
    QWidget *m_gutter;
    QList<int> m_reviewLines;
    int m_activeRange = -1;
    bool m_original = false;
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

bool RemoteTextEditor::decodeText(const QByteArray &bytes, QString &text, bool &bom, bool &crlf, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (bytes.size() > MaxBytes) return fail(tr("内置编辑器仅支持 1 MiB 以内的纯文本。"));
    bom = bytes.startsWith("\xef\xbb\xbf");
    const QByteArray raw = bytes.mid(bom ? 3 : 0);
    text = QString::fromUtf8(raw);
    if (text.toUtf8() != raw) return fail(tr("不是有效的 UTF-8 文件；请下载后用合适的应用查看。"));
    crlf = text.contains(QStringLiteral("\r\n"));
    if (crlf) {
        if (text.count('\n') != text.count(QStringLiteral("\r\n")))
            return fail(tr("文件包含混合换行符，已停止以保留原格式。"));
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    }
    if (!suitableText(text)) return fail(tr("文件含二进制数据、特殊换行或超长文本，无法安全编辑。"));
    return true;
}

QString RemoteTextEditor::textFormat(const QString &text, bool bom, bool crlf)
{
    const auto encoding = bom ? QStringLiteral("UTF-8 BOM") : QStringLiteral("UTF-8");
    const auto lines = !text.contains(QLatin1Char('\n')) ? tr("无换行")
                     : crlf ? QStringLiteral("CRLF") : QStringLiteral("LF");
    return encoding + QStringLiteral(" / ") + lines;
}

bool RemoteTextEditor::load(const QString &name, const QString &destination, const QByteArray &bytes, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) *error = message;
        return false;
    };
    if (!m_remoteHash.isEmpty()) return fail(tr("此编辑器已打开文件。"));
    QString text;
    if (!decodeText(bytes, text, m_bom, m_crlf, error)) return false;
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
    auto *review = confirm.addButton(tr("先对比…"), QMessageBox::ActionRole);
    review->setObjectName(QStringLiteral("reviewBeforeUpload"));
    auto *upload = confirm.addButton(tr("上传并覆盖"), QMessageBox::AcceptRole);
    auto *cancel = confirm.addButton(tr("取消"), QMessageBox::RejectRole);
    confirm.setDefaultButton(cancel);
    confirm.exec();
    if (confirm.clickedButton() != upload) {
        finishUpload(false);
        // Returning from review must never continue a pending upload.
        if (confirm.clickedButton() == review) compareDraft();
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

bool RemoteTextEditor::confirmChangedFile(const QString &name, const QByteArray &bytes)
{
    if (!m_busy) return false;
    QString server, error;
    bool bom = false, crlf = false;
    if (!decodeText(bytes, server, bom, crlf, &error)) {
        // A text file may have been replaced with a binary or unsupported format.
        // Never allow an unreadable conflict to be overwritten from this editor.
        finishUpload(false, tr("远端已变化，未覆盖。%1").arg(error));
        return false;
    }

    QMessageBox conflict(QMessageBox::Warning, tr("远端文件已改变"),
        tr("%1 自上次同步后已有变化。覆盖会丢失这段时间的远端修改。").arg(name),
        QMessageBox::Yes | QMessageBox::No, this);
    conflict.setTextFormat(Qt::PlainText);
    auto *review = conflict.addButton(tr("对比远端…"), QMessageBox::ActionRole);
    review->setObjectName(QStringLiteral("reviewRemoteConflict"));
    auto *overwrite = conflict.button(QMessageBox::Yes);
    overwrite->setText(tr("仍要覆盖"));
    // Avoid a green acceptance glyph on the destructive choice.
    overwrite->setIcon(QIcon());
    auto *cancel = conflict.button(QMessageBox::No);
    cancel->setText(tr("取消"));
    cancel->setIcon(QIcon());
    conflict.setDefaultButton(QMessageBox::No);
    conflict.exec();
    if (conflict.clickedButton() == overwrite) return true;
    finishUpload(false, tr("未覆盖远端，草稿仍保留。"));
    if (conflict.clickedButton() == review)
        compareAgainst(server, textFormat(server, bom, crlf));
    return false;
}

void RemoteTextEditor::compareDraft()
{
    compareAgainst(m_syncedText);
}

void RemoteTextEditor::compareAgainst(const QString &before, const QString &remoteFormat)
{
    if (m_busy) return;
    const QString current = currentText();
    if (current.size() > MaxBytes || !suitableText(current)) {
        m_state->setText(tr("无法对比：文本过大或包含超长行。"));
        return;
    }
    const bool remote = !remoteFormat.isEmpty();
    const auto draftFormat = textFormat(current, m_bom, m_crlf);
    const auto report = DraftChanges::compare(before, current);
    const int count = int(report.changes.size());
    QDialog preview(this);
    preview.setObjectName(QStringLiteral("remoteDraftComparison"));
    preview.setWindowTitle(remote ? tr("对比远端 · FlpyLink") : tr("对比草稿 · FlpyLink"));
    preview.resize(qBound(360, width(), 1220), qMax(390, height()));
    auto *layout = new QVBoxLayout(&preview);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);
    auto *bar = new QToolBar(&preview);
    WorkspaceChrome::toolbar(bar);
    bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    bar->setIconSize(QSize(16, 16));
    auto *position = new QLabel(bar);
    position->setObjectName(QStringLiteral("comparisonPosition"));
    position->setMargin(6);
    auto font = position->font();
    font.setWeight(QFont::DemiBold);
    position->setFont(font);
    position->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    bar->addWidget(position);
    auto *previous = bar->addAction(WorkspaceIcons::icon(Glyph::Back), tr("上一处"));
    auto *next = bar->addAction(WorkspaceIcons::icon(Glyph::Forward), tr("下一处"));
    previous->setObjectName(QStringLiteral("previousDraftChange"));
    next->setObjectName(QStringLiteral("nextDraftChange"));
    previous->setShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F7));
    next->setShortcut(QKeySequence(Qt::Key_F7));
    previous->setToolTip(tr("上一处变化 (Shift+F7)"));
    next->setToolTip(tr("下一处变化 (F7)"));
    previous->setVisible(count > 1);
    next->setVisible(count > 1);
    layout->addWidget(bar);

    auto *columns = new ComparisonPanes(&preview);
    layout->addWidget(columns, 1);
    struct Pane {
        NumberedText *view;
        QLabel *range;
    };
    const auto panel = [&](const QString &heading, const QString &content, const QString &name, bool original) {
        auto *pane = new QWidget(columns);
        pane->setAutoFillBackground(true);
        pane->setBackgroundRole(QPalette::Base);
        auto *stack = new QVBoxLayout(pane);
        stack->setContentsMargins(0, 0, 0, 2);
        stack->setSpacing(4);
        auto *header = new QHBoxLayout;
        header->setContentsMargins(12, 8, 12, 4);
        auto *label = new QLabel(heading, pane);
        label->setFont(font);
        header->addWidget(label);
        int lines = 0;
        for (const auto &part : report.changes)
            lines += original ? part.original.count : part.draft.count;
        if (lines && !report.grouped) {
            const auto delta = original ? tr("− %1").arg(lines) : tr("+ %1").arg(lines);
            auto *badge = new QLabel(delta, pane);
            badge->setAccessibleName(original ? tr("减少 %1 行").arg(lines) : tr("增加 %1 行").arg(lines));
            badge->setStyleSheet(original
                ? QStringLiteral("padding: 2px 6px; border-radius: 5px; background: rgba(215,78,78,40);")
                : QStringLiteral("padding: 2px 6px; border-radius: 5px; background: rgba(31,181,133,44);"));
            header->addWidget(badge);
        }
        auto *range = new QLabel(pane);
        range->setObjectName(name + QStringLiteral("Range"));
        range->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        header->addWidget(range, 1);
        stack->addLayout(header);
        auto *view = new NumberedText(pane);
        view->setObjectName(name);
        view->setAccessibleName(heading);
        view->setReadOnly(true);
        view->setFont(m_text->font());
        view->setPlainText(content);
        view->setMinimumSize(120, 74);
        view->setUndoRedoEnabled(false);
        view->markReview(report, original);
        if (content.size() <= 256 * 1024 && m_text->document()->findChild<QSyntaxHighlighter *>())
            new ConfigColors(view);
        stack->addWidget(view, 1);
        columns->addWidget(pane);
        return Pane{view, range};
    };
    const auto left = panel(remote ? tr("远端快照") : tr("上次同步"), before,
                            QStringLiteral("comparisonSnapshot"), true);
    const auto right = panel(tr("当前草稿"), current, QStringLiteral("comparisonDraft"), false);

    auto explanation = remote
        ? tr("远端：%1　草稿：%2。已停止上传，再次上传时会重新核对远端。").arg(remoteFormat, draftFormat)
        : tr("仅对比上次同步的本地快照，未重新读取远程文件。");
    if (report.grouped)
        explanation.prepend(tr("大幅修改已按范围合并，可能包含未改动的行。"));
    auto *note = new QLabel(explanation, &preview);
    note->setTextFormat(Qt::PlainText);
    note->setObjectName(QStringLiteral("comparisonNote"));
    note->setWordWrap(true);
    layout->addWidget(note);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &preview);
    auto *close = buttons->button(QDialogButtonBox::Close);
    close->setText(tr("关闭"));
    close->setDefault(true);
    auto *jump = buttons->addButton(tr("定位到草稿"), QDialogButtonBox::ActionRole);
    jump->setIcon(WorkspaceIcons::icon(Glyph::Edit));
    jump->setObjectName(QStringLiteral("locateDraftChange"));
    jump->setAutoDefault(false);
    jump->setVisible(count > 0);
    DialogChrome::button(jump, true);
    DialogChrome::button(close);
    close->setMinimumWidth(80);
    connect(jump, &QPushButton::clicked, &preview, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &preview, &QDialog::reject);
    layout->addWidget(buttons);

    int index = 0;
    const auto highlight = [&](const Pane &pane, bool original) {
        auto *doc = pane.view->document();
        pane.view->focusRange(index);
        QList<QTextEdit::ExtraSelection> changes;
        for (int i = 0; i < count; ++i) {
            const auto part = report.changes.at(i);
            const auto span = original ? part.original : part.draft;
            if (i == index) {
                QString range;
                if (!span.count)
                    range = span.start == doc->blockCount() ? tr("文件末尾") : tr("第 %1 行前").arg(span.start + 1);
                else if (span.count == 1) range = tr("第 %1 行").arg(span.start + 1);
                else range = tr("第 %1–%2 行").arg(span.start + 1).arg(span.end());
                pane.range->setText(range);
                pane.view->setTextCursor(lineCursor(doc, span.start));
                pane.view->centerCursor();
            }
            if (!span.count) continue;
            QTextEdit::ExtraSelection change;
            auto color = original ? QColor(221, 78, 76) : QColor(31, 181, 133);
            color.setAlpha(i == index ? 58 : 26);
            change.format.setBackground(color);
            change.format.setProperty(QTextFormat::FullWidthSelection, true);
            change.cursor = lineCursor(doc, span.start);
            // A collapsed cursor paints the full line, including blank lines.
            // Keep a single selection for large spans rather than one per row.
            if (span.count > 1) {
                const int last = span.end() == doc->blockCount() ? doc->characterCount() - 1
                    : doc->findBlockByNumber(span.end()).position() - 1;
                change.cursor.setPosition(last, QTextCursor::KeepAnchor);
            }
            changes.append(change);
        }
        pane.view->setExtraSelections(changes);
    };
    const auto navigate = [&](int step) {
        if (count == 0) {
            position->setText(remote && remoteFormat != draftFormat
                ? tr("仅格式不同") : tr("内容相同"));
            return;
        }
        index = (index + step + count) % count;
        const auto part = report.changes.at(index);
        const auto kind = report.grouped ? tr("变化范围")
            : !part.original.count ? tr("新增")
            : !part.draft.count ? tr("删除") : tr("修改");
        position->setText(tr("%1  ·  %2 / %3").arg(kind).arg(index + 1).arg(count));
        highlight(left, true);
        highlight(right, false);
    };
    connect(previous, &QAction::triggered, &preview, [&] { navigate(-1); });
    connect(next, &QAction::triggered, &preview, [&] { navigate(1); });
    navigate(0);
    QTimer::singleShot(0, &preview, [left, right] {
        left.view->centerCursor();
        right.view->centerCursor();
    });
    if (preview.exec() == QDialog::Accepted && count && !m_busy && current == currentText()) {
        m_text->setTextCursor(lineCursor(m_text->document(), report.changes.at(index).draft.start));
        m_text->centerCursor();
        m_text->setFocus();
    }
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
