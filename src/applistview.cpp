#include "applistview.h"

#include "icondraw.h"
#include "theme.h"

#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSet>
#include <QTextLayout>
#include <QTextOption>
#include <QTimer>
#include <QToolTip>
#include <QVariantAnimation>
#include <QVector>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace {

QString appRowKey(const QString &groupId, const QString &appId)
{
    return groupId + QStringLiteral("::") + appId;
}

QString dirRowKey(const QString &groupId, const QString &name)
{
    return groupId + QStringLiteral("::dir::") + name;
}

// Custom double-click window (tighter than the Windows default ~500ms): two releases on the
// same row within 200ms trigger launch. Native MouseButtonDblClick is consumed separately.
constexpr qint64 kRowDoubleClickMs = 200;

QColor hueTextColor(const QString &seed)
{
    const uint h = qHash(seed);
    const int hue = static_cast<int>(h % 360);
    return QColor::fromHsl(hue, 150, 96);
}

QString elideText(const QFontMetrics &fm, const QString &text, qreal width)
{
    return fm.elidedText(text, Qt::ElideRight, qMax(0, static_cast<int>(width)));
}

qreal twoLineLabelLineH(const QFont &font)
{
    return qMax<qreal>(QFontMetrics(font).height(), 16.0);
}

// Grid captions wrap into at most two top-aligned, horizontally centered lines: wrap when
// a single line is not wide enough and only elide on the second line when text still overflows.
void drawTwoLineLabel(QPainter &p, const QFont &font, const QRectF &rect,
                     const QString &text, const QColor &color)
{
    if (rect.width() <= 0.0 || text.isEmpty()) return;
    p.setFont(font);
    const QFontMetrics fm(font);
    const qreal lineH = twoLineLabelLineH(font);
    const int maxW = static_cast<int>(rect.width());

    QTextOption option;
    option.setAlignment(Qt::AlignHCenter);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    QTextLayout layout(text, font);
    layout.setTextOption(option);

    QVector<QPair<int, int>> lines;
    layout.beginLayout();
    for (int i = 0; i < 2; ++i) {
        QTextLine line = layout.createLine();
        if (!line.isValid()) break;
        line.setLineWidth(rect.width());
        lines.append(qMakePair(line.textStart(), line.textLength()));
    }
    layout.endLayout();

    if (lines.isEmpty()) return;
    int consumed = 0;
    for (const auto &pair : lines) consumed = qMax(consumed, pair.first + pair.second);
    const bool overflow = consumed < text.size();
    const qreal top = rect.top();

    auto fitLine = [&](const QString &raw, bool forceEllipsis) {
        QString s = raw.trimmed();
        if (!forceEllipsis && fm.horizontalAdvance(s) <= maxW) return s;
        const QString ellipsis = QStringLiteral("…");
        while (!s.isEmpty() && fm.horizontalAdvance(s + ellipsis) > maxW) s.chop(1);
        return s + ellipsis;
    };

    for (int i = 0; i < qMin(2, lines.size()); ++i) {
        const QString raw = text.mid(lines[i].first, lines[i].second);
        const QString shown = fitLine(raw, i == 1 && overflow);
        const QRectF lineRect(rect.left(), top + i * lineH, rect.width(), lineH);
        p.setPen(QColor(0, 0, 0, 55));
        p.drawText(lineRect.translated(0.0, 1.0), Qt::AlignHCenter | Qt::AlignTop, shown);
        p.setPen(color);
        p.drawText(lineRect, Qt::AlignHCenter | Qt::AlignTop, shown);
    }
}

// High-quality Lanczos3 resample used for both directions: low-resolution shell icons are
// enlarged, oversized ones are reduced to the exact integer display size. Drawing the cached
// result 1:1 on whole pixels keeps icon edges clean at 100% scaling.
inline double lanczosWeight(double x)
{
    if (x == 0.0) return 1.0;
    const double px = 3.14159265358979323846 * x;
    return (std::sin(px) / px) * (std::sin(px / 3.0) / (px / 3.0));
}

QImage resampleLanczos(const QImage &source, int targetW, int targetH)
{
    const QImage src = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (src.isNull() || targetW <= 0 || targetH <= 0) return QImage();
    if (src.width() == targetW && src.height() == targetH) return src;

    const int sw = src.width();
    const int sh = src.height();
    QVector<float> tmp(targetW * sh * 4, 0.0f);

    const double scaleX = static_cast<double>(sw) / targetW;
    const double supportX = 3.0 * scaleX;
    for (int x = 0; x < targetW; ++x) {
        const double center = (x + 0.5) * scaleX - 0.5;
        const int left = std::max(0, static_cast<int>(std::floor(center - supportX)));
        const int right = std::min(sw - 1, static_cast<int>(std::ceil(center + supportX)));
        QVector<double> weights(right - left + 1);
        double sum = 0.0;
        for (int i = left; i <= right; ++i) {
            const double t = (i - center) / scaleX;
            const double w = (std::fabs(t) < 3.0) ? lanczosWeight(t) : 0.0;
            weights[i - left] = w;
            sum += w;
        }
        if (sum == 0.0) sum = 1.0;
        for (int y = 0; y < sh; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(src.constScanLine(y));
            double a = 0.0, r = 0.0, g = 0.0, b = 0.0;
            for (int i = left; i <= right; ++i) {
                const double w = weights[i - left] / sum;
                if (w == 0.0) continue;
                const QRgb px = line[i];
                a += qAlpha(px) * w;
                r += qRed(px) * w;
                g += qGreen(px) * w;
                b += qBlue(px) * w;
            }
            float *out = &tmp[(y * targetW + x) * 4];
            out[0] = static_cast<float>(a);
            out[1] = static_cast<float>(r);
            out[2] = static_cast<float>(g);
            out[3] = static_cast<float>(b);
        }
    }

    QImage dst(targetW, targetH, QImage::Format_ARGB32_Premultiplied);
    dst.fill(Qt::transparent);
    const double scaleY = static_cast<double>(sh) / targetH;
    const double supportY = 3.0 * scaleY;
    for (int y = 0; y < targetH; ++y) {
        const double center = (y + 0.5) * scaleY - 0.5;
        const int top = std::max(0, static_cast<int>(std::floor(center - supportY)));
        const int bottom = std::min(sh - 1, static_cast<int>(std::ceil(center + supportY)));
        QVector<double> weights(bottom - top + 1);
        double sum = 0.0;
        for (int j = top; j <= bottom; ++j) {
            const double t = (j - center) / scaleY;
            const double w = (std::fabs(t) < 3.0) ? lanczosWeight(t) : 0.0;
            weights[j - top] = w;
            sum += w;
        }
        if (sum == 0.0) sum = 1.0;
        QRgb *outLine = reinterpret_cast<QRgb *>(dst.scanLine(y));
        for (int x = 0; x < targetW; ++x) {
            double a = 0.0, r = 0.0, g = 0.0, b = 0.0;
            for (int j = top; j <= bottom; ++j) {
                const double w = weights[j - top] / sum;
                if (w == 0.0) continue;
                const float *p = &tmp[(j * targetW + x) * 4];
                a += p[0] * w;
                r += p[1] * w;
                g += p[2] * w;
                b += p[3] * w;
            }
            int ia = qBound(0, static_cast<int>(std::lround(a)), 255);
            int ir = qBound(0, static_cast<int>(std::lround(r)), 255);
            int ig = qBound(0, static_cast<int>(std::lround(g)), 255);
            int ib = qBound(0, static_cast<int>(std::lround(b)), 255);
            ir = qMin(ir, ia);
            ig = qMin(ig, ia);
            ib = qMin(ib, ia);
            outLine[x] = qRgba(ir, ig, ib, ia);
        }
    }
    return dst;
}

QRect iconContentBounds(const QImage &img)
{
    auto scan = [&img](int threshold) {
        int left = img.width();
        int top = img.height();
        int right = -1;
        int bottom = -1;
        for (int y = 0; y < img.height(); ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                if (qAlpha(line[x]) <= threshold) continue;
                left = qMin(left, x);
                right = qMax(right, x);
                top = qMin(top, y);
                bottom = qMax(bottom, y);
            }
        }
        if (right < left || bottom < top) return QRect();
        return QRect(left, top, right - left + 1, bottom - top + 1);
    };
    // Legacy shell icons come back on a 256px canvas with a faint 1px translucent frame
    // around it (alpha ~= 38-80); ignore low-opacity noise so the frame itself cannot
    // become the icon bounds (which would leave the real artwork tiny inside a border).
    QRect bounds = scan(128);
    if (bounds.isEmpty()) bounds = scan(1);
    return bounds;
}

// Normalizes any extracted icon (app or folder, small or large, with or without transparent
// padding) into a square canvas of `size` px: transparent margins are trimmed and the actual
// artwork is scaled up or down, preserving aspect ratio, so every icon looks uniformly sized.
QPixmap normalizedIcon(const QImage &icon, int size)
{
    if (icon.isNull() || size <= 0) return QPixmap();
    static QHash<QString, QPixmap> cache;
    const QString key = QString::number(icon.cacheKey()) + QLatin1Char('|') + QString::number(size) + QStringLiteral("|v3");
    auto it = cache.constFind(key);
    if (it != cache.constEnd()) return it.value();

    const QImage src = icon.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage canvas(size, size, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);

    const QRect bounds = iconContentBounds(src);
    if (!bounds.isEmpty()) {
        const QImage content = src.copy(bounds);
        const double scale = static_cast<double>(size) /
                             static_cast<double>(qMax(content.width(), content.height()));
        const int tw = qBound(1, static_cast<int>(std::lround(content.width() * scale)), size);
        const int th = qBound(1, static_cast<int>(std::lround(content.height() * scale)), size);
        const QImage scaled = resampleLanczos(content, tw, th);
        QPainter p(&canvas);
        p.drawImage((size - tw) / 2, (size - th) / 2, scaled);
    }

    const QPixmap result = QPixmap::fromImage(canvas);
    if (cache.size() > 240) cache.clear();
    cache.insert(key, result);
    return result;
}

