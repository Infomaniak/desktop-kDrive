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
import kDriveCore
import Testing

struct SynchroBannerViewTests {
    @Test(arguments: [
        (kinds: [SynchroErrorKind](), expected: false),
        (kinds: [.quotaExceeded], expected: true),
        (kinds: [.quotaExceeded, .quotaExceeded], expected: true),
        (kinds: [.quotaExceeded, .conflict], expected: false)
    ])
    func onlyHasQuotaExceededErrors(kinds: [SynchroErrorKind], expected: Bool) {
        let errors = kinds.enumerated().map { makeError(dbId: $0.offset, kind: $0.element) }

        #expect(errors.onlyHasQuotaExceededErrors == expected)
    }

    private func makeError(dbId: Int, kind: SynchroErrorKind) -> SynchroError {
        SynchroError(
            kind: kind,
            metadata: SynchroErrorMetadata(
                dbId: dbId,
                synchroDbId: 1,
                date: Date(timeIntervalSince1970: 1_788_318_759),
                path: "/file",
                destinationPath: "",
                nodeType: .file,
                nodeId: ErrorNodeID(local: "1", remote: "2"),
                isAutoResolved: false,
                level: KDC.ErrorLevel.SyncPal,
                exitCode: KDC.ExitCode.Unknown,
                exitCause: KDC.ExitCause.DriveAsleep
            )
        )
    }
}
