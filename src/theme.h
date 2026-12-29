#pragma once

#include <QColor>
#include <QFont>
#include <QGuiApplication>
#include <QScreen>
#include <QString>

namespace Theme {

struct Colors {
    QColor windowBg;
    QColor titlebarBg;
    QColor barBg;
    QColor panel;
    QColor groupBg;
    QColor groupBgHover;
    QColor groupBodyTop;
    QColor groupBodyBottom;
    QColor line;
    QColor lineStrong;
    QColor text;
    QColor text2;
    QColor text3;
    QColor accent;
    QColor accentStrong;
    QColor accentSoft;
    QColor selectBg;
    QColor selectBgHover;
    QColor selectBar;
    QColor rowHover;
    QColor inputBg;
    QColor chipBg;
    QColor star;
    QColor starSoft;
    QColor wsTop;
    QColor danger;
    QColor dangerSoft;
    QColor primaryBg;
    QColor primaryHover;
    QColor primaryText;
    QColor brandLime;
    QColor brandInk;
    QColor folderFg;
    QColor folderBg1;
    QColor folderBg2;
    QColor scrim;
};

inline QColor rgba(int r, int g, int b, int a = 255) { return QColor(r, g, b, a); }

inline const Colors &light()
{
    static const Colors c = {
        rgba(252, 252, 250),   // windowBg
        rgba(245, 246, 242),   // titlebarBg
        rgba(247, 248, 245),   // barBg
        rgba(255, 255, 255),   // panel
        rgba(245, 247, 243),   // groupBg
        rgba(238, 242, 236),   // groupBgHover
        rgba(239, 246, 242),   // groupBodyTop (soft mint-white gradient start)
        rgba(249, 251, 248),   // groupBodyBottom (warm off-white gradient end)
        rgba(24, 43, 36, 19),  // line
        rgba(24, 43, 36, 33),  // lineStrong
        rgba(26, 41, 36),      // text
        rgba(82, 99, 93),      // text2
        rgba(122, 136, 130),   // text3
        rgba(29, 143, 109),    // accent
        rgba(17, 110, 82),     // accentStrong
        rgba(29, 143, 109, 26),// accentSoft
        rgba(237, 246, 220),   // selectBg
        rgba(230, 242, 207),   // selectBgHover
        rgba(130, 189, 58),    // selectBar
        rgba(243, 246, 241),   // rowHover
        rgba(240, 243, 238),   // inputBg
        rgba(24, 43, 36, 14),  // chipBg
        rgba(229, 155, 34),    // star
        rgba(229, 155, 34, 36),// starSoft
        rgba(238, 247, 234),   // wsTop
        rgba(198, 69, 52),     // danger
        rgba(198, 69, 52, 23), // dangerSoft
        rgba(21, 59, 50),      // primaryBg
        rgba(14, 45, 38),      // primaryHover
        rgba(246, 250, 245),   // primaryText
        rgba(201, 243, 108),   // brandLime
        rgba(19, 34, 29),      // brandInk
        rgba(217, 140, 31),    // folderFg
        rgba(255, 245, 223),   // folderBg1
        rgba(255, 232, 186),   // folderBg2
        rgba(8, 20, 16, 87),   // scrim
    };
    return c;
}

inline const Colors &colors() { return light(); }

inline QColor alpha(const QColor &c, int a)
{
    QColor r = c;
    r.setAlpha(a);
    return r;
}

inline QColor mix(const QColor &a, const QColor &b, qreal t)
{
    return QColor::fromRgbF(
        a.redF() * (1.0 - t) + b.redF() * t,
        a.greenF() * (1.0 - t) + b.greenF() * t,
        a.blueF() * (1.0 - t) + b.blueF() * t,
        a.alphaF() * (1.0 - t) + b.alphaF() * t);
}

inline bool integerScale()
{
    const QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen)
        return true;
    const qreal dpr = screen->devicePixelRatio();
    return qAbs(dpr - qRound(dpr)) < 0.01;
}

inline void applyFontRendering(QFont &f)
{
    if (integerScale()) {
        // 100% / 200% ...: use GDI with ClearType (CLEARTYPE_QUALITY) and full hinting,
        // exactly what native Win32 controls do. ClearType needs PreferAntialias without
        // NoSubpixelAntialias to select the subpixel RGB glyph path in Qt's raster engine.
        f.setHintingPreference(QFont::PreferFullHinting);
        f.setStyleStrategy(QFont::PreferAntialias);
    } else {
        // Fractional scaling (125%, 150% ...): DirectWrite renders scaled glyphs more
        // evenly than GDI, whose hinting is lost under a non-integer transform.
        f.setHintingPreference(QFont::PreferVerticalHinting);
    }
}

namespace detail {

inline QString &fontFamilyRef()
{
    static QString family;
    return family;
}

inline int &fontBaseSizeRef()
{
    static int baseSize = 12;
    return baseSize;
}

} // namespace detail

inline void setFontPreferences(const QString &family, int baseSize)
{
    detail::fontFamilyRef() = family.trimmed();
    detail::fontBaseSizeRef() = qBound(10, baseSize, 20);
}

inline QString fontFamily()
{
    return detail::fontFamilyRef();
}

inline int fontBaseSize()
{
    return detail::fontBaseSizeRef();
}

inline QStringList fontFamilies(const QString &preferred = QString())
{
    const QString custom = preferred.isEmpty() ? detail::fontFamilyRef() : preferred;
    if (!custom.isEmpty()) {
        return {custom,
                QStringLiteral("Segoe UI"),
                QStringLiteral("Microsoft YaHei UI"),
                QStringLiteral("Microsoft YaHei")};
    }
    return {QStringLiteral("Segoe UI Variable Text"),
            QStringLiteral("Segoe UI"),
            QStringLiteral("Microsoft YaHei UI"),
            QStringLiteral("Microsoft YaHei")};
}

inline int scaledPixelSize(int pixelSize)
{
    // Keep relative hierarchy between titles, body and captions while shifting the base size.
    return qMax(9, pixelSize + (detail::fontBaseSizeRef() - 12));
}

inline QFont font(int pixelSize, int weight = QFont::Normal)
{
    QFont f(QStringLiteral("Segoe UI"));
    // Explicit CJK fallback: without this Qt's Windows font fallback picks SimSun (宋体)
    // for Chinese, despite Microsoft YaHei UI being installed. Mixing the families in one
    // QFont keeps Segoe UI for Latin and Microsoft YaHei UI for Chinese, matching CSS.
    f.setFamilies(fontFamilies());
    f.setPixelSize(scaledPixelSize(pixelSize));
    f.setWeight(weight == QFont::DemiBold ? QFont::Bold : weight);
    applyFontRendering(f);
    return f;
}

inline QFont latinFont(int pixelSize, int weight = QFont::DemiBold)
{
    QFont f(QStringLiteral("Segoe UI"));
    f.setFamilies(fontFamilies());
    f.setPixelSize(scaledPixelSize(pixelSize));
    f.setWeight(weight);
    applyFontRendering(f);
    return f;
}

inline QString css(const QColor &c)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

} // namespace Theme
