#include "icondraw.h"

#include <QLinearGradient>
#include <QPainterPath>
#include <QtMath>

namespace {

QPainterPath starPath(qreal cx, qreal cy, qreal outer, qreal inner)
{
    QPainterPath path;
    for (int i = 0; i < 10; ++i) {
        const qreal angle = (-90.0 + i * 36.0) * 3.14159265358979323846 / 180.0;
        const qreal radius = (i % 2 == 0) ? outer : inner;
        const QPointF pt(cx + std::cos(angle) * radius, cy + std::sin(angle) * radius);
        if (i == 0) path.moveTo(pt);
        else path.lineTo(pt);
    }
    path.closeSubpath();
    return path;
}

QPainterPath folderOutlinePath()
{
    QPainterPath path;
    path.moveTo(3.5, 7.8);
    path.quadTo(3.5, 5.2, 6.1, 5.2);
    path.lineTo(9.4, 5.2);
    path.quadTo(10.4, 5.2, 11.1, 6.0);
    path.lineTo(12.3, 7.4);
    path.lineTo(17.9, 7.4);
    path.quadTo(20.5, 7.4, 20.5, 10.0);
    path.lineTo(20.5, 16.8);
    path.quadTo(20.5, 19.4, 17.9, 19.4);
    path.lineTo(6.1, 19.4);
    path.quadTo(3.5, 19.4, 3.5, 16.8);
    path.closeSubpath();
    return path;
}

void drawDot(QPainter &p, const QColor &color, qreal x, qreal y, qreal r)
{
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(color);
    p.drawEllipse(QPointF(x, y), r, r);
    p.restore();
}

} // namespace

