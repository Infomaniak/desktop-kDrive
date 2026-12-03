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

// Inline textual action. It carries no surface of its own so it can sit directly on a card without competing with the
// card background, unlike IKModalButton which owns a filled or outlined shape.
Button {
    id: root

    property bool actionEnabled: true
    // Appends the external-link glyph. Set it whenever the action hands the user over to the web browser.
    property bool external: false
    // Stable, language-independent id of the action in the user action log (see UserActionLog).
    required property string actionId
    // Context appended to the log line: ids, booleans or enum values only, never displayed or typed text.
    property var actionDetails: ({})

    readonly property real externalIconAllowance: external ? externalIcon.width + IKLinkTokens.externalIconSpacing : 0

    enabled: actionEnabled
    padding: 0
    // The Basic style adds 2 px to the padding: the width, computed from the label alone, would elide it.
    horizontalPadding: 0
    implicitWidth: Math.ceil(labelMetrics.advanceWidth) + externalIconAllowance
    implicitHeight: Math.max(linkText.implicitHeight, IKLinkTokens.minimumHeight)
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    onClicked: UserActionLog.action(root.actionId, root.actionDetails)
    Accessible.role: Accessible.Button
    Accessible.name: text

    TextMetrics {
        id: labelMetrics

        font: linkText.font
        text: root.text
    }

    // The control sizes background and contentItem itself, so neither is anchored here.
    background: Rectangle {
        radius: IKRadius.r4
        color: "transparent"
        border.width: root.visualFocus ? IKLinkTokens.focusRingWidth : 0
        border.color: IKColors.accentPrimary
    }

    contentItem: Item {
        id: linkContent

        Row {
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            spacing: root.external ? IKLinkTokens.externalIconSpacing : 0

            Text {
                id: linkText

                // Width is taken from the content Item rather than from the Row, whose implicit width this feeds back into.
                width: Math.min(implicitWidth, Math.max(0, linkContent.width - root.externalIconAllowance))
                text: root.text
                // Labels can carry external values such as local paths; never interpret them as markup.
                textFormat: Text.PlainText
                color: root.enabled ? IKColors.actionPrimary : IKColors.actionDisabled
                font.pixelSize: IKFonts.bodySize
                font.underline: root.hovered || root.down
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            IKExternalLinkIcon {
                id: externalIcon

                anchors.verticalCenter: parent.verticalCenter
                visible: root.external
                // A glyph paler than its own label would read as disabled on an otherwise active link.
                color: linkText.color
            }
        }
    }
}
