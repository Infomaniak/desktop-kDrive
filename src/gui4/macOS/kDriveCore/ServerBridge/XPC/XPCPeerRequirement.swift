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
import Security

/// Restricts XPC peers to processes signed by the same Apple team as the running app.
/// Swift counterpart of `extensions/MacOSX/kDriveFinderSync/LoginItemAgent/xpcPeerValidation.h`.
/// Not enforced in Debug builds, in unsigned/ad hoc signed builds, or below macOS 13.
enum XPCPeerRequirement {
    static let requirement: String? = {
        guard let teamIdentifier = ownTeamIdentifier() else {
            IKLogger.xpc.log("[KD] XPC peer validation disabled: process not signed with a team identifier")
            return nil
        }
        return "anchor apple generic and certificate leaf[subject.OU] = \"\(teamIdentifier)\""
    }()

    static func protect(_ connection: NSXPCConnection) {
        #if !DEBUG
        guard let requirement else { return }
        if #available(macOS 13.0, *) {
            connection.setCodeSigningRequirement(requirement)
        }
        #endif
    }

    private static func ownTeamIdentifier() -> String? {
        var code: SecCode?
        guard SecCodeCopySelf([], &code) == errSecSuccess, let code else { return nil }

        var staticCode: SecStaticCode?
        guard SecCodeCopyStaticCode(code, [], &staticCode) == errSecSuccess, let staticCode else { return nil }

        var signingInformation: CFDictionary?
        guard SecCodeCopySigningInformation(staticCode, SecCSFlags(rawValue: kSecCSSigningInformation), &signingInformation)
            == errSecSuccess,
            let information = signingInformation as? [String: Any],
            let teamIdentifier = information[kSecCodeInfoTeamIdentifier as String] as? String,
            !teamIdentifier.isEmpty else {
            return nil
        }
        return teamIdentifier
    }
}
