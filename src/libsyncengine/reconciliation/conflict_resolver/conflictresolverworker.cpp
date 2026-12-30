/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "conflictresolverworker.h"
#include "reconciliation/platform_inconsistency_checker/platforminconsistencycheckerutility.h"
#include "libcommonserver/utility/utility.h"
#include "utility/logiffail.h"

namespace KDC {

ConflictResolverWorker::ConflictResolverWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name,
                                               const std::string &shortName) :
    OperationProcessor(syncPal, name, shortName) {}

void ConflictResolverWorker::execute() {
    LOG_SYNCPAL_DEBUG(_logger, "Worker started: name=" << name());

    ExitInfo exitInfo = ExitCode::Ok;
    _syncPal->syncOps()->startUpdate();
    _discardedIds = BlacklistedSubtreeIds{};
    _rescuedRootNodeIds.clear();
    _snapshotsInvalidated = false;

    do {
        const Conflict conflict = _syncPal->conflictQueue()->top();
        _syncPal->conflictQueue()->pop();

        // Skip the conflicts referencing items that have been blacklisted while solving a previous conflict of this
        // pass: those items are being removed from the update trees and must not be processed. The ids are checked on
        // the replica of each node, as local and remote ids use independent namespaces.
        if (const auto localNode = conflict.localNode();
            localNode && localNode->id() && _discardedIds.localIds.contains(*localNode->id())) {
            LOG_SYNCPAL_DEBUG(_logger, "Ignoring conflict on a blacklisted item: " << conflict.type());
            continue;
        }
        if (const auto remoteNode = conflict.remoteNode();
            remoteNode && remoteNode->id() && _discardedIds.remoteIds.contains(*remoteNode->id())) {
            LOG_SYNCPAL_DEBUG(_logger, "Ignoring conflict on a blacklisted item: " << conflict.type());
            continue;
        }

        // Skip the conflicts on local files for which an operation has already been generated in this pass (e.g. a
        // rescue while solving a parent-deletion conflict on their directory): solving them again would schedule an
        // operation against the pre-rescue path, executed after the rescue move, and it would fail with NotFound.
        // The conflicts on directories and on untouched siblings are not affected.
        if (const auto localNode = conflict.localNode();
            localNode && localNode->type() == NodeType::File && localNode->status() == NodeStatus::ConflictOpGenerated) {
            LOG_SYNCPAL_DEBUG(_logger,
                              "Ignoring conflict on a local file with an already generated operation: " << conflict.type());
            continue;
        }

        bool continueSolving = false;
        exitInfo = generateOperations(conflict, continueSolving);

        if (!continueSolving) {
            _syncPal->conflictQueue()->clear();
            break;
        }
    } while (!_syncPal->conflictQueue()->empty() || exitInfo.code() != ExitCode::Ok);

    // The sync must be restarted after the execution of the operations that resolve the conflict
    _syncPal->setRestart(true);

    if (!exitInfo) {
        // Keep the error cause, so that SyncPalWorker can apply the adequate error handling policy.
        LOG_SYNCPAL_WARN(_logger, "Error in ConflictResolverWorker: " << exitInfo);
        setExitCause(exitInfo.cause());
    }
    LOG_SYNCPAL_DEBUG(_logger, "Worker stopped: name=" << name());
    setDone(exitInfo.code());
}