constexpr int kIconShadowPad = 10;

// Three separable box-blur passes approximate a soft Gaussian alpha blur. Computed once
// per cached icon at <=64px, so painting just blits a single QPixmap.
void blurIconAlphaMask(QVector<int> &buf, int w, int h, int radius)
{
    QVector<int> tmp(w * h, 0);
    const int div = radius * 2 + 1;
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < h; ++y) {
            int sum = 0;
            for (int dx = -radius; dx <= radius; ++dx)
                if (dx >= 0 && dx < w) sum += buf[y * w + dx];
            for (int x = 0; x < w; ++x) {
                tmp[y * w + x] = sum / div;
                const int removeX = x - radius;
                if (removeX >= 0) sum -= buf[y * w + removeX];
                const int addX = x + radius + 1;
                if (addX < w) sum += buf[y * w + addX];
            }
        }
        for (int x = 0; x < w; ++x) {
            int sum = 0;
            for (int dy = -radius; dy <= radius; ++dy)
                if (dy >= 0 && dy < h) sum += tmp[dy * w + x];
            for (int y = 0; y < h; ++y) {
                buf[y * w + x] = sum / div;
                const int removeY = y - radius;
                if (removeY >= 0) sum -= tmp[removeY * w + x];
                const int addY = y + radius + 1;
                if (addY < h) sum += tmp[addY * w + x];
            }
        }
    }
}

// Returns a pixmap whose visible icon occupies (pad, pad, size, size) inside a larger
// transparent canvas carrying a soft silhouette drop shadow underneath it.
QPixmap shadowedIcon(const QImage &icon, int size, bool roundedTile, qreal cornerRadius)
{
    if (icon.isNull() || size <= 0) return QPixmap();
    static QHash<QString, QPixmap> cache;
    const QString key = QString::number(icon.cacheKey()) + QLatin1Char('|') + QString::number(size) +
                        QLatin1Char('|') + QString::number(roundedTile ? cornerRadius : 0.0) +
                        QStringLiteral("|shadow-v1");
    auto it = cache.constFind(key);
    if (it != cache.constEnd()) return it.value();

    QImage art(size, size, QImage::Format_ARGB32_Premultiplied);
    art.fill(Qt::transparent);
    {
        QPainter ap(&art);
        ap.setRenderHint(QPainter::Antialiasing, true);
        if (roundedTile) {
            QPainterPath clip;
            clip.addRoundedRect(QRectF(0.0, 0.0, size, size), cornerRadius, cornerRadius);
            ap.setClipPath(clip);
        }
        ap.drawImage(0, 0, normalizedIcon(icon, size).toImage());
        ap.end();
    }

    const int w = size + 2 * kIconShadowPad;
    const int h = size + 2 * kIconShadowPad;
    QVector<int> mask(w * h, 0);
    for (int y = 0; y < size; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(art.constScanLine(y));
        int *row = &mask[(y + kIconShadowPad) * w + kIconShadowPad];
        for (int x = 0; x < size; ++x) row[x] = qAlpha(line[x]);
    }
    blurIconAlphaMask(mask, w, h, 2);

    QImage shadow(w, h, QImage::Format_ARGB32_Premultiplied);
    shadow.fill(Qt::transparent);
    constexpr int kMaxShadowAlpha = 62;
    constexpr int kOffsetY = 2;
    for (int y = 0; y < h; ++y) {
        const int srcY = y - kOffsetY;
        if (srcY < 0 || srcY >= h) continue;
        QRgb *out = reinterpret_cast<QRgb *>(shadow.scanLine(y));
        const int *src = &mask[srcY * w];
        for (int x = 0; x < w; ++x) {
            const int a = src[x] * kMaxShadowAlpha / 255;
            if (a > 0) out[x] = qPremultiply(qRgba(18, 36, 28, a));
        }
    }

    QImage composed(w, h, QImage::Format_ARGB32_Premultiplied);
    composed.fill(Qt::transparent);
    QPainter cp(&composed);
    cp.setRenderHint(QPainter::Antialiasing, true);
    cp.drawImage(0, 0, shadow);
    cp.drawImage(kIconShadowPad, kIconShadowPad, art);
    cp.end();

    const QPixmap result = QPixmap::fromImage(composed);
    if (cache.size() > 180) cache.clear();
    cache.insert(key, result);
    return result;
}

} // namespace

struct AppListView::Private {
    enum class RowKind { App, Folder };
    enum class EmptyMode { None, NoGroups, Search };

    struct Row {
        RowKind kind = RowKind::App;
        QString key;
        AppEntry app;
        DirEntry dir;
        QString groupId;
        QRectF rect;      // content coordinates
        QRectF arrowRect; // folder row arrow area (content coordinates)
    };

    struct Section {
        bool isGroup = true;
        QString id;
        QString title;
        QString colorHex;
        QString path;
        QString hint;
        IconId icon = IconId::Search;
        bool collapsed = false;
        bool emptyGroup = false;
        bool invalidGroup = false;
        bool scanning = false;
        ViewMode viewMode = ViewMode::List;
        int count = 0;
        QVector<Row> rows;
        qreal top = 0;
        qreal bodyTop = 0;
        qreal bottom = 0;
        QRectF emptyBtnRect; // content coordinates
    };

    struct EmptyState {
        EmptyMode mode = EmptyMode::None;
        IconId icon = IconId::Search;
        QString title;
        QString desc;
        QString action;
        QString actionKey;
        QRectF artRect;
        QRectF titleRect;
        QRectF descRect;
        QRectF actionRect;
    };

    AppListView *q = nullptr;
    AppState *state = nullptr;
    QString query;

    QString selectedKey;
    qreal scroll = 0;
    qreal contentHeight = 0;
    qreal contentWidth = 412;
    int visibleRows = 0;
    QVector<Section> sections;
    QVector<QString> orderedKeys;
    EmptyState empty;

    QString hoverRowKey;
    QString flashRowKey;
    qreal flashOpacity = 0.0;
    QVariantAnimation *flashAnim = nullptr;
    QHash<QString, QString> launchingRows; // row key -> app id
    int hoverSection = -1;
    bool hoverOpen = false;
    bool hoverDelete = false;
    bool hoverView = false;
    QString pressedRowKey;
    QString lastRowClickKey;      // first click of a pending double-click pair
    qint64 lastRowClickMs = 0;
    int headerPressSection = -1;
    QPointF headerPressPos;
    QPointF headerDragOffset;
    bool headerDragging = false;
    int headerDragSection = -1;
    QPointF headerDragPos;
    int headerDropIndex = -1;
    int hoverEmptyBtnSection = -1;
    bool hoverEmptyAction = false;
    bool hoverThumb = false;
    bool draggingThumb = false;
    bool pointerInside = false;
    qreal dragStartY = 0;
    qreal dragStartScroll = 0;
    bool thumbVisible = false;
    QRectF thumbRect;

    qreal maxScroll() const
    {
        return qMax<qreal>(0.0, contentHeight - q->height());
    }

    bool indicatorVisible() const
    {
        return thumbVisible && (pointerInside || draggingThumb);
    }

    QRectF thumbHitRect() const
    {
        return QRectF(q->width() - 9.0, thumbRect.top(), 9.0, thumbRect.height());
    }

    void clampScroll()
    {
        scroll = qBound<qreal>(0.0, scroll, maxScroll());
        updateThumb();
    }

    void updateThumb()
    {
        const qreal h = q->height();
        if (contentHeight <= h + 0.5) {
            thumbVisible = false;
            thumbRect = QRectF();
            return;
        }
        thumbVisible = true;
        const qreal thumbH = qMax<qreal>(32.0, h * h / contentHeight);
        const qreal maxS = maxScroll();
        const qreal y = maxS > 0.0 ? (scroll / maxS) * (h - thumbH) : 0.0;
        thumbRect = QRectF(q->width() - 6.0, y, 4.0, thumbH);
    }

    Row *rowByKey(const QString &key)
    {
        for (Section &s : sections)
            for (Row &r : s.rows)
                if (r.key == key) return &r;
        return nullptr;
    }

    const Row *rowByKey(const QString &key) const
    {
        for (const Section &s : sections)
            for (const Row &r : s.rows)
                if (r.key == key) return &r;
        return nullptr;
    }

    qreal headerTop(int index) const
    {
        const qreal sTop = sections[index].top - scroll;
        qreal hY = qMax<qreal>(0.0, sTop);
        if (index + 1 < sections.size()) {
            const qreal nextTop = sections[index + 1].top - scroll;
            if (nextTop < hY + 32.0) hY = nextTop - 32.0;
        }
        return hY;
    }

    QRectF openButtonRect(qreal hY) const
    {
        return QRectF(contentWidth - 36.0 - 26.0, hY + 4.0, 24.0, 24.0);
    }

