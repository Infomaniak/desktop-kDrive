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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

pragma Singleton
import QtQuick

QtObject {
    readonly property real headerHeight: 48
    readonly property real titleMaxWidth: 240
    readonly property real controlButtonWidth: 46
    readonly property real controlIconSize: 10
    readonly property real resizeHandleThickness: 8
    // Minimum window content size when half of the screen is smaller than a window's own minimum, so that half-screen
    // snapping fits (layout checked at 720x416 content).
    readonly property real minimumSnappedContentWidth: 720
    readonly property real minimumSnappedContentHeight: 400
    // Space left for the desktop panels, which Wayland does not report.
    readonly property real snapPanelsAllowance: 72
}
