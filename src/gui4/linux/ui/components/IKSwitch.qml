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
import QtQuick.Templates as T
import kDrive.UI

T.CheckBox {
    id: root
    required text
    property bool value: false
    // Stable, language-independent id of the action in the user action log (see UserActionLog).
    required property string actionId
    // Context appended to the log line: ids, booleans or enum values only, never displayed or typed text.
    property var actionDetails: ({})
    signal toggleRequested(bool value)
    implicitWidth: IKSettings.switchWidth
    implicitHeight: IKSettings.buttonHeight
    focusPolicy: Qt.StrongFocus
    hoverEnabled: true
    // Screen readers read the state of the checkbox itself, which Accessible.checked cannot override on a button. It stays
    // driven by `value`: a click keeps it, the owner sets the next one.
    checkState: root.value ? Qt.Checked : Qt.Unchecked
    nextCheckState: () => root.checkState
    Accessible.role: Accessible.CheckBox
    // Buttons copy their checked state into Accessible only when it is set through setChecked, which a check state
    // change bypasses: the binding keeps screen readers in sync.
    Accessible.checked: root.value
    Accessible.name: text
    Accessible.onPressAction: root.clicked()
    Accessible.onToggleAction: root.clicked()
    onClicked: {
        UserActionLog.action(actionId, Object.assign({}, actionDetails, { value: !value }));
        toggleRequested(!value);
    }
    background: Item {}
    contentItem: Item {
        // Drawn around the track with a gap: on the track, it would blend with the checked color.
        Rectangle {
            anchors.centerIn: parent
            width: IKSettings.switchWidth + 2 * (IKSettings.switchFocusRingGap + IKSettings.switchFocusRingWidth)
            height: IKSettings.switchHeight + 2 * (IKSettings.switchFocusRingGap + IKSettings.switchFocusRingWidth)
            radius: height / 2
            color: "transparent"
            border.width: IKSettings.switchFocusRingWidth
            border.color: IKColors.accentPrimary
            visible: root.visualFocus
        }
        Rectangle {
            anchors.centerIn: parent
            width: IKSettings.switchWidth
            height: IKSettings.switchHeight
            radius: height / 2
            color: !root.enabled ? IKColors.actionDisabled : root.value ? IKColors.actionPrimary : IKColors.textTertiary
            Rectangle {
                x: root.value ? parent.width - width - IKSettings.switchInset : IKSettings.switchInset
                y: IKSettings.switchInset
                width: parent.height - 2 * IKSettings.switchInset
                height: width
                radius: height / 2
                color: IKColors.actionOnPrimary
            }
        }
    }
}