    QRectF deleteButtonRect(qreal hY) const
    {
        return QRectF(contentWidth - 36.0, hY + 4.0, 24.0, 24.0);
    }

    QRectF viewButtonRect(qreal hY) const
    {
        return QRectF(contentWidth - 36.0 - 52.0, hY + 4.0, 24.0, 24.0);
    }

    int headerIndexAt(const QPointF &wt, bool *onOpen = nullptr, bool *onDelete = nullptr,
                      bool *onView = nullptr, bool respectHover = false) const
    {
        if (onOpen) *onOpen = false;
        if (onDelete) *onDelete = false;
        if (onView) *onView = false;
        for (int i = sections.size() - 1; i >= 0; --i) {
            const Section &s = sections[i];
            if (s.bottom - scroll <= 0.0 || s.top - scroll >= q->height()) continue;
            const qreal hY = headerTop(i);
            const QRectF hr(0, hY, contentWidth, 32);
            if (hr.contains(wt)) {
                if (s.isGroup && (!respectHover || hoverSection == i)) {
                    if (onOpen) *onOpen = openButtonRect(hY).contains(wt);
                    if (onDelete) *onDelete = deleteButtonRect(hY).contains(wt);
                    if (onView) *onView = viewButtonRect(hY).contains(wt);
                }
                return i;
            }
        }
        return -1;
    }

    ViewMode viewModeForRow(const QString &key) const
    {
        for (const Section &s : sections)
            for (const Row &r : s.rows)
                if (r.key == key) return s.viewMode;
        return ViewMode::List;
    }

    QVector<int> otherGroupSectionIndices() const
    {
        QVector<int> indices;
        for (int i = 0; i < sections.size(); ++i) {
            if (!sections[i].isGroup) continue;
            if (headerDragging && i == headerDragSection) continue;
            indices.append(i);
        }
        return indices;
    }

    // Insertion position among the non-dragged group sections (0..count).
    int computeHeaderDropIndex(const QPointF &pos) const
    {
        const QVector<int> others = otherGroupSectionIndices();
        for (int k = 0; k < others.size(); ++k) {
            if (pos.y() < headerTop(others[k]) + 16.0) return k;
        }
        return others.size();
    }

    Row *rowAt(const QPointF &wt)
    {
        if (wt.y() < 32.0) return nullptr;
        for (Section &s : sections) {
            for (Row &row : s.rows) {
                if (row.rect.translated(0, -scroll).contains(wt)) return &row;
            }
        }
        return nullptr;
    }

    int emptyGroupBtnAt(const QPointF &wt) const
    {
        if (wt.y() < 32.0) return -1;
        for (int i = 0; i < sections.size(); ++i) {
            const Section &s = sections[i];
            if (s.isGroup && s.emptyGroup && !s.invalidGroup && !s.scanning && !s.collapsed &&
                s.emptyBtnRect.translated(0, -scroll).contains(wt))
                return i;
        }
        return -1;
    }

    void ensureSelected()
    {
        if (!orderedKeys.contains(selectedKey)) {
            hoverRowKey.clear();
            selectedKey = orderedKeys.isEmpty() ? QString() : orderedKeys.first();
        }
    }

    void ensureVisibleKey(const QString &key)
    {
        const Row *row = rowByKey(key);
        if (!row) return;
        const qreal top = row->rect.top();
        const qreal bottom = row->rect.bottom();
        const qreal viewH = q->height();
        if (top - scroll < 36.0) scroll = top - 36.0;
        if (bottom - scroll > viewH - 8.0) scroll = bottom - (viewH - 8.0);
        clampScroll();
    }

    // Shared list-row vertical metrics so layout and painting never drift apart.
    // At the default 12px font these evaluate to rowH=42, name (4, 20), meta (22, 17),
    // leaving ~5px between the 32px icon content and the highlight's top/bottom edges.
    qreal listMetrics(qreal &nameOffset, qreal &nameH, qreal &metaOffset, qreal &metaH) const
    {
        if (Theme::fontBaseSize() <= 12) {
            nameOffset = 4.0;
            nameH = 20.0;
            metaOffset = 22.0;
            metaH = 17.0;
            return 42.0;
        }
        const QFontMetrics nfm(Theme::font(12, QFont::Normal));
        const QFontMetrics mfm(Theme::font(12, QFont::Normal));
        nameOffset = 4.0;
        nameH = qMax<qreal>(20.0, nfm.height() + 4.0);
        metaOffset = nameOffset + nameH + 1.0;
        metaH = qMax<qreal>(17.0, mfm.height() + 2.0);
        return metaOffset + metaH + 4.0;
    }

    int gridColumns() const
    {
        const qreal gapX = 0.0;
        const qreal minCellW = 90.0;
        const qreal usableW = qMax(minCellW, contentWidth - 14.0);
        return qMax(1, static_cast<int>(std::floor((usableW + gapX) / (minCellW + gapX))));
    }

    qreal gridLabelH() const
    {
        if (Theme::fontBaseSize() <= 12) return 38.0;
        return qMax<qreal>(38.0, 2.0 * twoLineLabelLineH(Theme::font(12, QFont::Normal)) + 4.0);
    }

    qreal gridCellH() const
    {
        if (Theme::fontBaseSize() <= 12) return 100.0;
        return qMax<qreal>(100.0, 58.0 + gridLabelH() + 4.0);
    }

    const Section *sectionForKey(const QString &key) const
    {
        for (const Section &s : sections)
            for (const Row &r : s.rows)
                if (r.key == key) return &s;
        return nullptr;
    }

    qreal layoutListRows(Section &s, qreal y)
    {
        qreal nameOffset = 0.0, nameH = 0.0, metaOffset = 0.0, metaH = 0.0;
        const qreal rowH = listMetrics(nameOffset, nameH, metaOffset, metaH);
        Q_UNUSED(nameOffset);
        Q_UNUSED(nameH);
        Q_UNUSED(metaOffset);
        Q_UNUSED(metaH);
        y += 3.0;
        for (Row &row : s.rows) {
            row.rect = QRectF(5.0, y, contentWidth - 10.0, rowH);
            row.arrowRect = row.kind == RowKind::Folder
                                ? QRectF(row.rect.right() - 8.0 - 28.0, row.rect.center().y() - 14.0, 28.0, 28.0)
                                : QRectF();
            y += rowH;
        }
        return y + 4.0;
    }

    qreal layoutGridRows(Section &s, qreal y)
    {
        // Zero gap between cells horizontally and vertically; outer window margins unchanged.
        const qreal gapX = 0.0;
        const qreal gapY = 0.0;
        const qreal cellH = gridCellH();
        const qreal minCellW = 90.0;
        const qreal usableW = qMax(minCellW, contentWidth - 14.0);
        const int cols = gridColumns();
        const qreal totalGap = gapX * (cols - 1);
        const qreal cellW = qMax<qreal>(1.0, std::floor((usableW - totalGap) / cols));
        const qreal totalW = cellW * cols + totalGap;
        const qreal startX = std::floor((contentWidth - totalW) / 2.0);
        y += 8.0;
        for (int i = 0; i < s.rows.size(); ++i) {
            Row &row = s.rows[i];
            const int col = i % cols;
            const int rowIndex = i / cols;
            row.rect = QRectF(startX + col * (cellW + gapX), y + rowIndex * (cellH + gapY), cellW, cellH);
            row.arrowRect = QRectF();
        }
        const int rowsCount = (s.rows.size() + cols - 1) / cols;
        y += rowsCount * cellH + qMax(0, rowsCount - 1) * gapY + 8.0;
        return y;
    }

    void buildSections();
    void measure();
    void rebuild();

    // painting helpers
    void paint(QPainter &p);
    void paintEmptyState(QPainter &p, const Theme::Colors &c);
    void paintHeader(QPainter &p, const Theme::Colors &c, const Section &s, int index, const QRectF &hr);
    void paintEmptyGroup(QPainter &p, const Theme::Colors &c, const Section &s, int index);
    void paintListRow(QPainter &p, const Theme::Colors &c, const Section &s, const Row &row, const QRectF &r);
    void paintGridRow(QPainter &p, const Theme::Colors &c, const Section &s, const Row &row, const QRectF &r);
    void paintScrollbar(QPainter &p, const Theme::Colors &c);
    void paintAppTile(QPainter &p, const QRectF &tile, const AppEntry &app, bool grid, bool launching);
    void paintFolderTile(QPainter &p, const QRectF &tile, bool grid, const DirEntry &dir);

    void updateHover(const QPointF &wt);
    void selectKey(const QString &key);
    void activateRow(const Row &row);

    void resetFlash()
    {
        if (flashAnim) flashAnim->stop();
        flashRowKey.clear();
        flashOpacity = 0.0;
        if (q) q->update();
    }

    void beginPressFlash(const QString &key)
    {
        if (flashAnim) flashAnim->stop();
        flashRowKey = key;
        flashOpacity = 1.0;
        if (q) q->update();
    }

