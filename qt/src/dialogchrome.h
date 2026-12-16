#pragma once

#include <QComboBox>
#include <QCheckBox>
#include <QStyleOptionButton>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QTabBar>
#include <QTabWidget>

#include "workspacechrome.h"
#include "workspaceicons.h"

// Dialog-local polish only. Keep the platform's popup, focus chain,
// accessibility, input methods, password echo modes and file choosers.
namespace DialogChrome {
// Keep Qt's popup and input handling. The system arrow can disappear entirely
// when a borderless QSS drop-down is used, or retain an old beveled frame.
class Combo final : public QComboBox {
public:
    explicit Combo(QWidget *parent) : QComboBox(parent) {}
protected:
    void paintEvent(QPaintEvent *event) override
    {
        QComboBox::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto color = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text);
        p.setPen(QPen(color, 1.65, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const int center = isRightToLeft() ? 14 : width() - 14;
        QPainterPath arrow;
        arrow.moveTo(center - 4, height()/2 - 2);
        arrow.lineTo(center, height()/2 + 2);
        arrow.lineTo(center + 4, height()/2 - 2);
        p.drawPath(arrow);
    }
};

// Some dark desktop styles render unchecked indicators the same color as
// the panel. Keep native accessibility, focus and hit targets, and draw a
// crisp, scalable mark inside Qt's own indicator geometry.
class Check final : public QCheckBox {
public:
    Check(const QString &label, QWidget *parent) : QCheckBox(label, parent)
    {
        setStyleSheet(QStringLiteral(
            "QCheckBox { spacing: 8px; padding: 2px 0px; }"
            "QCheckBox::indicator { width: 16px; height: 16px; border: 0px; background: transparent; }"));
    }
protected:
    void paintEvent(QPaintEvent *event) override
    {
        QCheckBox::paintEvent(event);
        QStyleOptionButton opt;
        initStyleOption(&opt);
        const auto bounds = style()->subElementRect(QStyle::SE_CheckBoxIndicator, &opt, this);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto accent = opt.palette.highlight().color();
        auto outline = opt.palette.text().color();
        outline.setAlpha(145);
        p.setPen(QPen(isChecked() || hasFocus() || underMouse() ? accent : outline, 1.25));
        p.setBrush(isChecked() ? accent : opt.palette.base().color());
        p.drawRoundedRect(QRectF(bounds).adjusted(.75, .75, -.75, -.75), 4, 4);
        if (!isChecked()) return;
        p.translate(bounds.topLeft());
        p.scale(bounds.width()/16.0, bounds.height()/16.0);
        p.setPen(QPen(opt.palette.highlightedText().color(), 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath mark;
        mark.moveTo(4, 8);
        mark.lineTo(7, 11);
        mark.lineTo(12, 5);
        p.drawPath(mark);
    }
};

inline void tabs(QTabWidget *tabs)
{
    tabs->setDocumentMode(true);
    tabs->setIconSize(QSize(17, 17));
    tabs->tabBar()->setExpanding(false);
    tabs->tabBar()->setDrawBase(false);
    tabs->setStyleSheet(QStringLiteral(
        "QTabWidget::pane { border: 0px; }"
        "QTabBar::tab { border: 0px; padding: 8px 9px; margin-right: 2px;"
        " border-top-left-radius: 7px; border-top-right-radius: 7px;"
        " border-bottom: 2px solid transparent; }"
        "QTabBar::tab:hover { background: palette(alternate-base); }"
        "QTabBar::tab:selected { background: palette(base);"
        " border-bottom-color: palette(highlight); }"));
}

inline void button(QPushButton *button, bool primary = false)
{
    button->setMinimumHeight(qMax(34, button->fontMetrics().height() + 14));
    const auto normal = primary
        ? QStringLiteral("background: palette(highlight); color: palette(highlighted-text);"
                         "border: 1px solid palette(highlight); font-weight: 600;")
        : QStringLiteral("background: palette(alternate-base); border: 1px solid palette(midlight);");
    const auto disabled = button->palette().color(QPalette::Disabled, QPalette::ButtonText).name();
    button->setStyleSheet(QStringLiteral(
        "QPushButton { padding: 3px 12px; border-radius: 7px; %1 }"
        "QPushButton:focus, QPushButton:hover { border: 1px solid palette(window-text); }"
        "QPushButton:pressed { background: palette(base); color: palette(text); }"
        "QPushButton:disabled { background: palette(window); color: %2; }").arg(normal, disabled));
}

inline void finish(QDialogButtonBox *buttons)
{
    auto *save = buttons->button(QDialogButtonBox::Save);
    auto *cancel = buttons->button(QDialogButtonBox::Cancel);
    save->setIcon(WorkspaceIcons::icon(WorkspaceIcons::Glyph::Save));
    cancel->setIcon(WorkspaceIcons::icon(WorkspaceIcons::Glyph::Close));
    save->setMinimumWidth(84);
    cancel->setMinimumWidth(76);
    button(save, true);
    button(cancel);
}

inline void fields(QWidget *root)
{
    for (auto *edit : root->findChildren<QLineEdit *>()) {
        if (qobject_cast<QComboBox *>(edit->parentWidget())) continue;
        WorkspaceChrome::field(edit);
        edit->setMinimumHeight(qMax(34, edit->fontMetrics().height() + 12));
    }
    for (auto *combo : root->findChildren<QComboBox *>()) {
        combo->setMinimumHeight(qMax(34, combo->fontMetrics().height() + 12));
        combo->setStyleSheet(QStringLiteral(
            "QComboBox { border: 1px solid palette(midlight); border-radius: 8px;"
            " padding: 3px 7px; background: palette(alternate-base); }"
            "QComboBox:focus, QComboBox:hover { border-color: palette(highlight); }"
            "QComboBox::drop-down { border: none; width: 28px; }"
            "QComboBox::down-arrow { width: 0px; height: 0px; image: none; }"));
    }
}
} // namespace DialogChrome
