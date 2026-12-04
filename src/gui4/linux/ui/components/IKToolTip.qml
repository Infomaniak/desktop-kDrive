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

import QtQuick
import QtQuick.Controls.Basic
import kDrive.UI

ToolTip {
    id: root

    property var targetButton: null
    property bool showRequested: targetButton && (targetButton.hovered || targetButton.visualFocus)

    property real maximumTextWidth: IKMainWindow.syncSelectorTooltipMaxWidth
    property color foregroundColor: IKColors.tooltipText
    property color surfaceColor: IKColors.tooltipSurface
    property real textLineHeight: 0
    // Transparent shadow margin of the hosting window: the tooltip stays on the visible surface, and flips below its
    // target when there is no room above. Without it, a window touching the top of the screen would show the tooltip
    // in its shadow, outside the screen.
    readonly property real hostShadowMargin: (root.parent?.Window.window as IKShadowedWindow)?.effectiveShadowMargin ?? 0

    visible: showRequested && text.length > 0 && parent && parent.Window.active
             && (!targetButton || (targetButton.visible && targetButton.enabled && !targetButton.down))
    focus: false
    delay: IKMainWindow.tooltipDelay
    timeout: -1
    padding: IKMainWindow.syncSelectorTooltipPadding
    margins: IKMainWindow.tooltipWindowMargin + hostShadowMargin

    contentItem: Text {
        width: Math.min(implicitWidth, root.maximumTextWidth)
        text: root.text
        // Tooltips mostly show folder, file, and drive names: never interpret them as markup.
        textFormat: Text.PlainText
        color: root.foregroundColor
        font.pixelSize: IKFonts.bodySize
        lineHeightMode: root.textLineHeight > 0 ? Text.FixedHeight : Text.ProportionalHeight
        lineHeight: root.textLineHeight > 0 ? root.textLineHeight : 1
        // Long file names and paths have no space to break at: they wrap anywhere instead of being cut.
        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
    }

    background: Rectangle {
        radius: IKMainWindow.syncSelectorTooltipRadius
        color: root.surfaceColor
    }
}
