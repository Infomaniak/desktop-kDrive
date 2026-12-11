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

import Cocoa
import Combine
import InfomaniakDI
import kDriveCore
import kDriveResources
import Sentry
import SwiftUI

/// Presents the pop-up windows informing the user of the progress of a file opening requested through a
/// "kdrive://open/..." deeplink, and of its failure, and forwards the cancellation requests to the server.
@MainActor
final class FileOpeningModalPresenter {
    @LazyInjectService private var fileOpeningStatusCacheObservable: FileOpeningStatusCacheObservable
    @LazyInjectService private var fileOpeningDownloadStateCacheObservable: FileOpeningDownloadStateCacheObservable

    private struct WindowEntry {
        let window: NSWindow
        let hostingController: NSHostingController<FileOpeningStatusView>
    }

    private struct FailureWindowEntry {
        let window: NSWindow
        let hostingController: NSHostingController<FileOpeningFailureView>
        let jobId: Int64
        let phase: FileOpeningStatusPhase
        let itemName: String
        let itemPath: String
        /// True when the identity of the item is known: the window can then offer its download into the download
        /// folder of the user.
        let canDownload: Bool
        let driveDbId: Int64
        let remoteNodeId: String
        /// Id of the download of the item into the download folder of the user, once it has been started.
        var downloadId: Int64?
    }

    private var bindStore = Set<AnyCancellable>()
    private var windowEntriesByJobId = [Int64: WindowEntry]()
    private var failureWindowEntriesByJobId = [Int64: FailureWindowEntry]()
    private var failureWindowJobIdsByDownloadId = [Int64: Int64]()
    private var lastStatusByJobId = [Int64: FileOpeningStatus]()
    private var dismissedJobIds = Set<Int64>()

    /// The maximum number of download states buffered per download id while its registration is awaited.
    private static let maxBufferedDownloadStates = 32

    /// Download states received for a download id that is not registered yet. The reply of a download request
    /// reaches the client asynchronously and can lose the race against the first state of a fast download: the
    /// states are buffered here and replayed when the download id is registered (see the download task and
    /// replayBufferedDownloadStates). The buffer is capped so that the states of a download whose reply never
    /// arrives cannot grow without bound.
    private var pendingDownloadStatesByDownloadId = [Int64: [FileOpeningDownloadStateUpdate]]()
    /// The requests whose failure window has been dismissed by the user: their failure window must never be
    /// presented again.
    private var failureWindowDismissedJobIds = Set<Int64>()

    init() {
        fileOpeningStatusCacheObservable.fileOpeningStatusPublisher
            .receive(on: DispatchQueue.main)
            .sink { [weak self] status in
                self?.handleStatus(status)
            }
            .store(in: &bindStore)
        fileOpeningDownloadStateCacheObservable.fileOpeningDownloadStatePublisher
            .receive(on: DispatchQueue.main)
            .sink { [weak self] update in
                self?.handleDownloadState(update)
            }
            .store(in: &bindStore)
    }

    // MARK: - Status handling

    private func handleStatus(_ status: FileOpeningStatus) {
        // The server delivers the signals through a concurrent pool: a status can be reordered after the terminal
        // phases of the same request. Ignore such late statuses: the request is already dismissed, and resurrecting
        // it would present a pop-up window that would never close. The failure phases are delivered after the
        // Finished one and must not be dropped: they open the failure window.
        if status.phase != .finished && status.phase != .failed && status.phase != .notFound &&
            dismissedJobIds.contains(status.jobId) {
            return
        }

        switch status.phase {
        case .finished:
            // The file opening request has been processed: close the progress pop-up window, if one is open. The
            // last reported state is kept: the failure phases are delivered after the Finished one and need the
            // identity of the item to feed the failure window.
            dismissedJobIds.insert(status.jobId)
            closeWindow(for: status.jobId)
        case .failed, .notFound:
            // The file opening request failed: close the progress pop-up window, if one is open, and present the
            // failure window. The identity of the item is the last one reported before the failure.
            dismissedJobIds.insert(status.jobId)
            let lastKnownStatus = lastStatusByJobId[status.jobId]
            lastStatusByJobId.removeValue(forKey: status.jobId)
            closeWindow(for: status.jobId)
            presentFailureWindow(status: status, lastKnownStatus: lastKnownStatus)
        default:
            lastStatusByJobId[status.jobId] = status
            presentProgressWindow(for: status)
        }
    }

