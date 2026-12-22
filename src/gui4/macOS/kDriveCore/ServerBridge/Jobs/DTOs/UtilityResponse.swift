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

import CppInterop
import Foundation

struct UtilityBestVFSQuery: Codable, Sendable {
    @Base64CodedString var path: String
}

struct UtilityBestVFSResponse: Codable, Sendable {
    let bestMode: KDC.VirtualFileMode
}

struct UtilityGoodPathNewSyncQuery: Codable, Sendable {
    @Base64CodedString var driveName: String
}

struct UtilityGoodPathNewSyncResponse: Codable, Sendable {
    @Base64CodedString var goodPath: String
    @Base64CodedString var errorMessage: String
}

struct UtilityIsPathValidForNewSyncQuery: Codable, Sendable {
    @Base64CodedString var path: String
    let syncConfiguration: KDC.SyncConfiguration
}

struct UtilityIsPathValidForNewSyncResponse: Codable, Sendable {
    let isValid: Bool
}

struct UtilitySetAppStateQuery: Codable, Sendable {
    let key: KDC.AppStateKey
    @Base64CodedString var value: String
}

struct UtilityGetAppStateQuery: Codable, Sendable {
    let key: KDC.AppStateKey
}

struct UtilityGetAppStateResponse: Codable, Sendable {
    @Base64CodedString var value: String
}

struct UtilitySendLogToSupportQuery: Codable, Sendable {
    let includeArchivedLogs: Bool
}

public struct UtilityCheckMacOsPermissionsResponse: Codable, Sendable {
    // Retained for wire compatibility; the Server no longer checks its own Full Disk Access.
    let fullDiskAccess: Bool
    let liteSyncExtEnabled: Bool
    let liteSyncExtFullDiskAccess: Bool
    let liteSyncExtStatus: MacOSAuthorizationStatus?

    public init(
        fullDiskAccess: Bool,
        liteSyncExtEnabled: Bool,
        liteSyncExtFullDiskAccess: Bool,
        liteSyncExtStatus: MacOSAuthorizationStatus? = nil
    ) {
        self.fullDiskAccess = fullDiskAccess
        self.liteSyncExtEnabled = liteSyncExtEnabled
        self.liteSyncExtFullDiskAccess = liteSyncExtFullDiskAccess
        self.liteSyncExtStatus = liteSyncExtStatus
    }
}
