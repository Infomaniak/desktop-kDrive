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

import QtQuick

// Keeps the item that takes the keyboard focus in a scrolled view in sight: tabbing to a control outside the visible part
// scrolls the view to it. Declared inside the view, with the view's Flickable (a ScrollView's contentItem).
QtObject {
    id: focusFollower

    required property Flickable flickable
    // Space kept around the item, for its focus ring.
    property real margin: IKSpacing.s8

    // A nested object: the handlers of a root Connections would resolve ids in the file that declares the follower.
    readonly property Connections windowConnection: Connections {
        target: focusFollower.flickable ? focusFollower.flickable.Window.window : null

        function onActiveFocusItemChanged(): void {
            focusFollower.showItem(focusFollower.flickable.Window.activeFocusItem);
        }
    }

    function showItem(item: Item): void {
        const view = focusFollower.flickable;
        const content = view ? view.contentItem : null;
        let ancestor = item;
        while (ancestor && ancestor !== content) {
            ancestor = ancestor.parent;
        }
        if (!ancestor || view.contentHeight <= view.height) {
            return;
        }

        const itemTop = item.mapToItem(content, 0, 0).y - focusFollower.margin;
        const itemBottom = itemTop + item.height + 2 * focusFollower.margin;
        const maximumContentY = view.contentHeight - view.height;
        if (itemTop < view.contentY || itemBottom - itemTop > view.height) {
            view.contentY = Math.max(0, Math.min(itemTop, maximumContentY));
        } else if (itemBottom > view.contentY + view.height) {
            view.contentY = Math.max(0, Math.min(itemBottom - view.height, maximumContentY));
        }
    }
}
