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
import QtQuick.Controls.Basic
import QtQuick.Layouts
import kDrive.UI

// One error of the errors page, as a card: title, item, description and the button of its action. The variants add
// an information tooltip, a copyable path or the technical details of an unexpected error.
Rectangle {
    id: root

    // Prefix of the user action log ids of this file (see UserActionLog).
    readonly property string actionIdPrefix: "main.errors.row"

    required property string rowId
    // Error kind of the user action log, such as `notEnoughDiskSpace`.
    required property string kindId
    required property string titleId
    required property int titleArgCount
    required property int titleCount
    required property string descriptionId
    required property int descriptionArgCount
    // A 64-bit count (the inotify watches limit): `real` keeps it whole.
    required property real descriptionCount
    required property string nodeLabelId
    required property string itemName
    required property string itemPath
    required property string itemIconName
    required property bool isDirectory
    required property int variant
    required property string copyablePath
    required property var technicalDetails
    required property string actionLabelId
    required property int actionLabelArgCount
    required property bool actionPending

    readonly property string title: ErrorTexts.text(root.titleId, root.titleArgCount, root.nodeLabelId, root.titleCount)
    readonly property string fullDescription: ErrorTexts.text(root.descriptionId, root.descriptionArgCount,
                                                              root.nodeLabelId, root.descriptionCount)
    // The information variant keeps the first line as description and shows the advice that follows in its tooltip.
    readonly property int adviceSeparator: root.variant === SyncErrors.InfoTooltip ? root.fullDescription.indexOf("\n") : -1
    readonly property string description: root.adviceSeparator < 0 ? root.fullDescription
                                                                   : root.fullDescription.slice(0, root.adviceSeparator)
    readonly property string advice: root.adviceSeparator < 0 ? "" : root.fullDescription.slice(root.adviceSeparator + 1)
    property bool detailsExpanded: false
    property bool revealed: false

    // Brings the attention to this row: the keyboard focus goes to its action, or to the card itself when it has none or
    // the action is running, and the card is outlined for a moment, since a focus ring alone is hard to notice after a
    // mouse click.
    function reveal() {
        if (actionButton.visible && actionButton.enabled) {
            actionButton.forceActiveFocus();
        } else {
            root.forceActiveFocus();
        }
        root.revealed = true;
        revealTimer.restart();
    }

    signal actionTriggered(string rowId)
    signal copyRequested(string rowId)
    signal technicalDetailsCopyRequested(string rowId)

    // One technical detail: its name, then its value right after it. Names are field names for the support, not
    // translated.
    component DetailLine: RowLayout {
        id: detailLine

        required property var modelData

        Layout.fillWidth: true
        spacing: IKActivities.errorsDetailsPairSpacing

        Text {
            text: detailLine.modelData.label + ":"
            textFormat: Text.PlainText
            color: IKColors.errorsDetailsLabel
            font.pixelSize: IKFonts.subheadlineSize
        }

        Text {
            Layout.fillWidth: true
            text: detailLine.modelData.value
            textFormat: Text.PlainText
            color: IKColors.textPrimary
            font.pixelSize: IKFonts.subheadlineSize
            font.weight: IKFonts.medium
            // A long value keeps one line and its end, which tells most (file name, function): the copy button still
            // sends it whole.
            elide: Text.ElideLeft
        }
    }

    implicitHeight: card.implicitHeight + 2 * IKActivities.errorsCardVerticalPadding
    radius: IKActivities.errorsCardRadius
    color: IKColors.errorsCardSurface
    border.width: root.revealed || root.activeFocus ? IKActivities.errorsRevealBorderWidth : 0
    border.color: IKColors.accentPrimary
    Accessible.role: Accessible.ListItem
    Accessible.name: root.title
    Accessible.description: root.description

    Timer {
        id: revealTimer

        interval: IKActivities.errorsRevealDuration
        onTriggered: root.revealed = false
    }

    ColumnLayout {
        id: card

        anchors.fill: parent
        anchors.leftMargin: IKActivities.errorsCardHorizontalPadding
        anchors.rightMargin: IKActivities.errorsCardHorizontalPadding
        anchors.topMargin: IKActivities.errorsCardVerticalPadding
        anchors.bottomMargin: IKActivities.errorsCardVerticalPadding
        spacing: IKActivities.errorsCardContentSpacing

        RowLayout {
            Layout.fillWidth: true
            spacing: IKActivities.errorsCardActionSpacing

            ColumnLayout {
                Layout.fillWidth: true
                spacing: IKActivities.errorsCardContentSpacing

                Text {
                    Layout.fillWidth: true
                    text: root.title
                    textFormat: Text.PlainText
                    color: IKColors.textPrimary
                    font.pixelSize: IKFonts.bodySize
                    font.weight: IKFonts.emphasized
                    wrapMode: Text.WordWrap
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }

                ErrorItemChip {
                    Layout.maximumWidth: card.width * IKActivities.errorsChipMaximumWidthRatio
                    visible: root.itemName.length > 0
                    name: root.itemName
                    path: root.itemPath
                    iconName: root.itemIconName
                    isDirectory: root.isDirectory
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: IKSpacing.s4

                    Text {
                        Layout.fillWidth: true
                        text: root.description
                        textFormat: Text.PlainText
                        color: IKColors.textSecondary
                        font.pixelSize: IKFonts.subheadlineSize
                        wrapMode: Text.WordWrap
                        Accessible.role: Accessible.StaticText
                        Accessible.name: text
                    }

                    ToolButton {
                        id: infoButton

                        Layout.alignment: Qt.AlignTop
                        implicitWidth: IKActivities.errorsInfoIconSize + 2 * IKSpacing.s4
                        implicitHeight: implicitWidth
                        visible: root.advice.length > 0
                        text: qsTrId("accessibilityMoreInformation")
                        focusPolicy: Qt.StrongFocus
                        hoverEnabled: true
                        display: AbstractButton.IconOnly
                        Accessible.name: text
                        Accessible.description: root.advice

                        contentItem: Item {
                            IKTintedIcon {
                                anchors.centerIn: parent
                                width: IKActivities.errorsInfoIconSize
                                height: width
                                source: "qrc:/assets/settings/information.svg"
                                color: IKColors.textSecondary
                            }
                        }

                        background: Rectangle {
                            radius: width / 2
                            color: infoButton.hovered ? IKColors.surfaceTertiary : "transparent"
                            border.width: infoButton.visualFocus ? 2 : 0
                            border.color: IKColors.accentPrimary
                        }

                        IKToolTip {
                            targetButton: infoButton
                            text: root.advice
                        }
                    }
                }
            }

            IKModalButton {
                id: actionButton

                Layout.alignment: Qt.AlignVCenter
                implicitHeight: IKActivities.errorsActionButtonHeight
                visible: root.actionLabelId.length > 0
                role: IKModalButton.Tonal
                text: ErrorTexts.text(root.actionLabelId, root.actionLabelArgCount, root.nodeLabelId, 0)
                busy: root.actionPending
                // Several rows can share a label ("Rename file"): the item tells them apart.
                Accessible.description: root.itemName.length > 0 ? root.itemName : root.title
                actionId: root.actionIdPrefix + "." + root.kindId
                actionDetails: ({ rowId: root.rowId })
                onClicked: root.actionTriggered(root.rowId)
            }
        }

        ErrorCopyablePath {
            Layout.fillWidth: true
            visible: root.variant === SyncErrors.CopyablePath && root.copyablePath.length > 0
            value: root.copyablePath
            onCopyRequested: {
                UserActionLog.action(root.actionIdPrefix + ".copyPath", { rowId: root.rowId, kind: root.kindId });
                root.copyRequested(root.rowId);
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: root.variant === SyncErrors.Technical && root.technicalDetails.length > 0
            spacing: IKActivities.errorsDetailsLineSpacing

            // A full-width disclosure row: the hover surface and the hand cursor tell that it unfolds.
            ToolButton {
                id: detailsButton

                Layout.fillWidth: true
                text: qsTrId("defaultErrorDetailsLabel")
                focusPolicy: Qt.StrongFocus
                hoverEnabled: true
                checkable: true
                checked: root.detailsExpanded
                padding: IKActivities.errorsDetailsHeaderPadding
                Accessible.name: text
                Accessible.role: Accessible.Button
                onToggled: {
                    UserActionLog.action(root.actionIdPrefix + ".technicalDetails", { rowId: root.rowId, expanded: checked });
                    root.detailsExpanded = checked;
                }

                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                }

                contentItem: RowLayout {
                    spacing: IKSpacing.s4

                    Text {
                        Layout.fillWidth: true
                        text: detailsButton.text
                        textFormat: Text.PlainText
                        color: IKColors.textSecondary
                        font.pixelSize: IKFonts.subheadlineSize
                        font.weight: IKFonts.emphasized
                    }

                    IKTintedIcon {
                        Layout.preferredWidth: IKActivities.errorsChipIconSize
                        Layout.preferredHeight: IKActivities.errorsChipIconSize
                        source: "qrc:/assets/main/chevron-down.svg"
                        color: IKColors.textSecondary
                        // Right when folded, down when unfolded, as on the mockup.
                        rotation: root.detailsExpanded ? 0 : -90

                        Behavior on rotation {
                            NumberAnimation {
                                duration: IKActivities.errorsDetailsChevronDuration
                            }
                        }
                    }
                }

                background: Rectangle {
                    radius: IKRadius.r4
                    color: detailsButton.hovered || detailsButton.down ? IKColors.errorsDetailsHover : "transparent"
                    border.width: detailsButton.visualFocus ? 2 : 0
                    border.color: IKColors.accentPrimary
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: IKActivities.errorsDetailsHeaderPadding
                visible: root.detailsExpanded
                spacing: IKActivities.errorsDetailsCopySpacing

                // One "name: value" line per field, in two columns filled from top to bottom when the card is wide
                // enough; the first column takes the extra field of an odd count.
                RowLayout {
                    id: detailColumns

                    readonly property bool twoColumns: width >= IKActivities.errorsDetailsTwoColumnsMinWidth
                    readonly property int firstColumnCount: twoColumns ? Math.ceil(root.technicalDetails.length / 2)
                                                                       : root.technicalDetails.length
                    readonly property real columnWidth: twoColumns ? (width - spacing) / 2 : width

                    Layout.fillWidth: true
                    spacing: IKActivities.errorsDetailsColumnSpacing

                    ColumnLayout {
                        Layout.preferredWidth: detailColumns.columnWidth
                        Layout.alignment: Qt.AlignTop
                        spacing: IKActivities.errorsDetailsLineSpacing

                        Repeater {
                            model: root.detailsExpanded ? root.technicalDetails.slice(0, detailColumns.firstColumnCount) : []

                            DetailLine {}
                        }
                    }

                    ColumnLayout {
                        Layout.preferredWidth: detailColumns.columnWidth
                        Layout.alignment: Qt.AlignTop
                        visible: detailColumns.twoColumns
                        spacing: IKActivities.errorsDetailsLineSpacing

                        Repeater {
                            model: root.detailsExpanded ? root.technicalDetails.slice(detailColumns.firstColumnCount) : []

                            DetailLine {}
                        }
                    }
                }

                ErrorCopyLinkButton {
                    text: qsTrId("buttonCopyTechnicalDetails")
                    copiedText: qsTrId("labelCopied")
                    onCopyRequested: {
                        UserActionLog.action(root.actionIdPrefix + ".copyTechnicalDetails", { rowId: root.rowId });
                        root.technicalDetailsCopyRequested(root.rowId);
                    }
                }
            }
        }
    }
}
