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

import Collections
import CppInterop
import Foundation
import OrderedCollections

public typealias IndexedSynchros = OrderedDictionary<Int32, Synchro>

public struct Synchro: Identifiable, Hashable, Sendable {
    public var id: Int32 {
        dbId
    }

    public let dbId: Int32
    public let driveDbId: Int32
    public let localPath: String

    public let targetPath: String
    public let targetNodeId: String
    public let supportVfs: Bool
    public let virtualFileMode: KDC.VirtualFileMode
    public var progress: SynchroProgressInfo?
    public var synchNodes: OrderedDictionary<Int32, SynchroNode> = [:]
    public var errors: IndexedErrors = [:]
    public var latestError: BlockingSynchroError?

    private static let maxSynchNodesCount = 100

    public mutating func addOrUpdateSynchNode(_ node: SynchroNode) {
        guard node.status != .Ignored else {
            return
        }

        // Signal jobs are dispatched concurrently, so a progress snapshot can be delivered after the
        // completion signal of the same operation. Ignore updates that would regress the stored state.
        if let storedNode = synchNodes[node.id], node.isOutdated(than: storedNode) {
            return
        }

        let nodeToStore = synchNodes[node.id]?.updating(with: node) ?? node
        synchNodes[node.id] = nodeToStore
        synchNodes.sort { $0.value.date > $1.value.date }

        let itemsToRemove = max(synchNodes.count - Self.maxSynchNodesCount, 0)
        guard itemsToRemove > 0 else {
            return
        }

        synchNodes.removeLast(itemsToRemove)
    }

    public mutating func removeSyncingActivities() {
        let syncingNodeIds = synchNodes.compactMap { nodeId, node in
            node.status == .Syncing ? nodeId : nil
        }

        for nodeId in syncingNodeIds {
            synchNodes.removeValue(forKey: nodeId)
        }
    }

    public func getSynchNode(by operationId: Int32) -> SynchroNode? {
        return synchNodes[operationId]
    }
}

public struct SynchroProgressInfo: Hashable, Sendable {
    public let syncStatus: KDC.SyncStatus
    public let syncStep: KDC.SyncStep
    public let syncProgress: SyncProgress
    public let nbItems: UInt64

    public init(syncStatus: KDC.SyncStatus, syncStep: KDC.SyncStep, syncProgress: SyncProgress, nbItems: UInt64) {
        self.syncStatus = syncStatus
        self.syncStep = syncStep
        self.syncProgress = syncProgress
        self.nbItems = nbItems
    }

    public func withSyncStatus(_ newStatus: KDC.SyncStatus) -> SynchroProgressInfo {
        SynchroProgressInfo(syncStatus: newStatus, syncStep: syncStep, syncProgress: syncProgress, nbItems: nbItems)
    }

    public static func placeholder(status: KDC.SyncStatus) -> SynchroProgressInfo {
        SynchroProgressInfo(
            syncStatus: status,
            syncStep: .None,
            syncProgress: SyncProgress(currentFile: 0, totalFiles: 0, completedSize: 0, totalSize: 0,
                                       estimatedRemainingTime: 0),
            nbItems: 0
        )
    }

    public var displayStep: SyncProgressDisplayStep {
        switch syncStep {
        case .Idle, .UpdateDetection1:
            return .exploring
        case .UpdateDetection2, .Reconciliation1, .Reconciliation2, .Reconciliation3, .Reconciliation4, .Propagation1:
            return .analysing
        case .Propagation2:
            return .propagating
        case .None, .Done, .EnumEnd:
            return .unknown
        @unknown default:
            return .unknown
        }
    }
}

public enum SyncProgressDisplayStep: Sendable, Equatable {
    case exploring
    case analysing
    case propagating
    case unknown
}

public struct SyncProgress: Hashable, Sendable {
    public let currentFile: Int64
    public let totalFiles: Int64
    public let completedSize: Int64
    public let totalSize: Int64
    public let estimatedRemainingTime: Int64

