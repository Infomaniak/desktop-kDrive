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
import InfomaniakDI

public enum MacOSPermission: Sendable {
    case endpointSecurityExtension
    case fullDiskAccess
}

protocol AuthorizationChecker: Sendable {
    var systemPreferencesURL: URL { get }
    func hasAccess() async -> Bool
}

public protocol MacOSPermissionHandling: Sendable {
    func isAuthorized(for permission: MacOSPermission) async -> Bool
    func systemPreferencesURL(for permission: MacOSPermission) -> URL?
}

public final class MacOSPermissionHandler: MacOSPermissionHandling {
    private let permissionsProvider: MacOSPermissionsProviding

    init(permissionsProvider: MacOSPermissionsProviding? = nil) {
        if let permissionsProvider {
            self.permissionsProvider = permissionsProvider
        } else {
            @InjectService var provider: MacOSPermissionsProviding
            self.permissionsProvider = provider
        }
    }

    public func isAuthorized(for permission: MacOSPermission) async -> Bool {
        let checker = authorizationChecker(for: permission)
        return await checker.hasAccess()
    }

    public func systemPreferencesURL(for permission: MacOSPermission) -> URL? {
        return authorizationChecker(for: permission).systemPreferencesURL
    }

    private func authorizationChecker(for permission: MacOSPermission) -> AuthorizationChecker {
        switch permission {
        case .endpointSecurityExtension:
            return EndpointSecurityExtensionChecker(permissionsProvider: permissionsProvider)
        case .fullDiskAccess:
            return FullDiskChecker(permissionsProvider: permissionsProvider)
        }
    }
}

// MARK: - Server permissions provider

/// Provides the state of the macOS authorizations required by Lite Sync, as reported by the Server process.
///
/// The Server queries the extension's Endpoint Security status over XPC. Neither the GUI nor the Server needs Full Disk Access
/// merely to check the extension's authorization.
protocol MacOSPermissionsProviding: Sendable {
    func fetchPermissions() async -> UtilityCheckMacOsPermissionsResponse?
}

struct ServerMacOSPermissionsProvider: MacOSPermissionsProviding {
    func fetchPermissions() async -> UtilityCheckMacOsPermissionsResponse? {
        do {
            return try await UtilityJobs().checkMacOsPermissions()
        } catch {
            IKLogger.general.error("Failed to check macOS permissions: \(error)")
            return nil
        }
    }
}

actor SingleFlightMacOSPermissionsProvider: MacOSPermissionsProviding {
    private let provider: MacOSPermissionsProviding
    private var currentFetch: Task<UtilityCheckMacOsPermissionsResponse?, Never>?

    init(provider: MacOSPermissionsProviding = ServerMacOSPermissionsProvider()) {
        self.provider = provider
    }

    func fetchPermissions() async -> UtilityCheckMacOsPermissionsResponse? {
        if let currentFetch {
            return await currentFetch.value
        }

        let fetch = Task {
            await provider.fetchPermissions()
        }
        currentFetch = fetch

        let permissions = await fetch.value
        currentFetch = nil
        return permissions
    }
}

// MARK: - Full Disk Access

/// Only the Lite Sync extension requires Full Disk Access for Endpoint Security.
final class FullDiskChecker: AuthorizationChecker {
    let systemPreferencesURL = SystemPreferencesURL.fullDiskAccess

    private let permissionsProvider: MacOSPermissionsProviding

    init(permissionsProvider: MacOSPermissionsProviding) {
        self.permissionsProvider = permissionsProvider
    }

    func hasAccess() async -> Bool {
        guard let permissions = await permissionsProvider.fetchPermissions() else {
            return false
        }
        return permissions.liteSyncExtEnabled && permissions.liteSyncExtFullDiskAccess
    }
}

// MARK: - Endpoint Security Extension

final class EndpointSecurityExtensionChecker: AuthorizationChecker {
    let systemPreferencesURL = SystemPreferencesURL.endpointSecurityExtension

    private let permissionsProvider: MacOSPermissionsProviding

    init(permissionsProvider: MacOSPermissionsProviding) {
        self.permissionsProvider = permissionsProvider
    }

    func hasAccess() async -> Bool {
        guard let permissions = await permissionsProvider.fetchPermissions() else {
            return false
        }
        return permissions.liteSyncExtEnabled
    }
}
