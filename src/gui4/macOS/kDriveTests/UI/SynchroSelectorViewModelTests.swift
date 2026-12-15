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
@testable import kDriveCoreUI
import Testing

@MainActor
struct SynchroSelectorViewModelTests {
    @Test("Drives are alphabetical with their main synchro before alphabetical advanced synchros")
    func sortsDrivesAndSynchros() {
        let viewModel = SynchroSelectorViewModel()
        let contexts = [
            makeInfo(id: 1, driveDbId: 2, driveName: "Bravo", folder: "apple", advanced: true),
            makeInfo(id: 2, driveDbId: 1, driveName: "alpha", folder: "Zebra", advanced: true),
            makeInfo(id: 3, driveDbId: 2, driveName: "Bravo", folder: "Main B"),
            makeInfo(id: 4, driveDbId: 1, driveName: "alpha", folder: "apple", advanced: true),
            makeInfo(id: 5, driveDbId: 1, driveName: "alpha", folder: "Main A")
        ]

        viewModel.update(with: contexts)

        #expect(viewModel.items.map(\.id) == [5, 4, 2, 3, 1])
        #expect(viewModel.items.map(\.title) == ["alpha", "apple", "Zebra", "Bravo", "apple"])

        viewModel.update(with: Array(contexts.reversed()))

        #expect(viewModel.items.map(\.id) == [5, 4, 2, 3, 1])
    }

    @Test("Drives without a main synchro and drives with several main synchros remain sorted")
    func handlesMissingAndMultipleMainSynchros() {
        let viewModel = SynchroSelectorViewModel()
        viewModel.update(with: [
            makeInfo(id: 1, driveDbId: 2, driveName: "Bravo", folder: "Zebra"),
            makeInfo(id: 2, driveDbId: 1, driveName: "alpha", folder: "Zebra", advanced: true),
            makeInfo(id: 3, driveDbId: 2, driveName: "Bravo", folder: "Aardvark", advanced: true),
            makeInfo(id: 4, driveDbId: 2, driveName: "Bravo", folder: "apple"),
            makeInfo(id: 5, driveDbId: 1, driveName: "alpha", folder: "apple", advanced: true)
        ])

        #expect(viewModel.items.map(\.id) == [5, 2, 4, 1, 3])
        #expect(viewModel.items.map(\.title) == ["apple", "Zebra", "apple", "Zebra", "Aardvark"])
        #expect(viewModel.items.map(\.subtitle) == ["alpha", "alpha", "Bravo", "Bravo", "Bravo"])
    }

    @Test("Distinct drives with the same name keep their synchros grouped")
    func groupsDrivesWithIdenticalNames() {
        let viewModel = SynchroSelectorViewModel()
        viewModel.update(with: [
            makeInfo(id: 1, driveDbId: 2, driveName: "Drive", folder: "apple", advanced: true),
            makeInfo(id: 2, driveDbId: 1, driveName: "Drive", folder: "Zebra", advanced: true),
            makeInfo(id: 3, driveDbId: 2, driveName: "Drive", folder: "Main B"),
            makeInfo(id: 4, driveDbId: 1, driveName: "Drive", folder: "Main A")
        ])

        #expect(viewModel.items.map(\.id) == [4, 2, 3, 1])
    }

    private func makeInfo(
        id: Int,
        driveDbId: Int,
        driveName: String,
        folder: String,
        advanced: Bool = false
    ) -> UISynchroInfo {
        let synchro = UISynchro(
            dbId: id,
            driveDbId: driveDbId,
            localPath: URL(fileURLWithPath: "/sync/\(folder)"),
            targetNodeId: advanced ? "node-\(id)" : nil,
            supportsVirtualFileSystem: false,
            useVirtualFileSystem: false
        )
        let drive = UIDrive(dbId: driveDbId, driveId: driveDbId, name: driveName, isAdmin: false, hexColor: nil)
        let context = UISynchroContext(
            synchro: synchro,
            drive: drive,
            account: UIAccount(dbId: 1, name: "Account"),
            user: UIUser(dbId: 1, userId: 1, name: "User", firstName: "", email: "", avatar: nil, isStaff: false),
            blockingError: nil
        )
        return UISynchroInfo(context: context, state: UISynchroState(errorCount: 0, status: .idle))
    }
}
