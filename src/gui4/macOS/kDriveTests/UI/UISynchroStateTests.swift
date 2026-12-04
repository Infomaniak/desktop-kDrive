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
@testable import kDriveCore
import kDriveCoreUI
import Testing

@MainActor
struct UISynchroStateTests {
    @Test("Unknown progress does not produce a label on Home or Activities", arguments: [
        UISynchroStatus.starting, .running
    ])
    func unknownProgressHasNoDescription(status: UISynchroStatus) {
        let progressInfo = SynchroProgressInfo(
            syncStatus: .Running,
            syncStep: .None,
            syncProgress: SyncProgress(currentFile: 0, totalFiles: 0, completedSize: 0, totalSize: 0, estimatedRemainingTime: 0),
            nbItems: 0
        )
        let progress = UISynchroProgress(progressInfo)
        let state = UISynchroState(errorCount: 0, status: status, progress: progress)
        #expect(state.progressDescription == nil)

        let home = SynchroStatusView(
            state: .synchroIsRunning,
            progressDescription: state.progressDescription,
            synchroDbId: nil,
            isConverting: false
        )
        #expect(home.description == nil)
    }

    @Test("Home keeps the progress label and its ellipsis when a description is available")
    func knownProgressHasDescription() {
        let home = SynchroStatusView(
            state: .synchroIsRunning,
            progressDescription: "Progress",
            synchroDbId: nil,
            isConverting: false
        )
        #expect(home.description == "Progress…")
    }
}
