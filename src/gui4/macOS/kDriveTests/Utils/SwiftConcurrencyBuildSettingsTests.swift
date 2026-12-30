/*
 Infomaniak kDrive - Desktop
 Copyright (C) 2026 Infomaniak Network SA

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
import Testing

/// The macOS 12 Swift runtime (5.7.x) cannot resolve the `nonisolated(nonsending)` async
/// function-type mangling (`yyYaYCc...`, SE-0461) and crashes with SIGSEGV while registering such
/// metadata (observed with kDrive 4.1.0 on macOS 12.7.6). `SWIFT_UPCOMING_FEATURE_NONISOLATED_NONSENDING_BY_DEFAULT`
/// must stay `NO` while `MACOSX_DEPLOYMENT_TARGET` is below 13.0.
struct SwiftConcurrencyBuildSettingsTests {
    @Test("Async function types are not mangled as nonisolated(nonsending)")
    func asyncFunctionTypeManglingHasNoNonisolatedNonsending() throws {
        let closure: () async -> Void = {}
        let mangledName = try #require(_mangledTypeName(type(of: closure)))
        #expect(mangledName.range(of: "YaYC") == nil)
    }
}
