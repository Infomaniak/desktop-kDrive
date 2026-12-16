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

pragma ComponentBehavior: Bound

import QtQuick
import kDrive.UI

Rectangle {
    id: root

    required property var controller
    // Status of the state shown before: the first state after loading is not announced, the window is read then.
    property int previousStatus: HomeController.Loading

    // Announces to screen readers the end of a synchronization, a pause or the loss of the connection, while the window
    // is in use. Entering a synchronization is not announced: it would repeat with every change.
    function announceStatus() {
        const status = root.controller.status;
        const announced = status === HomeController.UpToDate || status === HomeController.Paused
                          || status === HomeController.Offline;
        const state = stateLoader.item as HomeStateContent;
        if (announced && root.previousStatus !== HomeController.Loading && root.Window.active && state) {
            root.Accessible.announce(state.title);
        }
        root.previousStatus = status;
    }

    radius: IKRadius.r16
    clip: true
    color: IKColors.surfaceSecondary
    border.width: 1
    border.color: IKColors.accentSecondary

    // Background and accent glow: an ellipse centered above the panel, drawn by a dithered shader so that it does not
    // band on large panels. The shader reads its uniforms from the properties of the same name.
    ShaderEffect {
        id: glow

        readonly property real radiusX: Math.max(1, glow.width * IKMainWindow.homeStatusGlowRadiusX)
        readonly property real radiusY: Math.max(1, glow.height * IKMainWindow.homeStatusGlowRadiusY)
        readonly property real centerY: glow.height * IKMainWindow.homeStatusGlowCenterY
        readonly property color backgroundColor: root.color
        readonly property color glowColor: IKColors.accentSecondary
        readonly property vector2d itemSize: Qt.vector2d(glow.width, glow.height)
        readonly property vector2d glowCenter: Qt.vector2d(glow.width / 2, glow.centerY)
        readonly property vector2d glowRadius: Qt.vector2d(glow.radiusX, glow.radiusY)
        readonly property real cornerRadius: Math.max(0, root.radius - root.border.width)
        readonly property real intensity: IKMainWindow.homeStatusGlowOpacity

        x: root.border.width
        y: root.border.width
        width: Math.max(0, root.width - 2 * root.border.width)
        height: Math.max(0, root.height - 2 * root.border.width)
        fragmentShader: "qrc:/shaders/homestatusglow.frag.qsb"
    }

    Loader {
        id: stateLoader

        anchors.fill: parent
        anchors.margins: IKSpacing.s16
        onLoaded: root.announceStatus()
        sourceComponent: {
            switch (root.controller.status) {
            case HomeController.UpToDate:
                return upToDateComponent
            case HomeController.Syncing:
                return syncingComponent
            case HomeController.Paused:
                return pausedComponent
            case HomeController.Offline:
                return offlineComponent
            case HomeController.SetupRequired:
                return setupRequiredComponent
            default:
                return loadingComponent
            }
        }
    }

    Component {
        id: upToDateComponent

        HomeUpToDateState {
            controller: root.controller
            anchors.fill: parent
        }
    }

    Component {
        id: syncingComponent

        HomeSyncingState {
            controller: root.controller
            anchors.fill: parent
        }
    }

    Component {
        id: pausedComponent

        HomePausedState {
            controller: root.controller
            anchors.fill: parent
        }
    }

    Component {
        id: offlineComponent

        HomeOfflineState {
            controller: root.controller
            anchors.fill: parent
        }
    }

    Component {
        id: setupRequiredComponent

        HomeSetupRequiredState {
            controller: root.controller
            anchors.fill: parent
        }
    }

    Component {
        id: loadingComponent

        HomeLoadingState {
            controller: root.controller
            anchors.fill: parent
        }
    }
}