    // MARK: - Progress window

    private func presentProgressWindow(for status: FileOpeningStatus) {
        let entry = windowEntry(for: status.jobId)
        entry.hostingController.rootView = FileOpeningStatusView(itemName: status.itemName, itemPath: status.itemPath,
                                                                 phase: status.phase, receivedBytes: status.receivedBytes,
                                                                 totalBytes: status.totalBytes) { [weak self] in
            self?.cancel(jobId: status.jobId)
        }
        entry.window.setContentSize(NSSize(width: 392, height: contentHeight(for: status)))
        entry.window.makeKeyAndOrderFront(nil)
    }

    private func windowEntry(for jobId: Int64) -> WindowEntry {
        if let entry = windowEntriesByJobId[jobId] {
            return entry
        }

        IKLogger.general.info("[KD] Presenting the file opening progress window jobId=\(jobId)")
        let hostingController = NSHostingController(
            rootView: FileOpeningStatusView(itemName: "", itemPath: "", phase: .waitingSync, receivedBytes: -1,
                                            totalBytes: -1) {}
        )
        let window = makeWindow(contentViewController: hostingController)
        configure(window, width: 392, height: 116)

        let entry = WindowEntry(window: window, hostingController: hostingController)
        windowEntriesByJobId[jobId] = entry

        return entry
    }

    // MARK: - Failure window

    /// Presents the failure window of a failed request. The identity of the item (its name and its parent folder
    /// path) is the last one reported before the failure, and its server identity (its drive database id and its
    /// remote node id) comes from the failure status itself.
    private func presentFailureWindow(status: FileOpeningStatus, lastKnownStatus: FileOpeningStatus?) {
        let jobId = status.jobId
        // The failure pop-up windows are visually identical for the same failure: a window dismissed by the user is
        // never presented again, and a new window is presented with a cascade offset relative to the failure windows
        // already open, so that the user can tell them apart.
        guard failureWindowEntriesByJobId[jobId] == nil, !failureWindowDismissedJobIds.contains(jobId) else { return }

        let itemName = lastKnownStatus?.itemName ?? ""
        let itemPath = lastKnownStatus?.itemPath ?? ""
        let canDownload = status.driveDbId != 0 && !status.remoteNodeId.isEmpty

        IKLogger.general
            .info("[KD] Presenting the file opening failure window jobId=\(jobId) canDownload=\(canDownload)")
        let hostingController = NSHostingController(
            rootView: FileOpeningFailureView(itemName: itemName, itemPath: itemPath, isNotFound: status.phase == .notFound,
                                             canDownload: canDownload, onDownload: { [weak self] in
                                                 self?.startDownload(for: jobId)
                                             }, onClose: { [weak self] in
                                                 self?.closeFailureWindow(for: jobId)
                                             })
        )
        let window = makeWindow(contentViewController: hostingController, standardTitleBar: status.phase == .notFound)
        configure(window, width: 392, height: failureWindowHeight(phase: status.phase, itemName: itemName))
        cascadeFailureWindow(window)

        let entry = FailureWindowEntry(window: window, hostingController: hostingController, jobId: jobId,
                                       phase: status.phase, itemName: itemName, itemPath: itemPath,
                                       canDownload: canDownload, driveDbId: status.driveDbId,
                                       remoteNodeId: status.remoteNodeId, downloadId: nil)
        failureWindowEntriesByJobId[jobId] = entry
        window.makeKeyAndOrderFront(nil)
    }

    /// Returns the failure window content height for the given failure: the not-found variant drops the explanation
    /// and the download button, carries the "kDrive" title in its standard title bar instead of a drawn title row,
    /// and the card appears only when the identity of the item is known. The download states replace the download
    /// button with the progress of the download, or with an error message followed by the fallback button.
    private func failureWindowHeight(phase: FileOpeningStatusPhase, itemName: String,
                                     downloadPhase: FileOpeningFailureView.DownloadPhase = .idle) -> CGFloat {
        if phase == .notFound {
            return itemName.isEmpty ? 150 : 210
        }
        switch downloadPhase {
        case .idle, .downloading:
            return 348
        case .failed:
            return 384
        }
    }

