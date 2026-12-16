#pragma once

#include <QLineEdit>
#include <QToolBar>

// Styles are scoped to chrome only. In particular no terminal color, menu,
// clipboard, dialog, or native platform-wide style is replaced.
namespace WorkspaceChrome {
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
