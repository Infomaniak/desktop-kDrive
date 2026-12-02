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

import kDriveCore
import kDriveCoreUI
import kDriveResources
import SwiftUI

struct ErrorsListView: View {
    @StateObject private var synchroErrorManager = SynchroErrorManager()

    let errors: [UISynchroErrorCategory: [SynchroError]]
    let isAdmin: Bool

    static let maximumConflictsToDisplay = 5

    var body: some View {
        let displayedErrors = Self.displayedErrors(from: errors)

        IKForm {
            ForEach(displayedErrors.keys.sorted()) { category in
                IKSection {
                    if category == .conflicts {
                        ManyConflictsCellView(errors: displayedErrors[category, default: []], manager: synchroErrorManager)
                    } else {
                        ForEach(displayedErrors[category, default: []]) { error in
                            ErrorCellFactory().make(error: error, isAdmin: isAdmin, manager: synchroErrorManager)
                        }
                    }
                } header: {
                    Text(category.title)
                }
            }
        }
        .sheet(item: $synchroErrorManager.isShowingLocalAccessSheet) { error in
            LocalAccessErrorSheet(synchroErrorManager: synchroErrorManager, error: error)
        }
        .sheet(item: $synchroErrorManager.isShowingActivateOfflineSynchroSheet) { error in
            SystemUnableToStartVFSReasonSheet(error: error)
        }
        .sheet(item: $synchroErrorManager.isShowingVersionSelectorSheet) { conflictsToResolve in
            ConflictVersionSelectorView(errors: conflictsToResolve.errors)
        }
        .sheet(item: $synchroErrorManager.isShowingResolutionTipsSheet) { type in
            switch type {
            case .invalidSyncDirAccess(let error):
                InvalidSyncDirAccessReasonsSheet(synchroErrorManager: synchroErrorManager, error: error)
            case .systemSyncDirAccess(let error):
                SystemSyncDirAccessReasonsSheet(synchroErrorManager: synchroErrorManager, error: error)
            case .systemSyncDirDiskMissing(let error):
                SystemSyncDirDiskMissingReasonsSheet(synchroErrorManager: synchroErrorManager, error: error)
            case .dataSyncDirChanged:
                DataSyncDirChangedReasonsSheet(synchroErrorManager: synchroErrorManager)
            }
        }
        .genericErrorAlert(isPresented: $synchroErrorManager.isShowingGenericError)
        .alert(
            KDriveLocalizable.driveLoggingErrorUserMismatchTitle,
            isPresented: Binding(
                get: { synchroErrorManager.userMismatchEmail != nil },
                set: {
                    if !$0 {
                        synchroErrorManager.userMismatchEmail = nil
                    }
                }
            )
        ) {} message: {
            Text(KDriveLocalizable.driveLoggingErrorUserMismatchDescription(synchroErrorManager.userMismatchEmail ?? ""))
        }
    }

    private static func displayedErrors(
        from errors: [UISynchroErrorCategory: [SynchroError]]
    ) -> [UISynchroErrorCategory: [SynchroError]] {
        let filesErrors = errors[.filesToCheck, default: []]
        guard !filesErrors.isEmpty else {
            return errors
        }

        var conflicts: [SynchroError] = []
        var nonConflicts: [SynchroError] = []
        conflicts.reserveCapacity(filesErrors.count)
        nonConflicts.reserveCapacity(filesErrors.count)

        for error in filesErrors {
            if error.kind == .conflict {
                conflicts.append(error)
            } else {
                nonConflicts.append(error)
            }
        }

        var result = errors
        if conflicts.count >= Self.maximumConflictsToDisplay {
            result[.conflicts, default: []].append(contentsOf: conflicts)
            if nonConflicts.isEmpty {
                result.removeValue(forKey: .filesToCheck)
            } else {
                result[.filesToCheck] = nonConflicts
            }
        }

        return result
    }
}

#Preview {
    ErrorsListView(errors: [:], isAdmin: false)
}
