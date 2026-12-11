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

@testable import kDrive
import Testing

@MainActor
struct StorageSectionViewTests {
    @Test(arguments: [
        (used: Int64(999), quota: Int64(1000), expected: false),
        (used: 1000, quota: 1000, expected: true),
        (used: 1001, quota: 1000, expected: true),
        (used: 1100, quota: 1000, expected: true),
        (used: 0, quota: 0, expected: false)
    ])
    func labelAppearsWhenQuotaIsReached(used: Int64, quota: Int64, expected: Bool) {
        let view = makeView(storageData: .data(usedBytes: used, availableBytes: quota))

        #expect(view.showStorageButtonLabel == expected)
    }

    @Test func labelIsHiddenWhileLoading() {
        #expect(!makeView(storageData: .loading).showStorageButtonLabel)
    }

    private func makeView(storageData: StorageSectionView.StorageData) -> StorageSectionView {
        StorageSectionView(title: "", storageData: storageData, items: [], isLocalStorage: false)
    }
}
