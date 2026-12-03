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
import QtQuick.Controls
import kDrive.UI

Rectangle {
    id: root

    // Prefix of the user action log ids of this file (see UserActionLog).
    readonly property string actionIdPrefix: "main.toolbar"

    signal settingsRequested
    signal searchRequested

    required property var appRouter
    required property var controller
    property bool searchAvailable: false
    property string searchShortcutText: ""
    property string settingsShortcutText: ""

    readonly property int currentTab: root.appRouter.currentMainTabIndex
    readonly property int tabActivities: AppRouter.Activities
    readonly property int tabStorage: AppRouter.Storage
    readonly property var activitiesNavigation: root.appRouter.activitiesNavigation
    readonly property bool canGoBack: root.currentTab === root.tabActivities && root.activitiesNavigation.canGoBack

    color: "transparent"

    function tooltipWithShortcut(label, shortcutText) {
        return shortcutText.length > 0 ? label + " (" + shortcutText + ")" : label;
    }

    HeaderIconButton {
        id: backButton

        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        visible: root.canGoBack
        iconSource: "qrc:/assets/settings/chevron-left.svg"
        text: qsTrId("accessibilityBack")
        Accessible.description: qsTrId("tabTitleActivities")
        actionId: root.actionIdPrefix + ".back"
        actionDetails: {
            switch (root.activitiesNavigation.currentPage) {
            case ActivitiesNavigation.Errors:
                return { page: "errors" };
            case ActivitiesNavigation.ConflictsQuick:
                return { page: "conflictsQuick" };
            case ActivitiesNavigation.ConflictsList:
                return { page: "conflictsList" };
            default:
                return {};
            }
        }
        onClicked: root.activitiesNavigation.back()
    }

    Text {
        id: titleLabel

        anchors.left: root.canGoBack ? backButton.right : parent.left
        anchors.leftMargin: root.canGoBack ? IKSpacing.s12 : 0
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, Math.max(0, actionsRow.x - x - IKSpacing.s16))
        text: {
            switch (root.currentTab) {
            case root.tabActivities:
                switch (root.activitiesNavigation.currentPage) {
                case ActivitiesNavigation.Errors:
                    return qsTrId("errorPageTitle")
                case ActivitiesNavigation.ConflictsQuick:
                case ActivitiesNavigation.ConflictsList:
                    return qsTrId("conflictErrorTitle")
                default:
                    return qsTrId("tabTitleActivities")
                }
            case root.tabStorage:
                return qsTrId("tabTitleStorage")
            default:
                return qsTrId("tabTitleHome")
            }
        }
        color: IKColors.textPrimary
        font.pixelSize: IKFonts.headlineSize
        font.weight: IKFonts.emphasized
        elide: Text.ElideRight
    }

    Row {
        id: actionsRow

        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: IKSpacing.s8

        HeaderIconButton {
            iconSource: "qrc:/assets/main/home/headphones.svg"
            text: qsTrId("infomaniakSupport")
            actionId: root.actionIdPrefix + ".support"
            onClicked: root.controller.openSupport()
        }

        Rectangle {
            width: IKMainWindow.toolbarActionGroupWidth
            height: IKMainWindow.toolbarActionGroupHeight
            radius: height / 2
            color: IKColors.toolbarControlSurface
            border.width: 1
            border.color: IKColors.surfaceTertiary

            Row {
                anchors.centerIn: parent
                spacing: IKMainWindow.toolbarActionGroupSpacing

                GroupedIconButton {
                    enabled: root.controller.syncControlState === HomeController.Pause
                             || root.controller.syncControlState === HomeController.Resume
                    iconSource: root.controller.syncControlState === HomeController.Resume
                                ? "qrc:/assets/main/home/play.svg" : "qrc:/assets/main/home/pause.svg"
                    text: root.controller.syncControlState === HomeController.Resume
                          ? qsTrId("buttonRestartSync") : qsTrId("buttonPause")
                    actionId: root.controller.syncControlState === HomeController.Resume
                              ? root.actionIdPrefix + ".resumeSync"
                              : root.actionIdPrefix + ".pauseSync"
                    onClicked: root.controller.toggleSync()
                }

                GroupedIconButton {
                    iconSource: "qrc:/assets/main/home/cog.svg"
                    text: qsTrId("buttonSettings")
                    tooltipText: root.tooltipWithShortcut(text, root.settingsShortcutText)
                    actionId: root.actionIdPrefix + ".settings"
                    onClicked: root.settingsRequested()
                }
            }
        }

        HeaderIconButton {
            enabled: root.searchAvailable
            iconSource: "qrc:/assets/main/home/search.svg"
            iconSize: IKMainWindow.toolbarSearchIconSize
            text: qsTrId("buttonSearch")
            tooltipText: root.tooltipWithShortcut(text, root.searchShortcutText)
            actionId: root.actionIdPrefix + ".search"
            onClicked: root.searchRequested()
        }
    }

    component HeaderIconButton: ToolButton {
        id: buttonRoot

        required property url iconSource
        // Stable, language-independent id of the action in the user action log (see UserActionLog).
        required property string actionId
        // Context appended to the log line: ids, booleans or enum values only, never displayed or typed text.
        property var actionDetails: ({})
        property real iconSize: IKIconSizes.medium
        property string tooltipText: text

        width: IKMainWindow.toolbarIconButtonSize
        height: IKMainWindow.toolbarIconButtonSize
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        display: AbstractButton.IconOnly
        onClicked: UserActionLog.action(actionId, actionDetails)

        contentItem: Item {
            IKTintedIcon {
                anchors.centerIn: parent
                width: buttonRoot.iconSize
                height: buttonRoot.iconSize
                source: buttonRoot.iconSource
                color: buttonRoot.enabled ? IKColors.textSecondary : IKColors.actionDisabled
            }
        }

        background: Rectangle {
            radius: width / 2
            color: buttonRoot.hovered || buttonRoot.down ? IKColors.toolbarControlHover : IKColors.toolbarControlSurface
            border.width: buttonRoot.visualFocus ? 2 : 1
            border.color: buttonRoot.visualFocus ? IKColors.accentPrimary : IKColors.surfaceTertiary
        }

        IKToolTip {
            targetButton: buttonRoot
            text: buttonRoot.tooltipText
        }
    }

    component GroupedIconButton: ToolButton {
        id: groupedButton

        required property url iconSource
        // Stable, language-independent id of the action in the user action log (see UserActionLog).
        required property string actionId
        property string tooltipText: text

        width: IKMainWindow.toolbarActionGroupButtonSize
        height: IKMainWindow.toolbarActionGroupButtonSize
        focusPolicy: Qt.StrongFocus
        hoverEnabled: true
        display: AbstractButton.IconOnly
        onClicked: UserActionLog.action(actionId)

        contentItem: IKTintedIcon {
            width: IKIconSizes.medium
            height: IKIconSizes.medium
            source: groupedButton.iconSource
            color: groupedButton.enabled ? IKColors.textSecondary : IKColors.actionDisabled
        }

        background: Rectangle {
            radius: width / 2
            color: groupedButton.hovered || groupedButton.down ? IKColors.toolbarControlHover : "transparent"
            border.width: groupedButton.visualFocus ? 2 : 0
            border.color: IKColors.accentPrimary
        }

        IKToolTip {
            targetButton: groupedButton
            text: groupedButton.tooltipText
        }
    }
}