    void fadeFlash()
    {
        if (flashRowKey.isEmpty() || flashOpacity <= 0.001) {
            flashRowKey.clear();
            flashOpacity = 0.0;
            if (q) q->update();
            return;
        }
        if (!flashAnim) {
            flashAnim = new QVariantAnimation(q);
            flashAnim->setDuration(320);
            flashAnim->setEasingCurve(QEasingCurve::OutCubic);
            connect(flashAnim, &QVariantAnimation::valueChanged, q, [this](const QVariant &v) {
                flashOpacity = v.toReal();
                if (q) q->update();
            });
            connect(flashAnim, &QVariantAnimation::finished, q, [this]() {
                if (flashOpacity <= 0.01) {
                    flashOpacity = 0.0;
                    flashRowKey.clear();
                    if (q) q->update();
                }
            });
        }
        flashAnim->stop();
        flashAnim->setStartValue(flashOpacity);
        flashAnim->setEndValue(0.0);
        flashAnim->start();
    }

    void pulseFlash(const QString &key)
    {
        beginPressFlash(key);
        fadeFlash();
    }
};

// ---------------------------------------------------------------------------
// Sections
// ---------------------------------------------------------------------------

void AppListView::Private::buildSections()
{
    sections.clear();
    orderedKeys.clear();
    empty = EmptyState();
    visibleRows = 0;
    if (!state) return;

    auto pushRow = [this](Section &s, Row row) {
        orderedKeys.append(row.key);
        s.rows.append(row);
        ++visibleRows;
    };

    const QString trimmedQuery = query.trimmed();
    if (!trimmedQuery.isEmpty()) {
        const QString needle = trimmedQuery.toLower();
        struct AppCand { Row row; int score; QString sortName; };
        struct DirCand { Row row; int score; QString sortName; };
        QVector<AppCand> appCands;
        QVector<DirCand> dirCands;
        QSet<QString> seenApps;
        QSet<QString> seenDirs;

        for (const Group &group : state->groups) {
            const bool groupMatch = group.name.toLower().contains(needle);
            for (const AppEntry &app : group.apps) {
                if (seenApps.contains(app.id)) continue;
                const QString name = app.name.toLower();
                const QString category = app.category.toLower();
                int score = 1000;
                if (name.startsWith(needle)) score = 0;
                else if (name.contains(needle)) score = 1;
                else if (category.contains(needle)) score = 2;
                else if (groupMatch) score = 3;
                if (score >= 1000) continue;
                seenApps.insert(app.id);
                Row row;
                row.kind = RowKind::App;
                row.key = app.id;
                row.app = app;
                row.groupId = group.id;
                appCands.append(AppCand{row, score, app.name});
            }
            for (const DirEntry &dir : group.dirs) {
                const QString cacheKey = Backend::normalizedId(dir.path);
                if (seenDirs.contains(cacheKey)) continue;
                const QString name = dir.name.toLower();
                int score = 1000;
                if (name.startsWith(needle)) score = 0;
                else if (name.contains(needle)) score = 1;
                else if (groupMatch) score = 2;
                if (score >= 1000) continue;
                seenDirs.insert(cacheKey);
                Row row;
                row.kind = RowKind::Folder;
                row.key = dirRowKey(group.id, dir.name);
                row.dir = dir;
                row.groupId = group.id;
                dirCands.append(DirCand{row, score, dir.name});
            }
        }

        auto byScoreThenName = [](const auto &a, const auto &b) {
            if (a.score != b.score) return a.score < b.score;
            return QString::localeAwareCompare(a.sortName, b.sortName) < 0;
        };
        std::stable_sort(appCands.begin(), appCands.end(), byScoreThenName);
        std::stable_sort(dirCands.begin(), dirCands.end(), byScoreThenName);

        Section s;
        s.isGroup = false;
        s.viewMode = state->viewMode;
        s.id = QStringLiteral("search");
        s.title = QStringLiteral("搜索结果");
        s.hint = QStringLiteral("Esc 清空");
        s.icon = IconId::Search;
        s.count = appCands.size() + dirCands.size();
        for (const AppCand &cand : appCands) pushRow(s, cand.row);
        for (const DirCand &cand : dirCands) pushRow(s, cand.row);

        if (s.rows.isEmpty()) {
            empty.mode = EmptyMode::Search;
            empty.icon = IconId::Search;
            empty.title = QStringLiteral("没有找到“%1”").arg(trimmedQuery);
            empty.desc = QStringLiteral("换个关键词试试，或减少一点筛选条件。");
            empty.action = QStringLiteral("清空搜索");
            empty.actionKey = QStringLiteral("clear-search");
            return;
        }
        sections.append(s);
        return;
    }

    if (state->groups.isEmpty()) {
        empty.mode = EmptyMode::NoGroups;
        empty.icon = IconId::FolderPlus;
        empty.title = QStringLiteral("还没有分组");
        empty.desc = QStringLiteral("添加一个分组并指定映射目录，目录中的文件会自动显示。");
        empty.action = QStringLiteral("添加分组");
        empty.actionKey = QStringLiteral("add-group");
        return;
    }

    for (const Group &group : state->groups) {
        Section s;
        s.isGroup = true;
        s.id = group.id;
        s.viewMode = group.viewMode;
        s.title = group.name;
        s.colorHex = group.color;
        s.path = group.path;
        s.collapsed = !group.expanded;
        s.count = group.apps.size() + group.dirs.size();
        s.scanning = group.scanning;
        s.emptyGroup = group.exists && group.apps.isEmpty() && group.dirs.isEmpty();
        s.invalidGroup = !group.exists && !group.scanning;

        if (!s.collapsed) {
            for (const AppEntry &app : group.apps) {
                Row row;
                row.kind = RowKind::App;
                row.key = appRowKey(group.id, app.id);
                row.app = app;
                row.groupId = group.id;
                pushRow(s, row);
            }
            for (const DirEntry &dir : group.dirs) {
                Row row;
                row.kind = RowKind::Folder;
                row.key = dirRowKey(group.id, dir.name);
                row.dir = dir;
                row.groupId = group.id;
                pushRow(s, row);
            }
        }
        sections.append(s);
    }
}

void AppListView::Private::measure()
{
    contentWidth = qMax<qreal>(140.0, q->width());

    qreal y = 0.0;
    for (Section &s : sections) {
        s.top = y;
        s.bodyTop = y + 32.0;
        y = s.bodyTop;
        s.emptyBtnRect = QRectF();

        if (s.isGroup) {
            if (!s.collapsed) {
                if (s.invalidGroup || s.emptyGroup || s.scanning) {
                    if (s.emptyGroup && !s.invalidGroup && !s.scanning) {
                        const QFont btnFont = Theme::font(12, QFont::Normal);
                        const QFontMetrics fm(btnFont);
                        const qreal w = fm.horizontalAdvance(QStringLiteral("打开目录")) + 20.0;
                        s.emptyBtnRect = QRectF(contentWidth - 14.0 - w, y + (48.0 - 26.0) / 2.0, w, 26.0);
                    }
                    y += 48.0;
                } else if (s.viewMode == ViewMode::Grid) {
                    y = layoutGridRows(s, y);
                } else {
                    y = layoutListRows(s, y);
                }
            }
        } else if (s.viewMode == ViewMode::Grid) {
            y = layoutGridRows(s, y);
        } else {
            y = layoutListRows(s, y);
        }
        s.bottom = y;
    }

    contentHeight = sections.isEmpty() ? 0.0 : y + 6.0;

    if (empty.mode != EmptyMode::None) {
        const qreal h = q->height();
        const qreal top = qBound<qreal>(30.0, h * 0.14, 82.0);
        const qreal cx = contentWidth / 2.0;
        const qreal artSize = 52.0;
        empty.artRect = QRectF(cx - artSize / 2.0, top, artSize, artSize);
        const QFont titleFont = Theme::font(14, QFont::DemiBold);
        const qreal titleH = qMax<qreal>(20.0, QFontMetrics(titleFont).height() + 2.0);
        const qreal titleW = qMin<qreal>(320.0, qMax<qreal>(80.0, contentWidth - 24.0));
        empty.titleRect = QRectF(cx - titleW / 2.0, empty.artRect.bottom() + 12.0, titleW, titleH);

        const QFont descFont = Theme::font(12, QFont::Normal);
        const QFontMetrics dfm(descFont);
        const QRect br = dfm.boundingRect(QRect(0, 0, 280, 160), Qt::TextWordWrap | Qt::AlignHCenter, empty.desc);
        empty.descRect = QRectF(cx - 140.0, empty.titleRect.bottom() + 5.0, 280.0, qMax<qreal>(17.0, br.height()));
        const QFont actionFont = Theme::font(13, QFont::DemiBold);
        const QFontMetrics afm(actionFont);
        const qreal aw = afm.horizontalAdvance(empty.action) + 26.0;
        empty.actionRect = QRectF(cx - aw / 2.0, empty.descRect.bottom() + 13.0, aw, 30.0);
    }

    updateThumb();
}

void AppListView::Private::rebuild()
{
    resetFlash();
    pressedRowKey.clear();
    QToolTip::hideText();
    buildSections();
    measure();
    ensureSelected();
    clampScroll();
    q->update();
}

// ---------------------------------------------------------------------------
// Painting
// ---------------------------------------------------------------------------

