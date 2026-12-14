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
import kDrive.UI

// Copy action of the errors page written as a link, with a copy icon. After a click, a check mark and `copiedText`
// replace them for a moment; the owner does the copy itself on `copyRequested`.
Button {
    id: root

    // Short confirmation shown in place of the label after a copy.
    required property string copiedText
    property bool copied: false

    signal copyRequested

    padding: 0
    implicitWidth: contentRow.implicitWidth
    implicitHeight: Math.max(contentRow.implicitHeight, IKLinkTokens.minimumHeight)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    Accessible.role: Accessible.Button
    Accessible.name: label.text
    onClicked: {
        root.copyRequested();
        root.copied = true;
        copiedTimer.restart();
    }

    Timer {
        id: copiedTimer

        interval: IKActivities.errorsCopiedFeedbackDuration
        onTriggered: root.copied = false
    }

    HoverHandler {
        cursorShape: Qt.PointingHandCursor
    }

    contentItem: Item {
        Row {
            id: contentRow

            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: IKActivities.errorsCopyLinkIconSpacing

            Item {
                anchors.verticalCenter: parent.verticalCenter
                width: IKActivities.errorsCopyLinkIconSize
                height: width

                IKTintedIcon {
                    anchors.fill: parent
                    visible: !root.copied
                    source: "qrc:/assets/main/copy.svg"
                    color: label.color
                }

                IKCheckMark {
                    anchors.centerIn: parent
                    color: IKColors.errorsCopiedMark
                    width: parent.width
                    visible: root.copied
                }
            }

            Text {
                id: label

                anchors.verticalCenter: parent.verticalCenter
                text: root.copied ? root.copiedText : root.text
                textFormat: Text.PlainText
                color: root.copied ? IKColors.textPrimary : IKColors.actionPrimary
                font.pixelSize: IKFonts.bodySize
                font.underline: !root.copied && (root.hovered || root.down)
            }
        }
    }

    background: Rectangle {
        radius: IKRadius.r4
        color: "transparent"
        border.width: root.visualFocus ? IKLinkTokens.focusRingWidth : 0
        border.color: IKColors.accentPrimary
    }
}
