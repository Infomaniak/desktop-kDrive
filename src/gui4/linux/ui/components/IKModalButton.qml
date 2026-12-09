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

Button {
    id: root

    enum Role {
        Primary,
        Secondary,
        Destructive,
        DestructiveSecondary,
        Tonal
    }

    property int role: IKModalButton.Primary
    property bool actionEnabled: true
    property bool busy: false
    // Appends the external-link glyph. Set it whenever the action hands the user over to the web browser.
    property bool external: false
    // Optional leading glyph, tinted like the label.
    property url iconSource: ""
    // Stable, language-independent id of the action in the user action log (see UserActionLog).
    required property string actionId
    // Context appended to the log line: ids, booleans or enum values only, never displayed or typed text.
    property var actionDetails: ({})
    // Key that triggers the current activation, logged as its origin; empty for a pointer or Space activation.
    property string activationKey: ""

    readonly property real externalIconAllowance: external ? externalIcon.width + IKModalTokens.buttonExternalIconSpacing : 0
    readonly property real leadingIconAllowance: iconSource.toString().length > 0
                                                 ? IKModalTokens.buttonIconSize + IKModalTokens.buttonIconSpacing
                                                 : 0

    readonly property color foregroundColor: {
        if (!actionEnabled && !busy) {
            return IKColors.actionDisabled;
        }
        if (role === IKModalButton.Tonal)
            return IKColors.textPrimary;
        if (role === IKModalButton.Secondary) {
            return IKColors.actionPrimary;
        }
        if (role === IKModalButton.DestructiveSecondary) {
            return down ? IKColors.actionDestructivePressed : IKColors.actionDestructive;
        }
        return role === IKModalButton.Destructive ? IKColors.actionOnDestructive : IKColors.actionOnPrimary;
    }
    readonly property color focusRingColor: role === IKModalButton.Destructive || role === IKModalButton.DestructiveSecondary
                                            ? IKColors.actionDestructive
                                            : IKColors.accentPrimary

    // A held key must not repeat the action.
    function activateFromKey(event) {
        if (!event.isAutoRepeat) {
            root.activationKey = event.key === Qt.Key_Enter ? "enter" : "return";
            root.clicked();
            root.activationKey = "";
        }
    }

    enabled: actionEnabled && !busy
    implicitWidth: Math.max(IKModalTokens.buttonMinimumWidth,
                            buttonText.implicitWidth + leadingIconAllowance + externalIconAllowance
                            + 2 * IKModalTokens.buttonHorizontalPadding)
    implicitHeight: IKModalTokens.buttonHeight
    padding: 0
    leftPadding: IKModalTokens.buttonHorizontalPadding
    rightPadding: IKModalTokens.buttonHorizontalPadding
    focusPolicy: Qt.StrongFocus
    onClicked: UserActionLog.action(root.actionId, root.activationKey.length > 0
                                                   ? Object.assign({ key: root.activationKey }, root.actionDetails)
                                                   : root.actionDetails)
    // Qt Quick buttons only react to Space: Return and Enter activate the focused action too.
    Keys.onReturnPressed: event => root.activateFromKey(event)
    Keys.onEnterPressed: event => root.activateFromKey(event)
    Accessible.role: Accessible.Button
    Accessible.name: text
    hoverEnabled: true
    opacity: actionEnabled || busy ? 1 : IKModalTokens.disabledOpacity

    contentItem: Item {
        id: buttonContent

        Row {
            anchors.centerIn: parent
            visible: !root.busy
            spacing: root.external ? IKModalTokens.buttonExternalIconSpacing : 0

            Item {
                width: root.leadingIconAllowance
                height: IKModalTokens.buttonIconSize
                anchors.verticalCenter: parent.verticalCenter
                visible: root.leadingIconAllowance > 0

                IKTintedIcon {
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    width: IKModalTokens.buttonIconSize
                    height: IKModalTokens.buttonIconSize
                    source: root.iconSource
                    color: root.foregroundColor
                }
            }

            Text {
                id: buttonText

                // Width is taken from the content Item rather than from the Row, whose implicit width this feeds back into.
                width: Math.min(implicitWidth,
                                Math.max(0, buttonContent.width - root.leadingIconAllowance - root.externalIconAllowance))
                text: root.text
                color: root.foregroundColor
                font.pixelSize: IKFonts.bodySize
                font.weight: IKFonts.emphasized
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
            }

            IKExternalLinkIcon {
                id: externalIcon

                anchors.verticalCenter: parent.verticalCenter
                visible: root.external
                // Follows the label: textTertiary falls short of 4.5:1 on the Tonal surface in light mode.
                color: root.foregroundColor
            }
        }

        IKLoadingSpinner {
            anchors.centerIn: parent
            visible: root.busy
            width: IKModalTokens.buttonSpinnerSize
            height: IKModalTokens.buttonSpinnerSize
            strokeWidth: 2
            color: root.foregroundColor
        }
    }

    background: Item {
        Rectangle {
            anchors.fill: parent
            radius: IKRadius.r6
            color: {
                if (root.role === IKModalButton.Tonal)
                    return root.hovered || root.down ? IKColors.surfaceTertiary : IKColors.toolbarControlSurface;
                if (root.role === IKModalButton.Secondary) {
                    return root.hovered || root.down ? IKColors.modalSecondaryActionHover : "transparent";
                }
                if (root.role === IKModalButton.DestructiveSecondary) {
                    return root.hovered || root.down ? IKColors.modalSecondaryActionHover : "transparent";
                }
                if (root.role === IKModalButton.Destructive) {
                    return root.down ? IKColors.actionDestructivePressed : IKColors.actionDestructive;
                }
                return IKColors.actionPrimary;
            }
            opacity: root.down ? IKModalTokens.pressedOpacity : root.hovered ? IKModalTokens.hoverOpacity : 1
            // Tonal keeps the toolbar control outline: its fill alone is too close to the page surface.
            border.width: root.role === IKModalButton.Secondary || root.role === IKModalButton.Tonal ? IKModalTokens.borderWidth : 0
            border.color: IKColors.modalBorder
        }

        // Drawn outside with a gap: on the button edge, it would blend with the fill or the page.
        Rectangle {
            anchors.fill: parent
            anchors.margins: -(IKModalTokens.focusRingGap + IKModalTokens.focusBorderWidth)
            radius: IKRadius.r6 - anchors.margins
            color: "transparent"
            border.width: IKModalTokens.focusBorderWidth
            border.color: root.focusRingColor
            visible: root.visualFocus
        }
    }
}
