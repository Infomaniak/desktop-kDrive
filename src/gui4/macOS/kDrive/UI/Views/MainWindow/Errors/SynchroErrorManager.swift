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
import InfomaniakDI
import kDriveCore
import SwiftUI

@MainActor
final class SynchroErrorManager: ObservableObject {
    @Published var isShowingActivateOfflineSynchroSheet: SynchroError?
    @Published var isShowingLocalAccessSheet: SynchroError?
    @Published var isShowingResolutionTipsSheet: ExplanationsSheetType?
    @Published var isShowingVersionSelectorSheet: ConflictsToResolve?
    @Published var isShowingGenericError = false
    @Published var userMismatchEmail: String?

    private let reloginViewModel = ReloginViewModel()

    enum ExplanationsSheetType: Identifiable, Sendable {
        var id: String {
            switch self {
            case .invalidSyncDirAccess(let synchroError):
                return "invalidSyncDirAccess_\(synchroError.metadata.dbId)"
            case .systemSyncDirAccess(let synchroError):
                return "systemSyncDirAccess_\(synchroError.metadata.dbId)"
            case .systemSyncDirDiskMissing(let synchroError):
                return "systemSyncDirDiskMissing_\(synchroError.metadata.dbId)"
            case .dataSyncDirChanged:
                return "dataSyncDirChanged"
            }
        }

        case invalidSyncDirAccess(SynchroError)
        case systemSyncDirAccess(SynchroError)
        case systemSyncDirDiskMissing(SynchroError)
        case dataSyncDirChanged
    }

    // MARK: - Manage sync

    func refreshErrors(_ error: SynchroError) async {
        do {
            _ = try await ErrorJobs().refreshSyncErrors(syncDbId: Int32(error.metadata.synchroDbId))
        } catch {
            isShowingGenericError = true
        }
    }

    func tryToRestartSynchro(_ error: SynchroError) async {
        do {
            try await SyncJobs().startSync(syncDbId: Int32(error.metadata.synchroDbId))
        } catch {
            guard error.isWellDefinedSyncError else {
                isShowingGenericError = true
                return
            }
        }
    }

    // MARK: - Open URLs

    func openWebPageDrive(_ error: SynchroError) async {
        guard let drive = await getDrive(error) else {
            return
        }

        NSWorkspace.shared.open(URLConstants.kDrive(for: Int(drive.driveId)))
    }

    func showParentInFinder(_ error: SynchroError) async {
        await showInFinder(error, showParent: true)
    }

    func showInFinder(_ error: SynchroError, showParent: Bool = false) async {
        @InjectService var cache: CoherentCache
        guard let synchroPath = await Self.synchroLocalPath(
            synchroDbId: error.metadata.synchroDbId,
            cache: cache
        ) else {
            IKLogger.xpc.error("[KD] Cannot open error item: sync \(error.metadata.synchroDbId) was not found")
            return
        }

        let synchroURL = URL(fileURLWithPath: synchroPath, isDirectory: true)
        var url = NodePathResolver.localURL(for: error.metadata.path, synchroPath: synchroURL)
        if showParent {
            url = url.deletingLastPathComponent()
        }

        if let existingURL = Self.firstExistingURL(from: url, synchroURL: synchroURL) {
            NSWorkspace.shared.activateFileViewerSelecting([existingURL])
        } else {
            NSWorkspace.shared.selectFile(nil, inFileViewerRootedAtPath: synchroURL.path)
        }
    }

    func openRescueFolder(_ error: SynchroError) async {
        @InjectService var cache: CoherentCache
        guard !error.metadata.destinationPath.isEmpty else {
            IKLogger.xpc.error("[KD] Cannot open rescue folder: missing rescue destination path")
            return
        }

        guard let synchro = await cache.getSynchro(synchroDbId: Int32(error.metadata.synchroDbId)) else {
            IKLogger.xpc.error("[KD] Cannot open rescue folder: sync \(error.metadata.synchroDbId) was not found")
            return
        }

        let folderURL = Self.rescueFolderURL(
            destinationPath: error.metadata.destinationPath,
            synchroPath: synchro.localPath
        )
        if !NSWorkspace.shared.open(folderURL) {
            IKLogger.xpc.error("[KD] Failed to open rescue folder: \(folderURL.path)")
        }
    }

    func openSynchroParentFolder(_ error: SynchroError) async {
        @InjectService var cache: CoherentCache
        guard let localPath = await Self.synchroLocalPath(
            synchroDbId: error.metadata.synchroDbId,
            cache: cache
        ) else {
            IKLogger.xpc.error("[KD] Cannot open sync parent folder: sync \(error.metadata.synchroDbId) was not found")
            return
        }

        let synchroURL = URL(fileURLWithPath: localPath, isDirectory: true)
        let parentURL = synchroURL.deletingLastPathComponent()
        if !NSWorkspace.shared.open(parentURL) {
            IKLogger.xpc.error("[KD] Failed to open sync parent folder: \(parentURL.path)")
        }
    }

    func openShopURL(_ error: SynchroError) async {
        guard let drive = await getDrive(error) else {
            return
        }

        @InjectService var nodeURLGenerator: NodeURLGenerator
        let shopURL = nodeURLGenerator.shopURL(forDriveId: Int(drive.driveId))
        NSWorkspace.shared.open(shopURL)
    }

