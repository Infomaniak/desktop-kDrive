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
import QtQuick.Layouts
import QtQuick.Templates as T
import kDrive.UI

// Reusable in-app modal surface. It deliberately owns presentation and focus only; feature state and actions stay in
// the dialog that supplies bodyData and footerData. A dialog template rather than a popup: screen readers read its
// title as the name of the dialog.
T.Dialog {
    id: root

    required title
    // Stable, language-independent id of the dialog in the user action log (see UserActionLog). Its opening and closing
    // are logged, Escape logs `<dialogId>.escape`, and its buttons derive their action ids from it.
    required property string dialogId
    // Context appended to the opening line: ids, booleans or enum values only, never displayed or typed text.
    property var dialogDetails: ({})
    property url iconSource
    property color iconColor: IKColors.textPrimary
    // False keeps the colors of the icon, such as the application icon.
    property bool iconTinted: true
    property bool escapeDismissible: false
    property bool actionsStacked: false
    property int actionColumns: 2
    property Item initialFocusItem: null
    property real scrimInset: 0
    property real scrimRadius: 0
    property real preferredWidth: IKModalTokens.width
    readonly property IKShadowedWindow hostWindow: parent?.Window.window as IKShadowedWindow
    // On a screen too small for the minimum height of the window, the modal stays within the visible surface, so that its
    // buttons stay within reach. Elsewhere, it keeps its natural height.
    readonly property real maximumHeight: hostWindow?.shorterThanDesigned
                                          ? Math.max(0, hostWindow.surfaceHeight - 2 * IKModalTokens.surfaceMargin)
                                          : Infinity
    // Height left to the body between the title and the actions. A taller body scrolls: a body with its own list shrinks
    // this list instead.
    readonly property real availableBodyHeight: Math.max(0, maximumHeight - topPadding - bottomPadding
                                                            - headerArea.implicitHeight - footerArea.implicitHeight
                                                            - 2 * IKModalTokens.contentSpacing)
    property alias bodyData: bodyColumn.data
    // Shown at the right of the title, for instance a counter.
    property alias headerAccessoryData: headerAccessory.data
    property alias footerData: footerLayout.data

    signal dismissRequested

    parent: Overlay.overlay
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.round((parent.height - height) / 2) : 0
    width: parent ? Math.min(root.preferredWidth,
                             Math.max(0, parent.width - 2 * root.scrimInset - 2 * IKModalTokens.screenMargin))
                  : root.preferredWidth
    implicitHeight: modalContent.implicitHeight + topPadding + bottomPadding
    padding: IKModalTokens.contentPadding
    popupType: Popup.Item
    modal: true
    dim: true
    focus: true
    closePolicy: Popup.NoAutoClose

    Shortcut {
        sequences: [ StandardKey.Cancel ]
        enabled: root.opened && root.escapeDismissible
        context: Qt.WindowShortcut
        onActivated: {
            UserActionLog.action(root.dialogId + ".escape");
            root.dismissRequested();
        }
    }

    onAboutToShow: bodyViewport.contentY = 0
    onOpened: {
        UserActionLog.dialog(root.dialogId, true, root.dialogDetails);
        Qt.callLater(function() {
            if (root.initialFocusItem) {
                root.initialFocusItem.forceActiveFocus()
            }
        });
    }
    onClosed: UserActionLog.dialog(root.dialogId, false)

    Overlay.modal: Item {
        Rectangle {
            x: root.scrimInset
            y: root.scrimInset
            width: Math.max(0, parent.width - 2 * root.scrimInset)
            height: Math.max(0, parent.height - 2 * root.scrimInset)
            radius: root.scrimRadius
            color: IKColors.modalScrim
        }

    }

    enter: Transition {
        ParallelAnimation {
            NumberAnimation {
                property: "opacity"
                from: 0
                to: 1
                duration: IKModalTokens.enterDuration
                easing.type: Easing.OutCubic
            }
            NumberAnimation {
                property: "scale"
                from: IKModalTokens.enterScale
                to: 1
                duration: IKModalTokens.enterDuration
                easing.type: Easing.OutCubic
            }
        }
    }

    exit: Transition {
        NumberAnimation {
            property: "opacity"
            from: 1
            to: 0
            duration: IKModalTokens.exitDuration
            easing.type: Easing.InCubic
        }
    }

    background: Rectangle {
        radius: IKRadius.r16
        color: IKColors.modalSurface
        border.width: IKModalTokens.borderWidth
        border.color: IKColors.modalBorder
    }

    contentItem: Column {
        id: modalContent

        spacing: IKModalTokens.contentSpacing

        Item {
            id: headerArea

            width: parent.width
            implicitHeight: Math.max(headerIcon.height, titleText.implicitHeight, headerAccessory.implicitHeight)

            Item {
                id: headerIcon

                width: visible ? IKModalTokens.iconSize : 0
                height: visible ? IKModalTokens.iconSize : 0
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                visible: root.iconSource.toString().length > 0

                IKTintedIcon {
                    anchors.fill: parent
                    visible: root.iconTinted
                    source: root.iconSource
                    color: root.iconColor
                }
                Image {
                    anchors.fill: parent
                    visible: !root.iconTinted
                    source: root.iconTinted ? "" : root.iconSource
                    sourceSize: Qt.size(2 * IKModalTokens.iconSize, 2 * IKModalTokens.iconSize)
                    fillMode: Image.PreserveAspectFit
                }
            }

            Text {
                id: titleText

                anchors.left: headerIcon.right
                anchors.leftMargin: headerIcon.visible ? IKModalTokens.headerSpacing : 0
                anchors.right: headerAccessory.left
                anchors.rightMargin: headerAccessory.implicitWidth > 0 ? IKModalTokens.headerSpacing : 0
                anchors.verticalCenter: parent.verticalCenter
                text: root.title
                color: IKColors.textPrimary
                font.pixelSize: IKFonts.title3Size
                font.weight: IKFonts.emphasized
                wrapMode: Text.WordWrap
            }

            Row {
                id: headerAccessory

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
            }
        }

        Item {
            id: bodyArea

            width: parent.width
            implicitHeight: bodyViewport.height

            Flickable {
                id: bodyViewport

                readonly property Item focusedItem: Window.activeFocusItem

                // Tabbing to a control outside the visible part of a scrolled body brings it into view.
                function showFocusedItem(): void {
                    let ancestor = focusedItem;
                    while (ancestor && ancestor !== bodyColumn) {
                        ancestor = ancestor.parent;
                    }
                    if (!ancestor || !interactive || focusedItem.height > height) {
                        return;
                    }

                    // Bounded: a row scrolled out of a list of the body lies outside this list.
                    const itemTop = focusedItem.mapToItem(bodyColumn, 0, 0).y;
                    const itemBottom = itemTop + focusedItem.height;
                    if (itemTop < contentY) {
                        contentY = Math.max(0, itemTop);
                    } else if (itemBottom > contentY + height) {
                        contentY = Math.min(itemBottom, contentHeight) - height;
                    }
                }

                width: parent.width
                height: Math.min(bodyColumn.implicitHeight, root.availableBodyHeight)
                contentWidth: width
                contentHeight: bodyColumn.implicitHeight
                interactive: contentHeight > height
                clip: interactive
                boundsBehavior: Flickable.StopAtBounds
                acceptedButtons: Qt.NoButton // the wheel and the scroll bar scroll, a click goes to the controls
                onFocusedItemChanged: showFocusedItem()

                // In the padding of the modal, never over the controls.
                ScrollBar.vertical: ScrollBar {
                    parent: bodyArea
                    anchors.left: bodyViewport.right
                    anchors.top: bodyViewport.top
                    anchors.bottom: bodyViewport.bottom
                    policy: bodyViewport.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                }

                Column {
                    id: bodyColumn

                    width: bodyViewport.width
                    spacing: IKModalTokens.bodySpacing
                }
            }
        }

        Item {
            id: footerArea

            width: parent.width
            implicitHeight: footerLayout.implicitHeight

            GridLayout {
                id: footerLayout

                anchors.right: parent.right
                width: root.actionsStacked ? parent.width : implicitWidth
                columns: root.actionsStacked ? 1 : root.actionColumns
                columnSpacing: IKModalTokens.actionSpacing
                rowSpacing: IKModalTokens.actionSpacing
            }
        }
    }
}
