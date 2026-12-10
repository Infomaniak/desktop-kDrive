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
import QtQuick.Controls
import kDrive.UI

Flickable {
    id: root

    required property var controller
    required property var activationController
    property string navigationTitle: qsTrId("sidebarItemAccounts")
    // Screen of the user action log (see UserActionLog).
    readonly property string screenId: "settings.accounts"
    property var userExpansionStates: ({})
    // User whose card is unfolded, scrolled to and focused once it exists, when Settings opens on a user.
    property var revealUserDbId: null
    readonly property bool hasUsers: controller.usersModel.count > 0

    signal connectAccountRequested(Item trigger)
    signal disconnectAccountRequested(Item trigger, var userDbId, string userName)
    signal activateDriveRequested(Item trigger, var userDbId, var accountId, var driveId)
    signal manageDriveRequested(Item trigger, var driveDbId)

    function focusConnectButton() {
        const button = root.hasUsers ? connectButton : connectEmptyButton;
        if (button.enabled && button.visible) {
            button.forceActiveFocus(Qt.BacktabFocusReason);
        }
    }

    function userExpanded(userDbId) {
        const key = userDbId.toString();
        return userExpansionStates[key] === undefined ? true : userExpansionStates[key];
    }

    function rememberUserExpansion(userDbId, expanded) {
        userExpansionStates[userDbId.toString()] = expanded;
    }

    function revealUser(userDbId) {
        root.revealUserDbId = userDbId;
        root.revealPendingUser();
    }

    function revealPendingUser() {
        if (root.revealUserDbId === null) {
            return;
        }

        for (let index = 0; index < usersRepeater.count; ++index) {
            const card = usersRepeater.itemAt(index) as UserCard;
            if (card && card.userDbId === root.revealUserDbId) {
                root.revealUserDbId = null;
                card.expanded = true;
                // Waits for the unfolded card to be laid out before scrolling to it.
                Qt.callLater(() => {
                    root.contentY = Math.min(Math.max(0, card.y + contentColumn.y - IKSettings.pageMargin),
                                             Math.max(0, root.contentHeight - root.height));
                    card.focusHeader();
                });
                return;
            }
        }
    }

    Component.onCompleted: root.revealPendingUser()

    contentWidth: width
    contentHeight: contentColumn.implicitHeight + 2 * IKSettings.pageMargin
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    ScrollBar.vertical: ScrollBar {}

    Column {
        id: contentColumn

        x: IKSettings.pageMargin
        y: IKSettings.pageMargin
        width: root.width - 2 * IKSettings.pageMargin
        spacing: IKSettings.groupSpacing

        SettingsGroup {
            width: parent.width
            visible: !root.hasUsers

            Item {
                width: parent.width
                height: IKSettings.emptyUserCardHeight

                Rectangle {
                    id: emptyUserAvatar

                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: IKSettings.emptyUserAvatarSize
                    height: width
                    radius: width / 2
                    color: IKColors.settingsEmptyUserAvatarSurface
                    border.width: 1
                    border.color: IKColors.settingsEmptyUserAvatarBorder

                    Image {
                        anchors.centerIn: parent
                        width: IKSettings.emptyUserAvatarIconSize
                        height: width
                        source: "qrc:/assets/settings/single-user.svg"
                        sourceSize.width: width
                        sourceSize.height: height
                    }
                }

                Text {
                    anchors.left: emptyUserAvatar.right
                    anchors.leftMargin: IKSpacing.s8
                    anchors.right: connectEmptyButton.left
                    anchors.rightMargin: IKSpacing.s12
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTrId("noAccountConnected")
                    color: IKColors.textPrimary
                    font.pixelSize: IKFonts.bodySize
                    wrapMode: Text.WordWrap
                }

                IKModalButton {
                    id: connectEmptyButton

                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    implicitHeight: IKSettings.connectAccountButtonHeight
                    role: IKModalButton.Tonal
                    text: qsTrId("buttonConnectAccount")
                    actionId: root.screenId + ".connectAccount"
                    onClicked: root.connectAccountRequested(connectEmptyButton)
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: IKColors.settingsDivider
                }
            }
        }

        Repeater {
            id: usersRepeater

            model: root.controller.usersModel
            onItemAdded: root.revealPendingUser()

            delegate: UserCard {
                width: contentColumn.width
                activationController: root.activationController
                expanded: root.userExpanded(userDbId)
                onExpandedChanged: root.rememberUserExpansion(userDbId, expanded)
                onRetryRequested: root.controller.retryAvailableDrives(userDbId)
                onDisconnectRequested: (trigger, requestedUserDbId, userName) =>
                                       root.disconnectAccountRequested(trigger, requestedUserDbId, userName)
                onActivateRequested: (trigger, requestedUserDbId, accountId, driveId) =>
                                     root.activateDriveRequested(trigger, requestedUserDbId, accountId, driveId)
                onManageRequested: (trigger, driveDbId) => root.manageDriveRequested(trigger, driveDbId)
            }
        }

        SettingsGroup {
            width: parent.width
            visible: root.hasUsers

            Item {
                width: parent.width
                height: IKSettings.connectUserCardHeight

                IKModalButton {
                    id: connectButton

                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    implicitHeight: IKSettings.connectAccountButtonHeight
                    role: IKModalButton.Tonal
                    text: qsTrId("buttonConnectAccount")
                    actionId: root.screenId + ".connectAccount"
                    onClicked: root.connectAccountRequested(connectButton)
                }

                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 1
                    color: IKColors.settingsDivider
                }
            }
        }
    }

    IKFocusFollower {
        flickable: root
    }
}