void AppListView::Private::paintAppTile(QPainter &p, const QRectF &tile, const AppEntry &app, bool grid, bool launching)
{
    const int tileSize = grid ? 48 : 36;
    // Every icon, opaque or transparent, low-res or high-res, is normalized into the same
    // content box so all apps share one visual size.
    const int contentSize = grid ? 44 : 32;
    const int tileX = qRound(tile.x()) + (tileSize - contentSize) / 2;
    const int tileY = qRound(tile.y()) + (tileSize - contentSize) / 2;
    const QRectF contentRect(tileX, tileY, contentSize, contentSize);
    const QRectF tileRect(qRound(tile.x()), qRound(tile.y()), tileSize, tileSize);

    p.save();
    if (!app.icon.isNull()) {
        const QPixmap pm = shadowedIcon(app.icon, contentSize, app.iconOpaque, grid ? 12.0 : 9.0);
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        p.drawPixmap(tileX - kIconShadowPad, tileY - kIconShadowPad, pm);
    } else {
        // No extractable icon: show a coloured initial instead of an empty rounded box.
        const QFont f = Theme::font(grid ? 18 : 13, QFont::Bold);
        p.setFont(f);
        p.setPen(hueTextColor(app.id));
        const QString initial = app.name.left(1).toUpper();
        p.drawText(tileRect, Qt::AlignCenter, initial);
    }
    if (launching) {
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(12, 18, 16, 132)); // dark translucent veil dims the app icon
        p.drawRoundedRect(contentRect, grid ? 10.0 : 8.0, grid ? 10.0 : 8.0);

        const qreal badgeSize = grid ? 26.0 : 22.0;
        const QRectF badgeRect(contentRect.center().x() - badgeSize / 2.0,
                               contentRect.center().y() - badgeSize / 2.0,
                               badgeSize, badgeSize);
        p.setBrush(QColor(248, 250, 249, 240));
        p.drawEllipse(badgeRect);
        drawIcon(p, IconId::Hourglass, badgeRect.adjusted(3.5, 3.5, -3.5, -3.5),
                 QColor(24, 32, 28), 2.1, false); // dark hourglass glyph
    }
    p.restore();
}

void AppListView::Private::paintFolderTile(QPainter &p, const QRectF &tile, bool grid, const DirEntry &dir)
{
    const Theme::Colors &c = Theme::colors();
    const int tileSize = grid ? 48 : 36;
    const int contentSize = grid ? 44 : 32;
    const int tileX = qRound(tile.x()) + (tileSize - contentSize) / 2;
    const int tileY = qRound(tile.y()) + (tileSize - contentSize) / 2;
    p.save();
    if (!dir.icon.isNull()) {
        // System shell folder icon gets the same subtle silhouette drop shadow.
        p.setRenderHint(QPainter::SmoothPixmapTransform, false);
        const QPixmap pm = shadowedIcon(dir.icon, contentSize, false, 0.0);
        p.drawPixmap(tileX - kIconShadowPad, tileY - kIconShadowPad, pm);
    } else {
        drawIcon(p, IconId::FolderSolid,
                 QRectF(tileX, tileY, contentSize, contentSize),
                 c.folderFg, 1.8, false);
    }
    p.restore();
}

void AppListView::Private::paintHeader(QPainter &p, const Theme::Colors &c, const Section &s, int index, const QRectF &hr)
{
    const bool hovered = hoverSection == index;
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(hovered && s.isGroup ? c.groupBgHover : c.groupBg);
    p.drawRect(hr);
    p.setPen(QPen(c.line, 1.0));
    p.drawLine(QPointF(0, hr.bottom() - 0.5), QPointF(contentWidth, hr.bottom() - 0.5));

    if (s.isGroup) {
        const QColor base = hovered ? c.text : c.text2;
        const QColor sub = hovered ? c.text2 : c.text3;

        // caret
        p.save();
        p.translate(12.0 + 6.5, hr.center().y());
        if (s.collapsed) p.rotate(-90.0);
        drawIcon(p, IconId::ChevronDown, QRectF(-6.5, -6.5, 13.0, 13.0), sub, 2.0, false);
        p.restore();

        const QFont nameFont = Theme::font(12, QFont::DemiBold);
        const QFont countFont = Theme::font(12, QFont::Normal);
        const QFontMetrics nfm(nameFont);
        const QFontMetrics cfm(countFont);
        const QString countText = QStringLiteral("(%1)").arg(s.count);
        const qreal countW = cfm.horizontalAdvance(countText);
        const qreal textX = 31.0;
        const qreal maxNameW = contentWidth - textX - countW - 82.0 - 8.0;

        const QString shownName = elideText(nfm, s.title, maxNameW);
        const qreal shownNameW = nfm.horizontalAdvance(shownName);
        p.setFont(nameFont);
        p.setPen(base);
        p.drawText(QRectF(textX, hr.top(), shownNameW + 2.0, hr.height()), Qt::AlignLeft | Qt::AlignVCenter,
                   shownName);
        p.setFont(countFont);
        p.setPen(sub);
        p.drawText(QRectF(textX + shownNameW + 4.0, hr.top(), countW + 2.0, hr.height()),
                   Qt::AlignLeft | Qt::AlignVCenter, countText);

        // view toggle / delete / open folder buttons on hover
        if (hovered) {
            const QRectF viewRect = viewButtonRect(hr.top());
            if (hoverView) {
                p.setPen(Qt::NoPen);
                p.setBrush(c.accentSoft);
                p.drawRect(viewRect);
            }
            drawIcon(p, s.viewMode == ViewMode::Grid ? IconId::List : IconId::Grid,
                     viewRect.adjusted(5.0, 5.0, -5.0, -5.0),
                     hoverView ? c.accentStrong : c.text3, 1.8, false);

            const QRectF deleteRect = deleteButtonRect(hr.top());
            if (hoverDelete) {
                p.setPen(Qt::NoPen);
                p.setBrush(c.dangerSoft);
                p.drawRect(deleteRect);
            }
            drawIcon(p, IconId::Trash, deleteRect.adjusted(5.5, 5.5, -5.5, -5.5),
                     hoverDelete ? c.danger : c.text3, 1.8, false);

            const QRectF openRect = openButtonRect(hr.top());
            if (hoverOpen) {
                p.setPen(Qt::NoPen);
                p.setBrush(c.accentSoft);
                p.drawRect(openRect);
            }
            drawIcon(p, IconId::Folder, openRect.adjusted(5.5, 5.5, -5.5, -5.5),
                     hoverOpen ? c.accentStrong : c.text3, 1.8, false);
        }
    } else {
        drawIcon(p, s.icon, QRectF(13.0, hr.center().y() - 6.5, 13.0, 13.0), c.text3, 1.8, false);

        const QFont titleFont = Theme::font(12, QFont::DemiBold);
        const QFont normalFont = Theme::font(12, QFont::Normal);
        const QFont hintFont = Theme::font(12, QFont::Normal);
        const QFontMetrics tfm(titleFont);
        const QFontMetrics hfm(hintFont);

        qreal x = 13.0 + 13.0 + 5.0;
        p.setFont(titleFont);
        p.setPen(c.text2);
        p.drawText(QRectF(x, hr.top(), tfm.horizontalAdvance(s.title) + 2.0, hr.height()),
                   Qt::AlignLeft | Qt::AlignVCenter, s.title);
        x += tfm.horizontalAdvance(s.title) + 4.0;

        p.setFont(normalFont);
        p.setPen(c.text3);
        const QString countText = QStringLiteral("(%1)").arg(s.count);
        p.drawText(QRectF(x, hr.top(), 60.0, hr.height()), Qt::AlignLeft | Qt::AlignVCenter, countText);

        p.setFont(hintFont);
        p.setPen(c.text3);
        const qreal hintW = hfm.horizontalAdvance(s.hint);
        p.drawText(QRectF(contentWidth - 13.0 - hintW - 2.0, hr.top(), hintW + 2.0, hr.height()),
                   Qt::AlignRight | Qt::AlignVCenter, s.hint);
    }
    p.restore();
}

void AppListView::Private::paintEmptyGroup(QPainter &p, const Theme::Colors &c, const Section &s, int index)
{
    const QRectF body(0, s.bodyTop - scroll, contentWidth, 48.0);
    if (body.bottom() <= 32.0 || body.top() >= q->height()) return;

    p.save();
    const QFont font = Theme::font(12, QFont::Normal);
    p.setFont(font);
    const QFontMetrics fm(font);
    const QString text = s.scanning
                             ? QStringLiteral("正在读取目录，请稍候…")
                             : s.invalidGroup
                                   ? QStringLiteral("映射目录不存在或无法访问，请检查该分组目录。")
                                   : QStringLiteral("目录里还没有文件，放入后会自动显示。");
    const bool hasButton = s.emptyGroup && !s.invalidGroup && !s.scanning;
    const qreal textW = hasButton ? (s.emptyBtnRect.left() - 10.0 - 14.0) : (contentWidth - 28.0);
    p.setPen(s.invalidGroup ? c.danger : c.text3);
    p.drawText(QRectF(14.0, body.top(), textW, body.height()), Qt::AlignLeft | Qt::AlignVCenter,
               elideText(fm, text, textW));

    if (hasButton) {
        const QRectF btn = s.emptyBtnRect.translated(0, -scroll);
        const bool hov = hoverEmptyBtnSection == index;
        p.setPen(Qt::NoPen);
        p.setBrush(hov ? Theme::mix(c.accentSoft, c.accent, 0.14) : c.accentSoft);
        p.drawRect(btn);
        p.setFont(Theme::font(12, QFont::Normal));
        p.setPen(c.accentStrong);
        p.drawText(btn, Qt::AlignCenter, QStringLiteral("打开目录"));
    }
    p.restore();
}

