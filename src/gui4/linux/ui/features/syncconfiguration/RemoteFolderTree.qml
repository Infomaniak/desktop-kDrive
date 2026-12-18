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
import QtQml.Models
import kDrive.UI

Rectangle {
    id: root

    required property var treeModel
    // Prefix of the user action log ids of the tree, given by its owner so the tree stays feature-neutral.
    required property string actionIdPrefix

    // The tree itself takes the keyboard focus; the surrounding frame is decoration.
    readonly property Item keyboardFocusItem: treeView
    readonly property bool contentVisible: !treeModel.loading && !treeModel.loadFailed && !treeModel.empty

    function toggleCurrentFromKeyboard() {
        const row = treeView.itemAtCell(Qt.point(0, treeView.currentRow));
        if (row && !row.accessDenied) {
            UserActionLog.action(root.actionIdPrefix + ".toggleFolder",
                                 { source: "keyboard", selection: row.selectionDirection });
        }
        root.treeModel.toggleSelection(treeSelection.currentIndex);
    }

    implicitHeight: IKSyncConfiguration.treeHeight
    radius: IKSyncConfiguration.treeRadius
    color: IKColors.syncConfigurationTreeSurface
    border.width: IKSyncConfiguration.treeBorderWidth
    border.color: IKColors.syncConfigurationDivider

    Rectangle {
        id: header

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: IKSyncConfiguration.treeHeaderHeight
        radius: root.radius
        color: IKColors.syncConfigurationTreeHeaderSurface

        // Squares off the bottom corners that the shared radius would otherwise round inside the container.
        Rectangle {
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            height: parent.radius
            color: parent.color
        }

        IKCheckBox {
            id: rootCheckBox

            anchors.left: parent.left
            anchors.leftMargin: IKSyncConfiguration.treeContentPadding
            anchors.verticalCenter: parent.verticalCenter
            checkState: root.treeModel.rootCheckState
            enabled: root.contentVisible
            Accessible.name: qsTrId("labelAllFolders")
            actionId: root.actionIdPrefix + ".toggleAll"
            onClicked: root.treeModel.toggleRootSelection()
        }

        Text {
            // Aligned with the folder icon of a root-level row rather than with its checkbox.
            anchors.left: rootCheckBox.right
            anchors.leftMargin: IKSyncConfiguration.treeDisclosureSize + IKSpacing.s4
            anchors.right: headerSizeLabel.left
            anchors.rightMargin: IKSyncConfiguration.treeRowSpacing
            anchors.verticalCenter: parent.verticalCenter
            text: qsTrId("labelName")
            color: IKColors.textSecondary
            font.pixelSize: IKFonts.subheadlineSize
            font.weight: IKFonts.emphasized
            elide: Text.ElideRight
        }

        Text {
            id: headerSizeLabel

            width: IKSyncConfiguration.treeSizeColumnWidth
            anchors.right: parent.right
            // The values sit inside the TreeView, which the header does not share: its padding is added here so the
            // two right edges line up.
            anchors.rightMargin: IKSyncConfiguration.treeStateSpacing + IKSyncConfiguration.treeContentPadding
            anchors.verticalCenter: parent.verticalCenter
            text: qsTrId("labelSize")
            color: IKColors.textSecondary
            font.pixelSize: IKFonts.subheadlineSize
            font.weight: IKFonts.emphasized
            horizontalAlignment: Text.AlignRight
        }
    }

    Rectangle {
        id: headerSeparator

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: header.bottom
        height: IKSyncConfiguration.treeBorderWidth
        color: IKColors.syncConfigurationDivider
    }

    Item {
        id: body

        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: headerSeparator.bottom
        anchors.bottom: parent.bottom

        IKLoadingSpinner {
            anchors.centerIn: parent
            visible: root.treeModel.loading
            width: IKIconSizes.large
            height: width
            color: IKColors.actionPrimary
        }

        Column {
            anchors.centerIn: parent
            width: parent.width - 2 * IKSpacing.s24
            spacing: IKSyncConfiguration.treeStateSpacing
            visible: root.treeModel.loadFailed

            Text {
                width: parent.width
                text: qsTrId("onboardingLoginErrorDescription")
                color: IKColors.textSecondary
                font.pixelSize: IKFonts.bodySize
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            IKModalButton {
                anchors.horizontalCenter: parent.horizontalCenter
                role: IKModalButton.Secondary
                text: qsTrId("buttonRetry")
                actionId: root.actionIdPrefix + ".retryRoot"
                onClicked: root.treeModel.retryRoot()
            }
        }

        Column {
            anchors.centerIn: parent
            width: parent.width - 2 * IKSpacing.s24
            spacing: IKSyncConfiguration.treeStateSpacing
            visible: root.treeModel.empty

            Text {
                width: parent.width
                text: qsTrId("labelSyncExclusionEmptyTitle")
                color: IKColors.textPrimary
                font.pixelSize: IKFonts.bodySize
                font.weight: IKFonts.emphasized
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                text: qsTrId("labelSyncExclusionEmptyDescription")
                color: IKColors.textSecondary
                font.pixelSize: IKFonts.subheadlineSize
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
            }
        }

        TreeView {
            id: treeView

            // The tree is a single tab stop that moves a current row internally, like a native tree: tabbing through
            // every checkbox of a large folder list would make the page unusable from the keyboard. TableView already
            // tracks that row as `currentRow`, driven by the selection model below.
            function moveCurrentToRow(targetRow: int): void {
                if (targetRow < 0 || targetRow >= treeView.rows) {
                    return
                }
                treeSelection.setCurrentIndex(treeView.index(targetRow, 0), ItemSelectionModel.NoUpdate)
                treeView.positionViewAtRow(targetRow, TableView.Contain)
            }

            // Logs an arrow key expanding or collapsing a row, as the disclosure button does; a row without
            // children has no disclosure, so nothing is logged for it. The model answers even when the row's
            // delegate is scrolled out and pooled.
            function logDisclosureFromKeyboard(row: int, disclosureAction: string): void {
                if (!root.treeModel.hasChildren(treeView.index(row, 0))) {
                    return
                }
                UserActionLog.action(root.actionIdPrefix + "." + disclosureAction,
                                     { depth: treeView.depth(row), source: "keyboard" })
            }

            // The tree is usually still empty when it takes the focus, so the cursor is also placed once the rows
            // arrive: without it Space and Enter stay inert until an arrow key moves the cursor.
            function placeInitialCurrentRow(): void {
                if (treeView.activeFocus && treeView.currentRow < 0) {
                    treeView.moveCurrentToRow(0)
                }
            }

            anchors.fill: parent
            anchors.margins: IKSyncConfiguration.treeContentPadding
            visible: root.contentVisible
            clip: true
            model: root.treeModel
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            // Arrow keys are handled below so collapsing and expanding behave the same on every Qt version.
            keyNavigationEnabled: false
            selectionModel: ItemSelectionModel {
                id: treeSelection

                model: root.treeModel
            }

            onActiveFocusChanged: treeView.placeInitialCurrentRow()
            onRowsChanged: treeView.placeInitialCurrentRow()

            Keys.onUpPressed: treeView.moveCurrentToRow(treeView.currentRow - 1)
            Keys.onDownPressed: treeView.moveCurrentToRow(treeView.currentRow + 1)
            Keys.onLeftPressed: {
                const row = treeView.currentRow
                if (row < 0) {
                    return
                }
                if (treeView.isExpanded(row)) {
                    treeView.logDisclosureFromKeyboard(row, "collapse")
                    treeView.collapse(row)
                    return
                }
                treeView.moveCurrentToRow(treeView.rowAtIndex(root.treeModel.parentIndex(treeSelection.currentIndex)))
            }
            Keys.onRightPressed: {
                const row = treeView.currentRow
                if (row < 0) {
                    return
                }
                if (!treeView.isExpanded(row)) {
                    treeView.logDisclosureFromKeyboard(row, "expand")
                    treeView.expand(row)
                    return
                }
                treeView.moveCurrentToRow(row + 1)
            }
            Keys.onSpacePressed: root.toggleCurrentFromKeyboard()
            Keys.onReturnPressed: root.toggleCurrentFromKeyboard()
            Keys.onEnterPressed: root.toggleCurrentFromKeyboard()

            ScrollBar.vertical: ScrollBar {
                policy: treeView.contentHeight > treeView.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
            }

            delegate: Item {
                id: folderRow

                required property TreeView treeView
                required property bool isTreeNode
                required property bool expanded
                required property bool hasChildren
                required property int depth
                required property int row
                required property int column
                required property string nodeId
                required property string folderName
                required property int checkState
                required property bool accessDenied
                required property string sizeText
                required property bool childrenLoading
                required property bool childrenLoadFailed
                required property int folderKind
                required property bool current

                readonly property string selectionDirection: folderRow.checkState === Qt.Unchecked ? "include" : "exclude"
                readonly property bool disclosureVisible: folderRow.isTreeNode && folderRow.hasChildren
                // Folder reported visible to the model, empty while the row is pooled.
                property string registeredNodeId: ""
                // Set while the view keeps the delegate aside for reuse.
                property bool pooled: false

                // The index is resolved when it is used, never kept: after an expansion, a row can show another folder
                // without its `row` changing, and a kept index would still target the previous one.
                function currentTreeIndex(): var {
                    return folderRow.treeView.index(folderRow.row, folderRow.column)
                }

                function registerVisibleNode(): void {
                    folderRow.registeredNodeId = folderRow.nodeId
                    root.treeModel.setNodeVisible(folderRow.registeredNodeId, true)
                }

                function unregisterVisibleNode(): void {
                    if (folderRow.registeredNodeId === "") {
                        return
                    }
                    root.treeModel.setNodeVisible(folderRow.registeredNodeId, false)
                    folderRow.registeredNodeId = ""
                }

                function requestToggle(): void {
                    if (folderRow.accessDenied) {
                        return
                    }
                    treeView.moveCurrentToRow(folderRow.row)
                    root.treeModel.toggleSelection(folderRow.currentTreeIndex())
                }

                implicitWidth: folderRow.treeView.width
                implicitHeight: IKSyncConfiguration.treeRowHeight

                // The row carries the accessible state; its checkbox and disclosure are decorations of that state
                // rather than separate controls, so a screen reader announces one folder instead of three items.
                Accessible.role: Accessible.TreeItem
                Accessible.name: folderRow.folderName
                Accessible.description: folderRow.sizeText
                Accessible.checkable: !folderRow.accessDenied
                Accessible.checked: folderRow.checkState === Qt.Checked
                Accessible.checkStateMixed: folderRow.checkState === Qt.PartiallyChecked
                Accessible.readOnly: folderRow.accessDenied
                // The row carries the check state, so it carries its action too: the checkbox is ignored above. It goes
                // through the checkbox click, which logs the action like the pointer does.
                Accessible.onToggleAction: {
                    if (!folderRow.accessDenied) {
                        rowCheckBox.clicked()
                    }
                }

                Component.onCompleted: folderRow.registerVisibleNode()
                Component.onDestruction: folderRow.unregisterVisibleNode()
                TableView.onPooled: {
                    folderRow.pooled = true
                    folderRow.unregisterVisibleNode()
                }
                TableView.onReused: {
                    folderRow.pooled = false
                    folderRow.registerVisibleNode()
                }
                // A displayed row switching folder hands the visibility over; while pooled, `onReused` registers it.
                onNodeIdChanged: {
                    if (folderRow.registeredNodeId === "") {
                        return
                    }
                    folderRow.unregisterVisibleNode()
                    folderRow.registerVisibleNode()
                }

                Rectangle {
                    anchors.fill: parent
                    radius: IKSyncConfiguration.treeRowRadius
    // The current row is a navigation cursor, not a focus ring: TreeView is a Flickable and has no
                    // `visualFocus`, so a border here would also show on a plain mouse click. A tint keeps the two
                    // meanings apart while staying useful to mouse users.
                    color: {
                        if (folderRow.current && folderRow.treeView.activeFocus) {
                            return IKColors.syncConfigurationRowCurrent
                        }
                        if (rowHover.hovered) {
                            return IKColors.syncConfigurationRowHover
                        }
                        return folderRow.checkState === Qt.Unchecked ? "transparent"
                                                                     : IKColors.syncConfigurationRowSelectedSurface
                    }
                }

                // Disabled while pooled: a delegate put aside under the cursor would otherwise keep reporting a hover once
                // reused for another row, since it no longer receives the pointer leaving it.
                HoverHandler {
                    id: rowHover

                    enabled: !folderRow.pooled
                }

                IKCheckBox {
                    id: rowCheckBox

                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    checkState: folderRow.checkState
                    enabled: !folderRow.accessDenied
                    focusPolicy: Qt.NoFocus
                    Accessible.ignored: true
                    actionId: root.actionIdPrefix + ".toggleFolder"
                    actionDetails: ({ depth: folderRow.depth, selection: folderRow.selectionDirection })
                    onClicked: folderRow.requestToggle()
                }

                Item {
                    id: disclosure

                    anchors.left: rowCheckBox.right
                    anchors.leftMargin: folderRow.depth * IKSyncConfiguration.treeIndent
                    anchors.verticalCenter: parent.verticalCenter
                    width: IKSyncConfiguration.treeDisclosureSize
                    height: width

                    IKLoadingSpinner {
                        anchors.centerIn: parent
                        visible: folderRow.childrenLoading
                        width: IKSyncConfiguration.treeSpinnerSize
                        height: width
                        strokeWidth: 2
                        color: IKColors.syncConfigurationDisclosureIcon
                    }

                    AbstractButton {
                        anchors.fill: parent
                        visible: folderRow.disclosureVisible && !folderRow.childrenLoading
                        focusPolicy: Qt.NoFocus
                        Accessible.ignored: true
                        onClicked: {
                            const disclosureAction = folderRow.childrenLoadFailed
                                                     ? "retryChildren"
                                                     : folderRow.treeView.isExpanded(folderRow.row) ? "collapse" : "expand"
                            UserActionLog.action(root.actionIdPrefix + "." + disclosureAction,
                                                 { depth: folderRow.depth })
                            if (folderRow.childrenLoadFailed) {
                                root.treeModel.retryChildren(folderRow.currentTreeIndex())
                            } else {
                                folderRow.treeView.toggleExpanded(folderRow.row)
                            }
                        }

                        contentItem: Item {
                            IKTintedIcon {
                                anchors.centerIn: parent
                                visible: !folderRow.childrenLoadFailed
                                width: IKSyncConfiguration.treeChevronSize
                                height: width
                                rotation: folderRow.expanded ? 0 : -90
                                source: "qrc:/assets/main/chevron-down.svg"
                                color: IKColors.syncConfigurationDisclosureIcon
                            }

                            IKTintedIcon {
                                anchors.centerIn: parent
                                visible: folderRow.childrenLoadFailed
                                width: IKSyncConfiguration.treeRowIconSize
                                height: width
                                source: "qrc:/assets/main/triangle-alert.svg"
                                color: IKColors.statusMediumWarning
                            }
                        }
                    }
                }

                RemoteFolderIcon {
                    id: folderIcon

                    anchors.left: disclosure.right
                    anchors.leftMargin: IKSpacing.s4
                    anchors.verticalCenter: parent.verticalCenter
                    width: IKSyncConfiguration.treeRowIconSize
                    height: width
                    folderKind: folderRow.folderKind
                    color: folderRow.accessDenied ? IKColors.actionDisabled : IKColors.syncConfigurationFolderIcon
                }

                Text {
                    id: folderNameText

                    anchors.left: folderIcon.right
                    anchors.leftMargin: IKSyncConfiguration.treeRowSpacing
                    anchors.right: sizeTextLabel.left
                    anchors.rightMargin: IKSyncConfiguration.treeRowSpacing
                    anchors.verticalCenter: parent.verticalCenter
                    text: folderRow.folderName
                    color: folderRow.accessDenied ? IKColors.actionDisabled : IKColors.textPrimary
                    font.pixelSize: IKFonts.bodySize
                    elide: Text.ElideRight

                    IKToolTip {
                        showRequested: rowHover.hovered && folderNameText.truncated
                        text: folderRow.folderName
                        maximumTextWidth: IKSyncConfiguration.tooltipMaximumWidth
                    }
                }

                Text {
                    id: sizeTextLabel

                    width: IKSyncConfiguration.treeSizeColumnWidth
                    anchors.right: parent.right
                    anchors.rightMargin: IKSyncConfiguration.treeStateSpacing
                    anchors.verticalCenter: parent.verticalCenter
                    text: folderRow.sizeText
                    color: IKColors.textSecondary
                    font.pixelSize: IKFonts.subheadlineSize
                    horizontalAlignment: Text.AlignRight
                }
            }
        }
    }
}
