/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "accentpalette.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace KDC::AccentPalette {

namespace {

struct LinearRgb {
        double red{0.0};
        double green{0.0};
        double blue{0.0};
};

struct Oklch {
        double lightness{0.0};
        double chroma{0.0};
        double hue{0.0}; // Radians.
};

// Below this chroma, a color is gray and its hue is meaningless.
constexpr double achromaticChroma = 1e-4;
constexpr double lightnessStep = 0.005;
constexpr int32_t maxContrastSteps = 200;
constexpr int32_t chromaBisectionSteps = 24;
constexpr double gamutTolerance = 1e-6;

double toLinear(const double component) {
    return component <= 0.04045 ? component / 12.92 : std::pow((component + 0.055) / 1.055, 2.4);
}

double toGamma(const double component) {
    return component <= 0.0031308 ? 12.92 * component : 1.055 * std::pow(component, 1.0 / 2.4) - 0.055;
}

LinearRgb toLinearRgb(const QColor &color) {
    return {toLinear(color.redF()), toLinear(color.greenF()), toLinear(color.blueF())};
}

/** Björn Ottosson's sRGB to OKLab conversion, then to polar coordinates. */
Oklch toOklch(const QColor &color) {
    const LinearRgb rgb = toLinearRgb(color);
    const double l = std::cbrt(0.4122214708 * rgb.red + 0.5363325363 * rgb.green + 0.0514459929 * rgb.blue);
    const double m = std::cbrt(0.2119034982 * rgb.red + 0.6806995451 * rgb.green + 0.1073969566 * rgb.blue);
    const double s = std::cbrt(0.0883024619 * rgb.red + 0.2817188376 * rgb.green + 0.6299787005 * rgb.blue);

    const double lightness = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
    const double a = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double b = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;

    return {lightness, std::hypot(a, b), std::atan2(b, a)};
}

LinearRgb toLinearRgb(const Oklch &color) {
    const double a = color.chroma * std::cos(color.hue);
    const double b = color.chroma * std::sin(color.hue);
    const double l = std::pow(color.lightness + 0.3963377774 * a + 0.2158037573 * b, 3);
    const double m = std::pow(color.lightness - 0.1055613458 * a - 0.0638541728 * b, 3);
    const double s = std::pow(color.lightness - 0.0894841775 * a - 1.2914855480 * b, 3);

    return {4.0767416621 * l - 3.3077085621 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
            -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
}

bool isInGamut(const LinearRgb &rgb) {
    const auto isComponent = [](const double component) {
        return component >= -gamutTolerance && component <= 1.0 + gamutTolerance;
    };
    return isComponent(rgb.red) && isComponent(rgb.green) && isComponent(rgb.blue);
}

/** Converts to sRGB, reducing the chroma until the color fits in the sRGB gamut, so that the hue is kept. */
QColor toColor(Oklch color, const float alpha) {
    color.lightness = std::clamp(color.lightness, 0.0, 1.0);

    if (!isInGamut(toLinearRgb(color))) {
        double inGamutChroma = 0.0;
        double outOfGamutChroma = color.chroma;
        for (int32_t step = 0; step < chromaBisectionSteps; ++step) {
            const double chroma = (inGamutChroma + outOfGamutChroma) / 2.0;
            if (isInGamut(toLinearRgb(Oklch{color.lightness, chroma, color.hue}))) {
                inGamutChroma = chroma;
            } else {
                outOfGamutChroma = chroma;
            }
        }
        color.chroma = inGamutChroma;
    }

    const LinearRgb rgb = toLinearRgb(color);
    const auto toComponent = [](const double component) {
        return static_cast<float>(std::clamp(toGamma(std::clamp(component, 0.0, 1.0)), 0.0, 1.0));
    };
    return QColor::fromRgbF(toComponent(rgb.red), toComponent(rgb.green), toComponent(rgb.blue), alpha);
}

/** WCAG 2 relative luminance. */
double relativeLuminance(const QColor &color) {
    const LinearRgb rgb = toLinearRgb(color);
    return 0.2126 * rgb.red + 0.7152 * rgb.green + 0.0722 * rgb.blue;
}

/** WCAG 2 contrast ratio, from 1 to 21. */
double contrastRatio(const QColor &first, const QColor &second) {
    const double firstLuminance = relativeLuminance(first);
    const double secondLuminance = relativeLuminance(second);
    return (std::max(firstLuminance, secondLuminance) + 0.05) / (std::min(firstLuminance, secondLuminance) + 0.05);
}

} // namespace

QColor deriveTone(const QColor &systemAccent, const QColor &brandAccent, const QColor &brandTone,
                  const QColor &contrastReference) {
    if (!systemAccent.isValid() || !brandAccent.isValid() || !brandTone.isValid()) {
        return brandTone;
    }

    const Oklch accent = toOklch(systemAccent);
    const Oklch brand = toOklch(brandAccent);
    const Oklch brandToneLch = toOklch(brandTone);

    Oklch tone = brandToneLch;
    tone.chroma = brand.chroma < achromaticChroma ? accent.chroma : brandToneLch.chroma * accent.chroma / brand.chroma;
    if (accent.chroma >= achromaticChroma) {
        tone.hue = std::remainder(brandToneLch.hue + accent.hue - brand.hue, 2.0 * std::numbers::pi);
    }

    const float alpha = brandTone.alphaF();
    QColor color = toColor(tone, alpha);
    if (!contrastReference.isValid()) {
        return color;
    }

    // Move away from the reference: darker when the reference is lighter than the brand tone, lighter otherwise.
    const double targetContrast = contrastRatio(brandTone, contrastReference);
    const double direction = relativeLuminance(contrastReference) > relativeLuminance(brandTone) ? -1.0 : 1.0;
    int32_t step = 0;
    while (step < maxContrastSteps && contrastRatio(color, contrastReference) < targetContrast) {
        tone.lightness += direction * lightnessStep;
        if (tone.lightness <= 0.0 || tone.lightness >= 1.0) {
            break;
        }
        color = toColor(tone, alpha);
        ++step;
    }

    return color;
}

} // namespace KDC::AccentPalette
