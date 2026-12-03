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

/// Special folders listed at the drive root by the server, in display order.
enum FileTreeSpecialFolder: CaseIterable {
    case commonDocuments
    case shared

    /// Must stay in sync with `ApiTranslator::v3SpecialFolderNames` (C++ server).
    var name: String {
        switch self {
        case .commonDocuments:
            return "Common documents"
        case .shared:
            return "Shared"
        }
    }

    init?(name: String) {
        guard let specialFolder = Self.allCases.first(where: { $0.name == name }) else { return nil }
        self = specialFolder
    }
}

extension [FileTreeItem] {
    /// Sorts the items alphabetically, like the Finder. When `pinningSpecialFolders` is `true`, the
    /// special folders ("Common documents" then "Shared") are listed first if present.
    func sortedForDisplay(pinningSpecialFolders: Bool) -> [FileTreeItem] {
        return sorted { lhs, rhs in
            if pinningSpecialFolders {
                let lhsPinIndex = Self.pinIndex(of: lhs)
                let rhsPinIndex = Self.pinIndex(of: rhs)
                if lhsPinIndex != rhsPinIndex {
                    return lhsPinIndex < rhsPinIndex
                }
            }

            return lhs.name.localizedStandardCompare(rhs.name) == .orderedAscending
        }
    }

    private static func pinIndex(of item: FileTreeItem) -> Int {
        guard let specialFolder = FileTreeSpecialFolder(name: item.name) else { return Int.max }
        return FileTreeSpecialFolder.allCases.firstIndex(of: specialFolder) ?? Int.max
    }
}