void AppListView::Private::paintListRow(QPainter &p, const Theme::Colors &c, const Section &s, const Row &row, const QRectF &r)
{
    Q_UNUSED(s);
    const bool hovered = (hoverRowKey == row.key);
    const bool flashing = (flashRowKey == row.key && flashOpacity > 0.001);

    p.save();
    if (flashing) {
        // Transient click/keyboard feedback only; normal state has no selection rectangle.
        p.setPen(Qt::NoPen);
        QColor fill = hovered ? c.selectBgHover : c.selectBg;
        fill.setAlpha(qRound(255.0 * flashOpacity));
        p.setBrush(fill);
        p.drawRect(r);
        QColor bar = c.selectBar;
        bar.setAlpha(qRound(255.0 * flashOpacity));
        p.setBrush(bar);
        p.drawRect(QRectF(r.left(), r.center().y() - 12.0, 3.0, 24.0));
    }

    const QRectF iconRect(r.left() + 10.0, r.center().y() - 18.0, 36.0, 36.0);
    if (row.kind == RowKind::App) paintAppTile(p, iconRect, row.app, false, launchingRows.contains(row.key));
    else paintFolderTile(p, iconRect, false, row.dir);

    const qreal textX = iconRect.right() + 10.0;
    const qreal textRight = (row.kind == RowKind::Folder) ? (r.right() - 8.0 - 28.0 - 6.0) : (r.right() - 10.0);
    const qreal textW = qMax<qreal>(20.0, textRight - textX);

    const QFont nameFont = Theme::font(12, QFont::Normal);
    const QFont metaFont = Theme::font(12, QFont::Normal);
    const QFontMetrics nfm(nameFont);
    const QFontMetrics mfm(metaFont);
    qreal nameOffset = 0.0, nameH = 0.0, metaOffset = 0.0, metaH = 0.0;
    listMetrics(nameOffset, nameH, metaOffset, metaH);

    const QRectF nameRect(textX, r.top() + nameOffset, textW, nameH);
    const QString shownName = elideText(nfm, row.kind == RowKind::App ? row.app.name : row.dir.name, textW);
    p.setFont(nameFont);
    p.setPen(QColor(0, 0, 0, 55));
    p.drawText(nameRect.translated(0.0, 1.0), Qt::AlignLeft | Qt::AlignVCenter, shownName);
    p.setPen(c.text);
    p.drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter, shownName);

    const QString meta = (row.kind == RowKind::App)
                             ? row.app.category
                             : QStringLiteral("文件夹  ·  资源管理器打开");
    p.setFont(metaFont);
    p.setPen(c.text3);
    p.drawText(QRectF(textX, r.top() + metaOffset, textW, metaH), Qt::AlignLeft | Qt::AlignVCenter,
               elideText(mfm, meta, textW));

    if (row.kind == RowKind::Folder) {
        const QRectF arrow = row.arrowRect.translated(0, -scroll);
        drawIcon(p, IconId::ArrowUpRight,
                 QRectF(arrow.center().x() - 7.0, arrow.center().y() - 7.0, 14.0, 14.0),
                 c.text3, 1.8, false);
    }
    p.restore();
}

void AppListView::Private::paintGridRow(QPainter &p, const Theme::Colors &c, const Section &s, const Row &row, const QRectF &r)
{
    Q_UNUSED(s);
    const bool flashing = (flashRowKey == row.key && flashOpacity > 0.001);

    p.save();
    if (flashing) {
        QColor fill = c.selectBg;
        fill.setAlpha(qRound(255.0 * flashOpacity));
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawRect(r);
    }

    const qreal iconX = r.center().x() - 24.0;
    const qreal iconTop = r.y() + 7.0;
    const QRectF tile(iconX, iconTop, 48.0, 48.0);
    if (row.kind == RowKind::App) paintAppTile(p, tile, row.app, true, launchingRows.contains(row.key));
    else paintFolderTile(p, tile, true, row.dir);

    const QFont nameFont = Theme::font(12, QFont::Normal);
    const qreal nameW = r.width() - 4.0;
    const qreal labelH = qMax<qreal>(0.0, r.height() - 58.0 - 4.0);
    p.setPen(c.text);
    drawTwoLineLabel(p, nameFont, QRectF(r.x() + 2.0, r.y() + 58.0, nameW, labelH),
                     row.kind == RowKind::App ? row.app.name : row.dir.name, c.text);
    p.restore();
}

void AppListView::Private::paintEmptyState(QPainter &p, const Theme::Colors &c)
{
    p.save();
    // art tile
    p.setPen(Qt::NoPen);
    p.setBrush(c.accentSoft);
    p.drawRect(empty.artRect);
    drawIcon(p, empty.icon,
             QRectF(empty.artRect.center().x() - 12.0, empty.artRect.center().y() - 12.0, 24.0, 24.0),
             c.accentStrong, 1.7, false);

    const QFont titleFont = Theme::font(14, QFont::DemiBold);
    p.setFont(titleFont);
    p.setPen(c.text);
    p.drawText(empty.titleRect, Qt::AlignHCenter | Qt::AlignVCenter,
               elideText(QFontMetrics(titleFont), empty.title, empty.titleRect.width()));

    p.setFont(Theme::font(12, QFont::Normal));
    p.setPen(c.text2);
    p.drawText(empty.descRect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, empty.desc);

    p.setPen(Qt::NoPen);
    p.setBrush(hoverEmptyAction ? Theme::mix(c.accentSoft, c.accent, 0.16) : c.accentSoft);
    p.drawRect(empty.actionRect);
    p.setFont(Theme::font(13, QFont::DemiBold));
    p.setPen(c.accentStrong);
    p.drawText(empty.actionRect, Qt::AlignCenter, empty.action);
    p.restore();
}

void AppListView::Private::paintScrollbar(QPainter &p, const Theme::Colors &c)
{
    if (!indicatorVisible()) return;
    const bool active = draggingThumb || hoverThumb;
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(Theme::alpha(c.text, active ? 100 : 54));
    p.drawRoundedRect(thumbRect, 2.0, 2.0);
    p.restore();
}

void AppListView::Private::paint(QPainter &p)
{
    const Theme::Colors &c = Theme::colors();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.fillRect(q->rect(), c.windowBg);

    if (empty.mode != EmptyMode::None) {
        paintEmptyState(p, c);
        return;
    }

    // Bodies
    p.save();
    p.setClipRect(QRectF(0, 32.0, q->width(), qMax(0.0, q->height() - 32.0)));
    for (int i = 0; i < sections.size(); ++i) {
        const Section &s = sections[i];
        const qreal sTop = s.top - scroll;
        const qreal sBot = s.bottom - scroll;
        if (sBot <= 32.0 || sTop >= q->height()) continue;

        if (s.isGroup && !s.collapsed && (s.emptyGroup || s.invalidGroup || s.scanning)) {
            paintEmptyGroup(p, c, s, i);
            continue;
        }
        for (const Row &row : s.rows) {
            const QRectF r = row.rect.translated(0, -scroll);
            if (r.bottom() < 32.0 || r.top() > q->height()) continue;
            if (s.viewMode == ViewMode::Grid) paintGridRow(p, c, s, row, r);
            else paintListRow(p, c, s, row, r);
        }
    }
    p.restore();

    // Sticky headers
    for (int i = 0; i < sections.size(); ++i) {
        const Section &s = sections[i];
        if (s.bottom - scroll <= 0.0 || s.top - scroll >= q->height()) continue;
        const qreal hY = headerTop(i);
        if (hY + 32.0 <= 0.0 || hY >= q->height()) continue;
        if (headerDragging && i == headerDragSection) {
            p.save();
            p.setOpacity(0.35);
            paintHeader(p, c, s, i, QRectF(0, hY, contentWidth, 32.0));
            p.restore();
        } else {
            paintHeader(p, c, s, i, QRectF(0, hY, contentWidth, 32.0));
        }
    }

    // Group reorder drag overlay: insertion bar and floating dragged header
    if (headerDragging && headerDragSection >= 0 && headerDragSection < sections.size()) {
        const Section &s = sections[headerDragSection];
        const QVector<int> others = otherGroupSectionIndices();
        qreal lineY = 0.0;
        bool haveLine = false;
        if (!others.isEmpty()) {
            lineY = headerDropIndex < others.size()
                        ? headerTop(others[headerDropIndex]) - 1.5
                        : sections[others.last()].bottom - scroll - 1.5;
            haveLine = true;
        }
        if (haveLine) {
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(c.accent);
            p.drawRect(QRectF(4.0, lineY, contentWidth - 8.0, 3.0));
            p.restore();
        }

        const qreal hY = headerDragPos.y() - headerDragOffset.y();
        const QRectF dr(4.0, hY, contentWidth - 8.0, 32.0);
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::alpha(c.text, 28));
        p.drawRect(dr.translated(0, 4.0));
        p.setPen(QPen(c.accent, 1.0));
        p.setBrush(c.panel);
        p.drawRect(dr);
        p.save();
        p.translate(dr.left() + 18.5, dr.center().y());
        if (s.collapsed) p.rotate(-90.0);
        drawIcon(p, IconId::ChevronDown, QRectF(-6.5, -6.5, 13.0, 13.0), c.text3, 2.0, false);
        p.restore();
        p.setFont(Theme::font(12, QFont::DemiBold));
        p.setPen(c.text);
        p.drawText(QRectF(dr.left() + 26.0, dr.top(), dr.width() - 34.0, dr.height()),
                   Qt::AlignLeft | Qt::AlignVCenter, elideText(QFontMetrics(Theme::font(12, QFont::DemiBold)), s.title, dr.width() - 38.0));
        p.restore();
    }

    paintScrollbar(p, c);
}

