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

@testable import kDriveCoreUI
import Testing

@Suite("FileTreeItem sorting Test")
struct FileTreeItemSortingTests {
    private func makeItems(_ names: [String]) -> [FileTreeItem] {
        names.map { FileTreeItem(id: $0, name: $0, isFolder: true) }
    }

    @Test("Special folders are pinned first, then the other folders are sorted alphabetically")
    func specialFoldersArePinnedFirst() {
        let items = makeItems(["zebra", "Shared", "Folder 10", "apple", "Common documents", "Folder 2"])

        let sortedNames = items.sortedForDisplay(pinningSpecialFolders: true).map(\.name)

        #expect(sortedNames == ["Common documents", "Shared", "apple", "Folder 2", "Folder 10", "zebra"])
    }

    @Test("A single present special folder is still pinned first")
    func singleSpecialFolderIsPinned() {
        let items = makeItems(["zebra", "Shared", "apple"])

        let sortedNames = items.sortedForDisplay(pinningSpecialFolders: true).map(\.name)

        #expect(sortedNames == ["Shared", "apple", "zebra"])
    }

    @Test("Special folder names are not pinned when pinning is disabled")
    func noPinningSortsAlphabetically() {
        let items = makeItems(["Shared", "Common documents", "apple"])

        let sortedNames = items.sortedForDisplay(pinningSpecialFolders: false).map(\.name)

        #expect(sortedNames == ["apple", "Common documents", "Shared"])
    }
}
