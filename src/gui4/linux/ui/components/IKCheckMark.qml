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

// Check mark drawn on the IKCheckBoxTokens mark grid. Set its width only.
Shape {
    id: root

    property color color: IKColors.checkboxMark

    readonly property real unit: width / IKCheckBoxTokens.markReferenceSize

    height: width
    preferredRendererType: Shape.CurveRenderer

    ShapePath {
        strokeColor: root.color
        strokeWidth: IKCheckBoxTokens.markStrokeWidth
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
        startX: IKCheckBoxTokens.markStart.x * root.unit
        startY: IKCheckBoxTokens.markStart.y * root.unit

        PathLine {
            x: IKCheckBoxTokens.markCorner.x * root.unit
            y: IKCheckBoxTokens.markCorner.y * root.unit
        }

        PathLine {
            x: IKCheckBoxTokens.markEnd.x * root.unit
            y: IKCheckBoxTokens.markEnd.y * root.unit
        }
    }
}
