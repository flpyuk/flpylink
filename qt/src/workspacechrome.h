#pragma once

#include <QApplication>
#include <QLineEdit>
#include <QScrollBar>
#include <QStyle>
#include <QToolBar>

// Styles are scoped to chrome only. In particular no terminal color, menu,
// clipboard, dialog, or native platform-wide style is replaced.
namespace WorkspaceChrome {
// Keep native platform/desktop scrollbars. On Qt's plain Fusion fallback
// only, replace the beveled end buttons with a thumb inside the original hit
// area. Apply to the bar itself, never to the terminal or its viewport.
inline void scrollBar(QScrollBar *bar)
{
    if (!bar || QApplication::style()->name().compare(QStringLiteral("fusion"), Qt::CaseInsensitive))
        return;
    bar->setStyleSheet(QStringLiteral(
        "QScrollBar { background: transparent; border: 0px; margin: 0px; }"
        "QScrollBar:vertical { width: 14px; } QScrollBar:horizontal { height: 14px; }"
        "QScrollBar::handle { background: #808995; border-radius: 3px; }"
        "QScrollBar::handle:disabled { background: transparent; }"
        "QScrollBar::handle:vertical { min-height: 28px; margin: 2px 4px; }"
        "QScrollBar::handle:horizontal { min-width: 28px; margin: 4px 2px; }"
        "QScrollBar::handle:hover, QScrollBar::handle:pressed { background: palette(highlight); }"
        "QScrollBar::add-line, QScrollBar::sub-line { height: 0px; width: 0px; border: 0px; }"
        "QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }"));
}

inline void toolbar(QToolBar *bar)
{
    bar->setStyleSheet(QStringLiteral(
        "QToolBar { border: none; background: palette(base); padding: 3px; spacing: 3px; }"
        "QToolBar::separator { width: 1px; margin: 6px 3px; background: palette(midlight); }"
        "QToolButton { border: 1px solid transparent; border-radius: 6px; padding: 5px 6px; }"
        "QToolButton:hover { background: palette(alternate-base); border-color: palette(midlight); }"
        "QToolButton:checked, QToolButton:pressed { background: palette(alternate-base); border-color: palette(highlight); }"
        "QToolButton:focus { border-color: palette(highlight); }"));
}

inline void field(QLineEdit *edit)
{
    edit->setStyleSheet(QStringLiteral(
        "QLineEdit { border: 1px solid palette(midlight); border-radius: 8px;"
        " background: palette(alternate-base); padding: 3px 6px; }"
        "QLineEdit:focus { border-color: palette(highlight); background: palette(base); }"));
}
} // namespace WorkspaceChrome