// ---------------------------------------------------------------------------
// Interaction
// ---------------------------------------------------------------------------

void AppListView::Private::updateHover(const QPointF &wt)
{
    QString newRow;
    int newSection = -1;
    bool newOpen = false;
    bool newDelete = false;
    bool newView = false;
    int newEmptyBtn = -1;
    bool newEmptyAction = false;
    bool newThumbHover = false;

    if (empty.mode != EmptyMode::None) {
        newEmptyAction = empty.actionRect.contains(wt);
    } else {
        if (indicatorVisible() && thumbHitRect().contains(wt)) {
            newThumbHover = true;
        } else {
            bool onOpen = false;
            bool onDelete = false;
            bool onView = false;
            const int hi = headerIndexAt(wt, &onOpen, &onDelete, &onView);
            if (hi >= 0) {
                newSection = hi;
                newOpen = onOpen;
                newDelete = onDelete;
                newView = onView;
            } else {
                const int eb = emptyGroupBtnAt(wt);
                if (eb >= 0) {
                    newEmptyBtn = eb;
                } else {
                    Row *row = rowAt(wt);
                    if (row) newRow = row->key;
                }
            }
        }
    }

    const bool changed = (newRow != hoverRowKey) ||
                         (newSection != hoverSection) || (newOpen != hoverOpen) ||
                         (newDelete != hoverDelete) || (newView != hoverView) ||
                         (newEmptyBtn != hoverEmptyBtnSection) || (newEmptyAction != hoverEmptyAction) ||
                         (newThumbHover != hoverThumb);
    const QString previousRow = hoverRowKey;
    hoverRowKey = newRow;
    hoverSection = newSection;
    hoverOpen = newOpen;
    hoverDelete = newDelete;
    hoverView = newView;
    hoverEmptyBtnSection = newEmptyBtn;
    hoverEmptyAction = newEmptyAction;
    hoverThumb = newThumbHover;

    const ViewMode rowMode = newRow.isEmpty() ? ViewMode::List : viewModeForRow(newRow);
    if (rowMode == ViewMode::Grid && newRow != previousRow) {
        const Row *row = rowByKey(newRow);
        if (row) {
            const QString name = row->kind == RowKind::App ? row->app.name : row->dir.name;
            const QFontMetrics fm(Theme::font(12, QFont::Normal));
            const qreal maxW = row->rect.width() - 4.0;
            if (fm.horizontalAdvance(name) > maxW + 0.5)
                QToolTip::showText(QCursor::pos(), name, q, QRect(), 1800);
            else
                QToolTip::hideText();
        }
    } else if (rowMode != ViewMode::Grid && newRow != previousRow) {
        QToolTip::hideText();
    }

    const bool clickable = newSection >= 0 || newEmptyBtn >= 0 ||
                           newEmptyAction || newThumbHover;
    q->setCursor(clickable ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (changed) q->update();
}

void AppListView::Private::selectKey(const QString &key)
{
    if (selectedKey == key) return;
    selectedKey = key;
    q->update();
}

void AppListView::Private::activateRow(const Row &row)
{
    if (row.kind == RowKind::App) {
        // Ignore repeat activations while the launching mask is up (mouse, double-click or Enter).
        if (launchingRows.contains(row.key)) return;
        launchingRows.insert(row.key, row.app.id);
        q->update();
        // Safety net: never leave the hourglass mask stuck if the launch handler never clears it.
        QTimer::singleShot(10000, q, [this, appId = row.app.id]() { q->stopLaunchingApp(appId); });
        emit q->appActivated(row.app.id);
    } else {
        emit q->folderActivated(row.dir.path, row.dir.name);
    }
}

// ---------------------------------------------------------------------------
// AppListView
// ---------------------------------------------------------------------------

AppListView::AppListView(AppState *state, QWidget *parent)
    : QWidget(parent), d(new Private)
{
    d->q = this;
    d->state = state;
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setCursor(Qt::ArrowCursor);
}

AppListView::~AppListView() = default;

void AppListView::setState(AppState *state)
{
    d->state = state;
    reload();
}

void AppListView::configure(const QString &query)
{
    const bool contextChanged = (d->query != query);
    d->query = query;
    if (contextChanged) {
        d->selectedKey.clear();
        d->hoverRowKey.clear();
        d->scroll = 0;
    }
    d->rebuild();
}

void AppListView::reload()
{
    d->rebuild();
}

void AppListView::selectAppById(const QString &appId)
{
    for (const QString &key : d->orderedKeys) {
        const Private::Row *row = d->rowByKey(key);
        if (row && row->kind == Private::RowKind::App && row->app.id == appId) {
            d->selectedKey = key;
            d->ensureVisibleKey(key);
            update();
            return;
        }
    }
}

void AppListView::scrollToGroup(const QString &groupId)
{
    for (const Private::Section &s : d->sections) {
        if (s.isGroup && s.id == groupId) {
            d->scroll = qBound<qreal>(0.0, s.top, d->maxScroll());
            d->updateThumb();
            update();
            return;
        }
    }
}

QString AppListView::selectedKey() const
{
    return d->selectedKey;
}

int AppListView::visibleRowCount() const
{
    return d->visibleRows;
}

void AppListView::clearDoubleClickState()
{
    d->resetFlash();
    d->pressedRowKey.clear();
    d->lastRowClickKey.clear();
    d->lastRowClickMs = 0;
    d->headerPressSection = -1;
    d->headerDragging = false;
    d->headerDragSection = -1;
    d->headerDropIndex = -1;
    d->draggingThumb = false;
    update();
}

void AppListView::stopLaunchingApp(const QString &appId)
{
    bool removed = false;
    for (auto it = d->launchingRows.begin(); it != d->launchingRows.end();) {
        if (it.value() == appId) {
            it = d->launchingRows.erase(it);
            removed = true;
        } else {
            ++it;
        }
    }
    if (removed) update();
}

bool AppListView::isAppLaunching(const QString &appId) const
{
    return d->launchingRows.values().contains(appId);
}

void AppListView::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    d->paint(p);
}

void AppListView::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    d->rebuild();
}

void AppListView::mouseMoveEvent(QMouseEvent *event)
{
    if (d->draggingThumb) {
        const qreal h = height();
        const qreal track = h - d->thumbRect.height();
        if (track > 1.0 && d->maxScroll() > 0.0) {
            const qreal delta = event->pos().y() - d->dragStartY;
            d->scroll = qBound<qreal>(0.0, d->dragStartScroll + delta * (d->maxScroll() / track), d->maxScroll());
            d->updateThumb();
            update();
        }
        return;
    }
    if (d->headerPressSection >= 0 && d->headerPressSection < d->sections.size()) {
        const QPointF delta = event->pos() - d->headerPressPos;
        if (!d->headerDragging) {
            if (qAbs(delta.x()) < QApplication::startDragDistance() &&
                qAbs(delta.y()) < QApplication::startDragDistance())
                return;
            d->headerDragging = true;
            d->headerDragSection = d->headerPressSection;
            d->hoverRowKey.clear();
            d->hoverOpen = false;
            d->hoverDelete = false;
            d->hoverView = false;
        }
        // Gentle auto-scroll near the top/bottom edges while dragging.
        if (event->pos().y() < 36.0) {
            d->scroll -= 16.0;
            d->clampScroll();
        } else if (event->pos().y() > height() - 36.0) {
            d->scroll += 16.0;
            d->clampScroll();
        }
        d->headerDragPos = QPointF(event->pos().x(), event->pos().y());
        d->headerDropIndex = d->computeHeaderDropIndex(d->headerDragPos);
        setCursor(Qt::ClosedHandCursor);
        update();
        return;
    }

    d->updateHover(QPointF(event->pos()));
}

void AppListView::mousePressEvent(QMouseEvent *event)
{
    d->pressedRowKey.clear();
    d->resetFlash();
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    const QPointF wt(event->pos());

    if (d->indicatorVisible() && d->thumbHitRect().contains(wt)) {
        d->draggingThumb = true;
        d->dragStartY = wt.y();
        d->dragStartScroll = d->scroll;
        update();
        return;
    }

    if (d->empty.mode != Private::EmptyMode::None) {
        if (d->empty.actionRect.contains(wt)) {
            emit emptyActionRequested(d->empty.actionKey);
        }
        return;
    }

    bool onOpen = false;
    bool onDelete = false;
    bool onView = false;
    const int hi = d->headerIndexAt(wt, &onOpen, &onDelete, &onView, true);
    if (hi >= 0) {
        const Private::Section &s = d->sections[hi];
        if (s.isGroup) {
            if (onView) {
                emit groupViewToggleRequested(s.id);
            } else if (onDelete) {
                emit groupDeleteRequested(s.id);
            } else if (onOpen) {
                emit groupOpenRequested(s.id);
            } else {
                // Defer collapse/expand to release so the same gesture can drag-reorder groups.
                d->headerPressSection = hi;
                d->headerPressPos = wt;
                d->headerDragOffset = QPointF(wt.x() - 4.0, wt.y() - d->headerTop(hi));
                d->headerDragging = false;
                d->headerDragSection = -1;
                d->headerDropIndex = -1;
            }
        }
        return;
    }

    const int eb = d->emptyGroupBtnAt(wt);
    if (eb >= 0) {
        emit groupOpenRequested(d->sections[eb].id);
        return;
    }

    Private::Row *row = d->rowAt(wt);
    if (!row) return;
    d->selectKey(row->key);
    d->pressedRowKey = row->key;
    d->beginPressFlash(row->key);
}