    /// Starts the download of the item of the failure window into the download folder of the user. The identity of
    /// the item is required: when it is unknown, the kDrive web application page of the item is opened instead.
    /// Starts the download of the item of the failure window into the download folder of the user. The window is
    /// presented with the download button only when the identity of the item is known.
    private func startDownload(for jobId: Int64) {
        guard let entry = failureWindowEntriesByJobId[jobId], entry.canDownload,
              entry.hostingController.rootView.downloadPhase != .downloading else { return }

        setFailureWindowDownloadPhase(jobId: jobId, downloadId: nil, phase: .downloading, receivedBytes: 0, totalBytes: -1)
        IKLogger.general.info("[KD] Downloading the item of the file opening jobId=\(jobId) into the download folder")
        Task {
            do {
                let response = try await FileOpeningJobs().downloadFileOpeningItem(driveDbId: entry.driveDbId,
                                                                                   remoteNodeId: entry.remoteNodeId,
                                                                                   destinationFolderPath: "")
                IKLogger.general
                    .info(
                        "[KD] Downloading the item of the file opening jobId=\(jobId) downloadId=\(response.downloadId) into \(response.finalPath)"
                    )
                setFailureWindowDownloadPhase(jobId: jobId, downloadId: response.downloadId,
                                              phase: .downloading, receivedBytes: 0, totalBytes: -1)
                replayBufferedDownloadStates(for: response.downloadId)
            } catch {
                IKLogger.general
                    .error("[KD] Failed to start the download of the item of the file opening jobId=\(jobId): \(error)")
                SentrySDK.capture(error: error)
                setFailureWindowDownloadPhase(jobId: jobId, downloadId: nil, phase: .failed, receivedBytes: -1,
                                              totalBytes: -1)
            }
        }
    }

    /// Handles a download state signal: updates the progress shown by the failure window, closes the window once the
    /// item has been downloaded, or falls back to the kDrive web application when the download failed.
    private func handleDownloadState(_ update: FileOpeningDownloadStateUpdate) {
        guard let jobId = failureWindowJobIdsByDownloadId[update.downloadId] else {
            // The reply of a download request reaches the client asynchronously: the first states of a fast
            // download can arrive before the awaited reply registers the download id. Buffer the states instead of
            // dropping them, and replay them when the id is registered.
            var pendingStates = pendingDownloadStatesByDownloadId[update.downloadId, default: []]
            if pendingStates.count >= Self.maxBufferedDownloadStates {
                pendingStates.removeFirst()
            }
            pendingStates.append(update)
            pendingDownloadStatesByDownloadId[update.downloadId] = pendingStates
            IKLogger.general
                .info(
                    "[KD] Buffered a download state received before the registration of its download. DownloadId: \(update.downloadId)"
                )
            return
        }

        switch update.state {
        case .downloading:
            setFailureWindowDownloadPhase(jobId: jobId, downloadId: update.downloadId, phase: .downloading,
                                          receivedBytes: update.receivedBytes, totalBytes: update.totalBytes)
        case .done:
            IKLogger.general.info("[KD] Item of the file opening jobId=\(jobId) downloaded into \(update.finalPath)")
            closeFailureWindow(for: jobId)
        case .failed:
            failureWindowJobIdsByDownloadId.removeValue(forKey: update.downloadId)
            IKLogger.general.error("[KD] Failed to download the item of the file opening jobId=\(jobId)")
            setFailureWindowDownloadPhase(jobId: jobId, downloadId: nil, phase: .failed, receivedBytes: -1,
                                          totalBytes: -1)
        }
    }

    /// Replays the download states that were buffered for a download id before its registration (see
    /// handleDownloadState), in arrival order, so that the fast completion or failure of a download is not lost
    /// when its state arrives before the awaited reply of the download request.
    private func replayBufferedDownloadStates(for downloadId: Int64) {
        guard let pendingStates = pendingDownloadStatesByDownloadId.removeValue(forKey: downloadId) else { return }

        for update in pendingStates {
            handleDownloadState(update)
        }
    }

