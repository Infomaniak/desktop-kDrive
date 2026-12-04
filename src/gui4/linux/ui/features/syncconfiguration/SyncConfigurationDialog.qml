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
import kDrive.UI

IKModal {
    id: root

    required property var controller
    property Item returnFocusItem: null
    property real summaryContentY: 0
    property bool focusRestorationPending: false

    // Current page in the user action log: its screen is `<dialogId>.<pageName>`.
    readonly property string pageName: root.controller.driveConfigurationPage ? "drive"
                                       : root.controller.folderSelectionPage ? "folders" : "summary"

    // Height left to the page by the error block.
    readonly property real availablePageHeight: root.availableBodyHeight
                                                - (errorBlock.errorText.length > 0
                                                   ? errorBlock.height + IKModalTokens.bodySpacing : 0)

    signal fallbackFocusRequested

    onOpened: UserActionLog.screen(root.dialogId + "." + root.pageName)
    onPageNameChanged: {
        if (root.opened) {
            UserActionLog.screen(root.dialogId + "." + root.pageName);
        }
    }

    onReturnFocusItemChanged: {
        if (returnFocusItem) {
            focusRestorationPending = true;
        }
    }

    preferredWidth: IKSyncConfiguration.modalWidth
    // Escape cancels the current page, but never while a request the user cannot see is still running.
    escapeDismissible: !root.controller.busy
    visible: root.controller.visible
    onClosed: {
        root.summaryContentY = 0;
        if (root.returnFocusItem && root.returnFocusItem.enabled && root.returnFocusItem.visible) {
            root.returnFocusItem.forceActiveFocus(Qt.BacktabFocusReason);
        } else if (root.focusRestorationPending) {
            root.fallbackFocusRequested();
        }
        root.returnFocusItem = null;
        root.focusRestorationPending = false;
    }
    title: {
        if (root.controller.driveConfigurationPage) {
            return qsTrId("onBoardingAdvancedSettingsDriveTitle")
        }
        if (root.controller.folderSelectionPage) {
            return qsTrId("onboardingAdvancedSettingsExclusionTitle")
        }
        return qsTrId("onboardingAdvancedSettingsDriveSelectionTitle")
    }
    onDismissRequested: root.controller.cancelCurrentPage()

    bodyData: [
        Loader {
            width: parent ? parent.width : implicitWidth
            sourceComponent: {
                if (root.controller.driveConfigurationPage) {
                    return drivePage
                }
                if (root.controller.folderSelectionPage) {
                    return folderPage
                }
                return summaryPage
            }
        },
        SyncConfigurationErrorBlock {
            id: errorBlock

            width: parent ? parent.width : implicitWidth
            errorText: root.controller.operationErrorText
        }
    ]

    footerData: [
        IKModalButton {
            role: IKModalButton.Secondary
            text: qsTrId("buttonCancel")
            actionEnabled: !root.controller.busy
            actionId: root.dialogId + ".cancel"
            actionDetails: ({ page: root.pageName })
            onClicked: root.controller.cancelCurrentPage()
        },
        IKModalButton {
            id: validateButton

            role: IKModalButton.Primary
            text: qsTrId("buttonValidate")
            actionEnabled: root.controller.canValidate
            busy: root.controller.busy
            actionId: root.dialogId + ".validate"
            actionDetails: ({ page: root.pageName })
            onClicked: root.controller.validateCurrentPage()
        }
    ]

    Component {
        id: summaryPage

        SyncConfigurationSummaryPage {
            controller: root.controller
            dialogId: root.dialogId
            availableHeight: root.availablePageHeight
            initialContentY: root.summaryContentY
            onContentYUpdated: contentY => root.summaryContentY = contentY
        }
    }

    Component {
        id: drivePage

        SyncConfigurationDrivePage {
            controller: root.controller
            dialogId: root.dialogId
        }
    }

    Component {
        id: folderPage

        SyncConfigurationFolderPage {
            controller: root.controller
            dialogId: root.dialogId
            availableHeight: root.availablePageHeight
        }
    }
}
