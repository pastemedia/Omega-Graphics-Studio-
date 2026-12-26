// SPDX-License-Identifier: GPL-3.0-or-later
#include "studio_icons.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>

namespace omega::ui {

QIcon make_tool_icon(const QString& key) {
    QPixmap pm(24, 24);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor stroke(224, 230, 240);
    const QColor accent(96, 165, 250);
    p.setPen(QPen(stroke, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    if (key == QStringLiteral("move")) {
        QPainterPath arrow;
        arrow.moveTo(6, 3);
        arrow.lineTo(18, 13);
        arrow.lineTo(12, 13.5);
        arrow.lineTo(14.5, 20);
        arrow.lineTo(11.5, 21);
        arrow.lineTo(9, 14.5);
        arrow.lineTo(5.5, 18);
        arrow.closeSubpath();
        p.fillPath(arrow, stroke);
    } else if (key == QStringLiteral("brush")) {
        p.drawLine(QPointF(19, 5), QPointF(10, 14));
        QPainterPath tip;
        tip.moveTo(10, 14);
        tip.cubicTo(7, 13, 4, 16, 4, 20);
        tip.cubicTo(8, 20, 11, 17, 10, 14);
        p.fillPath(tip, accent);
    } else if (key == QStringLiteral("eraser")) {
        p.save();
        p.translate(12, 12);
        p.rotate(-35);
        p.drawRoundedRect(QRectF(-7, -4, 14, 8), 2, 2);
        p.fillRect(QRectF(-7, -4, 6, 8), QColor(248, 113, 113, 190));
        p.restore();
    } else if (key == QStringLiteral("clone")) {
        p.drawEllipse(QPointF(8.5, 13), 4.5, 4.5);
        p.setPen(QPen(accent, 1.8, Qt::SolidLine, Qt::RoundCap));
        p.drawEllipse(QPointF(15.5, 11), 4.5, 4.5);
    } else if (key == QStringLiteral("heal")) {
        p.save();
        p.translate(12, 12);
        p.rotate(-45);
        p.drawRoundedRect(QRectF(-8, -3.5, 16, 7), 3.5, 3.5);
        p.drawLine(QPointF(-3, -3.5), QPointF(-3, 3.5));
        p.drawLine(QPointF(3, -3.5), QPointF(3, 3.5));
        p.restore();
    } else if (key == QStringLiteral("select_rect")) {
        p.setPen(QPen(stroke, 1.7, Qt::DashLine));
        p.drawRect(QRectF(4.5, 5.5, 15, 13));
    } else if (key == QStringLiteral("select_ellipse")) {
        p.setPen(QPen(stroke, 1.7, Qt::DashLine));
        p.drawEllipse(QRectF(4, 5.5, 16, 13));
    } else if (key == QStringLiteral("wand")) {
        p.drawLine(QPointF(5, 19), QPointF(15, 9));
        p.setPen(QPen(accent, 1.8, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(17, 4), QPointF(17, 8));
        p.drawLine(QPointF(15, 6), QPointF(19, 6));
        p.drawPoint(QPointF(20, 10));
        p.drawPoint(QPointF(12, 5));
    } else if (key == QStringLiteral("pen")) {
        QPainterPath nib;
        nib.moveTo(12, 3);
        nib.lineTo(18, 12);
        nib.lineTo(14.5, 20);
        nib.lineTo(9.5, 20);
        nib.lineTo(6, 12);
        nib.closeSubpath();
        p.drawPath(nib);
        p.drawLine(QPointF(12, 3), QPointF(12, 11));
        p.setBrush(accent);
        p.drawEllipse(QPointF(12, 12), 1.8, 1.8);
    } else if (key == QStringLiteral("node")) {
        p.drawLine(QPointF(4, 17), QPointF(20, 7));
        p.setBrush(accent);
        p.drawRect(QRectF(9.5, 9.5, 5, 5));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(5, 16.5), 1.8, 1.8);
        p.drawEllipse(QPointF(19, 7.5), 1.8, 1.8);
    } else if (key == QStringLiteral("shape")) {
        p.drawRect(QRectF(4.5, 5, 10, 10));
        p.setBrush(QColor(96, 165, 250, 170));
        p.drawEllipse(QRectF(10, 10, 9.5, 9.5));
    } else if (key == QStringLiteral("text")) {
        p.drawLine(QPointF(5, 6), QPointF(19, 6));
        p.drawLine(QPointF(12, 6), QPointF(12, 19));
        p.drawLine(QPointF(9, 19), QPointF(15, 19));
    } else if (key == QStringLiteral("crop")) {
        p.drawLine(QPointF(7, 3), QPointF(7, 17));
        p.drawLine(QPointF(7, 17), QPointF(21, 17));
        p.drawLine(QPointF(3, 7), QPointF(17, 7));
        p.drawLine(QPointF(17, 7), QPointF(17, 21));
    } else if (key == QStringLiteral("hand")) {
        p.drawRoundedRect(QRectF(7, 10, 10, 10), 4, 4);
        p.drawLine(QPointF(9, 10), QPointF(9, 5));
        p.drawLine(QPointF(12, 10), QPointF(12, 4));
        p.drawLine(QPointF(15, 10), QPointF(15, 5));
    } else if (key == QStringLiteral("zoom")) {
        p.drawEllipse(QPointF(10.5, 10.5), 6, 6);
        p.drawLine(QPointF(15, 15), QPointF(20, 20));
    } else if (key == QStringLiteral("photo")) {
        p.drawRoundedRect(QRectF(3, 6, 18, 13), 2.5, 2.5);
        p.drawEllipse(QPointF(12, 12.5), 3.5, 3.5);
    } else if (key == QStringLiteral("develop")) {
        p.drawLine(QPointF(5, 7), QPointF(19, 7));
        p.drawLine(QPointF(5, 12), QPointF(19, 12));
        p.drawLine(QPointF(5, 17), QPointF(19, 17));
        p.setBrush(accent);
        p.drawEllipse(QPointF(9, 7), 2.0, 2.0);
        p.drawEllipse(QPointF(15, 12), 2.0, 2.0);
        p.drawEllipse(QPointF(11, 17), 2.0, 2.0);
    } else if (key == QStringLiteral("vector")) {
        QPainterPath bez;
        bez.moveTo(4, 18);
        bez.cubicTo(8, 3, 16, 21, 20, 6);
        p.drawPath(bez);
        p.setBrush(accent);
        p.drawEllipse(QPointF(4, 18), 2, 2);
        p.drawEllipse(QPointF(20, 6), 2, 2);
    } else if (key == QStringLiteral("prepress")) {
        p.drawRect(QRectF(5, 4, 14, 16));
        p.setPen(QPen(accent, 1.5));
        p.drawLine(QPointF(2, 4), QPointF(4, 4));
        p.drawLine(QPointF(20, 4), QPointF(22, 4));
        p.drawLine(QPointF(2, 20), QPointF(4, 20));
        p.drawLine(QPointF(20, 20), QPointF(22, 20));
    }

    return QIcon(pm);
}

} // namespace omega::ui
