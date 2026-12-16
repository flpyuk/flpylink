#pragma once
#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QTemporaryDir>

namespace DialogFixture {
// A test must never clear a desktop clipboard or read a real profile.
inline void isolate(const QTemporaryDir &scratch)
{
    qputenv("HOME", scratch.path().toUtf8());
    qputenv("CFFIXED_USER_HOME", scratch.path().toUtf8());
    qputenv("XDG_DATA_HOME", scratch.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", scratch.path().toUtf8());
    qputenv("XDG_CACHE_HOME", scratch.path().toUtf8());
    qputenv("QT_QPA_PLATFORM", "offscreen");
}

inline void setStyle(QApplication &app, int pointSize, bool dark)
{
    if (pointSize > 0) {
        QFont font = app.font();
        font.setPointSize(pointSize);
        app.setFont(font);
    }
    if (dark) {
        QPalette colors(QColor(48, 51, 56));
        colors.setColor(QPalette::Base, QColor(35, 38, 42));
        colors.setColor(QPalette::AlternateBase, QColor(56, 61, 68));
        colors.setColor(QPalette::Highlight, QColor(82, 166, 218));
        colors.setColor(QPalette::HighlightedText, Qt::black);
        colors.setColor(QPalette::Disabled, QPalette::Text, QColor(164, 170, 179));
        colors.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(164, 170, 179));
        app.setPalette(colors);
    }
}
} // namespace DialogFixture
