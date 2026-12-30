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

    /// The probe above only covers code compiled in this test target, whose build settings are
    /// independent from the app targets'. Sweep the project file instead so that every target
    /// configuration enabling `SWIFT_APPROACHABLE_CONCURRENCY` carries the explicit `NO` override.
    @Test("Every build configuration enabling SWIFT_APPROACHABLE_CONCURRENCY disables NonisolatedNonsendingByDefault")
    func approachableConcurrencyConfigurationsDisableNonisolatedNonsending() throws {
        let projectFileURL = URL(fileURLWithPath: #filePath)
            .deletingLastPathComponent() // kDriveTests/Utils
            .deletingLastPathComponent() // kDriveTests
            .deletingLastPathComponent() // macOS
            .appendingPathComponent("kDrive.xcodeproj/project.pbxproj")
        let lines = try String(contentsOf: projectFileURL, encoding: .utf8).components(separatedBy: .newlines)

        var guardedConfigurations = Set<String>()
        var unguardedConfigurations = [String]()
        var index = 0
        while index < lines.count {
            guard lines[index].contains("buildSettings = {") else {
                index += 1
                continue
            }
            var settings = ""
            index += 1
            while index < lines.count, !lines[index].hasSuffix("};") {
                settings += lines[index]
                index += 1
            }
            index += 1 // closing "};" line
            var configurationName = ""
            while index < lines.count {
                if let range = lines[index].range(of: "name = ") {
                    configurationName = String(lines[index][range.upperBound...])
                        .trimmingCharacters(in: CharacterSet(charactersIn: " ;"))
                    break
                }
                index += 1
            }
            guard settings.contains("SWIFT_APPROACHABLE_CONCURRENCY = YES") else { continue }
            if settings.contains("SWIFT_UPCOMING_FEATURE_NONISOLATED_NONSENDING_BY_DEFAULT = NO") {
                guardedConfigurations.insert(configurationName)
            } else {
                unguardedConfigurations.append(configurationName)
            }
        }

        #expect(
            unguardedConfigurations.isEmpty,
            "Configurations enabling SWIFT_APPROACHABLE_CONCURRENCY without the NonisolatedNonsendingByDefault override: \(unguardedConfigurations)"
        )
        #expect(
            guardedConfigurations.contains("Debug") && guardedConfigurations.contains("Release"),
            "Expected SWIFT_APPROACHABLE_CONCURRENCY to be covered in Debug and Release, found: \(guardedConfigurations.sorted())"
        )
    }
}
