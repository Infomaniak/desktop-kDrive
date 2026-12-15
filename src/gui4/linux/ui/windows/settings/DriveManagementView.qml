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
import QtQuick.Layouts
import kDrive.UI

ScrollView {
    id: root

    required property var controller
    required property var activationController
    required property var driveDbId
    readonly property string navigationTitle: qsTrId("labelkDriveManagement")
    // Screen of the user action log (see UserActionLog).
    readonly property string screenId: "settings.accounts.driveManagement"
    // Reads the notifying preparing/busy properties before targets(), an invokable without change notification, so the
    // binding re-evaluates when an activation starts.
    readonly property bool activationBusy: root.controller.syncCreationPending
                                           || ((root.activationController.preparing || root.activationController.busy)
                                               && root.activationController.targets(root.controller.userDbId,
                                                                                    root.controller.accountId,
                                                                                    root.controller.driveId))

    signal activateRequested(Item trigger)
    signal deleteRequested(Item trigger)
    signal manageSynchronizationRequested(Item trigger)
    signal advancedSyncsRequested(Item trigger)

    contentWidth: availableWidth
    clip: true
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    Component.onCompleted: root.controller.open(root.driveDbId)
    Component.onDestruction: root.controller.close(root.driveDbId)

    Column {
        width: root.availableWidth
        padding: IKSettings.pageMargin
        spacing: IKSettings.driveManagementSectionSpacing

        Column {
            width: parent.width - 2 * IKSettings.pageMargin
            spacing: IKSettings.groupSpacing

            Row {
                width: parent.width
                spacing: IKSpacing.s8

                Rectangle {
                    width: IKSettings.driveManagementIconSize
                    height: width
                    radius: IKRadius.r4
                    color: root.controller.driveColor

                    IKTintedIcon {
                        anchors.fill: parent
                        anchors.margins: IKSettings.driveManagementIconGlyphInset
                        source: "qrc:/assets/onboarding/drive-icon-glyph.svg"
                        color: IKColors.settingsDriveGlyph
                    }
                }

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - IKSettings.driveManagementIconSize - parent.spacing
                    text: root.controller.driveName
                    textFormat: Text.PlainText
                    color: IKColors.textPrimary
                    font.pixelSize: IKFonts.bodySize
                    font.weight: IKFonts.emphasized
                    elide: Text.ElideRight
                }
            }

            SettingsGroup {
                width: parent.width

                SettingsRow {
                    visible: root.controller.hasMainSync
                    title: qsTrId("labelSyncLocation")

                    IKLinkButton {
                        Layout.maximumWidth: root.availableWidth * IKSettings.driveManagementPathMaxWidthRatio
                        text: root.controller.localPath
                        Accessible.name: qsTrId("labelSyncLocation") + " " + text
                        actionId: root.screenId + ".openLocalFolder"
                        actionDetails: ({ driveDbId: root.driveDbId })
                        onClicked: root.controller.openLocalFolder()
                    }
                }

                SyncSelectionRow {
                    separator: false
                    syncConfigured: root.controller.hasMainSync
                    customSelection: root.controller.customSelection
                    blackListLoading: root.controller.blackListLoading
                    blackListLoadFailed: root.controller.blackListLoadFailed
                    actionIdPrefix: root.screenId
                    actionDetails: ({ driveDbId: root.driveDbId })
                    onRetryRequested: root.controller.reloadBlackList()
                    onManageRequested: trigger => root.manageSynchronizationRequested(trigger)

                    Text {
                        visible: !root.controller.hasMainSync
                        text: qsTrId("notSyncedDrive")
                        color: IKColors.textSecondary
                        font.pixelSize: IKFonts.bodySize
                    }

                    IKModalButton {
                        id: activateButton

                        visible: !root.controller.hasMainSync
                        role: IKModalButton.Tonal
                        text: qsTrId("buttonEnable")
                        Accessible.name: text + " " + qsTrId("labelSynchronisation") + " " + root.controller.driveName
                        actionEnabled: !root.activationBusy
                        busy: root.activationBusy
                        actionId: root.screenId + ".enableSync"
                        actionDetails: ({ driveDbId: root.driveDbId })
                        onClicked: root.activateRequested(activateButton)
                    }
                }
            }
        }

        SettingsGroup {
            width: parent.width - 2 * IKSettings.pageMargin
            visible: root.controller.hasMainSync
            contentInset: 0

            SettingsNavigationRow {
                id: deleteRow

                title: qsTrId("buttonRemoveSync")
                actionId: root.screenId + ".deleteSync"
                destructive: true
                separator: false
                enabled: !root.controller.deletePending
                onNavigationRequested: root.deleteRequested(deleteRow)
            }
        }

        SettingsGroup {
            width: parent.width - 2 * IKSettings.pageMargin
            contentInset: 0

            SettingsNavigationRow {
                id: advancedSyncsRow

                title: qsTrId("advancedSyncTitle")
                actionId: root.screenId + ".advancedSyncs"
                separator: false
                onNavigationRequested: root.advancedSyncsRequested(advancedSyncsRow)
            }
        }
    }

    IKFocusFollower {
        flickable: root.contentItem as Flickable
    }
}