ExitInfo ConflictResolverWorker::generateOperations(const Conflict &conflict, bool &continueSolving) {
    LOGW_SYNCPAL_INFO(_logger, L"Solving " << conflict.type() << L" conflict for items "
                                           << Utility::formatSyncName(conflict.node()->name()) << L" ("
                                           << CommonUtility::s2ws(*conflict.node()->id()) << L") and "
                                           << Utility::formatSyncName(conflict.otherNode()->name()) << L" ("
                                           << CommonUtility::s2ws(*conflict.otherNode()->id()) << L")");

    continueSolving = false;
    if (auto exitInfo = handleConflictOnDehydratedPlaceholder(conflict, continueSolving); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in handleConflictOnDehydratedPlaceholder: " << exitInfo);
        return exitInfo;
    }

    if (continueSolving) return ExitCode::Ok;

    if (auto exitInfo = handleConflictOnOmittedEdit(conflict, continueSolving); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in handleConflictOnOmittedEdit: " << exitInfo);
        return exitInfo;
    }

    if (continueSolving) return ExitCode::Ok;

    ExitInfo exitInfo = ExitCode::Ok;
    switch (conflict.type()) {
        case ConflictType::MoveCreate: {
            exitInfo = generateMoveCreateConflictOperation(conflict, continueSolving);
            break;
        }
        case ConflictType::CreateCreate:
        case ConflictType::EditEdit: {
            exitInfo = generateLocalRenameOperation(conflict, continueSolving);
            break;
        }
        case ConflictType::EditDelete: {
            exitInfo = generateEditDeleteConflictOperation(conflict, continueSolving);
            break;
        }
        case ConflictType::MoveDelete: {
            exitInfo = generateMoveDeleteConflictOperation(conflict, continueSolving);
            break;
        }
        case ConflictType::MoveParentDelete:
        case ConflictType::CreateParentDelete: {
            exitInfo = generateParentDeleteConflictOperation(conflict);
            break;
        }
        case ConflictType::MoveMoveSource:
        case ConflictType::MoveMoveDest:
        case ConflictType::MoveMoveCycle: {
            exitInfo = generateUndoMoveOperation(conflict, conflict.localNode());
            break;
        }
        default: {
            LOG_SYNCPAL_WARN(_logger, "Unknown conflict type: " << conflict.type());
            exitInfo = ExitCode::DataError;
            break;
        }
    }

    return exitInfo;
}

ExitInfo ConflictResolverWorker::handleConflictOnOmittedEdit(const Conflict &conflict, bool &continueSolving) {
    if (const auto localNode = conflict.localNode(); localNode->hasChangeEvent(OperationType::Edit)) {
        bool propagateEdit = true;
        if (auto exitInfo = editChangeShouldBePropagated(localNode, propagateEdit); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in OperationProcessor::editChangeShouldBePropagated: "
                                               << Utility::formatSyncPath(localNode->getPath()) << L" " << exitInfo);
            _syncPal->addError(Error(_syncPal->syncDbId(), shortName(), exitInfo));
            return exitInfo;
        }

        if (!propagateEdit) {
            const auto editOp = std::make_shared<SyncOperation>();
            editOp->setType(OperationType::Edit);
            editOp->setAffectedNode(localNode);
            editOp->setCorrespondingNode(conflict.remoteNode());
            editOp->setOmit(true);
            editOp->setTargetSide(ReplicaSide::Remote);
            editOp->setConflict(conflict);
            LOGW_SYNCPAL_INFO(_logger, getLogString(editOp));
            (void) _syncPal->syncOps()->pushOp(editOp);
            continueSolving = true;
        }
    }

    return ExitCode::Ok;
}

ExitInfo ConflictResolverWorker::handleConflictOnDehydratedPlaceholder(const Conflict &conflict, bool &continueSolving) {
    if (_syncPal->vfsMode() == VirtualFileMode::Off) return ExitCode::Ok;

    const auto localNode = conflict.localNode();
    if (localNode->type() != NodeType::File) return ExitCode::Ok;
    if (localNode->hasChangeEvent(OperationType::Delete)) {
        // The local item has been deleted: the placeholder probe is meaningless and would report NotFound on Windows.
        // The normal conflict resolution will propagate the deletion or restore the item.
        return ExitCode::Ok;
    }

    VfsStatus vfsStatus;
    const auto moveNodeRelativePath = localNode->getPath();
    if (const auto exitInfo = _syncPal->vfs()->status(_syncPal->syncInfo().localPath / moveNodeRelativePath, vfsStatus);
        !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to get VFS status for file " << Utility::formatSyncPath(moveNodeRelativePath) << L": "
                                                                         << exitInfo);

        if (exitInfo.cause() == ExitCause::NotFound) {
            // The item is expected to exist but was not found by the VFS: the snapshots are out of sync. Recompute
            // them on next sync, like the executor does for missing files, instead of blacklisting the item as if the
            // access was denied. The conflict is skipped and the item will be reevaluated with the recomputed
            // snapshots.
            if (!_snapshotsInvalidated) {
                _syncPal->tryToInvalidateSnapshots();
                _snapshotsInvalidated = true;
            }
            continueSolving = true;
            return ExitCode::Ok;
        }

        return handleVfsStatusAccessError(conflict, exitInfo, moveNodeRelativePath, continueSolving);
    }
    if (vfsStatus.isPlaceholder && !vfsStatus.isHydrated && !vfsStatus.isSyncing) {
        // Local node is a dehydrated placeholder, remove it so it will be detected as new on next sync (if still present on
        // remote replica).
        const auto op = std::make_shared<SyncOperation>();
        op->setType(OperationType::Delete);
        op->setAffectedNode(conflict.remoteNode());
        op->setCorrespondingNode(localNode);

        op->setTargetSide(localNode->side());
        op->setConflict(conflict);
        op->setIsDehydratedPlaceholder(true);
        LOGW_SYNCPAL_INFO(_logger, L"The conflict occurred on a dehydrated placeholder. " << getLogString(op));

        (void) _syncPal->syncOps()->pushOp(op);
        continueSolving = true;
    }
    return ExitCode::Ok;
}

