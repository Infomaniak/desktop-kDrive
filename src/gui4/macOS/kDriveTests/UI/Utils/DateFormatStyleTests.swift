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
@testable import kDriveCoreUI
import kDriveResources
import Testing

@Suite("DateFormatStyle Tests")
struct DateFormatStyleTests {
    @Test("Format date within last 60 seconds returns just now")
    func formatWithinLast60Seconds() {
        let date = Date.now.addingTimeInterval(-30)
        let formatter = Date.FriendlyRelativeFormatStyle()

        let result = formatter.format(date)

        #expect(result == KDriveLocalizable.labelJustNow)
    }

    @Test("Format date exactly now returns just now")
    func formatExactlyNow() {
        let date = Date.now
        let formatter = Date.FriendlyRelativeFormatStyle()

        let result = formatter.format(date)

        #expect(result == KDriveLocalizable.labelJustNow)
    }

    @Test("Format date just under 60 seconds ago returns just now")
    func formatJustUnder60SecondsAgo() {
        let date = Date.now.addingTimeInterval(-59)
        let formatter = Date.FriendlyRelativeFormatStyle()

        let result = formatter.format(date)

        #expect(result == KDriveLocalizable.labelJustNow)
    }

    @Test("Format date more than 60 seconds ago returns relative format")
    func formatMoreThan60SecondsAgo() {
        let date = Date.now.addingTimeInterval(-61)
        let formatter = Date.FriendlyRelativeFormatStyle()

        let result = formatter.format(date)

        #expect(result != KDriveLocalizable.labelJustNow)
    }

    @Test("Format date within the next 60 seconds returns just now")
    func formatWithinNext60Seconds() {
        let date = Date.now.addingTimeInterval(30)
        let formatter = Date.FriendlyRelativeFormatStyle()

        let result = formatter.format(date)

        #expect(result == KDriveLocalizable.labelJustNow)
    }

    @Test("Format future date returns relative format")
    func formatFutureDate() {
        let date = Date.now.addingTimeInterval(120)
        let formatter = Date.FriendlyRelativeFormatStyle()

        let result = formatter.format(date)

        #expect(result != KDriveLocalizable.labelJustNow)
    }
}
