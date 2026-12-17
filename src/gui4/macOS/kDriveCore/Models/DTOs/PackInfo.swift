/*
 Infomaniak kDrive - Desktop
 Copyright (C) 2023-2026 Infomaniak Network SA

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import Foundation

// periphery:ignore - This is a DTO
public struct PackInfo: Codable, Hashable, Sendable {
    public let id: UInt64
    @Base64CodedString public var name: String
    @Base64CodedString public var displayName: String
    public let isFree: Bool
    public let kSuiteId: UInt64
    public let subscription: KDC.Subscription
    public let upsellTarget: KDC.UpsellTarget
}
