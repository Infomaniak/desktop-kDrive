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
import QtQuick.Shapes
import kDrive.UI

// Check mark that confirms a copy on the errors page, drawn like the IKCheckBox mark. Set its width only.
Shape {
    id: root

    readonly property real unit: width / IKCheckBoxTokens.markReferenceSize

    height: width
    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeColor: IKColors.errorsCopiedMark
        strokeWidth: IKCheckBoxTokens.markStrokeWidth
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        startX: root.unit * 3.8
        startY: root.unit * 8.4

        PathLine {
            x: root.unit * 6.6
            y: root.unit * 11.2
        }

        PathLine {
            x: root.unit * 12.2
            y: root.unit * 5
        }
    }
}