void AppListView::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    if (d->draggingThumb) {
        d->draggingThumb = false;
        d->updateHover(QPointF(event->pos()));
        update();
        return;
    }
    if (d->headerPressSection >= 0) {
        const int pressed = d->headerPressSection;
        if (d->headerDragging && d->headerDragSection >= 0 && d->headerDragSection < d->sections.size()) {
            const QString draggedId = d->sections[d->headerDragSection].id;
            const QVector<int> others = d->otherGroupSectionIndices();
            QStringList orderedIds;
            for (int secIdx : others) orderedIds.append(d->sections[secIdx].id);
            int insertAt = qBound(0, d->headerDropIndex, orderedIds.size());
            orderedIds.insert(insertAt, draggedId);
            d->headerPressSection = -1;
            d->headerDragging = false;
            d->headerDragSection = -1;
            d->headerDropIndex = -1;
            setCursor(Qt::ArrowCursor);
            emit groupsReordered(orderedIds);
            d->updateHover(QPointF(event->pos()));
            update();
            return;
        }

        d->headerPressSection = -1;
        d->headerDragging = false;
        d->headerDragSection = -1;
        bool onOpen = false, onDelete = false, onView = false;
        const int releaseHi = d->headerIndexAt(QPointF(event->pos()), &onOpen, &onDelete, &onView, true);
        if (releaseHi == pressed && pressed < d->sections.size() &&
            d->sections[pressed].isGroup && !onOpen && !onDelete && !onView)
            emit groupToggleRequested(d->sections[pressed].id);
        update();
        return;
    }
    if (d->state && d->state->singleClickLaunch) {
        const QString pressedKey = d->pressedRowKey;
        d->pressedRowKey.clear();
        if (!pressedKey.isEmpty()) {
            const QPointF wt(event->pos());
            if (d->empty.mode == Private::EmptyMode::None &&
                !(d->thumbVisible && d->thumbHitRect().contains(wt)) &&
                d->headerIndexAt(wt) < 0 && d->emptyGroupBtnAt(wt) < 0) {
                Private::Row *row = d->rowAt(wt);
                if (row && row->key == pressedKey) {
                    d->selectKey(row->key);
                    d->pulseFlash(row->key);
                    Private::Row copy = *row;
                    d->activateRow(copy);
                }
            }
        }
    } else {
        // Double-click mode: pair two releases on the same row within 200ms ourselves instead of
        // relying on the OS MouseButtonDblClick interval (which defaults to ~500ms).
        d->pressedRowKey.clear();
        const QPointF wt(event->pos());
        if (d->empty.mode == Private::EmptyMode::None &&
            !(d->thumbVisible && d->thumbHitRect().contains(wt)) &&
            d->headerIndexAt(wt) < 0 && d->emptyGroupBtnAt(wt) < 0) {
            Private::Row *row = d->rowAt(wt);
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (row && !d->lastRowClickKey.isEmpty() && row->key == d->lastRowClickKey &&
                now - d->lastRowClickMs <= kRowDoubleClickMs) {
                d->lastRowClickKey.clear();
                d->lastRowClickMs = 0;
                d->selectKey(row->key);
                d->pulseFlash(row->key);
                Private::Row copy = *row;
                d->activateRow(copy);
            } else {
                d->lastRowClickKey = row ? row->key : QString();
                d->lastRowClickMs = row ? now : 0;
            }
        } else {
            d->lastRowClickKey.clear();
            d->lastRowClickMs = 0;
        }
    }
    d->fadeFlash();
    QWidget::mouseReleaseEvent(event);
}

void AppListView::mouseDoubleClickEvent(QMouseEvent *event)
{
    // Double-click launch is handled by the 200ms release-pair logic in mouseReleaseEvent;
    // consume native DblClick here so it neither fires early nor clears the pending pair.
    d->pressedRowKey.clear();
    if (event->button() != Qt::LeftButton) QWidget::mouseDoubleClickEvent(event);
}

void AppListView::enterEvent(QEvent *event)
{
    QWidget::enterEvent(event);
    d->pointerInside = true;
    d->updateThumb();
    update();
}

void AppListView::leaveEvent(QEvent *event)
{
    Q_UNUSED(event);
    QToolTip::hideText();
    d->pressedRowKey.clear();
    d->lastRowClickKey.clear();
    d->lastRowClickMs = 0;
    d->pointerInside = false;
    d->hoverRowKey.clear();
    d->hoverSection = -1;
    d->hoverOpen = false;
    d->hoverDelete = false;
    d->hoverView = false;
    d->hoverEmptyBtnSection = -1;
    d->hoverEmptyAction = false;
    d->hoverThumb = false;
    d->fadeFlash();
    setCursor(Qt::ArrowCursor);
    update();
}

void AppListView::wheelEvent(QWheelEvent *event)
{
    d->pressedRowKey.clear();
    QToolTip::hideText();
    const QPoint pd = event->pixelDelta();
    if (!pd.isNull()) {
        const qreal before = d->scroll;
        d->scroll = qBound<qreal>(0.0, d->scroll - pd.y(), d->maxScroll());
        if (d->scroll != before) {
            d->updateThumb();
            update();
        }
        event->accept();
        return;
    }
    const int ad = event->angleDelta().y();
    if (ad != 0) {
        const qreal before = d->scroll;
        d->scroll = qBound<qreal>(0.0, d->scroll - (ad / 120.0) * 56.0, d->maxScroll());
        if (d->scroll != before) {
            d->updateThumb();
            update();
        }
        event->accept();
        return;
    }
    QWidget::wheelEvent(event);
}

void AppListView::keyPressEvent(QKeyEvent *event)
{
    if (d->empty.mode != Private::EmptyMode::None) {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) {
            emit emptyActionRequested(d->empty.actionKey);
            event->accept();
            return;
        }
        QWidget::keyPressEvent(event);
        return;
    }

    const int count = d->orderedKeys.size();
    if (count == 0) {
        QWidget::keyPressEvent(event);
        return;
    }

    int idx = d->orderedKeys.indexOf(d->selectedKey);
    int next = idx;

    const Private::Section *curSec = d->sectionForKey(d->selectedKey);
    const bool grid = curSec && curSec->viewMode == ViewMode::Grid && !curSec->rows.isEmpty();
    int secStart = -1;
    int secEnd = -1;
    if (grid) {
        secStart = d->orderedKeys.indexOf(curSec->rows.first().key);
        secEnd = secStart >= 0 ? secStart + curSec->rows.size() - 1 : -1;
    }
    const bool inSec = grid && secStart >= 0 && idx >= secStart && idx <= secEnd;
    const int cols = grid ? d->gridColumns() : 1;

    switch (event->key()) {
    case Qt::Key_Up:
        if (grid && secStart >= 0) {
            if (!inSec) next = secStart;
            else if (idx - secStart >= cols) next = idx - cols;
            else next = idx; // first grid row: keep current position
        } else {
            next = idx < 0 ? 0 : qMax(0, idx - 1);
        }
        break;
    case Qt::Key_Down:
        if (grid && secStart >= 0) {
            if (!inSec) next = secStart;
            else if (idx + cols <= secEnd) next = idx + cols;
            else next = idx; // target would pass the section's last row: keep current position
        } else {
            next = idx < 0 ? 0 : qMin(count - 1, idx + 1);
        }
        break;
    case Qt::Key_Left:
        if (grid && secStart >= 0)
            next = (inSec && idx > secStart) ? idx - 1 : secStart;
        else if (d->viewModeForRow(d->selectedKey) == ViewMode::Grid)
            next = idx < 0 ? 0 : qMax(0, idx - 1);
        else { QWidget::keyPressEvent(event); return; }
        break;
    case Qt::Key_Right:
        if (grid && secStart >= 0)
            next = (inSec && idx < secEnd) ? idx + 1 : (inSec ? idx : secStart);
        else if (d->viewModeForRow(d->selectedKey) == ViewMode::Grid)
            next = idx < 0 ? 0 : qMin(count - 1, idx + 1);
        else { QWidget::keyPressEvent(event); return; }
        break;
    case Qt::Key_Home:
        next = 0;
        break;
    case Qt::Key_End:
        next = count - 1;
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter: {
        const Private::Row *row = d->rowByKey(d->selectedKey);
        if (row) {
            d->pulseFlash(row->key);
            Private::Row copy = *row;
            d->activateRow(copy);
        }
        event->accept();
        return;
    }
    case Qt::Key_PageDown:
        d->scroll = qBound<qreal>(0.0, d->scroll + height() * 0.8, d->maxScroll());
        d->updateThumb();
        update();
        event->accept();
        return;
    case Qt::Key_PageUp:
        d->scroll = qBound<qreal>(0.0, d->scroll - height() * 0.8, d->maxScroll());
        d->updateThumb();
        update();
        event->accept();
        return;
    default:
        QWidget::keyPressEvent(event);
        return;
    }

    if (next < 0) next = 0;
    if (next >= count) next = count - 1;
    const QString key = d->orderedKeys[next];
    d->selectedKey = key;
    d->ensureVisibleKey(key);
    d->pulseFlash(key);
    d->updateHover(QPointF(-1, -1));
    d->hoverRowKey.clear();
    d->hoverSection = -1;
    update();
    event->accept();
}
