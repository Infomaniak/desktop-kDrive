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

#include "operationsorterfilter.h"

namespace KDC {

OperationSorterFilter::OperationSorterFilter(const std::unordered_map<UniqueId, SyncOpPtr> &ops) :
    _ops(ops) {}

ExitCode OperationSorterFilter::filterOperations() {
    clear();

    for (const auto &[_, op]: _ops) {
        if (const auto type = op->type();
            type != OperationType::Delete && type != OperationType::Move && type != OperationType::Create) {
            continue;
        }
        if (!op->affectedNode() || !op->affectedNode()->parentNode() || !op->affectedNode()->parentNode()->id().has_value()) {
            // Should not happen: an operation with an unknown parent location cannot be ordered nor propagated.
            LOGW_WARN(Log::instance()->getLogger(),
                      L"Missing parent node for operation "
                              << op->id() << L" on "
                              << (op->affectedNode() ? Utility::formatSyncName(op->affectedNode()->name()) : L"<null>"));
            return ExitCode::DataError;
        }
    }

    OpLocationToOpMap deleteBeforeMoveCandidates;
    OpLocationToOpMap moveBeforeCreateCandidates;
    SyncPathToSyncOpMap deletedDirectoryPaths;
    SyncPathToSyncOpMap moveOriginPaths;
    SyncPathToSyncOpMap createdDirectoryPaths;
    SyncPathToSyncOpMap moveDestinationPaths;
    OpLocationToOpMap deleteBeforeCreateCandidates;
    OpLocationToOpMap moveOriginCandidates;
    OpLocationToOpMap moveDestinationCandidates;
    std::list<std::pair<SyncOpPtr, SyncPath>> moveBeforeMoveHierarchyFlipCandidates;

    for (const auto &[_, op]: _ops) {
        filterDeleteBeforeMoveCandidates(op, deleteBeforeMoveCandidates);
        filterMoveBeforeCreateCandidates(op, moveBeforeCreateCandidates);
        filterMoveBeforeDeleteCandidates(op, deletedDirectoryPaths, moveOriginPaths);
        filterCreateBeforeMoveCandidates(op, createdDirectoryPaths, moveDestinationPaths);
        filterDeleteBeforeCreateCandidates(op, deleteBeforeCreateCandidates);
        filterMoveBeforeMoveOccupiedCandidates(op, moveOriginCandidates, moveDestinationCandidates);
        filterMoveBeforeChangeCandidates(op);
        filterMoveBeforeMoveHierarchyFlipCandidates(op, moveBeforeMoveHierarchyFlipCandidates);
    }
    return ExitCode::Ok;
}

void OperationSorterFilter::clear() {
    _fixDeleteBeforeMoveCandidates.clear();
    _fixMoveBeforeCreateCandidates.clear();
    _fixMoveBeforeDeleteCandidates.clear();
    _fixCreateBeforeMoveCandidates.clear();
    _fixDeleteBeforeCreateCandidates.clear();
    _fixMoveBeforeMoveOccupiedCandidates.clear();
    _moveBeforeChangeCandidates.clear();
    _fixMoveBeforeMoveHierarchyFlipCandidates.clear();
}

// delete before move, e.g. user deletes an object at path "x" and moves another object "a" to "x".
void OperationSorterFilter::filterDeleteBeforeMoveCandidates(const SyncOpPtr &op, OpLocationToOpMap &deleteBeforeMoveCandidates) {
    if (op->type() == OperationType::Delete || op->type() == OperationType::Move) {
        const SyncName name = op->affectedNode()->normalizedName();
        const OpLocation opLocation{*op->affectedNode()->parentNode()->id(), name};
        if (const auto [_, ok] = deleteBeforeMoveCandidates.try_emplace(opLocation, op); !ok) {
            const auto &otherOp = deleteBeforeMoveCandidates.at(opLocation);
            if (op->targetSide() != otherOp->targetSide() || op->type() == otherOp->type()) {
                return;
            }
            (void) _fixDeleteBeforeMoveCandidates.emplace_back(op, otherOp);
        }
    }
}

void OperationSorterFilter::filterMoveBeforeCreateCandidates(const SyncOpPtr &op, OpLocationToOpMap &moveBeforeCreateCandidates) {
    if (op->type() == OperationType::Create) {
        const SyncName name = op->affectedNode()->normalizedName();
        const OpLocation opLocation{*op->affectedNode()->parentNode()->id(), name};
        if (const auto &[otherOpIt, ok] = moveBeforeCreateCandidates.try_emplace(opLocation, op); !ok) {
            if (op->targetSide() != otherOpIt->second->targetSide() || otherOpIt->second->type() != OperationType::Move) {
                return;
            }
            (void) _fixMoveBeforeCreateCandidates.emplace_back(op, otherOpIt->second);
        }
    }

    if (op->type() == OperationType::Move) {
        const SyncName name = op->affectedNode()->moveOriginInfos().normalizedPath().filename().native();
        const OpLocation opLocation{op->affectedNode()->moveOriginInfos().parentNodeId(), name};
        if (const auto &[otherOpIt, ok] = moveBeforeCreateCandidates.try_emplace(opLocation, op); !ok) {
            // move before create, e.g. user moves an object "a" to "b" and creates another object at "a".
            if (op->targetSide() != otherOpIt->second->targetSide() || otherOpIt->second->type() != OperationType::Create) {
                return;
            }
            (void) _fixMoveBeforeCreateCandidates.emplace_back(op, otherOpIt->second);
        }
    }
}

void OperationSorterFilter::filterMoveBeforeDeleteCandidates(const SyncOpPtr &op, SyncPathToSyncOpMap &deletedDirectoryPaths,
                                                             SyncPathToSyncOpMap &moveOriginPaths) {
    if (op->type() == OperationType::Delete) {
        if (op->affectedNode()->type() != NodeType::Directory) {
            return;
        }

        SyncPath normalizedDeletedPath;
        if (const auto deletedPath = op->affectedNode()->getPath();
            !Utility::normalizedSyncPath(deletedPath, normalizedDeletedPath)) {
            LOGW_WARN(Log::instance()->getLogger(), L"Failed to normalize: " << Utility::formatSyncPath(deletedPath));
            normalizedDeletedPath = deletedPath;
        }
        (void) deletedDirectoryPaths.try_emplace(normalizedDeletedPath, op);

        // Check if any of the moved item origin path is inside the deleted folder.
        for (const auto &[normalizedMovePath, moveOp]: moveOriginPaths) {
            if (op->targetSide() != moveOp->targetSide()) {
                continue;
            }
            if (CommonUtility::isDescendantOrEqual(normalizedMovePath, normalizedDeletedPath)) {
                (void) _fixMoveBeforeDeleteCandidates.emplace_back(op, moveOp);
            }
        }
        return;
    }

    if (op->type() == OperationType::Move) {
        (void) moveOriginPaths.try_emplace(op->affectedNode()->moveOriginInfos().normalizedPath(), op);

        // Check if any of the deleted path contains the origin path.
        for (const auto &[normalizedDeletePath, deleteOp]: deletedDirectoryPaths) {
            if (op->targetSide() != deleteOp->targetSide()) {
                continue;
            }
            if (CommonUtility::isDescendantOrEqual(op->affectedNode()->moveOriginInfos().normalizedPath(),
                                                   normalizedDeletePath)) {
                (void) _fixMoveBeforeDeleteCandidates.emplace_back(op, deleteOp);
            }
        }
    }
}

void OperationSorterFilter::filterCreateBeforeMoveCandidates(const SyncOpPtr &op, SyncPathToSyncOpMap &createdDirectoryPaths,
                                                             SyncPathToSyncOpMap &moveDestinationPaths) {
    if (op->type() == OperationType::Create) {
        if (op->affectedNode()->type() != NodeType::Directory) {
            return;
        }

        SyncPath normalizedCreatedPath;
        if (const auto createdPath = op->affectedNode()->getPath();
            !Utility::normalizedSyncPath(createdPath, normalizedCreatedPath)) {
            LOGW_WARN(Log::instance()->getLogger(), L"Failed to normalize: " << Utility::formatSyncPath(createdPath));
            normalizedCreatedPath = createdPath;
        }
        (void) createdDirectoryPaths.try_emplace(normalizedCreatedPath, op);

        // Check if any of the moved item destination path is inside the created folder.
        for (const auto &[normalizedMovePath, moveOp]: moveDestinationPaths) {
            if (op->targetSide() != moveOp->targetSide()) {
                continue;
            }
            if (CommonUtility::isDescendantOrEqual(normalizedMovePath, normalizedCreatedPath)) {
                (void) _fixCreateBeforeMoveCandidates.emplace_back(op, moveOp);
            }
        }
        return;
    }

    if (op->type() == OperationType::Move) {
        SyncPath normalizedDestinationPath;
        if (const auto destinationPath = op->affectedNode()->getPath();
            !Utility::normalizedSyncPath(destinationPath, normalizedDestinationPath)) {
            LOGW_WARN(Log::instance()->getLogger(), L"Failed to normalize: " << Utility::formatSyncPath(destinationPath));
            normalizedDestinationPath = destinationPath;
        }
        (void) moveDestinationPaths.try_emplace(normalizedDestinationPath, op);

        // Check if any of the created path contains the destination path.
        for (const auto &[normalizedCreatedPath, createOp]: createdDirectoryPaths) {
            if (op->targetSide() != createOp->targetSide()) {
                continue;
            }
            if (CommonUtility::isDescendantOrEqual(normalizedDestinationPath, normalizedCreatedPath)) {
                (void) _fixCreateBeforeMoveCandidates.emplace_back(op, createOp);
            }
        }
    }
}
void OperationSorterFilter::filterDeleteBeforeCreateCandidates(const SyncOpPtr &op,
                                                               OpLocationToOpMap &deleteBeforeCreateCandidates) {
    if (op->type() == OperationType::Delete || op->type() == OperationType::Create) {
        const SyncName name = op->affectedNode()->normalizedName();
        const OpLocation opLocation{*op->affectedNode()->parentNode()->id(), name};
        if (const auto [otherOpIt, ok] = deleteBeforeCreateCandidates.try_emplace(opLocation, op); !ok) {
            if (op->targetSide() != otherOpIt->second->targetSide() ||
                otherOpIt->second->type() !=
                        (op->type() == OperationType::Delete ? OperationType::Create : OperationType::Delete)) {
                return;
            }
            (void) _fixDeleteBeforeCreateCandidates.emplace_back(op, otherOpIt->second);
        }
    }
}

void OperationSorterFilter::filterMoveBeforeMoveOccupiedCandidates(const SyncOpPtr &op, OpLocationToOpMap &moveOriginCandidates,
                                                                   OpLocationToOpMap &moveDestinationCandidates) {
    if (op->type() != OperationType::Move) return;

    const SyncName destinationName = op->affectedNode()->normalizedName();
    const OpLocation destinationOpLocation{*op->affectedNode()->parentNode()->id(), destinationName};

    if (moveOriginCandidates.contains(destinationOpLocation)) {
        const auto &otherOp = moveOriginCandidates.at(destinationOpLocation);
        if (op == otherOp || op->targetSide() != otherOp->targetSide()) {
            return;
        }
        // op must be executed after otherOp
        (void) _fixMoveBeforeMoveOccupiedCandidates.emplace_back(op, otherOp);
    }

    const SyncName originName = op->affectedNode()->moveOriginInfos().normalizedPath().filename().native();
    const OpLocation originOpLocation{op->affectedNode()->moveOriginInfos().parentNodeId(), originName};

    if (moveDestinationCandidates.contains(originOpLocation)) {
        const auto &otherOp = moveDestinationCandidates.at(originOpLocation);
        if (op == otherOp || op->targetSide() != otherOp->targetSide()) {
            return;
        }
        // otherOp must be executed after op
        (void) _fixMoveBeforeMoveOccupiedCandidates.emplace_back(otherOp, op);
    }

    (void) moveOriginCandidates.try_emplace(originOpLocation, op);
    (void) moveDestinationCandidates.try_emplace(destinationOpLocation, op);
}

void OperationSorterFilter::filterMoveBeforeChangeCandidates(const SyncOpPtr &op) {
    if (op->affectedNode()->hasChangeEvent(OperationType::Move)) {
        (void) _moveBeforeChangeCandidates[op->affectedNode()->idb().value()].emplace_back(op);
        return;
    }

    if (op->affectedNode()->hasChangeEvent(OperationType::Edit) || op->affectedNode()->hasChangeEvent(OperationType::Create)) {
        // If the item has been edited or created, the propagation of the change must be ordered after the propagation of the
        // move of any of its ancestors. Otherwise, the job generated to propagate the change may operate on a path that has
        // been freed by the move in the meantime, e.g. if another item has taken over the former name of the moved ancestor.
        // All moved ancestors are collected, since nested moves (e.g. "A" and "A/C") all change the path of the item. This must
        // be checked on the side where the change was made...
        for (auto node = op->affectedNode()->parentNode(); node; node = node->parentNode()) {
            if (node->hasChangeEvent(OperationType::Move)) {
                (void) _moveBeforeChangeCandidates[node->idb().value()].emplace_back(op);
            }
        }

        // ...as well as on the corresponding side, e.g. a remote move of an ancestor of a locally edited item.
        for (auto node = op->correspondingNode(); node; node = node->parentNode()) {
            if (node->hasChangeEvent(OperationType::Move)) {
                (void) _moveBeforeChangeCandidates[node->idb().value()].emplace_back(op);
            }
        }
    }
}

void OperationSorterFilter::filterMoveBeforeMoveHierarchyFlipCandidates(
        const SyncOpPtr &op, std::list<std::pair<SyncOpPtr, SyncPath>> &moveBeforeMoveHierarchyFlipCandidates) {
    if (op->type() != OperationType::Move || op->nodeType() != NodeType::Directory) return;

    const auto &originPath = op->affectedNode()->moveOriginInfos().normalizedPath();
    SyncPath normalizedDestinationPath;
    if (const auto destinationPath = op->affectedNode()->getPath();
        !Utility::normalizedSyncPath(destinationPath, normalizedDestinationPath)) {
        LOGW_WARN(Log::instance()->getLogger(), L"Failed to normalize: " << Utility::formatSyncPath(destinationPath));
        normalizedDestinationPath = destinationPath;
    }

    // Check if any of the moved path contains the destination path.
    for (const auto &[otherOp, otherDestinationPath]: moveBeforeMoveHierarchyFlipCandidates) {
        if (op->targetSide() != otherOp->targetSide()) {
            continue;
        }

        const auto &otherOriginPath = otherOp->affectedNode()->moveOriginInfos().normalizedPath();

        if (CommonUtility::isStrictDescendant(normalizedDestinationPath, otherDestinationPath) &&
            CommonUtility::isStrictDescendant(otherOriginPath, originPath)) {
            // op must be executed after otherOp
            (void) _fixMoveBeforeMoveHierarchyFlipCandidates.emplace_back(op, otherOp);
            continue;
        }
        if (CommonUtility::isStrictDescendant(otherDestinationPath, normalizedDestinationPath) &&
            CommonUtility::isStrictDescendant(originPath, otherOriginPath)) {
            // otherOp must be executed after op
            (void) _fixMoveBeforeMoveHierarchyFlipCandidates.emplace_back(otherOp, op);
        }
    }

    (void) moveBeforeMoveHierarchyFlipCandidates.emplace_back(op, normalizedDestinationPath);
}

} // namespace KDC
