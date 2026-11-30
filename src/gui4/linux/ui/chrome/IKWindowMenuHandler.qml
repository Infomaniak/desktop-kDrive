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
import kDrive.UI

// Right click on a window move area: opens the window manager menu (always on top, workspaces, close, ...), as on a
// native title bar. Shared by the window header and the move area kept above modals.
TapHandler {
    id: root

    required property var targetWindow
    required property string windowId

    acceptedButtons: Qt.RightButton
    // Button filtering does not apply to touch, and a stylus side button has no input serial the window manager accepts.
    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
    // On press, as native title bars and GTK do: the window manager then takes the pointer for its menu.
    onPressedChanged: {
        if (!pressed) {
            return
        }
        UserActionLog.action("window.menu", { window: root.windowId, source: "headerRightClick" })
        windowDecorationController.showWindowMenu(root.targetWindow, root.point.scenePosition)
    }
}
