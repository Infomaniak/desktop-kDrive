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

enum CallbackError: Error, Equatable {
    case serverError(code: KDC.ExitCode, cause: KDC.ExitCause)
}

extension CallbackError {
    /// The kind of sync error carried by a failed server reply, or `nil` when the failure cannot be classified as a
    /// known sync error (e.g. transport or unexpected failures).
    var synchroErrorKind: SynchroErrorKind? {
        guard case .serverError(let code, let cause) = self else {
            return nil
        }

        let kind = SynchroErrorKind(serverReplyCode: code, serverReplyCause: cause)
        return kind == .unknown ? nil : kind
    }
}

public extension Error {
    /// Whether this error is a failed server job reply that maps to a known sync error, in which case the server
    /// already re-added the error to the errors list and no generic error popup is needed.
    var isWellDefinedSyncError: Bool {
        (self as? CallbackError)?.synchroErrorKind != nil
    }
}

public struct CallbackMessage<Body: Codable>: Codable, CustomStringConvertible {
    public let code: KDC.ExitCode
    public let cause: KDC.ExitCause
    public let id: Int32
    public let body: Body

    public init(code: KDC.ExitCode, cause: KDC.ExitCause, id: Int32, body: Body) {
        self.code = code
        self.cause = cause
        self.id = id
        self.body = body
    }

    enum CodingKeys: String, CodingKey {
        case cause
        case code
        case id
        case body = "params"
    }

    public var description: String {
        "CallbackMessage(cause: \(cause.rawValue), code: \(code.rawValue), id: \(id), body: \(body))"
    }
}

extension CallbackMessage: Sendable where Body: Sendable {}

public extension CallbackMessage {
    func validate() throws {
        if code != .Ok || cause != .Unknown {
            throw CallbackError.serverError(code: code, cause: cause)
        }
    }
}
