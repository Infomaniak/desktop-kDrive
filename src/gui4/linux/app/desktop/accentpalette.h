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

#pragma once

#include <QColor>

namespace KDC::AccentPalette {

/**
 * Derives a tone of the brand palette from the desktop accent color, in OKLCH:
 * - the lightness stays the one of `brandTone`;
 * - the hue and chroma move from `brandAccent` to `systemAccent`, so an accent equal to `brandAccent` gives the brand
 *   palette back;
 * - the tone then moves away from `contrastReference` until it has at least the WCAG contrast `brandTone` has with it.
 *
 * Returns `brandTone` when `systemAccent` is invalid.
 */
QColor deriveTone(const QColor &systemAccent, const QColor &brandAccent, const QColor &brandTone,
                  const QColor &contrastReference);

} // namespace KDC::AccentPalette
