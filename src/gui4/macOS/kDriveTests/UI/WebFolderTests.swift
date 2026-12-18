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
@testable import kDrive
import Testing

struct WebFolderTests {
    private let driveID = 42
    private let baseURL = "https://kdrive.infomaniak.com/app/drive/42"

    @Test("kDrive home opens the synchronized folder when a remote folder id is provided")
    func kDriveHomeUsesRemoteFolderId() {
        let url = WebFolder.kDriveHome.url(driveID: driveID, remoteFolderId: "123")

        #expect(url.absoluteString == "\(baseURL)/files/123")
    }

    @Test("kDrive home opens the drive root without a remote folder id")
    func kDriveHomeWithoutRemoteFolderId() {
        let url = WebFolder.kDriveHome.url(driveID: driveID)

        #expect(url.absoluteString == "\(baseURL)/files")
    }

    @Test("Other web folders ignore the remote folder id", arguments: [WebFolder.favorites, .sharedWithMe, .trash])
    func otherFoldersIgnoreRemoteFolderId(folder: WebFolder) {
        let url = folder.url(driveID: driveID, remoteFolderId: "123")

        #expect(url.absoluteString == "\(baseURL)/\(folder.path)")
    }
}
