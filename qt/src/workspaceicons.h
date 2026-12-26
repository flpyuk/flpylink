#pragma once

#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>

// A small, theme-aware vector vocabulary for the native workspace. No icon
// pack, emoji font, or raster scaled from a historical desktop theme required.
namespace WorkspaceIcons {
enum class Glyph {
    Terminal, Folder, Desktop, Cloud, Grid, Tag, Star, Search, Sort, Refresh,
    Menu, Settings, Edit, Connect, Files, Undo, Save, Upload, Download, Replace,
    Columns, Rows, Back, Forward, Up, Home, Copy, Document, Shield, Close,
    Activity, Processes, Ports
};

inline void draw(QPainter &p, const QRectF &bounds, Glyph glyph, QColor color)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(bounds.left(), bounds.top());
    p.scale(bounds.width() / 24., bounds.height() / 24.);
    p.setPen(QPen(color, 1.75, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    const auto line = [&p](int x1, int y1, int x2, int y2) { p.drawLine(x1, y1, x2, y2); };
    const auto rect = [&p](int x, int y, int w, int h, qreal r = 2) {
        p.drawRoundedRect(QRectF(x, y, w, h), r, r);
    };
    QPainterPath path;
    switch (glyph) {
    case Glyph::Activity:
        line(2, 12, 6, 12); line(6, 12, 9, 4); line(9, 4, 14, 20);
        line(14, 20, 17, 12); line(17, 12, 22, 12); break;
    case Glyph::Processes:
        rect(3, 3, 18, 18); line(7, 16, 7, 12); line(12, 16, 12, 7); line(17, 16, 17, 10); break;
    case Glyph::Ports:
        rect(2, 5, 5, 5, 1); rect(17, 14, 5, 5, 1);
        line(7, 7, 21, 7); line(17, 3, 21, 7); line(17, 11, 21, 7);
        line(3, 17, 17, 17); line(3, 17, 7, 13); line(3, 17, 7, 21); break;
    case Glyph::Columns:
        rect(2, 4, 20, 16, 3); line(12, 4, 12, 20); break;
    case Glyph::Rows:
        rect(2, 4, 20, 16, 3); line(2, 12, 22, 12); break;
    case Glyph::Back:
        line(15, 5, 8, 12); line(8, 12, 15, 19); break;
    case Glyph::Forward:
        line(9, 5, 16, 12); line(16, 12, 9, 19); break;
    case Glyph::Up:
        line(12, 20, 12, 4); line(5, 11, 12, 4); line(19, 11, 12, 4); break;
    case Glyph::Home:
        line(2, 11, 12, 3); line(12, 3, 22, 11);
        line(5, 9, 5, 21); line(19, 9, 19, 21); line(5, 21, 19, 21);
        line(10, 21, 10, 14); line(10, 14, 14, 14); line(14, 14, 14, 21); break;
    case Glyph::Copy:
        rect(8, 8, 13, 13); line(15, 4, 4, 4); line(4, 4, 4, 15); break;
    case Glyph::Document:
        path.moveTo(5, 2); path.lineTo(14, 2); path.lineTo(19, 7);
        path.lineTo(19, 22); path.lineTo(5, 22); path.closeSubpath(); p.drawPath(path);
        line(14, 2, 14, 7); line(14, 7, 19, 7);
        line(9, 12, 15, 12); line(9, 16, 13, 16); break;
    case Glyph::Shield:
        path.moveTo(12, 2); path.lineTo(3, 6); path.lineTo(3, 11);
        path.quadTo(4, 18, 12, 22); path.quadTo(20, 18, 21, 11);
        path.lineTo(21, 6); path.closeSubpath(); p.drawPath(path);
        line(8, 12, 11, 15); line(11, 15, 16, 9); break;
    case Glyph::Close:
        line(6, 6, 18, 18); line(6, 18, 18, 6); break;
    case Glyph::Terminal:
        rect(2, 4, 20, 16, 3);
        line(6, 9, 9, 12); line(9, 12, 6, 15); line(12, 15, 17, 15);
        break;
    case Glyph::Folder:
    case Glyph::Files:
        path.moveTo(2, 7); path.quadTo(2, 4, 5, 4); path.lineTo(9, 4);
        path.lineTo(12, 7); path.lineTo(19, 7); path.quadTo(22, 7, 22, 10);
        path.lineTo(22, 17); path.quadTo(22, 20, 19, 20);
        path.lineTo(5, 20); path.quadTo(2, 20, 2, 17); path.closeSubpath();
        p.drawPath(path);
        if (glyph == Glyph::Files) { line(2, 10, 22, 10); line(7, 15, 12, 15); }
        break;
    case Glyph::Desktop:
        rect(2, 3, 20, 14); line(12, 17, 12, 21); line(8, 21, 16, 21); break;
    case Glyph::Cloud:
        path.moveTo(7, 19); path.cubicTo(0, 19, 0, 9, 6, 9);
        path.cubicTo(8, 2, 18, 3, 18, 10); path.cubicTo(24, 10, 24, 19, 18, 19);
        path.closeSubpath(); p.drawPath(path); break;
    case Glyph::Grid:
        for (int x : {3, 14}) for (int y : {3, 14}) rect(x, y, 7, 7, 1.5);
        break;
    case Glyph::Tag:
        path.moveTo(3, 4); path.lineTo(12, 4); path.lineTo(21, 13);
        path.lineTo(13, 21); path.lineTo(3, 11); path.closeSubpath();
        p.drawPath(path); p.drawEllipse(QPointF(8, 9), 1.2, 1.2); break;
    case Glyph::Star:
        p.drawPolygon(QPolygonF{{12, 2}, {15, 8.5}, {22, 9.5}, {17, 14.5}, {18, 21.5},
                                {12, 18}, {6, 21.5}, {7, 14.5}, {2, 9.5}, {9, 8.5}});
        break;
    case Glyph::Search:
        p.drawEllipse(QPointF(10.5, 10.5), 7.25, 7.25); line(16, 16, 21, 21); break;
    case Glyph::Sort:
        line(4, 6, 20, 6); line(4, 12, 15, 12); line(4, 18, 10, 18); break;
    case Glyph::Refresh:
        p.drawArc(QRectF(4, 4, 16, 16), 42 * 16, 280 * 16);
        line(19, 3, 19, 9); line(19, 9, 13, 9); break;
    case Glyph::Menu:
        for (int y : {6, 12, 18}) line(3, y, 21, y);
        break;
    case Glyph::Settings:
        line(3, 7, 6, 7); line(12, 7, 21, 7); p.drawEllipse(QPointF(9, 7), 3, 3);
        line(3, 17, 12, 17); line(18, 17, 21, 17); p.drawEllipse(QPointF(15, 17), 3, 3);
        break;
    case Glyph::Edit:
        p.drawPolygon(QPolygonF{{4, 16}, {17, 3}, {21, 7}, {8, 20}, {3, 21}});
        line(14, 6, 18, 10); break;
    case Glyph::Connect:
        line(3, 12, 20, 12); line(14, 6, 20, 12); line(14, 18, 20, 12); break;
    case Glyph::Undo:
        line(4, 5, 4, 11); line(4, 11, 10, 11);
        path.moveTo(4, 11); path.cubicTo(13, -1, 25, 10, 19, 17);
        path.quadTo(17, 20, 9, 19); p.drawPath(path); break;
    case Glyph::Save:
        rect(3, 3, 18, 18); rect(7, 3, 9, 6, 1); rect(7, 14, 10, 7, 1); break;
    case Glyph::Upload:
    case Glyph::Download:
        if (glyph == Glyph::Upload) {
            line(12, 16, 12, 3); line(7, 8, 12, 3); line(17, 8, 12, 3);
        } else {
            line(12, 3, 12, 16); line(7, 11, 12, 16); line(17, 11, 12, 16);
        }
        line(3, 16, 3, 20); line(3, 20, 21, 20); line(21, 20, 21, 16); break;
    case Glyph::Replace:
        line(4, 7, 20, 7); line(16, 3, 20, 7); line(16, 11, 20, 7);
        line(4, 17, 20, 17); line(4, 17, 8, 13); line(4, 17, 8, 21); break;
    }
    p.restore();
}

class Engine final : public QIconEngine {
public:
    explicit Engine(Glyph glyph) : m_glyph(glyph) {}
    QIconEngine *clone() const override { return new Engine(m_glyph); }
    void paint(QPainter *p, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
    {
        const auto role = mode == QIcon::Selected ? QPalette::HighlightedText
                          : state == QIcon::On ? QPalette::Highlight : QPalette::WindowText;
        auto ink = QApplication::palette().color(QPalette::Active, role);
        // Some dark themes still ship the light theme's near-black disabled
        // text. Dim the active ink instead of making navigation disappear.
        if (mode == QIcon::Disabled) ink.setAlpha(110);
        draw(*p, rect, m_glyph, ink);
    }
    QPixmap pixmap(const QSize &s, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap result(s);
        result.fill(Qt::transparent);
        QPainter p(&result);
        paint(&p, result.rect(), mode, state);
        return result;
    }
private:
    Glyph m_glyph;
};

inline QIcon icon(Glyph glyph) { return QIcon(new Engine(glyph)); }
} // namespace WorkspaceIcons
