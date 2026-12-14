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
import Foundation

/// State of the download of an item triggered from the failure window of a file opening request. When the opening
/// of an item fails, the failure window offers a last-resort fallback: downloading the item into the download
/// folder of the user, outside of the synchronization folders. The fields of this update drive the progress gauge
/// of that recovery download in the failure window.
public struct FileOpeningDownloadStateUpdate: Hashable, Sendable {
    public let downloadId: Int64
    public let state: FileOpeningDownloadState
    public let percent: Int
    public let receivedBytes: Int64
    public let totalBytes: Int64
    public let finalPath: String

    public init(downloadId: Int64, state: FileOpeningDownloadState, percent: Int, receivedBytes: Int64,
                totalBytes: Int64, finalPath: String) {
        self.downloadId = downloadId
        self.state = state
        self.percent = percent
        self.receivedBytes = receivedBytes
        self.totalBytes = totalBytes
        self.finalPath = finalPath
    }
}

public typealias FileOpeningDownloadStatePublisher = AnyPublisher<FileOpeningDownloadStateUpdate, Never>

public protocol FileOpeningDownloadStateCacheObservable: Sendable {
    /// The stream of the states of the recovery downloads triggered from the failure windows: the user interface
    /// subscribes to it to animate the progress gauge of the failure window.
    var fileOpeningDownloadStatePublisher: FileOpeningDownloadStatePublisher { get }
}

public protocol FileOpeningDownloadStateCaching: Sendable {
    /// Forwards a state of a recovery download received from the server: the signal handler of the file opening
    /// flow decodes each download state signal and hands it over to this method.
    func update(_ update: FileOpeningDownloadStateUpdate) async
}

/// Publishes the states of the recovery downloads triggered from the failure windows of the file opening flow.
/// When the opening of an item fails, the failure window offers a last-resort fallback: downloading the item into
/// the download folder of the user, outside of the synchronization folders. The states of that download flow from
/// the server through this cache to the progress gauge of the failure window. The actor stores nothing: it is a
/// pass-through dispatch point between the signal handler and the user interface.
///
/// This fallback download is distinct from the hydration of the main opening flow: the hydration downloads the
/// item in place, at its synchronized path, and reports its progress through the status signals of the flow (the
/// percentage of the Hydrating phase, displayed by the status window), while the fallback downloads the item into
/// the download folder of the user and reports its progress through the dedicated download state signals carried
/// by this cache and displayed by the failure window.
public actor FileOpeningDownloadStateCache: FileOpeningDownloadStateCaching, FileOpeningDownloadStateCacheObservable {
    private nonisolated let fileOpeningDownloadStateSubject = PassthroughSubject<FileOpeningDownloadStateUpdate, Never>()

    public nonisolated var fileOpeningDownloadStatePublisher: FileOpeningDownloadStatePublisher {
        fileOpeningDownloadStateSubject
            .subscribe(on: DispatchQueue.global(qos: .userInitiated))
            .eraseToAnyPublisher()
    }

    public init() {}

    public func update(_ update: FileOpeningDownloadStateUpdate) {
        fileOpeningDownloadStateSubject.send(update)
    }
}