    public init(currentFile: Int64, totalFiles: Int64, completedSize: Int64, totalSize: Int64, estimatedRemainingTime: Int64) {
        self.currentFile = currentFile
        self.totalFiles = totalFiles
        self.completedSize = completedSize
        self.totalSize = totalSize
        self.estimatedRemainingTime = estimatedRemainingTime
    }

    init(syncProgress: SyncProgressSignal) {
        self.init(
            currentFile: syncProgress.currentFile,
            totalFiles: syncProgress.totalFiles,
            completedSize: syncProgress.completedSize,
            totalSize: syncProgress.totalSize,
            estimatedRemainingTime: syncProgress.estimatedRemainingTime
        )
    }
}

public struct SynchroNode: Identifiable, Codable, Hashable, Sendable {
    public var id: Int32 {
        operationId
    }

    public let operationId: Int32
    public let type: KDC.NodeType
    /// Sync folder relative filesystem path
    public let path: String
    public let newPath: String
    public let localNodeId: String
    public let remoteNodeId: String
    public let direction: KDC.SyncDirection
    public let instruction: KDC.SyncFileInstruction
    public let status: KDC.SyncFileStatus
    public let conflict: KDC.ConflictType
    public let inconsistency: KDC.InconsistencyType
    public let cancelType: KDC.CancelType
    public let date: Date
    public let size: Int64
    public let progress: Int32
    public let error: String
}

extension SynchroNode {
    /// Returns `true` when `self` carries an older snapshot than `reference` for the same operation:
    /// a syncing snapshot delivered after the completion snapshot, or a lower progress value.
    func isOutdated(than reference: SynchroNode) -> Bool {
        if reference.status != .Syncing && reference.status != .Unknown {
            return status == .Syncing || status == .Unknown
        }

        return progress < reference.progress
    }

    /// Returns a new SynchroNode updated with values from the provided node, preserving this node's original date.
    func updating(with node: SynchroNode) -> SynchroNode {
        SynchroNode(
            operationId: node.operationId,
            type: node.type,
            path: node.path,
            newPath: node.newPath,
            localNodeId: node.localNodeId,
            remoteNodeId: node.remoteNodeId,
            direction: node.direction,
            instruction: node.instruction,
            status: node.status,
            conflict: node.conflict,
            inconsistency: node.inconsistency,
            cancelType: node.cancelType,
            date: date,
            size: node.size,
            progress: node.progress,
            error: node.error
        )
    }
}

public enum BlockingSynchroError: Error, Hashable, Sendable, CaseIterable {
    case asleep
    case wakingUp
    case notRenew
    case maintenance
    case accessDenied
    case loggingError

    init?(errorInfo: ErrorInfo) {
        if errorInfo.exitCode == .InvalidToken {
            self = .loggingError
            return
        }

        switch errorInfo.exitCause {
        case .DriveAsleep:
            self = .asleep
        case .DriveWakingUp:
            self = .wakingUp
        case .DriveNotRenew:
            self = .notRenew
        case .DriveMaintenance:
            self = .maintenance
        case .DriveAccessError:
            self = .accessDenied
        case .LoginError:
            self = .loggingError
        default:
            return nil
        }
    }

    /// The first blocking error sticks until resolution, except for a logging error: once the token is invalid, any other
    /// blocking error is meaningless (e.g. a 401 reported as `DriveAccessError`) and the user must log in again.
    var preemptsOtherErrors: Bool {
        self == .loggingError
    }
}

extension Synchro {
    mutating func updateLatestError(adding error: ErrorInfo) {
        guard let blockingError = BlockingSynchroError(errorInfo: error) else {
            return
        }

        if latestError == nil || blockingError.preemptsOtherErrors {
            latestError = blockingError
        }
    }

    mutating func refreshLatestErrorFromRemainingErrors() {
        let blockingErrors = errors.values.compactMap { BlockingSynchroError(errorInfo: $0) }
        latestError = blockingErrors.first { $0.preemptsOtherErrors } ?? blockingErrors.first
    }
}