ExitInfo ConflictResolverWorker::handleVfsStatusAccessError(const Conflict &conflict, const ExitInfo &statusExitInfo,
                                                            const SyncPath &relativePath, bool &continueSolving) {
    // Handle the error at item level, like the executor does on operation failures: report the item, temporarily
    // blacklist it and keep solving the remaining conflicts, instead of aborting the whole sync with a fatal error.
    // The item is flagged "to delete" instead of being detached from the update trees, so that the conflicts
    // referencing its ancestors keep seeing a consistent tree and can for example rescue its unsynced content.
    if (const auto rootExitInfo = _syncPal->isRootFolderValid(); !rootExitInfo) {
        return rootExitInfo;
    }

    BlacklistedSubtreeIds detachedIds;
    if (const auto res = _syncPal->handleAccessDeniedItem(relativePath, true, statusExitInfo.cause(), detachedIds); !res) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncPal::handleAccessDeniedItem: " << res);
        return res;
    }

    // Preserve the rescue operations that the normal resolution of this conflict would have generated, so that the
    // unsynced local content is not lost when the deletions propagate on a next pass. Each rescue root is walked at
    // most once per pass: the walk marks the rescued nodes and walking the same root again would visit them for
    // nothing.
    std::shared_ptr<Node> rescueRoot;
    switch (conflict.type()) {
        case ConflictType::EditDelete: {
            // Mirror generateEditDeleteConflictOperation: rescue a locally edited file whose parent is deleted
            // remotely.
            const auto deleteNode =
                    conflict.node()->hasChangeEvent(OperationType::Delete) ? conflict.node() : conflict.otherNode();
            const auto editNode = conflict.node()->hasChangeEvent(OperationType::Edit) ? conflict.node() : conflict.otherNode();
            if (editNode->side() == ReplicaSide::Local && deleteNode->parentNode() &&
                deleteNode->parentNode()->hasChangeEvent(OperationType::Delete)) {
                rescueRoot = editNode;
            }
            break;
        }
        case ConflictType::MoveDelete: {
            // Mirror generateMoveDeleteConflictOperation: rescue the modified content of the moved subtree.
            rescueRoot = conflict.node()->hasChangeEvent(OperationType::Move) ? conflict.node() : conflict.otherNode();
            break;
        }
        case ConflictType::MoveParentDelete:
        case ConflictType::CreateParentDelete: {
            // Mirror generateParentDeleteConflictOperation: rescue the modified local content of the deleted directory.
            // The deletion itself will be propagated on a next pass, once the blacklisted item has been removed from
            // the update trees.
            const auto deleteNode =
                    conflict.node()->hasChangeEvent(OperationType::Delete) ? conflict.node() : conflict.otherNode();
            rescueRoot = deleteNode->side() == ReplicaSide::Local ? deleteNode : correspondingNodeDirect(deleteNode);
            break;
        }
        default:
            break;
    }
    if (rescueRoot && rescueRoot->side() == ReplicaSide::Local && rescueRoot->id() &&
        _rescuedRootNodeIds.insert(*rescueRoot->id()).second) {
        rescueModifiedLocalNodes(conflict, rescueRoot);
    }

    // Track the ids of the blacklisted items and of their descendants, so that the remaining conflicts referencing them
    // are skipped when consumed. The blacklisted roots may differ from the conflict nodes, e.g. when the access error is
    // caused by a parent directory.
    _discardedIds.localIds.merge(detachedIds.localIds);
    _discardedIds.remoteIds.merge(detachedIds.remoteIds);

    // The conflicting item could not be processed and will be reevaluated on next sync.
    continueSolving = true;
    return ExitCode::Ok;
}

