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

public struct FileTreeItem: Identifiable, Hashable, Sendable {
    public let id: String
    public let name: String
    public let path: String?
    public let size: Int64?
    public let isFolder: Bool
    public let isEnabled: Bool

    public init(
        id: String,
        name: String,
        path: String? = nil,
        size: Int64? = nil,
        isFolder: Bool,
        isEnabled: Bool = true
    ) {
        self.id = id
        self.name = name
        self.path = path
        self.size = size
        self.isFolder = isFolder
        self.isEnabled = isEnabled
    }
}

extension [FileTreeItem] {
    /// Names of the special folders listed at the drive root by the server, in display order.
    /// Must stay in sync with `ApiTranslator::v3SpecialFolderNames` (C++ server).
    static let pinnedSpecialFolderNames = ["Common documents", "Shared"]

    /// Sorts the items alphabetically, like the Finder. When `pinningSpecialFolders` is `true`, the
    /// special folders ("Common documents" then "Shared") are listed first if present.
    func sortedForDisplay(pinningSpecialFolders: Bool) -> [FileTreeItem] {
        return sorted { lhs, rhs in
            if pinningSpecialFolders {
                let lhsPinIndex = Self.pinnedSpecialFolderNames.firstIndex(of: lhs.name) ?? Int.max
                let rhsPinIndex = Self.pinnedSpecialFolderNames.firstIndex(of: rhs.name) ?? Int.max
                if lhsPinIndex != rhsPinIndex {
                    return lhsPinIndex < rhsPinIndex
                }
            }

            return lhs.name.localizedStandardCompare(rhs.name) == .orderedAscending
        }
    }
}