void drawIcon(QPainter &p, IconId id, const QRectF &rect, const QColor &color,
              qreal strokeWidth, bool filled)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal side = qMin(rect.width(), rect.height());
    p.translate(rect.center().x() - side / 2.0, rect.center().y() - side / 2.0);
    p.scale(side / 24.0, side / 24.0);
    p.setPen(QPen(color, strokeWidth, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    switch (id) {
    case IconId::Search:
        p.drawEllipse(QPointF(11.0, 11.0), 6.6, 6.6);
        p.drawLine(QPointF(16.2, 16.2), QPointF(20.6, 20.6));
        break;
    case IconId::Plus:
        p.drawLine(QPointF(12.0, 5.0), QPointF(12.0, 19.0));
        p.drawLine(QPointF(5.0, 12.0), QPointF(19.0, 12.0));
        break;
    case IconId::Star: {
        const QPainterPath star = starPath(12.0, 12.4, 8.9, 4.0);
        if (filled) {
            p.setPen(QPen(color, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.setBrush(color);
            p.drawPath(star);
        } else {
            p.drawPath(star);
        }
        break;
    }
    case IconId::Grid: {
        const qreal xs[2] = {4.0, 13.6};
        const qreal ys[2] = {4.0, 13.6};
        for (qreal x : xs) {
            for (qreal y : ys) {
                p.drawRoundedRect(QRectF(x, y, 6.4, 6.4), 1.9, 1.9);
            }
        }
        break;
    }
    case IconId::List:
        for (qreal y : {6.5, 12.0, 17.5}) {
            p.drawLine(QPointF(8.5, y), QPointF(19.5, y));
        }
        drawDot(p, color, 4.4, 6.5, 1.15);
        drawDot(p, color, 4.4, 12.0, 1.15);
        drawDot(p, color, 4.4, 17.5, 1.15);
        break;
    case IconId::Clock:
        p.drawEllipse(QPointF(12.0, 12.0), 8.2, 8.2);
        p.drawLine(QPointF(12.0, 7.4), QPointF(12.0, 12.0));
        p.drawLine(QPointF(12.0, 12.0), QPointF(15.1, 13.9));
        break;
    case IconId::Settings: {
        // Open-end wrench outline (Lucide style, 24x24 coordinate space).
        QPainterPath path;
        path.moveTo(14.7, 6.3);
        path.cubicTo(14.319, 6.689, 14.319, 7.311, 14.7, 7.7);
        path.lineTo(16.3, 9.3);
        path.cubicTo(16.689, 9.681, 17.311, 9.681, 17.7, 9.3);
        path.lineTo(21.47, 5.53);
        path.cubicTo(22.5, 7.805, 22.012, 10.48, 20.246, 12.246);
        path.cubicTo(18.48, 14.012, 15.805, 14.5, 13.53, 13.47);
        path.lineTo(6.62, 20.38);
        path.cubicTo(5.792, 21.208, 4.448, 21.208, 3.62, 20.38);
        path.cubicTo(2.792, 19.552, 2.792, 18.208, 3.62, 17.38);
        path.lineTo(10.53, 10.47);
        path.cubicTo(9.5, 8.195, 9.988, 5.52, 11.754, 3.754);
        path.cubicTo(13.52, 1.988, 16.195, 1.5, 18.47, 2.53);
        path.lineTo(14.71, 6.29);
        path.closeSubpath();
        p.drawPath(path);
        break;
    }
    case IconId::Pin: {
        QPainterPath path;
        path.moveTo(9.2, 4.0);
        path.lineTo(14.8, 4.0);
        path.lineTo(13.9, 9.1);
        path.lineTo(16.8, 12.0);
        path.lineTo(16.8, 13.2);
        path.lineTo(7.2, 13.2);
        path.lineTo(7.2, 12.0);
        path.lineTo(10.1, 9.1);
        path.closeSubpath();
        if (filled) {
            p.save();
            p.setBrush(color);
            p.drawPath(path);
            p.restore();
        } else {
            p.drawPath(path);
        }
        p.drawLine(QPointF(12.0, 13.2), QPointF(12.0, 20.0));
        break;
    }
    case IconId::Minus:
        p.drawLine(QPointF(5.5, 12.0), QPointF(18.5, 12.0));
        break;
    case IconId::Close:
        p.drawLine(QPointF(6.0, 6.0), QPointF(18.0, 18.0));
        p.drawLine(QPointF(18.0, 6.0), QPointF(6.0, 18.0));
        break;
    case IconId::Folder:
        p.drawPath(folderOutlinePath());
        break;
    case IconId::FolderPlus:
        p.drawPath(folderOutlinePath());
        p.drawLine(QPointF(12.0, 11.3), QPointF(12.0, 15.5));
        p.drawLine(QPointF(9.9, 13.4), QPointF(14.1, 13.4));
        break;
    case IconId::FolderSolid: {
        QPainterPath tab;
        tab.addRoundedRect(QRectF(3.8, 4.8, 8.0, 6.0), 2.0, 2.0);
        QPainterPath body;
        body.addRoundedRect(QRectF(3.0, 7.4, 18.0, 11.8), 2.8, 2.8);
        const QPainterPath shape = tab.united(body);
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(shape);
        p.setBrush(QColor(255, 255, 255, 86));
        p.drawRoundedRect(QRectF(4.0, 10.4, 16.0, 1.3), 0.65, 0.65);
        p.restore();
        break;
    }
    case IconId::ChevronDown:
        p.drawLine(QPointF(6.0, 9.2), QPointF(12.0, 15.2));
        p.drawLine(QPointF(12.0, 15.2), QPointF(18.0, 9.2));
        break;
    case IconId::ArrowUpRight:
        p.drawLine(QPointF(7.0, 17.0), QPointF(17.0, 7.0));
        p.drawLine(QPointF(8.5, 7.0), QPointF(17.0, 7.0));
        p.drawLine(QPointF(17.0, 7.0), QPointF(17.0, 15.5));
        break;
    case IconId::Info:
        p.drawEllipse(QPointF(12.0, 12.0), 8.8, 8.8);
        p.drawLine(QPointF(12.0, 11.0), QPointF(12.0, 16.2));
        drawDot(p, color, 12.0, 7.9, 1.15);
        break;
    case IconId::Check:
        p.drawLine(QPointF(5.0, 12.6), QPointF(9.4, 17.0));
        p.drawLine(QPointF(9.4, 17.0), QPointF(19.0, 7.4));
        break;
    case IconId::Trash: {
        p.drawLine(QPointF(5.0, 7.0), QPointF(19.0, 7.0));
        p.drawLine(QPointF(9.6, 7.0), QPointF(9.6, 4.8));
        p.drawLine(QPointF(9.6, 4.8), QPointF(14.4, 4.8));
        p.drawLine(QPointF(14.4, 4.8), QPointF(14.4, 7.0));
        QPainterPath bin;
        bin.moveTo(6.5, 7.0);
        bin.lineTo(7.5, 19.0);
        bin.quadTo(7.6, 20.2, 8.9, 20.2);
        bin.lineTo(15.1, 20.2);
        bin.quadTo(16.4, 20.2, 16.5, 19.0);
        bin.lineTo(17.5, 7.0);
        p.drawPath(bin);
        p.drawLine(QPointF(10.3, 10.6), QPointF(10.7, 16.6));
        p.drawLine(QPointF(13.7, 10.6), QPointF(13.3, 16.6));
        break;
    }
    case IconId::Drawer: {
        QPainterPath box;
        box.moveTo(5.0, 8.2);
        box.lineTo(12.0, 4.0);
        box.lineTo(19.0, 8.2);
        box.lineTo(19.0, 15.8);
        box.lineTo(12.0, 20.0);
        box.lineTo(5.0, 15.8);
        box.closeSubpath();
        p.drawPath(box);
        p.drawLine(QPointF(5.0, 9.4), QPointF(12.0, 13.5));
        p.drawLine(QPointF(12.0, 13.5), QPointF(19.0, 9.4));
        p.drawLine(QPointF(12.0, 13.5), QPointF(12.0, 20.0));
        break;
    }
    case IconId::Hourglass: {
        QPainterPath left, right;
        left.moveTo(7.0, 3.0);
        left.lineTo(7.0, 7.0);
        left.lineTo(12.0, 12.0);
        left.lineTo(7.0, 17.0);
        left.lineTo(7.0, 21.0);
        right.moveTo(17.0, 3.0);
        right.lineTo(17.0, 7.0);
        right.lineTo(12.0, 12.0);
        right.lineTo(17.0, 17.0);
        right.lineTo(17.0, 21.0);
        p.drawLine(QPointF(5.0, 3.0), QPointF(19.0, 3.0));
        p.drawLine(QPointF(5.0, 21.0), QPointF(19.0, 21.0));
        p.drawPath(left);
        p.drawPath(right);
        break;
    }
    }

    p.restore();
}

QIcon makeIcon(IconId id, const QColor &color, int px, bool filled, qreal strokeWidth)
{
    QIcon icon;
    for (int scale : {1, 2}) {
        QPixmap pm(px * scale, px * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        drawIcon(p, id, QRectF(0, 0, px, px), color, strokeWidth, filled);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

QPixmap makeBrandPixmap(int size)
{
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal radius = size * 0.30;
    QLinearGradient grad(0, 0, size, size);
    grad.setColorAt(0.0, QColor(216, 250, 143));
    grad.setColorAt(1.0, QColor(191, 234, 90));
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawRoundedRect(QRectF(0, 0, size, size), radius, radius);
    const qreal inset = size * 0.21;
    drawIcon(p, IconId::Drawer, QRectF(inset, inset, size - inset * 2.0, size - inset * 2.0),
             QColor(19, 34, 29), 2.2, false);
    p.end();
    return pm;
}

QIcon makeBrandIcon()
{
    QIcon icon;
    for (int size : {16, 20, 24, 32, 40, 48, 64, 96, 128, 256}) {
        icon.addPixmap(makeBrandPixmap(size));
    }
    return icon;
}
