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

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Effects
import QtQuick.Templates as T
import kDrive.UI

// An ApplicationWindow carries a locale, which its controls and popups inherit and screen readers use to pick a voice.
T.ApplicationWindow {
    id: root

    default property alias windowContentData: contentHost.data
    property alias headerBackgroundData: windowHeader.backgroundData
    property alias headerData: windowHeader.contentData
    // Stable id of the window in the user action log (see UserActionLog): it logs its showing, hiding and closing.
    required property string windowId

    property real contentWidth: 900
    property real contentHeight: 600
    property real minimumContentWidth: 0
    property real minimumContentHeight: 0
    property color surfaceColor: IKColors.surfacePrimary
    property bool customShadowEnabled: false
    readonly property bool customShadowActive: customShadowEnabled
                                                && windowDecorationController.customShadowsSupported
    property bool headerVisible: customShadowActive
    property bool headerOverlaysContent: false
    property bool windowTitleVisible: true
    property real surfaceRadius: customFrameVisible ? IKRadius.r16 : 0
    property bool windowDecorationReady: false

    readonly property real shadowMargin: IKShadows.windowMargin
    readonly property bool customFrameVisible: customShadowActive
                                                && visibility !== Window.Maximized
                                                && visibility !== Window.FullScreen
    readonly property real reservedHeaderHeight: headerVisible && !headerOverlaysContent ? IKWindow.headerHeight : 0
    // Space of the window's screen left by the panels, in logical pixels: 0 while the screen is unknown. On a small
    // screen or a high scale factor (1920x1080 at 200% leaves about 960x512), it is smaller than the default size.
    readonly property real screenAvailableWidth: Math.min(Screen.width, Screen.desktopAvailableWidth)
    readonly property real screenAvailableHeight: Math.min(Screen.height, Screen.desktopAvailableHeight)
    // X11 reports the panels in the available space, Wayland does not.
    readonly property bool panelsReported: screenAvailableWidth < Screen.width || screenAvailableHeight < Screen.height
    // What the window may use: when the panels are not reported, IKWindow.panelsAllowance is left for them. A minimum
    // above the real work area would prevent the window manager from maximizing the window.
    readonly property real screenUsableWidth: usableScreenSize(screenAvailableWidth)
    readonly property real screenUsableHeight: usableScreenSize(screenAvailableHeight)
    // The window manager knows the shadow margin (see WindowDecorationController) and only places the surface: the
    // screen limits below apply to the surface, and the shadow may extend beyond the screen.
    readonly property real reservedShadowMargin: customShadowActive ? shadowMargin : 0
    readonly property real effectiveShadowMargin: customFrameVisible ? reservedShadowMargin : 0
    readonly property real effectiveHeaderHeight: headerVisible && visibility !== Window.FullScreen
                                                  ? IKWindow.headerHeight
                                                  : 0
    readonly property real surfaceWidth: Math.max(0, width - 2 * effectiveShadowMargin)
    readonly property real surfaceHeight: Math.max(0, height - 2 * effectiveShadowMargin)
    // The minimum surface height does not fit the screen: the window is shorter than its layouts are designed for.
    readonly property bool shorterThanDesigned: screenUsableHeight > 0
                                                && minimumContentHeight + reservedHeaderHeight > screenUsableHeight
    readonly property rect headerMoveArea: Qt.rect(effectiveShadowMargin, effectiveShadowMargin,
                                                   windowHeader.moveAreaWidth, effectiveHeaderHeight)

    function usableScreenSize(available: real): real {
        if (available <= 0) {
            return 0
        }
        return panelsReported ? available : Math.max(1, available - IKWindow.panelsAllowance)
    }

    // Keeps a size within the screen, so that the window and its bottom buttons stay reachable on a small screen.
    function fitToScreen(size: real, available: real): real {
        return available > 0 ? Math.min(size, available) : size
    }

    // Reduces a window whose default size does not fit its screen. Any other window keeps its size, which the user may
    // have chosen, when it moves to another screen.
    function fitToSmallScreen() {
        if (visibility === Window.Maximized || visibility === Window.FullScreen) {
            return
        }
        if (contentWidth > fitToScreen(contentWidth, screenUsableWidth) && surfaceWidth > screenUsableWidth) {
            width = screenUsableWidth + 2 * reservedShadowMargin
        }
        const defaultHeight = contentHeight + reservedHeaderHeight
        if (defaultHeight > fitToScreen(defaultHeight, screenUsableHeight) && surfaceHeight > screenUsableHeight) {
            height = screenUsableHeight + 2 * reservedShadowMargin
        }
    }

    function updateWindowDecoration() {
        if (!windowDecorationReady) {
            return
        }
        windowDecorationController.updateWindowDecoration(root, customShadowActive, effectiveShadowMargin,
                                                          IKWindow.resizeHandleThickness)
    }

    flags: customShadowActive ? Qt.Window | Qt.FramelessWindowHint : Qt.Window
    // Follows the language of the interface, which is applied once the parameters arrive, after the window opens.
    locale: Qt.locale(Qt.uiLanguage)
    color: customShadowActive ? "transparent" : surfaceColor
    width: contentWidth + 2 * reservedShadowMargin
    height: contentHeight + reservedHeaderHeight + 2 * reservedShadowMargin
    // The effective margin, not the reserved one: maximized, the published margin is 0 and the window manager would
    // receive the shadow as part of the minimum, which can exceed the work area.
    minimumWidth: fitToScreen(minimumContentWidth, screenUsableWidth) + 2 * effectiveShadowMargin
    minimumHeight: fitToScreen(minimumContentHeight + reservedHeaderHeight, screenUsableHeight)
                   + 2 * effectiveShadowMargin
    // Keep native Wayland surface allocations within the virtual desktop. Mesa can otherwise receive a null image
    // after an excessively large interactive resize and crash while swapping the window's EGL buffers.
    // The native window includes the shadow margin published to the window manager (see WindowDecorationController):
    // a maximized or tiled window gets the available area plus that margin, which a bound on the area alone would
    // shrink by twice the margin.
    maximumWidth: Math.max(minimumWidth, Screen.desktopAvailableWidth + 2 * reservedShadowMargin)
    maximumHeight: Math.max(minimumHeight, Screen.desktopAvailableHeight + 2 * reservedShadowMargin)

    onWidthChanged: updateWindowDecoration()
    onHeightChanged: updateWindowDecoration()
    onScreenUsableWidthChanged: fitToSmallScreen()
    onScreenUsableHeightChanged: fitToSmallScreen()
    // The header appears at the end of onboarding and makes the default height grow.
    onReservedHeaderHeightChanged: Qt.callLater(fitToSmallScreen)
    onDevicePixelRatioChanged: updateWindowDecoration()
    onCustomShadowActiveChanged: updateWindowDecoration()
    onEffectiveShadowMarginChanged: updateWindowDecoration()

    Component.onCompleted: {
        fitToSmallScreen()
        windowDecorationReady = true
        updateWindowDecoration()
    }

    onVisibleChanged: UserActionLog.window(root.windowId, root.visible)
    // Covers the close button, Ctrl+W and the window manager (Alt+F4) alike.
    onClosing: UserActionLog.action("window.close", { window: root.windowId })

    Item {
        anchors.fill: parent

        MultiEffect {
            id: windowShadow

            anchors.fill: parent
            visible: root.effectiveShadowMargin > 0
            source: Item {
                width: windowShadow.width
                height: windowShadow.height

                Rectangle {
                    x: root.effectiveShadowMargin
                    y: root.effectiveShadowMargin
                    width: root.surfaceWidth
                    height: root.surfaceHeight
                    radius: root.surfaceRadius
                    color: root.surfaceColor
                }
            }
            shadowEnabled: true
            shadowColor: IKShadows.windowColor
            shadowOpacity: IKShadows.windowOpacity
            shadowBlur: 1
            shadowHorizontalOffset: IKShadows.windowOffsetX
            shadowVerticalOffset: IKShadows.windowOffsetY
            blurMax: IKShadows.windowBlur
        }

        Rectangle {
            id: surface

            x: root.effectiveShadowMargin
            y: root.effectiveShadowMargin
            width: root.surfaceWidth
            height: root.surfaceHeight
            color: root.surfaceColor
            radius: root.surfaceRadius
            layer.enabled: root.customFrameVisible
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: surfaceMask
            }

            IKWindowHeader {
                id: windowHeader

                closeShortcutText: closeShortcut.nativeText
                windowId: root.windowId

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                height: root.effectiveHeaderHeight
                visible: root.effectiveHeaderHeight > 0
                targetWindow: root
                backgroundColor: root.surfaceColor
                titleVisible: root.windowTitleVisible
                z: 1
            }

            Item {
                id: contentHost

                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: root.headerOverlaysContent || !windowHeader.visible ? parent.top : windowHeader.bottom
                anchors.bottom: parent.bottom
            }
        }

        Rectangle {
            id: surfaceMask

            width: surface.width
            height: surface.height
            radius: root.surfaceRadius
            color: "white"
            visible: false
            layer.enabled: true
        }

        IKWindowResizeHandles {
            anchors.fill: parent
            targetWindow: root
            surfaceInset: root.effectiveShadowMargin
            visible: root.customFrameVisible
        }
    }

    // Same path as the window close button, so each window keeps its own closing behavior.
    Shortcut {
        id: closeShortcut

        sequences: [ StandardKey.Close ] // Ctrl+W
        autoRepeat: false
        context: Qt.WindowShortcut
        onActivated: {
            UserActionLog.action("shortcut.close", { window: root.windowId })
            root.close()
        }
    }
}
