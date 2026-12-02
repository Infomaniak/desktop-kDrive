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

import AppKit
import kDriveCore
@testable import kDriveCoreUI
import kDriveResources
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

    @Test("Only drive root children get special folder ordering and icons")
    @MainActor
    func specialFoldersDependOnActualDriveRoot() throws {
        let cases: [(rootNodeId: String?, isDriveRoot: Bool)] = [
            (nil, true),
            ("", true),
            (Constants.kDriveRootNodeId, true),
            ("projects", false)
        ]
        let items = makeItems(["Shared", "Common documents", "apple"])

        for testCase in cases {
            let fetcher = FileTreeChildrenFetcher(userDbId: 0, driveDbId: 0, rootNodeId: testCase.rootNodeId)
            let view = FileTreeOutlineView()
            view.setRootItems(items, initialBlacklist: [], rootIsDriveRoot: fetcher.rootIsDriveRoot)

            let outline = NSOutlineView()
            let nodes = try (0 ..< items.count).map {
                try #require(view.outlineView(outline, child: $0, ofItem: nil) as? FileTreeNode)
            }
            let expectedNames = testCase.isDriveRoot
                ? ["Common documents", "Shared", "apple"]
                : ["apple", "Common documents", "Shared"]
            #expect(nodes.map(\.item.name) == expectedNames)

            let nameColumn = NSTableColumn(identifier: NSUserInterfaceItemIdentifier("FileTree.name"))
            for node in nodes {
                let cell = try #require(view.outlineView(outline, viewFor: nameColumn, item: node) as? NSTableCellView)
                let expectedImage: NSImage
                switch (testCase.isDriveRoot, node.item.name) {
                case (true, "Common documents"):
                    expectedImage = KDriveResources.folderUsers.image
                case (true, "Shared"):
                    expectedImage = KDriveResources.folderShare.image
                default:
                    expectedImage = KDriveResources.folderOutline.image
                }
                #expect(cell.imageView?.image?.tiffRepresentation == expectedImage.tiffRepresentation)
            }

            let nestedShared = FileTreeNode(item: items[0], parent: nodes[0])
            let nestedCell = try #require(
                view.outlineView(outline, viewFor: nameColumn, item: nestedShared) as? NSTableCellView
            )
            #expect(nestedCell.imageView?.image?.tiffRepresentation == KDriveResources.folderOutline.image.tiffRepresentation)
        }
    }
}
