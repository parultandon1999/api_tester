#include "ui/fluent_icons.hpp"
#include "ui/theme.hpp"

#include <QGuiApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QScreen>

namespace ui {

namespace {

void drawGlyph(QPainter& p, const QString& name, const QColor& col) {
    // Draw in normalized 24x24 coordinate space
    QPen pen(col, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    if (name == QLatin1String("back")) {
        p.drawLine(QPointF(19, 12), QPointF(5, 12));
        p.drawLine(QPointF(11, 6), QPointF(5, 12));
        p.drawLine(QPointF(11, 18), QPointF(5, 12));
    } else if (name == QLatin1String("forward")) {
        p.drawLine(QPointF(5, 12), QPointF(19, 12));
        p.drawLine(QPointF(13, 6), QPointF(19, 12));
        p.drawLine(QPointF(13, 18), QPointF(19, 12));
    } else if (name == QLatin1String("reload")) {
        p.drawArc(QRectF(4.5, 4.5, 15, 15), 40 * 16, 290 * 16);
        p.drawLine(QPointF(17.5, 4.5), QPointF(18.5, 9.0));
        p.drawLine(QPointF(18.5, 9.0), QPointF(14.0, 9.2));
    } else if (name == QLatin1String("home")) {
        QPainterPath roof;
        roof.moveTo(3.5, 11.2);
        roof.lineTo(12.0, 4.0);
        roof.lineTo(20.5, 11.2);
        p.drawPath(roof);
        QPainterPath body;
        body.moveTo(6.0, 10.5);
        body.lineTo(6.0, 19.5);
        body.lineTo(18.0, 19.5);
        body.lineTo(18.0, 10.5);
        p.drawPath(body);
        p.drawRect(QRectF(10.0, 13.5, 4.0, 6.0));
    } else if (name == QLatin1String("plus")) {
        p.drawLine(QPointF(12, 5), QPointF(12, 19));
        p.drawLine(QPointF(5, 12), QPointF(19, 12));
    } else if (name == QLatin1String("close")) {
        p.drawLine(QPointF(6.5, 6.5), QPointF(17.5, 17.5));
        p.drawLine(QPointF(17.5, 6.5), QPointF(6.5, 17.5));
    } else if (name == QLatin1String("more")) {
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawEllipse(QPointF(5.5, 12), 1.6, 1.6);
        p.drawEllipse(QPointF(12.0, 12), 1.6, 1.6);
        p.drawEllipse(QPointF(18.5, 12), 1.6, 1.6);
    } else if (name == QLatin1String("star") || name == QLatin1String("star-filled")) {
        QPainterPath s;
        const QPointF pts[] = {
            {12, 3.2}, {14.7, 8.8}, {20.9, 9.6}, {16.4, 13.9}, {17.5, 20.1},
            {12, 17.1}, {6.5, 20.1}, {7.6, 13.9}, {3.1, 9.6}, {9.3, 8.8}
        };
        s.moveTo(pts[0]);
        for (int i = 1; i < 10; ++i) s.lineTo(pts[i]);
        s.closeSubpath();
        if (name == QLatin1String("star-filled")) p.setBrush(col);
        p.drawPath(s);
    } else if (name == QLatin1String("search")) {
        p.drawEllipse(QPointF(10.5, 10.5), 6.0, 6.0);
        p.drawLine(QPointF(15.0, 15.0), QPointF(20.0, 20.0));
    } else if (name == QLatin1String("settings")) {
        p.drawEllipse(QPointF(12, 12), 3.2, 3.2);
        p.drawEllipse(QPointF(12, 12), 6.8, 6.8);
        for (int i = 0; i < 8; ++i) {
            const double ang = i * 3.14159265 / 4.0;
            const double x1 = 12 + 6.9 * std::cos(ang);
            const double y1 = 12 + 6.9 * std::sin(ang);
            const double x2 = 12 + 9.4 * std::cos(ang);
            const double y2 = 12 + 9.4 * std::sin(ang);
            p.drawLine(QPointF(x1, y1), QPointF(x2, y2));
        }
    } else if (name == QLatin1String("collections") || name == QLatin1String("folder")) {
        QPainterPath f;
        f.moveTo(3.5, 7.0);
        f.lineTo(9.5, 7.0);
        f.lineTo(11.5, 9.2);
        f.lineTo(20.5, 9.2);
        f.lineTo(20.5, 18.5);
        f.lineTo(3.5, 18.5);
        f.closeSubpath();
        p.drawPath(f);
    } else if (name == QLatin1String("history")) {
        p.drawArc(QRectF(4.5, 4.5, 15, 15), 35 * 16, 290 * 16);
        p.drawLine(QPointF(12, 8.2), QPointF(12, 12.5));
        p.drawLine(QPointF(12, 12.5), QPointF(15.2, 14.3));
        p.drawLine(QPointF(4.5, 6.0), QPointF(4.5, 10.0));
        p.drawLine(QPointF(4.5, 10.0), QPointF(8.5, 10.0));
    } else if (name == QLatin1String("env")) {
        // Sliders / layers
        p.drawLine(QPointF(4, 7), QPointF(20, 7));
        p.drawLine(QPointF(4, 12), QPointF(20, 12));
        p.drawLine(QPointF(4, 17), QPointF(20, 17));
        p.setBrush(col);
        p.drawEllipse(QPointF(8.5, 7), 1.8, 1.8);
        p.drawEllipse(QPointF(15.5, 12), 1.8, 1.8);
        p.drawEllipse(QPointF(10.5, 17), 1.8, 1.8);
    } else if (name == QLatin1String("cookie")) {
        p.drawEllipse(QPointF(12, 12), 8.2, 8.2);
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawEllipse(QPointF(9.0, 9.5), 1.3, 1.3);
        p.drawEllipse(QPointF(14.5, 9.8), 1.1, 1.1);
        p.drawEllipse(QPointF(11.0, 15.0), 1.4, 1.4);
        p.drawEllipse(QPointF(15.5, 14.2), 1.0, 1.0);
    } else if (name == QLatin1String("websocket")) {
        // Plug / lightning socket
        p.drawLine(QPointF(7, 4.5), QPointF(7, 9.5));
        p.drawLine(QPointF(17, 4.5), QPointF(17, 9.5));
        p.drawRoundedRect(QRectF(4.5, 9.5, 15, 5.5), 2.5, 2.5);
        p.drawLine(QPointF(12, 15), QPointF(12, 20));
    } else if (name == QLatin1String("globe")) {
        p.drawEllipse(QPointF(12, 12), 8.2, 8.2);
        p.drawEllipse(QPointF(12, 12), 3.6, 8.2);
        p.drawLine(QPointF(4.2, 9.5), QPointF(19.8, 9.5));
        p.drawLine(QPointF(4.2, 14.5), QPointF(19.8, 14.5));
    } else if (name == QLatin1String("send")) {
        QPainterPath s;
        s.moveTo(4.0, 4.5);
        s.lineTo(20.5, 12.0);
        s.lineTo(4.0, 19.5);
        s.lineTo(7.5, 12.0);
        s.closeSubpath();
        p.drawPath(s);
        p.drawLine(QPointF(7.5, 12.0), QPointF(16.0, 12.0));
    } else if (name == QLatin1String("save")) {
        QPainterPath f;
        f.moveTo(5, 4.5);
        f.lineTo(16.5, 4.5);
        f.lineTo(19.5, 7.5);
        f.lineTo(19.5, 19.5);
        f.lineTo(5, 19.5);
        f.closeSubpath();
        p.drawPath(f);
        p.drawRect(QRectF(8.2, 4.5, 6.6, 4.8));
        p.drawRect(QRectF(8.0, 13.5, 8.0, 6.0));
    } else if (name == QLatin1String("server")) {
        p.drawRoundedRect(QRectF(4.0, 4.5, 16.0, 6.2), 1.8, 1.8);
        p.drawRoundedRect(QRectF(4.0, 13.3, 16.0, 6.2), 1.8, 1.8);
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawEllipse(QPointF(7.6, 7.6), 1.1, 1.1);
        p.drawEllipse(QPointF(7.6, 16.4), 1.1, 1.1);
    } else if (name == QLatin1String("code")) {
        p.drawLine(QPointF(8.5, 7.5), QPointF(4.0, 12.0));
        p.drawLine(QPointF(4.0, 12.0), QPointF(8.5, 16.5));
        p.drawLine(QPointF(15.5, 7.5), QPointF(20.0, 12.0));
        p.drawLine(QPointF(20.0, 12.0), QPointF(15.5, 16.5));
        p.drawLine(QPointF(13.2, 5.5), QPointF(10.8, 18.5));
    } else if (name == QLatin1String("layout")) {
        p.drawRoundedRect(QRectF(3.5, 4.5, 17, 15), 2.5, 2.5);
        p.drawLine(QPointF(12, 4.5), QPointF(12, 19.5));
    } else if (name == QLatin1String("play")) {
        QPainterPath tri;
        tri.moveTo(7.5, 5.0);
        tri.lineTo(18.5, 12.0);
        tri.lineTo(7.5, 19.0);
        tri.closeSubpath();
        p.drawPath(tri);
    } else if (name == QLatin1String("terminal")) {
        p.drawRoundedRect(QRectF(3.5, 5.0, 17, 14), 2.5, 2.5);
        p.drawLine(QPointF(7.5, 9.5), QPointF(10.5, 12.0));
        p.drawLine(QPointF(10.5, 12.0), QPointF(7.5, 14.5));
        p.drawLine(QPointF(12.5, 14.5), QPointF(16.5, 14.5));
    } else if (name == QLatin1String("chevron-up")) {
        p.drawLine(QPointF(6.5, 14.5), QPointF(12.0, 9.0));
        p.drawLine(QPointF(12.0, 9.0), QPointF(17.5, 14.5));
    } else if (name == QLatin1String("chevron-down")) {
        p.drawLine(QPointF(6.5, 9.5), QPointF(12.0, 15.0));
        p.drawLine(QPointF(12.0, 15.0), QPointF(17.5, 9.5));
    } else if (name == QLatin1String("popout")) {
        p.drawLine(QPointF(13.5, 4.5), QPointF(19.5, 4.5));
        p.drawLine(QPointF(19.5, 4.5), QPointF(19.5, 10.5));
        p.drawLine(QPointF(19.5, 4.5), QPointF(11.0, 13.0));
        QPainterPath box;
        box.moveTo(11.0, 6.5);
        box.lineTo(5.0, 6.5);
        box.lineTo(5.0, 19.0);
        box.lineTo(17.5, 19.0);
        box.lineTo(17.5, 13.0);
        p.drawPath(box);
    } else if (name == QLatin1String("fullscreen")) {
        p.drawLine(QPointF(4.5, 9.0), QPointF(4.5, 4.5));
        p.drawLine(QPointF(4.5, 4.5), QPointF(9.0, 4.5));
        p.drawLine(QPointF(15.0, 4.5), QPointF(19.5, 4.5));
        p.drawLine(QPointF(19.5, 4.5), QPointF(19.5, 9.0));
        p.drawLine(QPointF(4.5, 15.0), QPointF(4.5, 19.5));
        p.drawLine(QPointF(4.5, 19.5), QPointF(9.0, 19.5));
        p.drawLine(QPointF(19.5, 15.0), QPointF(19.5, 19.5));
        p.drawLine(QPointF(19.5, 19.5), QPointF(15.0, 19.5));
    } else if (name == QLatin1String("download")) {
        p.drawLine(QPointF(12, 4.5), QPointF(12, 15.0));
        p.drawLine(QPointF(7.5, 10.5), QPointF(12, 15.0));
        p.drawLine(QPointF(16.5, 10.5), QPointF(12, 15.0));
        p.drawLine(QPointF(5.0, 19.0), QPointF(19.0, 19.0));
    } else if (name == QLatin1String("palette")) {
        p.drawEllipse(QPointF(12, 12), 8.2, 8.2);
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawEllipse(QPointF(9.0, 9.5), 1.4, 1.4);
        p.drawEllipse(QPointF(14.5, 9.0), 1.4, 1.4);
        p.drawEllipse(QPointF(8.5, 14.2), 1.4, 1.4);
        p.drawEllipse(QPointF(14.8, 14.8), 1.8, 1.8);
    } else if (name == QLatin1String("shield")) {
        QPainterPath sh;
        sh.moveTo(12, 3.8);
        sh.lineTo(19.0, 6.8);
        sh.lineTo(19.0, 12.2);
        sh.quadTo(19.0, 17.5, 12.0, 20.5);
        sh.quadTo(5.0, 17.5, 5.0, 12.2);
        sh.lineTo(5.0, 6.8);
        sh.closeSubpath();
        p.drawPath(sh);
    } else if (name == QLatin1String("bolt")) {
        QPainterPath b;
        b.moveTo(13.2, 3.5);
        b.lineTo(5.5, 13.0);
        b.lineTo(11.5, 13.0);
        b.lineTo(10.8, 20.5);
        b.lineTo(18.5, 11.0);
        b.lineTo(12.5, 11.0);
        b.closeSubpath();
        p.drawPath(b);
    } else if (name == QLatin1String("copy")) {
        p.drawRoundedRect(QRectF(8.5, 8.5, 11.0, 11.5), 2.0, 2.0);
        QPainterPath back;
        back.moveTo(15.5, 8.5);
        back.lineTo(15.5, 5.0);
        back.lineTo(5.0, 5.0);
        back.lineTo(5.0, 16.0);
        back.lineTo(8.5, 16.0);
        p.drawPath(back);
    } else if (name == QLatin1String("pin")) {
        p.drawLine(QPointF(8.5, 5.0), QPointF(15.5, 5.0));
        p.drawLine(QPointF(9.5, 5.0), QPointF(9.0, 11.5));
        p.drawLine(QPointF(14.5, 5.0), QPointF(15.0, 11.5));
        p.drawLine(QPointF(6.5, 11.5), QPointF(17.5, 11.5));
        p.drawLine(QPointF(12.0, 11.5), QPointF(12.0, 19.5));
    } else if (name == QLatin1String("sun")) {
        p.drawEllipse(QPointF(12, 12), 4.0, 4.0);
        for (int i = 0; i < 8; ++i) {
            const double ang = i * 3.14159265 / 4.0;
            p.drawLine(QPointF(12 + 6.5 * std::cos(ang), 12 + 6.5 * std::sin(ang)),
                       QPointF(12 + 8.8 * std::cos(ang), 12 + 8.8 * std::sin(ang)));
        }
    } else if (name == QLatin1String("moon")) {
        QPainterPath m;
        m.moveTo(15.8, 4.5);
        m.arcTo(QRectF(4.5, 4.5, 15, 15), 60, 235);
        m.quadTo(QPointF(10.5, 13.5), QPointF(15.8, 4.5));
        p.drawPath(m);
    } else if (name == QLatin1String("keyboard")) {
        p.drawRoundedRect(QRectF(3.0, 6.5, 18.0, 11.0), 2.2, 2.2);
        p.drawLine(QPointF(7.0, 14.0), QPointF(17.0, 14.0));
        p.drawPoint(QPointF(7.0, 10.5));
        p.drawPoint(QPointF(10.3, 10.5));
        p.drawPoint(QPointF(13.7, 10.5));
        p.drawPoint(QPointF(17.0, 10.5));
    } else if (name == QLatin1String("sliders")) {
        p.drawLine(QPointF(4, 7), QPointF(20, 7));
        p.drawLine(QPointF(4, 17), QPointF(20, 17));
        p.setBrush(col);
        p.drawEllipse(QPointF(9, 7), 2.0, 2.0);
        p.drawEllipse(QPointF(15, 17), 2.0, 2.0);
    } else if (name == QLatin1String("minus")) {
        p.drawLine(QPointF(5.5, 12), QPointF(18.5, 12));
    } else if (name == QLatin1String("menu")) {
        p.drawLine(QPointF(4.0, 6.5), QPointF(20.0, 6.5));
        p.drawLine(QPointF(4.0, 12.0), QPointF(20.0, 12.0));
        p.drawLine(QPointF(4.0, 17.5), QPointF(20.0, 17.5));
    } else if (name == QLatin1String("layers")) {
        QPainterPath t;
        t.moveTo(12, 4); t.lineTo(20, 8.5); t.lineTo(12, 13); t.lineTo(4, 8.5); t.closeSubpath();
        p.drawPath(t);
        p.drawLine(QPointF(4, 12.5), QPointF(12, 17));
        p.drawLine(QPointF(12, 17), QPointF(20, 12.5));
        p.drawLine(QPointF(4, 16.0), QPointF(12, 20.5));
        p.drawLine(QPointF(12, 20.5), QPointF(20, 16.0));
    }
}

} // namespace

QIcon fluentIcon(const QString& name, bool dark, int logicalSize, const QColor& overrideColor) {
    QIcon icon;
    const QColor col = overrideColor.isValid()
        ? overrideColor
        : QColor(theme::colors(dark ? 1 : 0)["text"]);
    for (int dpr : {1, 2}) {
        const int px = logicalSize * dpr;
        QPixmap pm(px, px);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.scale(px / 24.0, px / 24.0);
        drawGlyph(p, name, col);
        p.end();
        pm.setDevicePixelRatio(dpr);
        icon.addPixmap(pm);
    }
    return icon;
}

} // namespace ui
