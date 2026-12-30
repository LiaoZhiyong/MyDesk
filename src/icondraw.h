#pragma once

#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QPixmap>

enum class IconId {
    Search,
    Plus,
    Star,
    Grid,
    List,
    Clock,
    Settings,
    Pin,
    Minus,
    Close,
    Folder,
    FolderPlus,
    FolderSolid,
    ChevronDown,
    ArrowUpRight,
    Info,
    Check,
    Trash,
    Drawer,
    Hourglass,
};

void drawIcon(QPainter &p, IconId id, const QRectF &rect, const QColor &color,
              qreal strokeWidth = 1.8, bool filled = false);

QIcon makeIcon(IconId id, const QColor &color, int px, bool filled = false, qreal strokeWidth = 1.8);

QIcon makeBrandIcon();
QPixmap makeBrandPixmap(int size);
