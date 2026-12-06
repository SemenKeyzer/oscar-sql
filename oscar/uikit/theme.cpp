/* Theme module
 *
 * Copyright (c) 2026 The OSCAR Team
 *
 * This file is subject to the terms and conditions of the GNU General Public
 * License. See the file COPYING in the main directory of the source code
 * for more details. */

#include "theme.h"

#include <QApplication>
#include <QGuiApplication>

#include <cmath>

namespace Theme {

namespace {

//! \brief Returns \a a moved a fraction \a t (0-1) of the way towards \a b
QColor mix(const QColor &a, const QColor &b, qreal t)
{
    auto ch = [t](int x, int y) { return qRound(x + (y - x) * t); };
    return QColor(ch(a.red(), b.red()), ch(a.green(), b.green()), ch(a.blue(), b.blue()));
}

//! \brief A colour with one value for light palettes and one for dark palettes
struct Pair {
    QColor light;
    QColor dark;
    QColor pick(bool dark) const { return dark ? this->dark : light; }
};

// Status colours. Good and Warn are the Oximetry Wizard's values.
const Pair kGood { QColor(0x1b, 0x6b, 0x43), QColor(0x6f, 0xcf, 0x97) };
const Pair kWarn { QColor(0x9a, 0x4a, 0x00), QColor(0xf2, 0xb3, 0x6b) };
const Pair kBad { QColor(0xc4, 0x37, 0x2c), QColor(0xf2, 0x8b, 0x82) };

// "By group" hues, mixed into the surface for card tints and borders
const QColor kBreath(0x7a, 0x5b, 0xc7);
const QColor kMask(0x2f, 0x80, 0xc8);
const QColor kUsage(0xb5, 0x82, 0x1f);

// Tinted alternate rows. Light: the Statistics report's pale green. Dark: the surface moved
// towards a saturated green, since a pale green mixed in thinly comes out as a muddy grey.
const QColor kRowTintLight(0xe8, 0xff, 0xe8);
const QColor kRowTintDarkSource(0x22, 0x9d, 0x5e);
constexpr qreal kRowTintDarkMix = 0.22;

// How far each derived colour moves from the surface towards its source colour
constexpr qreal kSoft = 0.14;   // icon boxes, chips
constexpr qreal kTint = 0.07;   // card backgrounds
constexpr qreal kLine = 0.30;   // card borders

// Light-mode neutral for thin marks. Neutral (text 38% of the way to the surface) is about as
// bright as the light Good green, so a gray arrow and a green arrow look alike; this gray is
// clearly lighter while keeping 3:1 contrast with the comparison boxes' fill (Surface2).
constexpr qreal kNeutralMarkLight = 0.52;

// Minimum contrast of AccentInk against the surface: the usual minimum for text, which also
// covers the icons and outlines drawn in it (3:1 needed)
constexpr double kAccentInkContrast = 4.5;

//! \brief WCAG relative luminance of \a c (0 = black, 1 = white)
double luminance(const QColor &c)
{
    auto lin = [](double s) { return s <= 0.03928 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(c.redF()) + 0.7152 * lin(c.greenF()) + 0.0722 * lin(c.blueF());
}

/*! \brief Returns \a c with its hue and saturation kept and its lightness moved away from
           \a background until the two reach \a ratio contrast (or black / white is reached)

    Works in HSL, so a pale colour keeps its colourfulness as it darkens: macOS's pale
    selection blue #a5cdff becomes a clear blue (#0057c2-ish), where QColor::darker(), which
    lowers HSV value only, would turn it grey-blue. */
QColor withContrast(const QColor &c, const QColor &background, double ratio)
{
    const bool darken = luminance(background) > 0.18;    // about where black and white contrast equally
    QColor hsl = c.toHsl();
    const int hue = hsl.hslHue(), sat = hsl.hslSaturation();
    for (int l = hsl.lightness(); l >= 0 && l <= 255; l += darken ? -1 : 1) {
        QColor out = QColor::fromHsl(hue, sat, l);
        if (contrast(out, background) >= ratio) return out.toRgb();
    }
    return darken ? QColor(Qt::black) : QColor(Qt::white);
}

/*! \brief Accent-coloured ink for text, icons and outlines on \a base

    The usual darker (light) or lighter (dark) shade of the system accent where that is legible.
    Where it isn't, as with macOS, whose Highlight is the pale text-selection colour, the accent's
    own hue moved until it has enough contrast, so the user's accent colour still shows. */
QColor accentInk(const QColor &accent, const QColor &base, bool dark)
{
    const QColor shade = dark ? accent.lighter(140) : accent.darker(130);
    if (contrast(shade, base) >= kAccentInkContrast) return shade;
    return withContrast(accent, base, kAccentInkContrast);
}

} // namespace

double contrast(const QColor &a, const QColor &b)
{
    const double la = luminance(a), lb = luminance(b);
    return (qMax(la, lb) + 0.05) / (qMin(la, lb) + 0.05);
}

bool isDark(const QPalette &palette)
{
    return palette.color(QPalette::Base).lightness() < 128;
}

QColor color(Role role, const QPalette &p)
{
    const bool dark = isDark(p);
    const QColor base = p.color(QPalette::Base);
    const QColor text = p.color(QPalette::Text);
    const QColor accent = p.color(QPalette::Highlight);
    const QColor good = kGood.pick(dark);
    const QColor bad = kBad.pick(dark);
    const QColor warn = kWarn.pick(dark);
    const QColor neutral = mix(text, base, 0.38);

    switch (role) {
    case Role::Page:            return p.color(QPalette::Window);
    case Role::Surface:         return base;
    case Role::Surface2:        return mix(base, text, dark ? 0.08 : 0.045);
    case Role::Ink:             return text;
    case Role::Ink2:            return mix(text, base, 0.28);
    case Role::Ink3:            return p.color(QPalette::PlaceholderText);
    case Role::Line:            return p.color(QPalette::Mid);
    case Role::Accent:          return accent;
    case Role::AccentInk:       return accentInk(accent, base, dark);
    case Role::AccentSoft:      return mix(base, accent, dark ? 0.22 : 0.12);
    case Role::OnAccent:        return p.color(QPalette::HighlightedText);
    case Role::Good:            return good;
    case Role::GoodSoft:        return mix(base, good, kSoft);
    case Role::GoodTint:        return mix(base, good, kTint);
    case Role::GoodLine:        return mix(base, good, kLine);
    case Role::Bad:             return bad;
    case Role::BadSoft:         return mix(base, bad, kSoft);
    case Role::BadTint:         return mix(base, bad, kTint);
    case Role::BadLine:         return mix(base, bad, kLine);
    case Role::Neutral:         return neutral;
    case Role::NeutralSoft:     return mix(base, text, 0.06);
    case Role::NeutralMark:     return dark ? neutral : mix(text, base, kNeutralMarkLight);
    case Role::Warn:            return warn;
    case Role::WarnSoft:        return mix(base, warn, 0.12);
    case Role::WarnLine:        return mix(base, warn, 0.35);
    case Role::GroupBreath:     return mix(base, kBreath, kTint);
    case Role::GroupBreathLine: return mix(base, kBreath, kLine);
    case Role::GroupMask:       return mix(base, kMask, kTint);
    case Role::GroupMaskLine:   return mix(base, kMask, kLine);
    case Role::GroupUsage:      return mix(base, kUsage, kTint);
    case Role::GroupUsageLine:  return mix(base, kUsage, kLine);
    case Role::RowTint:         return dark ? mix(base, kRowTintDarkSource, kRowTintDarkMix) : kRowTintLight;
    case Role::Shadow:          return QColor(0, 0, 0, dark ? 90 : 20);
    case Role::Count:           break;
    }
    return QColor();
}

QColor color(Role role)
{
    return color(role, QGuiApplication::palette());
}

QString css(const QColor &c)
{
    if (c.alpha() == 255) return c.name();
    return QString("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

QString css(Role role)
{
    return css(color(role));
}

QFont font(qreal scale, QFont::Weight weight, const QFont &base)
{
    QFont f = base;
    if (base.pointSizeF() > 0) {
        f.setPointSizeF(base.pointSizeF() * scale);
    } else {
        f.setPixelSize(qMax(1, qRound(base.pixelSize() * scale)));
    }
    f.setWeight(qMax(base.weight(), weight));
    return f;
}

QFont font(qreal scale, QFont::Weight weight)
{
    return font(scale, weight, QApplication::font());
}

} // namespace Theme
