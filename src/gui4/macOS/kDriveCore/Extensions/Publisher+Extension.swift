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

import Combine

public extension Publisher where Self.Failure == Never {
    func receiveOnMain(store: inout Set<AnyCancellable>, receiveValue: @escaping (Output) -> Void) {
        receive(on: RunLoop.main)
            .sink(receiveValue: receiveValue)
            .store(in: &store)
    }
}

public extension Publishers {
    /// Runs `operation` when subscribed to and publishes its result once.
    static func task<Output: Sendable>(
        _ operation: @escaping @Sendable () async -> Output
    ) -> AnyPublisher<Output, Never> {
        Deferred {
            Future { promise in
                // Future synchronizes its promise internally.
                nonisolated(unsafe) let promise = promise
                Task {
                    await promise(.success(operation()))
                }
            }
        }
        .eraseToAnyPublisher()
    }
}
