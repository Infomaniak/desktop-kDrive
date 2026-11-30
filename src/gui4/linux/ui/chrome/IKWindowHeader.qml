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

Item {
    id: root

    property alias backgroundData: customBackground.data
    property alias contentData: customContent.data
    required property var targetWindow
    // Window id of the user action log (see UserActionLog).
    required property string windowId
    property color backgroundColor: IKColors.surfacePrimary
    property bool titleVisible: true
    property string closeShortcutText: ""

    readonly property bool maximized: targetWindow.visibility === Window.Maximized
    readonly property real moveAreaWidth: windowMoveArea.width

    height: IKWindow.headerHeight

    Rectangle {
        anchors.fill: parent
        color: root.backgroundColor
    }

    Item {
        id: customBackground

        anchors.fill: parent
    }

    Item {
        id: windowMoveArea

        anchors.left: parent.left
        anchors.right: windowControls.left
        anchors.top: parent.top
        anchors.bottom: parent.bottom

        DragHandler {
            target: null
            acceptedButtons: Qt.LeftButton
            onActiveChanged: {
                if (active) {
                    root.targetWindow.startSystemMove()
                }
            }
        }

        IKWindowMenuHandler {
            targetWindow: root.targetWindow
            windowId: root.windowId
        }

        TapHandler {
            acceptedButtons: Qt.LeftButton
            onDoubleTapped: {
                if (root.maximized) {
                    UserActionLog.action("window.restore", { window: root.windowId, source: "headerDoubleClick" })
                    root.targetWindow.showNormal()
                } else {
                    UserActionLog.action("window.maximize", { window: root.windowId, source: "headerDoubleClick" })
                    root.targetWindow.showMaximized()
                }
            }
        }
    }

    Text {
        id: windowTitle

        anchors.left: parent.left
        anchors.leftMargin: IKSpacing.s16
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, IKWindow.titleMaxWidth)
        visible: root.titleVisible
        text: root.targetWindow.title
        color: IKColors.textPrimary
        font.pixelSize: IKFonts.headlineSize
        font.weight: IKFonts.emphasized
        elide: Text.ElideRight
    }

    Item {
        id: customContent

        anchors.left: root.titleVisible ? windowTitle.right : parent.left
        anchors.leftMargin: root.titleVisible ? IKSpacing.s16 : 0
        anchors.right: windowControls.left
        anchors.rightMargin: IKSpacing.s8
        anchors.top: parent.top
        anchors.bottom: parent.bottom
    }

    Row {
        id: windowControls

        anchors.right: parent.right
        anchors.top: parent.top
        height: parent.height
        spacing: 0

        IKWindowControlButton {
            targetWindow: root.targetWindow
            windowId: root.windowId
            controlType: IKWindowControlButton.Minimize
        }

        IKWindowControlButton {
            targetWindow: root.targetWindow
            windowId: root.windowId
            controlType: root.maximized ? IKWindowControlButton.Restore : IKWindowControlButton.Maximize
        }

        IKWindowControlButton {
            targetWindow: root.targetWindow
            windowId: root.windowId
            controlType: IKWindowControlButton.Close
            shortcutText: root.closeShortcutText
        }
    }
}