    /// Opens the drive's upsell offer URL, falling back to the shop URL when the drive has no offer.
    func openUpsellURL(_ error: SynchroError) async {
        guard let drive = await getDrive(error) else {
            return
        }

        @InjectService var nodeURLGenerator: NodeURLGenerator
        let url = nodeURLGenerator.upsellURL(forDriveId: Int(drive.driveId), offer: UpsellOffer(drive: drive))
        NSWorkspace.shared.open(url)
    }

    func openSupportURL() {
        NSWorkspace.shared.open(URLConstants.help)
    }

    func openItemRemotely(_ error: SynchroError) async {
        guard let remoteNodeId = error.metadata.nodeId.remote, let drive = await getDrive(error) else {
            return
        }

        @InjectService var nodeURLGenerator: NodeURLGenerator
        let remoteURL = nodeURLGenerator.remoteURL(for: remoteNodeId, driveId: Int(drive.driveId))
        NSWorkspace.shared.open(remoteURL)
    }

    func openPreferencesSystemStorage() {
        NSWorkspace.shared.open(SystemPreferencesURL.storage)
    }

    func openPreferencesSystemLiteSync() {
        NSWorkspace.shared.open(SystemPreferencesURL.endpointSecurityExtension)
    }

    // MARK: - App navigation

    func relogin(_ error: SynchroError) async {
        switch await reloginViewModel.relogin(synchroDbId: Int32(error.metadata.synchroDbId), anchor: NSApp.keyWindow) {
        case .success, .cancelled:
            break
        case .userMismatch(let email):
            userMismatchEmail = email
        case .failure:
            isShowingGenericError = true
        }
    }

    func navigateToSynchroCreation() {
        (NSApp.delegate as? AppDelegate)?.openPreferencesWindow()

        @InjectService var router: PreferencesViewRouter
        router.setCurrentTab(.accounts)
    }

    func navigateToExclusionRules() {
        (NSApp.delegate as? AppDelegate)?.openPreferencesWindow()

        @InjectService var router: PreferencesViewRouter
        router.setCurrentTab(.advanced)
        router.append(.synchroRules)
    }

    // MARK: - Sheets

    func showActivateOfflineSynchroSheet(_ error: SynchroError) {
        isShowingActivateOfflineSynchroSheet = error
    }

    func showLocalAccessSheet(_ error: SynchroError) {
        isShowingLocalAccessSheet = error
    }

    func showResolutionTipsSheet(_ error: SynchroError) {
        switch error.kind {
        case .invalidSyncDirAccess:
            isShowingResolutionTipsSheet = .invalidSyncDirAccess(error)
        case .systemSyncDirAccess:
            isShowingResolutionTipsSheet = .systemSyncDirAccess(error)
        case .systemSyncDirDiskMissing:
            isShowingResolutionTipsSheet = .systemSyncDirDiskMissing(error)
        case .dataSyncDirChanged:
            isShowingResolutionTipsSheet = .dataSyncDirChanged
        default:
            break
        }
    }

    // MARK: - Misc

    func handleConflicts(_ errors: [SynchroError]) {
        guard let error = errors.first else {
            IKLogger.general.warning("[KD] Cannot manage conflicts without errors")
            return
        }

        if errors.count == 1 {
            isShowingVersionSelectorSheet = ConflictsToResolve(errors: [error])
        } else {
            let synchroDbId = error.metadata.synchroDbId
            guard errors.allSatisfy({ $0.metadata.synchroDbId == synchroDbId }) else {
                IKLogger.general.error("[KD] Cannot manage conflicts from multiple syncs")
                return
            }

            @InjectService var router: MainViewRouter
            router.setCurrentTabIfNecessary(.activities)
            router.append(.quickConflictsResolution(synchroDbId: synchroDbId))
        }
    }

    func openItem(_ error: SynchroError) async {
        if error.metadata.nodeId.remote != nil {
            await openItemRemotely(error)
        } else {
            await showInFinder(error)
        }
    }

    func closeApp() async {
        try? await UtilityJobs().quit()
        NSApp.terminate(nil)
    }

    // MARK: - Helpers

    private func getDrive(_ error: SynchroError) async -> Drive? {
        @InjectService var cache: CoherentCache
        guard let synchroContext = await cache.getSynchroContext(Int32(error.metadata.synchroDbId)) else {
            return nil
        }

        return synchroContext.drive
    }

    nonisolated static func rescueFolderURL(destinationPath: String, synchroPath: String) -> URL {
        let synchroURL = URL(fileURLWithPath: synchroPath, isDirectory: true)
        let rescuedItemURL = URL(fileURLWithPath: destinationPath, relativeTo: synchroURL).standardizedFileURL
        return rescuedItemURL.deletingLastPathComponent()
    }

    /// Returns `url` or its closest existing ancestor located strictly inside `synchroURL`.
    nonisolated static func firstExistingURL(from url: URL, synchroURL: URL) -> URL? {
        let synchroComponents = synchroURL.standardizedFileURL.pathComponents
        var candidateURL = url.standardizedFileURL

        while candidateURL.pathComponents.count > synchroComponents.count,
              candidateURL.pathComponents.starts(with: synchroComponents) {
            if FileManager.default.fileExists(atPath: candidateURL.path) {
                return candidateURL
            }
            candidateURL = candidateURL.deletingLastPathComponent()
        }

        return nil
    }

    nonisolated static func synchroLocalPath(synchroDbId: Int, cache: CoherentCache) async -> String? {
        return await cache.getSynchro(synchroDbId: Int32(synchroDbId))?.localPath
    }
}