ExitCode ConflictResolverWorker::generateLocalRenameOperation(const Conflict &conflict, bool &continueSolving) {
    // Rename the file on the local replica and remove it from DB
    const auto op = std::make_shared<SyncOperation>();
    op->setType(OperationType::Move);
    op->setAffectedNode(conflict.remoteNode());
    op->setCorrespondingNode(conflict.localNode());
    op->setTargetSide(ReplicaSide::Local);

    SyncName newName;
    if (!generateConflictedName(conflict.localNode(), newName)) {
        // New path is too long, move file to the root directory
        // TODO : we need to discuss this behavior again!
        op->setNewParentNode(_syncPal->updateTree(ReplicaSide::Local)->rootNode());
    }
    op->setNewName(newName);
    op->setConflict(conflict);

    const auto originPath = conflict.remoteNode()->getPath();
    op->setRelativeOriginPath(originPath);
    op->setRelativeDestinationPath(originPath.parent_path() / newName);

    // Update node
    conflict.remoteNode()->setMoveOriginInfos({conflict.remoteNode()->getPath(), *conflict.remoteNode()->parentNode()->id()});
    conflict.remoteNode()->setChangeEvents(OperationType::Move);

    LOGW_SYNCPAL_INFO(_logger, getLogString(op));

    (void) _syncPal->syncOps()->pushOp(op);
    continueSolving = true; // solve them all in the same sync
    return ExitCode::Ok;
}

ExitCode ConflictResolverWorker::generateMoveCreateConflictOperation(const Conflict &conflict, bool &continueSolving) {
    ExitInfo res = ExitCode::Ok;
    if (conflict.localNode()->hasChangeEvent(OperationType::Move)) {
        res = generateUndoMoveOperation(conflict, conflict.localNode());
    } else {
        res = generateLocalRenameOperation(conflict, continueSolving);
    }

    return res;
}

ExitCode ConflictResolverWorker::generateEditDeleteConflictOperation(const Conflict &conflict, bool &continueSolving) {
    const auto deleteNode = conflict.node()->hasChangeEvent(OperationType::Delete) ? conflict.node() : conflict.otherNode();
    const auto editNode = conflict.node()->hasChangeEvent(OperationType::Edit) ? conflict.node() : conflict.otherNode();
    if (deleteNode->parentNode()->hasChangeEvent(OperationType::Delete)) {
        if (editNode->side() == ReplicaSide::Local) {
            // Move the items that have been modified locally to the rescue folder.
            // Delete operations will be propagated on next sync.
            rescueModifiedLocalNodes(conflict, editNode);
            continueSolving = true;
        } else {
            // Delete operation wins.
            const auto deleteOp = std::make_shared<SyncOperation>();
            deleteOp->setType(OperationType::Delete);
            deleteOp->setAffectedNode(deleteNode);
            deleteOp->setCorrespondingNode(editNode);
            deleteOp->setTargetSide(ReplicaSide::Remote);
            deleteOp->setConflict(conflict);
            continueSolving = true;
            LOGW_SYNCPAL_INFO(_logger, getLogString(deleteOp));
            (void) _syncPal->syncOps()->pushOp(deleteOp);
        }
    } else {
        // Edit operation wins.
        // Remove the edited node from DB.
        // This will cause the file to be detected as new in the next sync iteration, thus it will be restored.
        const auto deleteOp = std::make_shared<SyncOperation>();
        deleteOp->setType(OperationType::Delete);
        deleteOp->setAffectedNode(editNode);
        deleteOp->setCorrespondingNode(deleteNode);
        deleteOp->setOmit(true);
        deleteOp->setTargetSide(deleteNode->side()); // Target side does not matter when we remove only in DB
        deleteOp->setConflict(conflict);

        LOGW_SYNCPAL_INFO(_logger, getLogString(deleteOp, true));

        (void) _syncPal->syncOps()->pushOp(deleteOp);
    }
    return ExitCode::Ok;
}