    /// Rebuilds the content of the failure window for the given download state, and resizes the window accordingly.
    private func setFailureWindowDownloadPhase(jobId: Int64, downloadId: Int64?, phase: FileOpeningFailureView.DownloadPhase,
                                               receivedBytes: Int64, totalBytes: Int64) {
        guard var entry = failureWindowEntriesByJobId[jobId] else { return }

        if let downloadId {
            failureWindowJobIdsByDownloadId[downloadId] = jobId
        }
        entry.downloadId = downloadId
        entry.hostingController.rootView = FileOpeningFailureView(
            itemName: entry.itemName, itemPath: entry.itemPath, isNotFound: entry.phase == .notFound,
            canDownload: entry.canDownload, downloadPhase: phase, receivedBytes: receivedBytes, totalBytes: totalBytes,
            onDownload: { [weak self] in
                self?.startDownload(for: jobId)
            }, onClose: { [weak self] in
                self?.closeFailureWindow(for: jobId)
            }
        )
        entry.window.setContentSize(NSSize(width: 392, height: failureWindowHeight(phase: entry.phase,
                                                                                   itemName: entry.itemName,
                                                                                   downloadPhase: phase)))
        failureWindowEntriesByJobId[jobId] = entry
    }

    private func closeFailureWindow(for jobId: Int64) {
        guard let entry = failureWindowEntriesByJobId.removeValue(forKey: jobId) else {
            IKLogger.general.error("[KD] No failure window to close for jobId=\(jobId)")
            return
        }
        IKLogger.general.info("[KD] Closing the file opening failure window jobId=\(jobId)")
        failureWindowDismissedJobIds.insert(jobId)
        if let downloadId = entry.downloadId {
            failureWindowJobIdsByDownloadId.removeValue(forKey: downloadId)
        }
        entry.window.orderOut(nil)
    }

    /// Offsets the failure window from the screen center by one cascade step per failure window already open, so
    /// that simultaneous failure windows remain distinguishable: stacked at the exact same position, the identical
    /// window underneath would take the place of the one the user closes, making the Close button appear
    /// ineffective. The offset wraps around to keep the windows on screen.
    private func cascadeFailureWindow(_ window: NSWindow) {
        let cascadeStep: CGFloat = 24
        let offset = CGFloat(failureWindowEntriesByJobId.count % 6) * cascadeStep
        guard offset > 0 else { return }
        window.setFrameTopLeftPoint(NSPoint(x: window.frame.maxX + offset, y: window.frame.maxY - offset))
    }

    // MARK: - Window management

    /// Creates a pop-up window. By default it carries the title bar of the file opening flow: the native title is
    /// hidden and the title bar made transparent, so that the view draws the "kDrive" title centered in the title
    /// bar strip. With a standard title bar, the native "kDrive" title is shown in the title bar instead.
    private func makeWindow(contentViewController: NSViewController, standardTitleBar: Bool = false) -> NSWindow {
        let window = NSWindow(contentViewController: contentViewController)
        window.styleMask = standardTitleBar ? [.titled, .closable] : [.titled, .closable, .miniaturizable, .fullSizeContentView]
        window.title = KDriveLocalizable.fileOpeningWindowTitle
        window.titleVisibility = standardTitleBar ? .visible : .hidden
        window.titlebarAppearsTransparent = !standardTitleBar
        window.isMovableByWindowBackground = !standardTitleBar
        window.isReleasedWhenClosed = false
        return window
    }

    private func configure(_ window: NSWindow, width: CGFloat, height: CGFloat) {
        window.setContentSize(NSSize(width: width, height: height))
        window.center()
    }

    /// Returns the progress window content height for the given status: it includes the 28 pt title row drawn by the
    /// view. The waiting-sync window grows when the item card appears (once the identity of the item has been fetched
    /// from the server).
    private func contentHeight(for status: FileOpeningStatus) -> CGFloat {
        if status.phase == .hydrating {
            return 244
        }
        return status.itemName.isEmpty ? 116 : 220
    }

    private func closeWindow(for jobId: Int64) {
        guard let entry = windowEntriesByJobId.removeValue(forKey: jobId) else { return }
        entry.window.orderOut(nil)
    }

    // MARK: - Cancellation

    private func cancel(jobId: Int64) {
        IKLogger.general.info("[KD] Canceling the file opening jobId=\(jobId)")
        Task {
            do {
                try await FileOpeningJobs().cancelFileOpening(jobId: jobId)
                IKLogger.general.info("[KD] File opening cancellation accepted jobId=\(jobId)")
            } catch {
                SentrySDK.capture(error: error)
                IKLogger.general.error("[KD] Failed to cancel the file opening jobId=\(jobId): \(error)")
            }
        }
    }
}
