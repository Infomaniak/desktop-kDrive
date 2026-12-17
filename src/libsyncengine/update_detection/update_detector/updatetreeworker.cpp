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

#include "updatetreeworker.h"
#include "libcommon/log/sentry/ptraces.h"
#include "libcommon/utility/utility.h"
#include "libcommon/utility/logiffail.h"
#include "libcommonserver/utility/utility.h"
#include "requests/parameterscache.h"
#include "requests/syncnodecache.h"
#include "utility/timerutility.h"

#include <iostream>
#include <log4cplus/loggingmacros.h>


namespace KDC {

UpdateTreeWorker::UpdateTreeWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name, const std::string &shortName,
                                   ReplicaSide side) :
    ISyncWorker(syncPal, name, shortName),
    _syncDbReadOnlyCache(syncPal->syncDb()->cache()),
    _operationSet(syncPal->operationSet(side)),
    _updateTree(syncPal->updateTree(side)),
    _side(side) {}

UpdateTreeWorker::UpdateTreeWorker(SyncDbReadOnlyCache &syncDbReadOnlyCache, std::shared_ptr<FSOperationSet> operationSet,
                                   std::shared_ptr<UpdateTree> updateTree, const std::string &name, const std::string &shortName,
                                   ReplicaSide side) :
    ISyncWorker(nullptr, name, shortName),
    _syncDbReadOnlyCache(syncDbReadOnlyCache),
    _operationSet(operationSet),
    _updateTree(updateTree),
    _side(side) {}

UpdateTreeWorker::~UpdateTreeWorker() {
    _operationSet.reset();
    _updateTree.reset();
}

bool UpdateTreeWorker::resetNodes() {
    // Reset nodes working properties
    NodeSet tmpBlacklist;
    SyncNodeCache::instance()->syncNodes(
            syncDbId(), _side == ReplicaSide::Remote ? SyncNodeType::TmpRemoteBlacklist : SyncNodeType::TmpLocalBlacklist,
            tmpBlacklist);

    auto nodeIt = _updateTree->nodes().begin();
    std::unordered_set<NodeId> toDeleteNode;

    while (nodeIt != _updateTree->nodes().end()) {
        const auto node = nodeIt->second;
        const auto nodeId = nodeIt->first;
        ++nodeIt;

        // Make sure no node flagged with status "ToDelete" or blacklisted node remains in the update tree
        if (node->status() == NodeStatus::ToDelete || (node->id().has_value() && tmpBlacklist.contains(node->id().value()))) {
            (void) toDeleteNode.emplace(nodeId);
            continue;
        }

        node->clearChangeEvents();
        node->clearConflictAlreadyConsidered();
        node->setInconsistencyType(InconsistencyType::None);
        node->setPreviousId(std::nullopt);
        node->setStatus(NodeStatus::Unprocessed);
        node->clearMoveOriginInfos();
    }

    for (const auto &nodeId: toDeleteNode) {
        const auto node = _updateTree->getNodeById(nodeId);
        if (!node) continue; // The node might have been deleted because it was a child of another deleted node.
        if (!_updateTree->deleteNode(node)) return false;
    }

    return true;
}

void UpdateTreeWorker::execute() {
    ExitCode exitCode(ExitCode::Unknown);

    LOG_SYNCPAL_DEBUG(_logger, "Worker started: name=" << name());

    const TimerUtility timer;

    _updateTree->startUpdate();

    if (!resetNodes()) {
        LOG_SYNCPAL_WARN(_logger, "Failed to reset nodes. Rebuilding update tree from scratch!");
        _updateTree->clear();
    }

    _updateTree->previousIdSet().clear();

    const std::vector<stepptr> steptab = {&UpdateTreeWorker::step1MoveDirectory,   &UpdateTreeWorker::step2MoveFile,
                                          &UpdateTreeWorker::step3DeleteDirectory, &UpdateTreeWorker::step4DeleteFile,
                                          &UpdateTreeWorker::step5CreateDirectory, &UpdateTreeWorker::step6CreateFile,
                                          &UpdateTreeWorker::step7EditFile,        &UpdateTreeWorker::step8CompleteUpdateTree};

    uint16_t count = 0;
    for (const auto stepn: steptab) {
        ++count;

        exitCode = (this->*stepn)();
        if (exitCode != ExitCode::Ok) {
            LOG_SYNCPAL_WARN(_logger, "Error in step " << count << ": code=" << exitCode);
        }

        _updateTree->drawUpdateTree(count);
        if (exitCode != ExitCode::Ok) break;

        if (stopAsked()) {
            setDone(ExitCode::Ok);
            return;
        }
    }

    if (exitCode == ExitCode::Ok && !checkTreeIntegrity()) {
        exitCode = ExitCode::InvalidOperation;
        setExitCause(ExitCause::UpdateTreeIntegrityCheckFailed);
    }

    if (exitCode == ExitCode::Ok) {
        LOG_SYNCPAL_DEBUG(_logger, "Update Tree " << _side << " updated in: " << timer.elapsed<DoubleSeconds>().count() << "s");
    } else {
        LOG_SYNCPAL_WARN(_logger, "Update Tree " << _side << " generation failed after: "
                                                 << timer.elapsed<DoubleSeconds>().count() << "s");
    }

    // Clear unexpected operation set once used
    _operationSet->clear();

    LOG_SYNCPAL_DEBUG(_logger, "Worker stopped: name=" << name());
    setDone(exitCode);
}

ExitCode UpdateTreeWorker::step1MoveDirectory() {
    auto perfMonitor = sentry::pTraces::scoped::Step1MoveDirectory(syncDbId());
    return createMoveNodes(NodeType::Directory);
}

ExitCode UpdateTreeWorker::step2MoveFile() {
    auto perfMonitor = sentry::pTraces::scoped::Step2MoveFile(syncDbId());
    return createMoveNodes(NodeType::File);
}