ExitCode ConflictResolverWorker::generateMoveDeleteConflictOperation(const Conflict &conflict, bool &continueSolving) {
    const auto deleteNode = conflict.node()->hasChangeEvent(OperationType::Delete) ? conflict.node() : conflict.otherNode();
    const auto moveNode = conflict.node()->hasChangeEvent(OperationType::Move) ? conflict.node() : conflict.otherNode();

    if (const auto correspondingMoveNodeParent = correspondingNodeDirect(moveNode->parentNode());
        correspondingMoveNodeParent && correspondingMoveNodeParent->hasChangeEvent(OperationType::Delete) &&
        _syncPal->conflictQueue()->hasConflict(ConflictType::MoveParentDelete)) {
        // If the move operation happens within a directory that was deleted on the other replica,
        // therefore, we ignore the Move-Delete conflict.
        // This conflict will be handled as a Move-ParentDelete conflict.
        LOG_SYNCPAL_INFO(
                _logger,
                "Move-Delete conflict ignored because it will be solved by solving the Move-ParentDelete conflict instead.");
        continueSolving = true;
        return ExitCode::Ok;
    }

    // Otherwise we need to check if any item has been modified locally
    rescueModifiedLocalNodes(conflict, moveNode);

    // Then propagate the delete operation if the item is a directory or if the file has not been modified locally
    if (moveNode->type() == NodeType::Directory || moveNode->status() != NodeStatus::ConflictOpGenerated) {
        const auto deleteOp = std::make_shared<SyncOperation>();
        deleteOp->setType(OperationType::Delete);
        deleteOp->setAffectedNode(deleteNode);
        deleteOp->setCorrespondingNode(moveNode);
        deleteOp->setTargetSide(moveNode->side());
        deleteOp->setConflict(conflict);

        LOGW_SYNCPAL_INFO(_logger, getLogString(deleteOp));

        (void) _syncPal->syncOps()->pushOp(deleteOp);
    }

    return ExitCode::Ok;
}

ExitCode ConflictResolverWorker::generateParentDeleteConflictOperation(const Conflict &conflict) {
    const auto deleteNode = conflict.node()->hasChangeEvent(OperationType::Delete) ? conflict.node() : conflict.otherNode();
    const auto correspondingDeleteNode = correspondingNodeDirect(deleteNode);

    // We need to check if any item has been modified locally
    rescueModifiedLocalNodes(conflict, deleteNode->side() == ReplicaSide::Local ? deleteNode : correspondingDeleteNode);

    // Then propagate the delete operation
    const auto deleteOp = std::make_shared<SyncOperation>();
    deleteOp->setType(OperationType::Delete);
    deleteOp->setAffectedNode(deleteNode);
    const auto correspondingNode = correspondingNodeInOtherTree(deleteNode);
    if (!correspondingNode) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to get corresponding node: " << Utility::formatSyncName(deleteNode->name()));
        return ExitCode::DataError;
    }
    deleteOp->setCorrespondingNode(correspondingNode);
    deleteOp->setTargetSide(correspondingNode->side());
    deleteOp->setConflict(conflict);

    LOGW_SYNCPAL_INFO(_logger, getLogString(deleteOp));

    (void) _syncPal->syncOps()->pushOp(deleteOp);
    return ExitCode::Ok;
}

ExitCode ConflictResolverWorker::generateUndoMoveOperation(const Conflict &conflict, const std::shared_ptr<Node> loserNode) {
    // Undo move on the loser replica
    const auto moveOp = std::make_shared<SyncOperation>();
    if (const auto res = undoMove(loserNode, moveOp); res != ExitCode::Ok) {
        return res;
    }
    moveOp->setConflict(conflict);
    LOGW_SYNCPAL_INFO(_logger, getLogString(moveOp));
    (void) _syncPal->syncOps()->pushOp(moveOp);
    return ExitCode::Ok;
}

void ConflictResolverWorker::rescueModifiedLocalNodes(const Conflict &conflict, const std::shared_ptr<Node> node) {
    if (!node || node->side() != ReplicaSide::Local) return;

    generateRescueOperation(conflict, node);
    for (const auto &[_, child]: node->children()) {
        rescueModifiedLocalNodes(conflict, child);
    }
}

void ConflictResolverWorker::generateRescueOperation(const Conflict &conflict, const std::shared_ptr<Node> node) {
    if (node->status() == NodeStatus::ConflictOpGenerated) return; // Already processed
    if (node->type() != NodeType::File) return;
    if (!node->hasChangeEvent(OperationType::Edit) && !node->hasChangeEvent(OperationType::Create)) return;

    // Move the deleted node to the rescue folder
    const auto moveOp = std::make_shared<SyncOperation>();
    moveOp->setType(OperationType::Move);
    moveOp->setAffectedNode(node);
    moveOp->setCorrespondingNode(node);
    moveOp->setTargetSide(ReplicaSide::Local);
    moveOp->setRelativeOriginPath(node->getPath());
    moveOp->setConflict(conflict);
    moveOp->setIsRescueOperation(true);

    // Update node
    node->setMoveOriginInfos({conflict.remoteNode()->getPath(), *conflict.remoteNode()->parentNode()->id()});
    node->setChangeEvents(OperationType::Move);
    node->setStatus(NodeStatus::ConflictOpGenerated);

    LOGW_SYNCPAL_INFO(_logger, getLogString(moveOp) << L" because it has been modified locally.");

    (void) _syncPal->syncOps()->pushOp(moveOp);
}

