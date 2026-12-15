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
@testable import kDriveCore
import Testing

@Suite("SyncNotifyManyDeletes Signal Parsing Test")
struct SyncNotifyManyDeletesParsingTest {
    private let decoder = JSONDecoder()

    // MARK: - Test Data

    var validSignalData: Data {
        let bundle = Bundle(for: TestBundleMarker.self)

        guard let url = bundle.url(forResource: "SYNC_NOTIFY_MANY_DELETES", withExtension: "json") else {
            fatalError("Unable to find specified JSON file")
        }

        return try! Data(contentsOf: url)
    }

    // MARK: - Parsing Test

    @Test("Successfully parses a valid SYNC_NOTIFY_MANY_DELETES.json")
    func parseValidSignal() throws {
        // GIVEN
        let signalData = validSignalData

        // WHEN
        let signal = try decoder.decode(SignalMessage<SyncNotifyManyDeletesSignal>.self, from: signalData)

        // THEN
        #expect(signal.id == 16969)
        #expect(signal.num == SignalNum.SYNC_NOTIFY_MANY_DELETES)
        #expect(signal.body.syncDbId == 1)
        #expect(signal.body.notificationType == .hardLimit)
        #expect(signal.body.nbFiles == 12345)
        let expectedFilesPaths = ["/Users/test/kDrive/Documents/report.pdf", "/Users/test/kDrive/Photos/été.jpg"]
        #expect(signal.body.filesPaths == expectedFilesPaths)
    }

    @Test("Preserves IPC notification types when decoding and encoding", arguments: [
        (0, ManyDeletesNotificationType.unknown),
        (1, ManyDeletesNotificationType.softLimit),
        (2, ManyDeletesNotificationType.hardLimit),
        (3, ManyDeletesNotificationType.enumEnd)
    ])
    func notificationTypeRoundTrip(rawValue: Int, expectedType: ManyDeletesNotificationType) throws {
        let data = Data("""
        {"syncDbId":1,"notificationType":\(rawValue),"nbFiles":12345,"filesPaths":[]}
        """.utf8)

        let signal = try decoder.decode(SyncNotifyManyDeletesSignal.self, from: data)
        #expect(signal.notificationType == expectedType)

        let notification = ManyDeletesNotification(syncDbId: signal.syncDbId,
                                                   notificationType: signal.notificationType,
                                                   nbFiles: signal.nbFiles,
                                                   filesPaths: signal.filesPaths)
        #expect(notification.notificationType == expectedType)

        let encodedData = try JSONEncoder().encode(signal)
        let encodedSignal = try #require(JSONSerialization.jsonObject(with: encodedData) as? [String: Any])
        #expect(encodedSignal["notificationType"] as? Int == rawValue)
    }

    @Test("Rejects invalid IPC notification types", arguments: [-1, 4])
    func invalidNotificationType(rawValue: Int) {
        let data = Data("""
        {"syncDbId":1,"notificationType":\(rawValue),"nbFiles":12345,"filesPaths":[]}
        """.utf8)

        #expect(throws: DecodingError.self) {
            try decoder.decode(SyncNotifyManyDeletesSignal.self, from: data)
        }
    }
}
