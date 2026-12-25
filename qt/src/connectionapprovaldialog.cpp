#include "connectionapprovaldialog.h"
#include "dialogchrome.h"
#include "profiletypes.h"

#include <QGridLayout>
#include <QLabel>
#include <QScreen>
#include <QScrollArea>
#include <QTextLayout>
#include <QVBoxLayout>

namespace {
// QLabel's word wrap can clip an indivisible hostname or path. Use the same
// wrap mode for measurement and painting without inserting characters.
class ProfileValue final : public QLabel {
public:
    using QLabel::QLabel;
    int heightForWidth(int width) const override { return wrap(width); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setPen(palette().text().color());
        wrap(width(), &p);
    }

private:
    int wrap(int width, QPainter *painter = nullptr) const
    {
        QTextLayout layout(text(), font());
        QTextOption options;
        options.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(options);
        qreal y = 0;
        layout.beginLayout();
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(qMax(1, width));
            line.setPosition(QPointF(0, y));
            y += line.height();
        }
        layout.endLayout();
        if (painter) layout.draw(painter, {});
        return qCeil(y);
    }
};
}

ConnectionApprovalDialog::ConnectionApprovalDialog(const RemminaProfile &profile, bool globalAccess,
                                                  QWidget *parent)
    : QDialog(parent)
{
    using WorkspaceIcons::Glyph;
    setWindowTitle(tr("AI 连接请求 · FlpyLink"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 18);
    root->setSpacing(14);

    auto *heading = new QHBoxLayout;
    heading->setSpacing(10);
    auto *shield = new QLabel(this);
    shield->setPixmap(WorkspaceIcons::icon(Glyph::Shield).pixmap(26, 26, QIcon::Normal, QIcon::On));
    heading->addWidget(shield);
    auto *title = new QLabel(tr("允许 AI 发起连接吗？"), this);
    title->setTextFormat(Qt::PlainText);
    auto titleFont = title->font();
    titleFont.setPointSizeF(qMax(13., titleFont.pointSizeF() * 1.35));
    titleFont.setBold(true);
    title->setFont(titleFont);
    title->setWordWrap(true);
    heading->addWidget(title, 1);
    root->addLayout(heading);

    // Keep the decision and its scope visible even for long, untrusted profile fields.
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    WorkspaceChrome::scrollBar(scroll->verticalScrollBar());
    auto *details = new QWidget;
    details->setBackgroundRole(QPalette::Base);
    details->setForegroundRole(QPalette::Text);
    auto *grid = new QGridLayout(details);
    grid->setContentsMargins(15, 13, 15, 13);
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(9);
    grid->setColumnStretch(1, 1);
    const auto row = [details, grid](int index, const QString &caption, const QString &value) {
        if (index) {
            auto *key = new QLabel(caption, details);
            key->setTextFormat(Qt::PlainText);
            grid->addWidget(key, index, 0, Qt::AlignTop);
        }
        auto *field = new ProfileValue(details);
        field->setTextFormat(Qt::PlainText);
        field->setAccessibleName(caption);
        field->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        field->setWordWrap(true);
        field->setText(value.trimmed().isEmpty() ? tr("未设置") : value);
        grid->addWidget(field, index, 1, Qt::AlignTop);
        return field;
    };
    const auto protocol = profile.protocol.toUpper();
    auto *badge = new QLabel(details);
    badge->setTextFormat(Qt::PlainText);
    badge->setText(protocol.isEmpty() ? tr("未设置") : protocol);
    badge->setAlignment(Qt::AlignCenter);
    badge->setStyleSheet(QStringLiteral(
        "QLabel { background: palette(alternate-base); color: palette(text);"
        " border-radius: 6px; padding: 3px 6px; font-weight: 600; }"));
    grid->addWidget(badge, 0, 0, Qt::AlignTop);
    auto *target = row(0, tr("服务器"), profile.server);
    auto targetFont = target->font();
    targetFont.setWeight(QFont::DemiBold);
    targetFont.setPointSizeF(qMax(11., targetFont.pointSizeF() * 1.13));
    target->setFont(targetFont);
    row(1, tr("配置名"), profile.name);
    row(2, tr("分组"), profile.group);
    row(3, tr("标签"), profile.labels);
    row(4, tr("配置文件"), profile.filePath);
    grid->setRowStretch(5, 1);
    scroll->setWidget(details);
    root->addWidget(scroll, 1);

    QString scope;
    if (protocol == QStringLiteral("SFTP") || protocol == QStringLiteral("FTP"))
        scope = globalAccess
            ? tr("全局文件授权已开启。AI 可读写本地和远端账号能访问的全部文件。")
            : tr("全局文件授权已关闭。AI 只能在此标签页已授权的目录内操作文件。");
    else if (protocol == QStringLiteral("SSH"))
        scope = tr("你将与 AI 共享终端输入，可随时在「活动会话」中接管。");
    else
        scope = tr("远程桌面由你操作。AI 无法查看画面或控制键盘和鼠标。");
    auto *notice = new QLabel(scope, this);
    notice->setTextFormat(Qt::PlainText);
    notice->setWordWrap(true);
    notice->setStyleSheet(QStringLiteral(
        "QLabel { border: none; border-left: 3px solid palette(highlight); padding-left: 10px; }"));
    root->addWidget(notice);
    auto *hint = new QLabel(tr("无法自动登录。请在 2 分钟内决定是否连接。密码只在本机填写。"), this);
    hint->setTextFormat(Qt::PlainText);
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch();
    buttons->setSpacing(10);
    auto *decline = new QPushButton(tr("拒绝"), this);
    auto *approve = new QPushButton(tr("连接"), this);
    decline->setObjectName(QStringLiteral("rejectConnection"));
    approve->setObjectName(QStringLiteral("approveConnection"));
    for (auto *button : {decline, approve}) {
        button->setMinimumWidth(88);
        button->setAutoDefault(false);
        DialogChrome::button(button, button == approve);
        buttons->addWidget(button);
    }
    decline->setDefault(true);
    decline->setFocus();
    connect(decline, &QPushButton::clicked, this, &QDialog::reject);
    connect(approve, &QPushButton::clicked, this, &QDialog::accept);
    root->addLayout(buttons);

    const auto available = screen()->availableGeometry().size();
    resize(qMin(available.width() - 24, qMax(500, fontMetrics().height() * 29)),
           qMin(available.height() - 52, qMax(386, fontMetrics().height() * 15 + 125)));
}