bool ConflictResolverWorker::generateConflictedName(const std::shared_ptr<Node> node, SyncName &newName,
                                                    const bool isOrphanNode /*= false*/) const {
    const auto absoluteLocalFilePath = _syncPal->localPath() / node->getPath();
    newName = PlatformInconsistencyCheckerUtility::instance()->generateNewValidName(
            absoluteLocalFilePath, isOrphanNode ? PlatformInconsistencyCheckerUtility::SuffixType::Orphan
                                                : PlatformInconsistencyCheckerUtility::SuffixType::Conflict);

    // Check path size
    if (const auto pathSize = absoluteLocalFilePath.parent_path().native().size() + 1 + newName.size();
        PlatformInconsistencyCheckerUtility::instance()->isPathTooLong(pathSize)) {
        // Path is now too long, file needs to be moved to root directory
        return false;
    }

    return true;
}

ExitCode ConflictResolverWorker::undoMove(const std::shared_ptr<Node> moveNode, const SyncOpPtr moveOp) {
    LOG_IF_FAIL(moveNode)

    const auto updateTree = _syncPal->updateTree(moveNode->side());
    const auto originParentNode = updateTree->getNodeById(moveNode->moveOriginInfos().parentNodeId());
    const auto originPath = moveNode->moveOriginInfos().path();
    bool undoPossible = true;

    if (!originParentNode) {
        LOG_SYNCPAL_WARN(_logger, "Failed to retrieve origin parent node");
        return ExitCode::DataError;
    }

    if (isABelowB(originParentNode, moveNode) || originParentNode->hasChangeEvent(OperationType::Delete)) {
        undoPossible = false;
    } else {
        auto potentialOriginNode = originParentNode->getChildExcept(originPath.filename().native(), OperationType::Delete);
        if (potentialOriginNode && (potentialOriginNode->hasChangeEvent(OperationType::Create) ||
                                    potentialOriginNode->hasChangeEvent(OperationType::Move))) {
            undoPossible = false;
        }
    }

    SyncPath destinationPath;
    if (undoPossible) {
        moveOp->setNewParentNode(originParentNode);
        moveOp->setNewName(originPath.filename().native());
        destinationPath = originPath.parent_path() / moveOp->newName();
    } else {
        // We cannot undo the move operation, so the file is moved under the root node instead.
        // TODO : move it to the rescue folder instead
        moveOp->setNewParentNode(_syncPal->updateTree(moveNode->side())->rootNode());
        SyncName newName;
        (void) generateConflictedName(moveNode, newName);
        moveOp->setNewName(newName);
        destinationPath = moveOp->newName();
    }

    moveOp->setType(OperationType::Move);
    const auto correspondingNode = correspondingNodeInOtherTree(moveNode);
    if (!correspondingNode) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to get corresponding node: " << Utility::formatSyncName(moveNode->name()));
        return ExitCode::DataError;
    }
    correspondingNode->setMoveOriginInfos({moveNode->getPath(), moveNode->parentNode()->id().value_or("")});
    correspondingNode->insertChangeEvent(OperationType::Move);
    moveOp->setAffectedNode(correspondingNode);
    moveOp->setCorrespondingNode(moveNode);
    moveOp->setTargetSide(moveNode->side());
    moveOp->setRelativeOriginPath(moveNode->getPath());
    moveOp->setRelativeDestinationPath(destinationPath);

    return ExitCode::Ok;
}

std::wstring ConflictResolverWorker::getLogString(SyncOpPtr op, bool omit /*= false*/) {
    if (!op->correspondingNode()) return {};
    std::wstringstream ss;
    if (omit) {
        ss << L"Operation " << op->type() << L" to be propagated on DB only for item "
           << Utility::formatSyncName(op->correspondingNode()->name()) << L" ("
           << CommonUtility::s2ws(*op->correspondingNode()->id()) << L")";
    } else {
        ss << L"Operation " << op->type() << L" to be propagated on " << op->targetSide() << L" replica for item "
           << Utility::formatSyncName(op->correspondingNode()->name()) << L" ("
           << CommonUtility::s2ws(*op->correspondingNode()->id()) << L")";
    }
    return ss.str();
}

} // namespace KDC