ExitCode UpdateTreeWorker::searchForAncestorNode(const SyncPath &nodePath, std::shared_ptr<Node> &ancestorNode) {
    ancestorNode.reset();
    SyncPath parentPath{nodePath.parent_path()};
    do {
        std::optional<NodeId> parentNodeId;
        bool found = false;
        if (!_syncDbReadOnlyCache.id(_side, parentPath, parentNodeId, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::id");
            return ExitCode::DbError;
        }

        if (found && parentNodeId) {
            if (auto parentNodeIt = _updateTree->nodes().find(*parentNodeId); parentNodeIt != _updateTree->nodes().end()) {
                // The parent node exists.
                ancestorNode = parentNodeIt->second;
                continue;
            } else {
                parentPath = parentPath.parent_path();
            }
        } else {
            parentPath = parentPath.parent_path();
        }
    } while (!ancestorNode);

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::step3DeleteDirectory() {
    auto perfMonitor = sentry::pTraces::scoped::Step3DeleteDirectory(syncDbId());

    const OpSet deleteOpsIds = _operationSet->getOpsByType(OperationType::Delete);
    for (const auto &deleteOpId: deleteOpsIds) {
        // worker stop or pause
        if (stopAsked()) {
            return ExitCode::Ok;
        }

        FSOpPtr deleteOp = nullptr;
        _operationSet->getOp(deleteOpId, deleteOp);

        if (deleteOp->objectType() != NodeType::Directory) {
            continue;
        }

        const auto currentNodeIt = _updateTree->nodes().find(deleteOp->nodeId());
        if (currentNodeIt != _updateTree->nodes().end()) {
            currentNodeIt->second->setChangeEvents(OperationType::Delete);
            currentNodeIt->second->setCreatedAt(deleteOp->createdAt());
            currentNodeIt->second->setModificationTime(deleteOp->lastModified());
            currentNodeIt->second->setSize(deleteOp->size());
            currentNodeIt->second->setIsTmp(false);
            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(_logger, _side << L" update tree: Node '"
                                                  << SyncName2WStr(currentNodeIt->second->name()).c_str() << L"' (node ID: '"
                                                  << CommonUtility::s2ws(currentNodeIt->second->id().value_or(""))
                                                  << L"', DB ID: '" << currentNodeIt->second->idb().value_or(-1)
                                                  << L"') updated. Operation Delete inserted in change events.");
            }
        } else {
            std::shared_ptr<Node> parentNode;
            if (const auto createExitCode = createMissingNodesForDeletedItem(deleteOp->path(), parentNode);
                createExitCode != ExitCode::Ok) {
                LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::createMissingNodesForDeletedItem: code=" << createExitCode);
                return createExitCode;
            }

            // Find dbNodeId
            DbNodeId idb = 0;
            bool found = false;
            if (!_syncDbReadOnlyCache.dbId(_side, deleteOp->nodeId(), idb, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
                return ExitCode::DbError;
            }
            if (!found) {
                LOG_SYNCPAL_WARN(_logger, "Node not found for id = " << deleteOp->nodeId());
                return ExitCode::DataError;
            }

            // Check if parentNode has got a child with the same name
            std::shared_ptr<Node> existingNode = parentNode->findChild(deleteOp->path().filename(), deleteOp->nodeId());
            if (existingNode && existingNode->isTmp()) {
                // Node already exists, update it
                existingNode->setIdb(idb);
                if (!_updateTree->updateNodeId(existingNode, deleteOp->nodeId())) {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateNodeId");
                    return ExitCode::DataError;
                }
                if (existingNode->changeEvents() != OperationType::None) {
                    assert(false);
                    LOGW_SYNCPAL_WARN(_logger, _side << L" update tree: Node '" << SyncName2WStr(existingNode->name()).c_str()
                                                     << L"' (node ID: '" << CommonUtility::s2ws(existingNode->id().value_or(""))
                                                     << L"', DB ID: '" << existingNode->idb().value_or(-1)
                                                     << L"') events is not empty: " << existingNode->changeEvents());
                    return ExitCode::DataError;
                }
                existingNode->setCreatedAt(deleteOp->createdAt());
                existingNode->setModificationTime(deleteOp->lastModified());
                existingNode->setSize(deleteOp->size());
                existingNode->setChangeEvents(OperationType::Delete);
                existingNode->setIsTmp(false);
                _updateTree->nodes()[deleteOp->nodeId()] = existingNode;
                if (ParametersCache::isExtendedLogEnabled()) {
                    LOGW_SYNCPAL_DEBUG(_logger, _side << L" update tree: Node '" << SyncName2WStr(existingNode->name()).c_str()
                                                      << L"' (node ID: '" << CommonUtility::s2ws(existingNode->id().value_or(""))
                                                      << L"', DB ID: '" << existingNode->idb().value_or(-1)
                                                      << L"') updated. Operation Delete inserted in change events.");
                }
            } else {
                // create node
                existingNode = std::make_shared<Node>(idb, _side, deleteOp->path().filename().native(), deleteOp->objectType(),
                                                      OperationType::Delete, deleteOp->nodeId(), deleteOp->createdAt(),
                                                      deleteOp->lastModified(), deleteOp->size());
                if (existingNode == nullptr) {
                    std::cout << "Failed to allocate memory" << std::endl;
                    LOG_SYNCPAL_ERROR(_logger, "Failed to allocate memory");
                    return ExitCode::SystemError;
                }

                if (!existingNode->moveTo(parentNode)) {
                    LOGW_SYNCPAL_WARN(_logger,
                                      L"Error in Node::setParentNode: " << Node::formatNodeWithParent(existingNode, parentNode));
                    return ExitCode::DataError;
                }

                _updateTree->nodes()[deleteOp->nodeId()] = existingNode;
                if (ParametersCache::isExtendedLogEnabled()) {
                    LOGW_SYNCPAL_DEBUG(
                            _logger,
                            _side << L" update tree: Node '" << SyncName2WStr(existingNode->name()) << L"' (node ID: '"
                                  << CommonUtility::s2ws(existingNode->id().has_value() ? *existingNode->id() : NodeId()).c_str()
                                  << L"', DB ID: '" << (existingNode->idb().has_value() ? *existingNode->idb() : -1)
                                  << L"', parent ID: '"
                                  << CommonUtility::s2ws(parentNode->id().has_value() ? *parentNode->id() : NodeId()).c_str()
                                  << L"') inserted. Operation Delete inserted in change events.");
                }
            }
        }
    }
    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::handleCreateOperationsWithSamePath() {
    _createFileOperationSet.clear();
    FSOpPtrMap createDirectoryOperationSet;
    const OpSet createOpsIds = _operationSet->getOpsByType(OperationType::Create);

    bool isSnapshotRebuildRequired = false;

    for (const auto &createOpId: createOpsIds) {
        // worker stop or pause
        if (stopAsked()) {
            return ExitCode::Ok;
        }

        FSOpPtr createOp;
        (void) _operationSet->getOp(createOpId, createOp);

        bool insertionFailedBecausePathExists = false;
        SyncPath path;
        switch (createOp->objectType()) {
            case NodeType::File: {
                if (!Utility::normalizedSyncPath(createOp->path(), path)) {
                    path = createOp->path();
                    LOGW_SYNCPAL_WARN(_logger, L"Failed to normalize: " << Utility::formatSyncPath(createOp->path()));
                }
                if (!_createFileOperationSet.try_emplace(path, createOp).second) {
                    insertionFailedBecausePathExists = _createFileOperationSet.contains(
                            path); // The insertion might have failed because of unsupported
                                   // characters in `path` (e.g.: a file name finishing by a space or a dot).
                }
                break;
            }
            case NodeType::Directory:
                if (!createDirectoryOperationSet.try_emplace(createOp->path(), createOp).second) {
                    insertionFailedBecausePathExists = createDirectoryOperationSet.contains(
                            path); // The insertion might have failed because of unsupported
                                   // characters (e.g.: a folder name finishing by a space or a dot).
                }
                break;
            default:
                break;
        }

        if (insertionFailedBecausePathExists) {
            // Failed to insert Create operation. A full rebuild of the snapshot is required.
            // The following issue has been identified: the operating system missed a delete operation, in which case a
            // liveSnapshot rebuild is both required and sufficient.
            LOGW_SYNCPAL_WARN(_logger, _side << L" update tree: Operation Create already exists on item with "
                                             << Utility::formatSyncPath(createOp->path()) << L", ID: "
                                             << CommonUtility::s2ws(createOp->nodeId()) << L", type " << createOp->objectType()
                                             << L", destination path: " << Utility::formatSyncPath(createOp->destinationPath()));

            sentry::Handler::captureMessage(sentry::Level::Warning, "UpdateTreeWorker::step4",
                                            "2 Create operations detected on the same item");
            isSnapshotRebuildRequired = true;
        }
    }

    return isSnapshotRebuildRequired ? ExitCode::DataError : ExitCode::Ok;
}

void UpdateTreeWorker::logUpdate(const std::shared_ptr<Node> node, const OperationType opType,
                                 const std::shared_ptr<Node> parentNode) {
    if (!ParametersCache::isExtendedLogEnabled()) return;

    std::wstring parentIdStr;
    std::wstring updateTypeStr = L"updated";
    if (parentNode) {
        parentIdStr = L"parent ID: '" + CommonUtility::s2ws(parentNode->id() ? *parentNode->id() : NodeId()) + L"'";
        updateTypeStr = L"inserted";
    }

    const std::wstring updateTreeStr = CommonUtility::s2ws(toString(_side)) + L" update tree";
    const std::wstring nodeStr = L"Node '" + SyncName2WStr(node->name()) + L"'";
    const std::wstring nodeIdStr = L"node ID: '" + CommonUtility::s2ws(node->id() ? *node->id() : NodeId()) + L"'";
    const std::wstring dbIdStr = L"DB ID: '" + std::to_wstring(node->idb() ? *node->idb() : -1) + L"'";
    const std::wstring opTypeStr = CommonUtility::s2ws(toString(opType));

    LOGW_SYNCPAL_DEBUG(_logger, updateTreeStr.c_str() << L": " << nodeStr << L" (" << nodeIdStr << L", " << dbIdStr << L", "
                                                      << parentIdStr << L") " << updateTypeStr << L". Operation " << opTypeStr
                                                      << L" inserted in change events.");
}

bool UpdateTreeWorker::updateTmpFileNode(std::shared_ptr<Node> newNode, const FSOpPtr op, const FSOpPtr deleteOp,
                                         OperationType opType) {
    assert(newNode != nullptr && newNode->isTmp());

    if (!_updateTree->updateNodeId(newNode, op->nodeId())) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateNodeId");
        return false;
    }
    newNode->setCreatedAt(op->createdAt());
    newNode->setModificationTime(op->lastModified());
    newNode->setSize(op->size());
    newNode->insertChangeEvent(opType);
    newNode->setIsTmp(false);

    if (opType == OperationType::Edit) {
        newNode->setPreviousId(deleteOp->nodeId());
        _updateTree->previousIdSet()[deleteOp->nodeId()] = op->nodeId();
    }

    _updateTree->nodes()[op->nodeId()] = newNode;
    logUpdate(newNode, opType);

    return true;
}

ExitCode UpdateTreeWorker::step4DeleteFile() {
    auto perfMonitor = sentry::pTraces::scoped::Step4DeleteFile(syncDbId());

    const ExitCode exitCode = handleCreateOperationsWithSamePath();
    if (exitCode != ExitCode::Ok) return exitCode; // Rebuild the snapshot.

    const OpSet deleteOpsIds = _operationSet->getOpsByType(OperationType::Delete);
    for (const auto &deleteOpId: deleteOpsIds) {
        // worker stop or pause
        if (stopAsked()) {
            return ExitCode::Ok;
        }

        FSOpPtr deleteOp = nullptr;
        _operationSet->getOp(deleteOpId, deleteOp);
        if (deleteOp->objectType() != NodeType::File) {
            continue;
        }

        FSOpPtr op = deleteOp;
        bool skipOp = false;
        if (const auto mergeExitCode = mergeWithCreateOperationIfApplicable(deleteOp, op, skipOp);
            mergeExitCode != ExitCode::Ok) {
            return mergeExitCode;
        }

        if (skipOp) continue;

        const OperationType opType = op->operationType() == OperationType::Create ? OperationType::Edit : OperationType::Delete;
        if (auto currentNodeIt = _updateTree->nodes().find(deleteOp->nodeId()); currentNodeIt != _updateTree->nodes().end()) {
            // Node is already in the update tree, it can be a Delete or an Edit
            std::shared_ptr<Node> currentNode = currentNodeIt->second;
            if (!_updateTree->updateNodeId(currentNode, op->nodeId())) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateNodeId");
                return ExitCode::DataError;
            }
            currentNode->setCreatedAt(op->createdAt());
            currentNode->setModificationTime(op->lastModified());
            currentNode->setSize(op->size());
            currentNode->insertChangeEvent(opType);
            currentNode->setIsTmp(false);

            // TODO: refactor other OperationType::Edit conditions

            // If it's an edit (Delete-Create) we change it's id
            if (opType == OperationType::Edit) {
                currentNode->setPreviousId(deleteOp->nodeId());
                _updateTree->previousIdSet()[deleteOp->nodeId()] = op->nodeId();
                currentNode->setName(op->path().filename().native());
            }

            logUpdate(currentNode, opType);
        } else {
            std::shared_ptr<Node> parentNode;
            if (const auto createExitCode = createMissingNodesForDeletedItem(deleteOp->path(), op->path(), parentNode);
                createExitCode != ExitCode::Ok) {
                LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::createMissingNodesForDeletedItem: code=" << createExitCode);
                return createExitCode;
            }

            // find child node
            std::shared_ptr<Node> newNode = parentNode->findChildById(deleteOp->nodeId());
            if (newNode != nullptr && newNode->isTmp()) {
                // Tmp node already exists, update it
                if (!updateTmpFileNode(newNode, op, deleteOp, opType)) {
                    LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::updateTmpFileNode");
                    return ExitCode::DataError;
                }
            } else {
                // create node
                DbNodeId idb = 0;
                bool found = false;
                if (!_syncDbReadOnlyCache.dbId(_side, deleteOp->nodeId(), idb, found)) {
                    LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
                    return ExitCode::DbError;
                }
                if (!found) {
                    LOG_SYNCPAL_WARN(_logger, "Node not found for id = " << deleteOp->nodeId());
                    return ExitCode::DataError;
                }

                newNode = std::make_shared<Node>(idb, _side, op->path().filename().native(), op->objectType(), opType,
                                                 op->nodeId(), op->createdAt(), op->lastModified(), op->size());
                if (newNode == nullptr) {
                    std::cout << "Failed to allocate memory" << std::endl;
                    LOG_SYNCPAL_ERROR(_logger, "Failed to allocate memory");
                    return ExitCode::SystemError;
                }

                if (!newNode->moveTo(parentNode)) {
                    LOGW_SYNCPAL_WARN(_logger,
                                      L"Error in Node::setParentNode: " << Node::formatNodeWithParent(newNode, parentNode));
                    return ExitCode::DataError;
                }

                // store old NodeId to retrieve node in Db
                if (opType == OperationType::Edit) {
                    newNode->setPreviousId(deleteOp->nodeId());
                    _updateTree->previousIdSet()[deleteOp->nodeId()] = op->nodeId();
                }

                _updateTree->nodes()[op->nodeId()] = newNode;
                logUpdate(newNode, opType, parentNode);
            }
        }
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::mergeWithCreateOperationIfApplicable(const FSOpPtr &deleteOp, FSOpPtr &op, bool &skipOp) {
    skipOp = false;

    if (_side != ReplicaSide::Local) return ExitCode::Ok;

    // Transform a Delete and a Create operations into one Edit operation.
    // Some software, such as Excel, keeps the current version into a temporary directory and move it to the destination,
    // replacing the original file. However, this behavior should be applied only on local side.
    SyncPath normalizedPath;
    if (!Utility::normalizedSyncPath(deleteOp->path(), normalizedPath)) {
        normalizedPath = deleteOp->path();
        LOGW_SYNCPAL_WARN(_logger, L"Failed to normalize: " << Utility::formatSyncPath(deleteOp->path()));
    }

    const auto createFileOpSetIt = _createFileOperationSet.find(normalizedPath);
    if (createFileOpSetIt == _createFileOperationSet.end()) {
        // There is no Create operation on an item reusing the same path as the deleted one.

        return ExitCode::Ok;
    }

    FSOpPtr createOp = nullptr;
    if (!_operationSet->findOp(createFileOpSetIt->second->nodeId(), createFileOpSetIt->second->operationType(), createOp)) {
        const std::string errorMsg =
                "Failed to find Create operation in the operation set: nodeId=" + createFileOpSetIt->second->nodeId() +
                ", operationType=" + toString(createFileOpSetIt->second->operationType()) +
                ", path=" + createFileOpSetIt->second->path().string() +
                ". This should never happen, as the Create operation was previously found in the operation set.";
        LOG_MSG_IF_FAIL(_logger, false, errorMsg);
        skipOp = true;

        return ExitCode::Ok;
    }

    bool canMerge = false;
    if (const auto exitCode = checkIfDeleteAndCreateCanBeMerged(deleteOp, createOp, canMerge); exitCode != ExitCode::Ok) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::checkIfDeleteAndCreateCanBeMerged"
                                           << Utility::formatExitInfo(deleteOp->path(), exitCode));
        return exitCode;
    }

    if (canMerge) {
        // The Delete operation is replaced by the Create one, transforming both operations into a single Edit operation.
        op = createOp;
        _createFileOperationSet.erase(normalizedPath);
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::checkIfDeleteAndCreateCanBeMerged(const FSOpPtr &deleteOp, const FSOpPtr &createOp, bool &canMerge) {
    canMerge = true;
    if (deleteOp->objectType() != createOp->objectType()) {
        canMerge = false;

        return ExitCode::Ok;
    }

    // A symbolic link is stored as a File node, both in the snapshots and in the database. A change of type between
    // the deleted item and the newly created one (e.g., a symbolic link replaced by a regular file) can therefore
    // only be detected by comparing the link flags of the two items.
    if (!_syncPal) {
        // A worker instantiated without a SyncPal (e.g., in some tests) cannot access the snapshots.
        return ExitCode::Ok;
    }

    // The deleted item is not present in the local snapshot anymore, since the newly created item replaced it at the
    // same path. Its link flag is thus retrieved from the corresponding item of the other replica, through the sync DB.
    NodeId deletedItemCorrespondingNodeId;
    bool found = false;
    if (!_syncDbReadOnlyCache.correspondingNodeId(_side, deleteOp->nodeId(), deletedItemCorrespondingNodeId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDbReadOnlyCache::correspondingNodeId");

        return ExitCode::DbError;
    }

    bool deletedItemIsLink = false;
    if (found) {
        if (const auto otherReplicaSnapshot = _syncPal->snapshot(otherSide(_side))) {
            deletedItemIsLink = otherReplicaSnapshot->isLink(deletedItemCorrespondingNodeId);
        }
    }

    bool createdItemIsLink = false;
    if (const auto snapshot = _syncPal->snapshot(_side)) {
        createdItemIsLink = snapshot->isLink(createOp->nodeId());
    }

    if (deletedItemIsLink != createdItemIsLink) {
        // Do not merge the Delete and Create operations into an Edit operation, as the API does not support
        // editing an item while changing its type (e.g., replacing a symbolic link with a regular file).
        // Keeping both operations separate allows the corresponding remote item to be deleted and re-created.
        LOGW_SYNCPAL_DEBUG(_logger, L"Type of the item " << Utility::formatSyncPath(deleteOp->path())
                                                         << L" has changed. Do not merge Delete and Create operations.");
        canMerge = false;
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::step5CreateDirectory() {
    const auto perfMonitor = sentry::pTraces::scoped::Step5CreateDirectory(syncDbId());

    const OpSet createOpsIds = _operationSet->getOpsByType(OperationType::Create);
    for (const auto &createOpId: createOpsIds) {
        // worker stop or pause
        if (stopAsked()) {
            return ExitCode::Ok;
        }

        FSOpPtr createOp = nullptr;
        (void) _operationSet->getOp(createOpId, createOp);
        if (createOp->objectType() != NodeType::Directory) {
            continue;
        }

        if (createOp->path().empty()) {
            LOG_SYNCPAL_WARN(_logger, "Invalid create operation on nodeId=" << createOp->nodeId());
            assert(false);
            sentry::Handler::captureMessage(sentry::Level::Warning, "UpdateTreeWorker::step5CreateDirectory",
                                            "Invalid create operation");
            continue;
        }

        // find node by path because it may have been created before
        std::shared_ptr<Node> currentNode;
        if (const auto exitCode = getOrCreateNodeFromPath(createOp->path(), currentNode); exitCode != ExitCode::Ok) {
            LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::getOrCreateNodeFromPath");
            return exitCode;
        }

        if (currentNode == _updateTree->rootNode()) {
            LOG_SYNCPAL_WARN(_logger, "No operation allowed on the root node");
            assert(false);
            return ExitCode::DataError;
        }

        if (currentNode->hasChangeEvent(OperationType::Delete)) {
            // A directory has been deleted and another one has been created with the same name
            currentNode->setPreviousId(currentNode->id());
        }

        if (!_updateTree->updateNodeId(currentNode, createOp->nodeId())) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateNodeId");
            return ExitCode::DataError;
        }

        currentNode->setCreatedAt(createOp->createdAt());
        currentNode->setModificationTime(createOp->lastModified());
        currentNode->setSize(createOp->size());
        currentNode->insertChangeEvent(createOp->operationType());
        currentNode->setIsTmp(false);
        _updateTree->nodes()[createOp->nodeId()] = currentNode;
        if (ParametersCache::isExtendedLogEnabled()) {
            LOGW_SYNCPAL_DEBUG(
                    _logger,
                    _side << L" update tree: Node '" << SyncName2WStr(currentNode->name()) << L"' (node ID: '"
                          << CommonUtility::s2ws(currentNode->id().has_value() ? *currentNode->id() : std::string()).c_str()
                          << L"', DB ID: '" << (currentNode->idb().has_value() ? *currentNode->idb() : -1)
                          << L"') inserted. Operation " << createOp->operationType() << L" inserted in change events.");
        }

        // Verify if the same path exists on a deleted branch
        const std::shared_ptr<Node> alreadyExistingNode = getNodeFromDeletedPath(createOp->path());
        if (alreadyExistingNode && alreadyExistingNode->isTmp()) {
            LOG_SYNCPAL_DEBUG(_logger,
                              "The branch has been deleted and re-created. Merging tmp node with the newly created one.");
            if (!mergingTempNodeToRealNode(alreadyExistingNode, currentNode)) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::mergingTempNodeToRealNode");
                return ExitCode::DataError;
            }
        }
    }
    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::step6CreateFile() {
    auto perfMonitor = sentry::pTraces::scoped::Step6CreateFile(syncDbId());
    for (const auto &op: _createFileOperationSet) {
        // worker stop or pause
        if (stopAsked()) {
            return ExitCode::Ok;
        }

        FSOpPtr operation = op.second;

        // find parentNode by path
        std::shared_ptr<Node> parentNode;
        if (const auto exitCode = getOrCreateNodeFromPath(operation->path().parent_path(), parentNode);
            exitCode != ExitCode::Ok) {
            LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::getOrCreateNodeFromPath");
            return exitCode;
        }

        std::shared_ptr<Node> newNode = parentNode->findChildById(operation->nodeId());
        if (newNode != nullptr) {
            // Node already exists, update it
            if (!_updateTree->updateNodeId(newNode, operation->nodeId())) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateNodeId");
                return ExitCode::DataError;
            }
            newNode->setName(operation->path().filename().native());
            newNode->setCreatedAt(operation->createdAt());
            newNode->setModificationTime(operation->lastModified());
            newNode->setSize(operation->size());
            newNode->insertChangeEvent(operation->operationType());
            newNode->setIsTmp(false);

            _updateTree->nodes()[operation->nodeId()] = newNode;
            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(
                        _logger,
                        _side << L" update tree: Node '" << SyncName2WStr(newNode->name()) << L"' (node ID: '"
                              << CommonUtility::s2ws(newNode->id().has_value() ? *newNode->id() : std::string()) << L"', DB ID: '"
                              << (newNode->idb().has_value() ? *newNode->idb() : -1) << L"', parent ID: '"
                              << CommonUtility::s2ws(parentNode->id().has_value() ? *parentNode->id() : "-1")
                              << L"') updated. Operation " << operation->operationType() << L" inserted in change events.");
            }
            continue;
        }

        // create node
        newNode = std::make_shared<Node>(std::nullopt, _side, operation->path().filename().native(), operation->objectType(),
                                         operation->operationType(), operation->nodeId(), operation->createdAt(),
                                         operation->lastModified(), operation->size());
        if (newNode == nullptr) {
            std::cout << "Failed to allocate memory" << std::endl;
            LOG_SYNCPAL_ERROR(_logger, "Failed to allocate memory");
            return ExitCode::SystemError;
        }

        if (!newNode->moveTo(parentNode)) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in Node::setParentNode: " << Node::formatNodeWithParent(newNode, parentNode));
            return ExitCode::DataError;
        }

        _updateTree->nodes()[operation->nodeId()] = newNode;
        if (ParametersCache::isExtendedLogEnabled()) {
            LOGW_SYNCPAL_DEBUG(
                    _logger, _side << L" update tree: Node '" << SyncName2WStr(newNode->name()) << L"' (node ID: '"
                                   << CommonUtility::s2ws(newNode->id().has_value() ? *newNode->id() : "") << L"', DB ID: '"
                                   << (newNode->idb().has_value() ? *newNode->idb() : -1) << L"', parent ID: '"
                                   << CommonUtility::s2ws(parentNode->id().has_value() ? *parentNode->id() : "-1")
                                   << L"') inserted. Operation " << operation->operationType() << L" inserted in change events.");
        }
    }
    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::step7EditFile() {
    auto perfMonitor = sentry::pTraces::scoped::Step7EditFile(syncDbId());
    const OpSet editOpsIds = _operationSet->getOpsByType(OperationType::Edit);
    for (const auto &editOpId: editOpsIds) {
        // worker stop or pause
        if (stopAsked()) {
            return ExitCode::Ok;
        }

        FSOpPtr editOp = nullptr;
        _operationSet->getOp(editOpId, editOp);
        if (editOp->objectType() != NodeType::File) {
            continue;
        }
        // find parentNode by path because should have been created
        std::shared_ptr<Node> parentNode;
        if (const auto exitCode = getOrCreateNodeFromPath(editOp->path().parent_path(), parentNode); exitCode != ExitCode::Ok) {
            LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::getOrCreateNodeFromPath");
            return exitCode;
        }

        std::shared_ptr<Node> newNode = parentNode->findChildById(editOp->nodeId());
        if (newNode != nullptr) {
            // Node already exists, update it
            newNode->setCreatedAt(editOp->createdAt());
            newNode->setModificationTime(editOp->lastModified());
            newNode->setSize(editOp->size());
            newNode->insertChangeEvent(editOp->operationType());
            if (!_updateTree->updateNodeId(newNode, editOp->nodeId())) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateNodeId");
                return ExitCode::DataError;
            }
            newNode->setIsTmp(false);

            _updateTree->nodes()[editOp->nodeId()] = newNode;
            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(
                        _logger, _side << L" update tree: Node '" << SyncName2WStr(newNode->name()) << L"' (node ID: '"
                                       << CommonUtility::s2ws(newNode->id().has_value() ? *newNode->id() : std::string())
                                       << L"', DB ID: '" << (newNode->idb().has_value() ? *newNode->idb() : -1)
                                       << L"') updated. Operation " << editOp->operationType() << L" inserted in change events.");
            }
            continue;
        }

        // create node
        DbNodeId idb;
        bool found = false;
        if (!_syncDbReadOnlyCache.dbId(_side, editOp->nodeId(), idb, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
            return ExitCode::DbError;
        }
        if (!found) {
            LOG_SYNCPAL_WARN(_logger, "Node not found for id = " << editOp->nodeId());
            return ExitCode::DataError;
        }

        newNode = std::make_shared<Node>(idb, _side, editOp->path().filename().native(), editOp->objectType(),
                                         editOp->operationType(), editOp->nodeId(), editOp->createdAt(), editOp->lastModified(),
                                         editOp->size());

        if (newNode == nullptr) {
            std::cout << "Failed to allocate memory" << std::endl;
            LOG_SYNCPAL_ERROR(_logger, "Failed to allocate memory");
            return ExitCode::SystemError;
        }

        if (!newNode->moveTo(parentNode)) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in Node::setParentNode: " << Node::formatNodeWithParent(newNode, parentNode));
            return ExitCode::DataError;
        }

        _updateTree->nodes()[editOp->nodeId()] = newNode;
        if (ParametersCache::isExtendedLogEnabled()) {
            LOGW_SYNCPAL_DEBUG(
                    _logger, _side << L" update tree: Node '" << SyncName2WStr(newNode->name()) << L"' (node ID: '"
                                   << CommonUtility::s2ws(newNode->id().has_value() ? *newNode->id() : std::string())
                                   << L"', DB ID: '" << (newNode->idb().has_value() ? *newNode->idb() : -1) << L"', parent ID: '"
                                   << CommonUtility::s2ws(parentNode->id().has_value() ? *parentNode->id() : std::string())
                                   << L"') inserted. editOp " << editOp->operationType() << L" inserted in change events.");
        }
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::step8CompleteUpdateTree() {
    auto perfMonitor = sentry::pTraces::scoped::Step8CompleteUpdateTree(syncDbId());
    if (stopAsked()) {
        return ExitCode::Ok;
    }

    bool found = false;
    NodeSet dbNodeIds;
    if (!_syncDbReadOnlyCache.ids(_side, dbNodeIds, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbNodeIds");
        return ExitCode::DbError;
    }
    if (!found) {
        LOG_SYNCPAL_DEBUG(_logger, "There is no dbNodeIds for side=" << _side);
        return ExitCode::Ok;
    }

    // update each existing nodes
    ExitCode exitCode = ExitCode::Unknown;
    try {
        exitCode = updateNodeWithDb(_updateTree->rootNode());
    } catch (const std::exception &e) {
        LOG_WARN(_logger, "updateNodeWithDb failed: error=" << e.what());
        return ExitCode::DataError;
    }

    if (exitCode != ExitCode::Ok) {
        LOG_SYNCPAL_WARN(_logger, "Error in updateNodeWithDb");
        return exitCode;
    }

    std::optional<NodeId> rootNodeId = (_side == ReplicaSide::Local ? _syncDbReadOnlyCache.rootNode().nodeIdLocal()
                                                                    : _syncDbReadOnlyCache.rootNode().nodeIdRemote());

    // creating missing nodes
    auto dbNodeIdIt = dbNodeIds.begin();
    while (!dbNodeIds.empty()) {
        // worker stop or pause
        if (stopAsked()) {
            return ExitCode::Ok;
        }
        if (dbNodeIdIt == dbNodeIds.end()) {
            dbNodeIdIt = dbNodeIds.begin();
        }
        const NodeId dbNodeId = *dbNodeIdIt;
        if (dbNodeId == rootNodeId.value()) {
            // Ignore root folder
            dbNodeIdIt = dbNodeIds.erase(dbNodeIdIt);
            continue;
        }
        const NodeId previousNodeId = dbNodeId;

        NodeId newNodeId = dbNodeId;
        auto previousToNewIdIt = _updateTree->previousIdSet().find(dbNodeId);
        if (previousToNewIdIt != _updateTree->previousIdSet().end()) {
            newNodeId = previousToNewIdIt->second;
        }

        if (_updateTree->nodes().find(newNodeId) == _updateTree->nodes().end()) {
            // create node
            NodeId parentId;
            if (!_syncDbReadOnlyCache.parentId(_side, previousNodeId, parentId, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::parent");
                return ExitCode::DbError;
            }
            if (!found) {
                LOG_SYNCPAL_WARN(_logger, "Node or parent node not found for dbNodeId = " << previousNodeId);
                return ExitCode::DataError;
            }

            std::shared_ptr<Node> parentNode;
            auto parentIt = _updateTree->nodes().find(parentId);
            if (parentIt != _updateTree->nodes().end()) {
                parentNode = parentIt->second;
            } else if (const auto parentDbNodeIdIt = dbNodeIds.find(parentId); parentDbNodeIdIt != dbNodeIds.end()) {
                dbNodeIdIt = parentDbNodeIdIt;
                continue; // Create the parent node first
            } else {
                // parent node not found in _nodes and not in dbNodeIds
                LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::getOrCreateNodeFromDeletedPath");
                return ExitCode::DataError;
            }

            DbNode dbNode;
            if (!_syncDbReadOnlyCache.node(_side, previousNodeId, dbNode, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::node");
                return ExitCode::DbError;
            }
            if (!found) {
                LOG_SYNCPAL_WARN(_logger, "Failed to retrieve node for dbId=" << previousNodeId);
                return ExitCode::DataError;
            }

            SyncTime lastModified =
                    _side == ReplicaSide::Local ? dbNode.lastModifiedLocal().value() : dbNode.lastModifiedRemote().value();
            SyncName name = _side == ReplicaSide::Local ? dbNode.nameLocal() : dbNode.nameRemote();
            const auto newNode = std::make_shared<Node>(dbNode.nodeId(), _side, name, dbNode.type(), OperationType::None,
                                                        newNodeId, dbNode.created(), lastModified, dbNode.size());

            if (newNode == nullptr) {
                std::cout << "Failed to allocate memory" << std::endl;
                LOG_SYNCPAL_ERROR(_logger, "Failed to allocate memory");
                return ExitCode::SystemError;
            }

            if (!newNode->moveTo(parentNode)) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in Node::setParentNode: " << Node::formatNodeWithParent(newNode, parentNode));
                return ExitCode::DataError;
            }

            _updateTree->nodes()[newNodeId] = newNode;
            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(_logger,
                                   _side << L" update tree: Node '" << SyncName2WStr(newNode->name()) << L"' (node ID: '"
                                         << CommonUtility::s2ws(newNode->id().has_value() ? *newNode->id() : std::string())
                                         << L"', DB ID: '" << (newNode->idb().has_value() ? *newNode->idb() : 1)
                                         << L"', parent ID: '"
                                         << CommonUtility::s2ws(parentNode->id().has_value() ? *parentNode->id() : std::string())
                                         << L"') inserted. Without change events.");
            }
        }
        dbNodeIdIt = dbNodeIds.erase(dbNodeIdIt);
    }

    return exitCode;
}

ExitCode UpdateTreeWorker::createMoveNodes(const NodeType &nodeType) {
    const OpSet moveOpsIds = _operationSet->getOpsByType(OperationType::Move);
    for (const auto &moveOpId: moveOpsIds) {
        if (stopAsked()) {
            return ExitCode::Ok;
        }

        FSOpPtr moveOp = nullptr;
        _operationSet->getOp(moveOpId, moveOp);
        if (moveOp->objectType() != nodeType) {
            continue;
        }

        auto currentNodeIt = _updateTree->nodes().find(moveOp->nodeId());
        std::optional<NodeId> moveOriginParentId; // Current parent can be a tmp node at this point, so we need
                                                  // to fetch its id from the db.
        if (bool found = false; !_syncDbReadOnlyCache.id(_side, moveOp->path().parent_path(), moveOriginParentId, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
            return ExitCode::DbError;
        } else if (!found) {
            LOG_SYNCPAL_WARN(_logger, "Parent node not found for id=" << moveOp->nodeId());
            return ExitCode::DataError;
        }

        if (!moveOriginParentId.has_value()) {
            LOGW_SYNCPAL_WARN(_logger, L"Parent node id is empty for node with " << Utility::formatSyncPath(moveOp->path()));
            return ExitCode::DataError;
        }

        // if node exist
        if (currentNodeIt != _updateTree->nodes().end()) {
            // verify if the same node exist
            const std::shared_ptr<Node> currentNode = currentNodeIt->second;
            if (const std::shared_ptr<Node> alreadyExistNode = _updateTree->getNodeByPath(moveOp->destinationPath());
                alreadyExistNode && alreadyExistNode->isTmp()) {
                // merging nodes we keep currentNode
                if (!mergingTempNodeToRealNode(alreadyExistNode, currentNode)) {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::mergingTempNodeToRealNode");
                    return ExitCode::DataError;
                }
            }

            currentNode->setMoveOriginInfos({moveOp->path(), moveOriginParentId.value()});
            currentNode->insertChangeEvent(OperationType::Move);
            currentNode->setCreatedAt(moveOp->createdAt());
            currentNode->setModificationTime(moveOp->lastModified());
            currentNode->setSize(moveOp->size());
            currentNode->setName(moveOp->destinationPath().filename().native());
            currentNode->setIsTmp(false);

            // Create the parent node if it does not exist
            std::shared_ptr<Node> parentNode;
            if (const auto exitCode = getOrCreateNodeFromPath(moveOp->destinationPath().parent_path(), parentNode);
                exitCode != ExitCode::Ok) {
                LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::getOrCreateNodeFromPath");
                return exitCode;
            }

            // Set new parent
            if (!currentNode->moveTo(parentNode)) {
                LOGW_SYNCPAL_WARN(_logger,
                                  L"Error in Node::setParentNode: " << Node::formatNodeWithParent(currentNode, parentNode));
                return ExitCode::DataError;
            }

            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(
                        _logger,
                        _side << L" update tree: Node '" << SyncName2WStr(currentNode->name()) << L"' (node ID: '"
                              << CommonUtility::s2ws(currentNode->id().has_value() ? *currentNode->id() : std::string()).c_str()
                              << L"', DB ID: '" << (currentNode->idb().has_value() ? *currentNode->idb() : -1)
                              << L"', parent ID: '"
                              << CommonUtility::s2ws(parentNode->id().has_value() ? *parentNode->id() : std::string()).c_str()
                              << L"') inserted. Operation " << moveOp->operationType() << L" inserted in change events.");
            }
        } else {
            // get parentNode
            std::shared_ptr<Node> parentNode;
            if (const auto exitCode = getOrCreateNodeFromPath(moveOp->destinationPath().parent_path(), parentNode);
                exitCode != ExitCode::Ok) {
                LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::getOrCreateNodeFromPath");
                return exitCode;
            }

            // create node
            DbNodeId idb = 0;
            bool found = false;
            if (!_syncDbReadOnlyCache.dbId(_side, moveOp->nodeId(), idb, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
                return ExitCode::DbError;
            }
            if (!found) {
                LOG_SYNCPAL_WARN(_logger, "Node not found for id = " << moveOp->nodeId());
                return ExitCode::DataError;
            }

            const auto newNode = std::make_shared<Node>(
                    idb, _side, moveOp->destinationPath().filename().native(), moveOp->objectType(), OperationType::Move,
                    moveOp->nodeId(), moveOp->createdAt(), moveOp->lastModified(), moveOp->size(),
                    Node::MoveOriginInfos(moveOp->path(), NodeId(moveOriginParentId.value())));

            if (newNode == nullptr) {
                std::cout << "Failed to allocate memory" << std::endl;
                LOG_SYNCPAL_ERROR(_logger, "Failed to allocate memory");
                return ExitCode::SystemError;
            }

            if (!newNode->moveTo(parentNode)) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in Node::setParentNode: " << Node::formatNodeWithParent(newNode, parentNode));
                return ExitCode::DataError;
            }

            if (const auto exitCode = mergeNodeToParentChildren(parentNode, newNode); exitCode != ExitCode::Ok) {
                LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::mergeNodeToParentChildren");
                return exitCode;
            }

            _updateTree->nodes()[*newNode->id()] = newNode;
            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(
                        _logger,
                        _side << L" update tree: Node '" << SyncName2WStr(newNode->name()) << L"' (node ID: '"
                              << CommonUtility::s2ws(newNode->id().has_value() ? *newNode->id() : std::string()).c_str()
                              << L"', DB ID: '" << (newNode->idb().has_value() ? *newNode->idb() : -1) << L"', parent ID: '"
                              << CommonUtility::s2ws(parentNode->id().has_value() ? *parentNode->id() : std::string()).c_str()
                              << L"') inserted. Operation " << moveOp->operationType() << L" inserted in change events.");
            }
        }
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::getOrCreateNodeFromPath(const SyncPath &path, std::shared_ptr<Node> &node) {
    node = nullptr;

    if (path.empty()) {
        node = _updateTree->rootNode();
        return ExitCode::Ok;
    }

    const auto names = CommonUtility::splitSyncPath(path);

    // create intermediate nodes if needed
    std::shared_ptr<Node> tmpNode = _updateTree->rootNode();
    for (const auto &name: names) {
        std::shared_ptr<Node> tmpChildNode = nullptr;
        for (const auto &[_, childNode]: tmpNode->children()) {
            if (childNode->type() == NodeType::Directory && name == childNode->name()) {
                if (childNode->hasChangeEvent(OperationType::Delete)) {
                    continue;
                }
                tmpChildNode = childNode;
                break;
            }
        }

        if (!tmpChildNode) {
            if (const auto exitCode = createTmpNode(tmpChildNode, name, tmpNode); exitCode != ExitCode::Ok) {
                return exitCode;
            }
        }

        tmpNode = tmpChildNode;
    }

    node = tmpNode;

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::createTmpNode(std::shared_ptr<Node> &tmpNode, const SyncName &name,
                                         const std::shared_ptr<Node> parentNode) {
    tmpNode = std::make_shared<Node>(_side, name, NodeType::Directory);

    if (!tmpNode) {
        std::cout << "Failed to allocate memory" << std::endl;
        LOG_SYNCPAL_ERROR(_logger, "Failed to allocate memory");
        return ExitCode::SystemError;
    }

    if (!tmpNode->moveTo(parentNode)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in Node::setParentNode: " << Node::formatNodeWithParent(tmpNode, parentNode));
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::createMissingNodesFromPath(const SyncPath &path, const std::shared_ptr<Node> ancestorNode,
                                                      std::shared_ptr<Node> &parentNode) {
    assert(ancestorNode);

    if (path.empty()) {
        assert(ancestorNode == _updateTree->rootNode());
        parentNode = _updateTree->rootNode();
        return ExitCode::Ok;
    }

    auto ancestorNodePath = ancestorNode->getPath();
    auto isRelative = false;
    auto pathRelativeToAncestor = CommonUtility::relativePath(ancestorNodePath, path, isRelative);
    if (!isRelative) {
        LOGW_SYNCPAL_WARN(_logger, L"Node: " << Utility::formatSyncPath(path) << L" is not relative to ancestor: "
                                             << Utility::formatSyncPath(ancestorNodePath));
        return ExitCode::LogicError;
    }

    const auto names = CommonUtility::splitSyncPath(pathRelativeToAncestor);

    // create intermediate nodes if needed
    std::shared_ptr<Node> tmpNode = ancestorNode;
    for (const auto &name: names) {
        std::shared_ptr<Node> tmpChildNode = nullptr;
        if (const auto exitCode = createTmpNode(tmpChildNode, name, tmpNode); exitCode != ExitCode::Ok) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::createTmpNode: " << Utility::formatSyncName(name)
                                                                                     << L", parent " << Node::formatNode(tmpNode)
                                                                                     << L", code=" << exitCode);
            return exitCode;
        }

        tmpNode = tmpChildNode;
    }

    parentNode = tmpNode;
    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::createMissingNodesForDeletedItem(const SyncPath &path, const SyncPath &createPath,
                                                            std::shared_ptr<Node> &parentNode) {
    parentNode = nullptr;

    LOGW_SYNCPAL_WARN(_logger, L"createMissingNodesForDeletedItem: " << Utility::formatSyncPath(path) << L", create: "
                                                                     << Utility::formatSyncPath(createPath));

    // Search for the nearest ancestor in the update tree
    std::shared_ptr<Node> ancestorNode;
    if (const auto searchExitCode = searchForAncestorNode(createPath, ancestorNode); searchExitCode != ExitCode::Ok) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::searchForAncestorNode: " << Utility::formatSyncPath(createPath)
                                                                                         << L", code=" << searchExitCode);
        return searchExitCode;
    };

    LOGW_SYNCPAL_WARN(_logger, L"createMissingNodesForDeletedItem: " << Node::formatNode(ancestorNode));

    // Determines the new path taking into account the Move operations
    SyncPath newPath;
    if (const auto newPathExitCode = getNewPathAfterMove(path, newPath); newPathExitCode != ExitCode::Ok) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::getNewPathAfterMove: " << Utility::formatSyncPath(path)
                                                                                       << L", code=" << newPathExitCode);
        return newPathExitCode;
    }

    LOGW_SYNCPAL_WARN(_logger, L"createMissingNodesForDeletedItem: " << Utility::formatSyncPath(newPath));

    // Get or create the ancestor nodes in the update tree according to the new path
    if (const auto createExitCode = createMissingNodesFromPath(newPath.parent_path(), ancestorNode, parentNode);
        createExitCode != ExitCode::Ok) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::createMissingNodesFromPath: "
                                           << Utility::formatSyncPath(newPath.parent_path()) << L", ancestor: "
                                           << Node::formatNode(ancestorNode) << L", code=" << createExitCode);
        return createExitCode;
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::createMissingNodesForDeletedItem(const SyncPath &path, std::shared_ptr<Node> &parentNode) {
    return createMissingNodesForDeletedItem(path, path, parentNode);
}

namespace {
[[nodiscard]] std::shared_ptr<Node> getNodeFromDeletedPathRecursively(const std::list<SyncName> &names,
                                                                      const std::shared_ptr<Node> parentNode) {
    for (const auto &[_, childNode]: parentNode->children()) {
        if (names.front() != childNode->name()) continue;
        if (childNode->hasChangeEvent() && !childNode->hasChangeEvent(OperationType::Delete)) continue;

        auto newNames = names;
        newNames.pop_front();
        if (newNames.empty()) {
            return childNode;
        }

        if (childNode->type() == NodeType::Directory) {
            if (const auto node = getNodeFromDeletedPathRecursively(newNames, childNode); node) {
                return node;
            }
            continue;
        }
    }
    return nullptr;
}
} // namespace

std::shared_ptr<Node> UpdateTreeWorker::getNodeFromDeletedPath(const SyncPath &path) {
    if (path.empty()) {
        return _updateTree->rootNode();
    }

    const auto names = CommonUtility::splitSyncPath(path);
    const auto tmpNode = _updateTree->rootNode();
    return getNodeFromDeletedPathRecursively(names, tmpNode);
}

bool UpdateTreeWorker::mergingTempNodeToRealNode(std::shared_ptr<Node> tmpNode, std::shared_ptr<Node> realNode) {
    // merging ids
    if (tmpNode->id().has_value() && !realNode->id().has_value()) {
        // TODO: How is this possible?? Tmp node should NEVER have a valid id and real node should ALWAYS have a valid id
        if (!_updateTree->updateNodeId(realNode, tmpNode->id().value())) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateNodeId");
            return false;
        }
        LOGW_SYNCPAL_DEBUG(_logger, _side << L" update tree: Real node ID updated with tmp node ID. Should never happen...");
    }

    LOGW_SYNCPAL_DEBUG(_logger, _side << L" update tree: Merging tmp node " << CommonUtility::s2ws(tmpNode->id().value())
                                      << L" and real node " << CommonUtility::s2ws(realNode->id().value()) << L" - "
                                      << Utility::formatSyncName(realNode->name()));

    // merging tmpNode's children to realNode
    const auto children = tmpNode->children();
    for (const auto &[__, childNode]: children) {
        if (!childNode->moveTo(realNode)) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in Node::setParentNode: " << Node::formatNodeWithParent(childNode, realNode));
            return false;
        }

        LOGW_SYNCPAL_DEBUG(
                _logger, _side << L" update tree: Node '" << SyncName2WStr(childNode->name()) << L"' (node ID: '"
                               << CommonUtility::s2ws((childNode->id().has_value() ? *childNode->id() : std::string()))
                               << L"') inserted in children list of node '" << SyncName2WStr(tmpNode->name()) << L"' (node ID: '"
                               << CommonUtility::s2ws((tmpNode->id().has_value() ? *tmpNode->id() : std::string())) << L"')");
    }

    tmpNode->detach();
    return true;
}

std::wstring logStr(const std::shared_ptr<Node> node) {
    std::wstringstream logStream;
    const auto nodeParentId = CommonUtility::s2ws(
            node->parentNode() && node->parentNode()->id().has_value() ? node->parentNode()->id().value() : "-1");
    logStream << L" (node ID: '" << CommonUtility::s2ws(node->id().value_or("-1")) << L", node parent ID: " << nodeParentId
              << L"', DB ID: '" << node->idb().value_or(-1) << L"', " << Utility::formatSyncName(node->name()) << L")";
    return logStream.str();
}
static const auto integrityCheckFailureMsg = L" update tree integrity check failed.";

bool UpdateTreeWorker::checkTreeIntegrity() {
    LOG_SYNCPAL_INFO(_logger, _side << " update tree integrity check started");
    for (const auto &[_, node]: _updateTree->nodes()) {
        if (!checkNodeIntegrity(node)) return false;
        // In some cases, the pointer to the parent node might not have been updated correctly and still pointing to a temporary
        // node.

        if (node->parentNode() && !checkNodeIntegrity(node->parentNode())) return false;
        if (!checkOperationTypes(node)) return false;
    }
    return true;
}

bool UpdateTreeWorker::checkNodeIntegrity(const std::shared_ptr<Node> node) {
    if (!node->id().has_value()) throw IntegrityError("checkNodeIntegrity failed");

    const bool tmpFlagIsConsistent =
            (node->isTmp() && CommonUtility::startsWith(*node->id(), "tmp_")) ||
            (!node->isTmp() &&
             !CommonUtility::startsWith(*node->id(), "tmp_")); // Check that the ID is consistent with the "_isTmp" flag

    if (!tmpFlagIsConsistent) throw IntegrityError("checkNodeIntegrity failed");

    const bool hasTempPrefix = node->id().has_value() && CommonUtility::startsWith(node->id().value(), "tmp_");
    if (!node->isValid() || hasTempPrefix) {
        if (node->isTmp() || hasTempPrefix) {
            LOGW_SYNCPAL_WARN(_logger, _side << integrityCheckFailureMsg << L" A temporary node remains in the update tree: "
                                             << logStr(node));

        } else {
            LOGW_SYNCPAL_WARN(_logger,
                              _side << integrityCheckFailureMsg << L" Found a non-temporary node without ID: " << logStr(node));
        }

        sentry::Handler::captureMessage(sentry::Level::Warning, "UpdateTreeWorker::integrityCheck",
                                        "A node without a valid ID remains in the update tree");

        return false;
    }

    return true;
}

bool UpdateTreeWorker::checkOperationTypes(const std::shared_ptr<Node> node) {
    for (const auto type: {OperationType::Create, OperationType::Delete}) {
        if (node->hasChangeEvent(type) && (node->changeEvents() | type) != type) {
            auto typeStr = type == OperationType::Create ? L"Create" : L"Delete";
            LOGW_SYNCPAL_WARN(_logger, _side << integrityCheckFailureMsg << L" " << typeStr
                                             << L"d node has associated operations other than " << typeStr << L" : "
                                             << logStr(node));
            sentry::Handler::captureMessage(sentry::Level::Warning, "UpdateTreeWorker::integrityCheck", "Bad operations types!");
            return false;
        }
    }
    return true;
}

ExitCode UpdateTreeWorker::getNewPathAfterMove(const SyncPath &path, SyncPath &newPath) {
    const auto &itemNames = CommonUtility::splitSyncPath(path);
    std::list<NodeId> nodeIds;

    // Vector ID
    SyncPath tmpPath;

    for (const auto &name: itemNames) {
        tmpPath /= name;
        bool found = false;
        std::optional<NodeId> tmpNodeId{std::nullopt};
        if (!_syncDbReadOnlyCache.id(_side, tmpPath, tmpNodeId, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::id");
            return ExitCode::DbError;
        }
        if (!found || !tmpNodeId.has_value()) {
            LOGW_SYNCPAL_WARN(_logger, L"Node not found for " << Utility::formatSyncPath(tmpPath));
            return ExitCode::DataError;
        }
        (void) nodeIds.emplace_back(*tmpNodeId);
    }

    auto nameIt = itemNames.begin();
    auto nodeIdIt = nodeIds.begin();

    for (; nameIt != itemNames.end() && nodeIdIt != nodeIds.end(); ++nameIt, ++nodeIdIt) {
        if (FSOpPtr op = nullptr; _operationSet->findOp(*nodeIdIt, OperationType::Move, op)) {
            newPath = op->destinationPath();
        } else {
            newPath /= *nameIt;
        }
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::updateNodeWithDb(const std::shared_ptr<Node> parentNode) {
    std::unordered_set<std::shared_ptr<Node>> visitedNodes;
    std::queue<std::shared_ptr<Node>> nodeQueue;
    nodeQueue.push(parentNode);

    while (!nodeQueue.empty()) {
        const auto node = nodeQueue.front();
        nodeQueue.pop();

        if (stopAsked()) {
            return ExitCode::Ok;
        }

        // If node is temporary and merged with a permanent node, its children will be moved to the permanent node, so we need to
        // copy them before merging.
        auto queueChildren = [&nodeQueue](const NodeByIdMap &children) {
            for (const auto &[_, child]: children) {
                nodeQueue.push(child);
            }
        };

        // Get the children of the node before possibly merging it.
        const auto children = node->children();

        if (node->isTmp()) {
            // Merge the node with a permanent one if possible.
            std::shared_ptr<Node> permanentNode = nullptr;
            if (const auto exitCode = tryToMergeTmpNode(node, permanentNode); exitCode != ExitCode::Ok) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::tryToMergeTmpNode for node "
                                                   << Utility::formatSyncName(node->name()));
                return exitCode;
            }

            if (permanentNode) {
                assert(node.use_count() == 1); // The node does not exist anymore in the tree.
                if (visitedNodes.contains(permanentNode)) {
                    // If the permanent node has already been visited, we need to queue the new children.
                    queueChildren(children);
                }
                continue;
            }
        }

        // Update the node with DB data if it exists in the database. For a Create operation there is no data in DB.
        bool childrenMerged = false;
        if (!node->hasChangeEvent(OperationType::Create)) {
            if (node->isTmp()) {
                std::shared_ptr<Node> mergedNode = nullptr;
                if (const auto exitCode = updateTmpNode(node, mergedNode); exitCode != ExitCode::Ok) {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateTmpNode for node "
                                                       << Utility::formatSyncName(node->name()));
                    return exitCode;
                }

                if (mergedNode && visitedNodes.contains(mergedNode)) {
                    // If the merged node has already been visited, we need to queue the new children
                    queueChildren(children);
                    childrenMerged = true;
                }
            }

            // use previous nodeId if it's an Edit from Delete-Create
            if (!node->id().has_value()) {
                LOGW_SYNCPAL_WARN(_logger, L"Failed to retrieve ID for node " << Utility::formatSyncName(node->name()));
                return ExitCode::DataError;
            }

            NodeId usableNodeId = node->id().value();
            if (node->isEditFromDeleteCreate()) {
                if (!node->previousId().has_value()) {
                    LOGW_SYNCPAL_WARN(_logger,
                                      L"Failed to retrieve previousId for node " << Utility::formatSyncName(node->name()));
                    return ExitCode::DataError;
                }
                usableNodeId = node->previousId().value();
            }

            DbNode dbNode;
            bool found = false;
            if (!_syncDbReadOnlyCache.node(_side, usableNodeId, dbNode, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::node");
                return ExitCode::DbError;
            }
            if (!found) {
                LOG_SYNCPAL_WARN(_logger, "Failed to retrieve node for id=" << usableNodeId);
                return ExitCode::DataError;
            }

            // if its dbNodeId is null
            if (!node->idb().has_value() && dbNode.nodeId()) {
                node->setIdb(dbNode.nodeId());
            }

            // if its meta-data is null
            if (!node->createdAt().has_value()) {
                node->setCreatedAt(dbNode.created());
            }
            if (!node->modificationTime().has_value()) {
                node->setModificationTime(_side == ReplicaSide::Local ? dbNode.lastModifiedLocal() : dbNode.lastModifiedRemote());
            }
            if (node->size() == 0) {
                node->setSize(dbNode.size());
            }
        }

        if (!childrenMerged) {
            queueChildren(node->children());
        }

        (void) visitedNodes.insert(node);
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::mergeNodeToParentChildren(std::shared_ptr<Node> parentNode, const std::shared_ptr<Node> node) {
    LOG_IF_FAIL(parentNode)
    LOG_IF_FAIL(node)

    for (auto &child: parentNode->children()) {
        if (child.second->name() == node->name() && child.second->isTmp()) {
            if (!mergingTempNodeToRealNode(child.second, node)) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::mergingTempNodeToRealNode");
                return ExitCode::DataError;
            }

            break;
        }
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::tryToMergeTmpNode(const std::shared_ptr<Node> tmpNode, std::shared_ptr<Node> &permanentNode) {
    assert(tmpNode);
    assert(tmpNode->parentNode());

    permanentNode = nullptr;

    for (const auto &[_, brotherNode]: tmpNode->parentNode()->children()) {
        if (brotherNode == tmpNode || brotherNode->isTmp() || brotherNode->hasChangeEvent(OperationType::Delete)) continue;
        if (brotherNode->name() == tmpNode->name()) {
            // Move tmpNode children to its brother
            const auto children = tmpNode->children();
            for (const auto &[__, childNode]: children) {
                std::shared_ptr<Node> prevChildNode = nullptr;
                if (!childNode->moveTo(brotherNode, prevChildNode)) {
                    LOGW_SYNCPAL_WARN(_logger,
                                      L"Error in Node::setParentNode: " << Node::formatNodeWithParent(childNode, brotherNode));
                    return ExitCode::DataError;
                }

                if (prevChildNode) {
                    if (!_updateTree->deleteNode(prevChildNode)) {
                        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTree::deleteNode: node "
                                                           << Node::formatNodeWithParent(prevChildNode, brotherNode));
                    }
                    _updateTree->insertNode(childNode);
                }

                LOGW_SYNCPAL_DEBUG(
                        _logger,
                        _side << L" update tree: Node '" << SyncName2WStr(childNode->name()) << L"' (node ID: '"
                              << CommonUtility::s2ws((childNode->id().has_value() ? *childNode->id() : std::string()))
                              << L"') inserted in children list of node '" << SyncName2WStr(tmpNode->name()) << L"' (node ID: '"
                              << CommonUtility::s2ws((tmpNode->id().has_value() ? *tmpNode->id() : std::string())) << L"')");
            }

            tmpNode->detach();
            permanentNode = brotherNode;
            break;
        }
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::updateTmpNode(const std::shared_ptr<Node> tmpNode, std::shared_ptr<Node> &mergedNode) {
    assert(tmpNode);

    mergedNode = nullptr;

    // If it's a move, we need the previous path to be able to retrieve database data from path
    SyncPath dbPath;
    if (const auto exitCode = getOriginPath(tmpNode, dbPath); exitCode != ExitCode::Ok) {
        return exitCode;
    }

    std::optional<NodeId> id;
    bool found = false;
    if (!_syncDbReadOnlyCache.id(_side, dbPath, id, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::id");
        return ExitCode::DbError;
    }
    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Node not found in DB for " << Utility::formatSyncPath(dbPath) << L" (Node name: '"
                                                                << SyncName2WStr(tmpNode->name()) << L"') on side" << _side);
        return ExitCode::DataError;
    }
    if (!id) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to retrieve ID for node= " << SyncName2WStr(tmpNode->name()));
        return ExitCode::DataError;
    }

    if (auto it = _updateTree->nodes().find(*id); it != _updateTree->nodes().end()) {
        auto prevNode = it->second;
        if (prevNode && prevNode != tmpNode) {
            // Update children list
            const auto children = prevNode->children();
            for (const auto &[_, childNode]: children) {
                std::shared_ptr<Node> prevChildNode = nullptr;
                if (!childNode->moveTo(tmpNode, prevChildNode)) {
                    LOGW_SYNCPAL_WARN(_logger,
                                      L"Error in Node::setParentNode: " << Node::formatNodeWithParent(prevChildNode, tmpNode));
                    return ExitCode::DataError;
                }

                if (prevChildNode) {
                    if (!_updateTree->deleteNode(prevChildNode)) {
                        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTree::deleteNode: node "
                                                           << Node::formatNodeWithParent(prevChildNode, tmpNode));
                    }
                    _updateTree->insertNode(childNode);
                }

                LOGW_SYNCPAL_DEBUG(
                        _logger,
                        _side << L" update tree: Node '" << SyncName2WStr(childNode->name()) << L"' (node ID: '"
                              << CommonUtility::s2ws((childNode->id().has_value() ? *childNode->id() : std::string()))
                              << L"') inserted in children list of node '" << SyncName2WStr(tmpNode->name()) << L"' (node ID: '"
                              << CommonUtility::s2ws((tmpNode->id().has_value() ? *tmpNode->id() : std::string())) << L"')");
            }

            // Update events
            if (tmpNode->changeEvents() != prevNode->changeEvents()) {
                // if it's a Move event
                if (prevNode->hasChangeEvent(OperationType::Move)) {
                    tmpNode->setName(prevNode->name());
                    tmpNode->setMoveOriginInfos(prevNode->moveOriginInfos());
                }

                // Update change events
                tmpNode->setChangeEvents(prevNode->changeEvents());

                LOGW_SYNCPAL_DEBUG(_logger,
                                   _side << L" update tree: Changed events to '" << prevNode->changeEvents() << L"' for node '"
                                         << SyncName2WStr(tmpNode->name()) << L"' (node ID: '"
                                         << CommonUtility::s2ws((tmpNode->id().has_value() ? *tmpNode->id() : std::string()))
                                         << L"')");
            }

            prevNode->detach();
            mergedNode = prevNode;
        }
    }

    if (!_updateTree->updateNodeId(tmpNode, *id)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTreeWorker::updateNodeId");
        return ExitCode::DataError;
    }

    DbNodeId dbId;
    if (!_syncDbReadOnlyCache.dbId(_side, *id, dbId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
        return ExitCode::DbError;
    }
    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Node not found for ID = " << CommonUtility::s2ws(*id) << L" (Node name: '"
                                                               << SyncName2WStr(tmpNode->name()) << L"', node valid name: '"
                                                               << SyncName2WStr(tmpNode->name()) << L"') on side" << _side);
        return ExitCode::DataError;
    }
    tmpNode->setIdb(dbId);
    tmpNode->setIsTmp(false);

    _updateTree->nodes()[*id] = tmpNode;
    if (ParametersCache::isExtendedLogEnabled()) {
        LOGW_SYNCPAL_DEBUG(_logger,
                           _side << L" update tree: Node '" << SyncName2WStr(tmpNode->name()) << L"' (node ID: '"
                                 << CommonUtility::s2ws((tmpNode->id().has_value() ? *tmpNode->id() : std::string()))
                                 << L"', DB ID: '" << (tmpNode->idb().has_value() ? *tmpNode->idb() : -1) << L"', parent ID: '"
                                 << CommonUtility::s2ws(tmpNode->parentNode()->id().has_value() ? *tmpNode->parentNode()->id()
                                                                                                : std::string())
                                            .c_str()
                                 << L"') updated. Node updated with DB");
    }

    return ExitCode::Ok;
}

ExitCode UpdateTreeWorker::getOriginPath(const std::shared_ptr<Node> node, SyncPath &path) {
    path.clear();

    if (!node) {
        return ExitCode::DataError;
    }

    std::vector<SyncName> names;
    std::shared_ptr<Node> tmpNode = node;
    while (tmpNode && tmpNode->parentNode() != nullptr) {
        if (tmpNode->hasChangeEvent(OperationType::Move)) {
            // Save origin file name
            names.push_back(tmpNode->moveOriginInfos().path().filename());

            // Get origin parent
            DbNode dbNode;
            bool found = false;
            if (!_syncDbReadOnlyCache.node(tmpNode->side(), tmpNode->moveOriginInfos().parentNodeId(), dbNode, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::node");
                return ExitCode::DbError;
            }
            if (!found) {
                LOG_SYNCPAL_WARN(_logger,
                                 "Failed to retrieve node for id=" << (node->id().has_value() ? *node->id() : std::string()));
                return ExitCode::DataError;
            }

            SyncPath localPath;
            SyncPath remotePath;
            if (!_syncDbReadOnlyCache.path(dbNode.nodeId(), localPath, remotePath, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::path");
                return ExitCode::DbError;
            }
            if (!found) {
                LOG_SYNCPAL_WARN(_logger, "Failed to retrieve node path for nodeId=" << dbNode.nodeId());
                return ExitCode::DataError;
            }

            path = _side == ReplicaSide::Local ? localPath : remotePath;
            break;
        } else {
            names.push_back(tmpNode->name());
            tmpNode = tmpNode->parentNode();
        }
    }

    for (std::vector<SyncName>::reverse_iterator nameIt = names.rbegin(); nameIt != names.rend(); ++nameIt) {
        path /= *nameIt;
    }

    return ExitCode::Ok;
}

} // namespace KDC
