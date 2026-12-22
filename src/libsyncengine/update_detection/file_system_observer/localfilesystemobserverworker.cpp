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

#include "localfilesystemobserverworker.h"
#include "requests/parameterscache.h"
#include "requests/exclusiontemplatecache.h"
#include "snapshot/snapshotitem.h"
#include "utility/timerutility.h"

#include "libcommon/utility/utility.h"
#include "libcommon/log/sentry/ptraces.h"

#include "libcommonserver/io/filestat.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/io/cachedirectory.h"
#include "libcommonserver/utility/utility.h"

#include <log4cplus/loggingmacros.h>

#include <array>
#include <filesystem>

namespace KDC {

static const int64_t waitForUpdateDelay = 1000; // 1sec
static const int64_t waitForUpdateDelayExtended = waitForUpdateDelay * 5; // 5sec, for slow-writing extensions

static constexpr std::array<std::string_view, 11> slowWritingExtensions = {".psd", ".psb", ".ai",  ".indd",   ".blend", ".dwg",
                                                                           ".dxf", ".pln", ".pla", ".prproj", ".aep"};

LocalFileSystemObserverWorker::LocalFileSystemObserverWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name,
                                                             const std::string &shortName) :
    FileSystemObserverWorker(syncPal, name, shortName, ReplicaSide::Local),
    _rootFolder(syncPal->localPath()) {}

LocalFileSystemObserverWorker::~LocalFileSystemObserverWorker() {
    LOG_SYNCPAL_DEBUG(_logger, "~LocalFileSystemObserverWorker");
}

void LocalFileSystemObserverWorker::start() {
    //    _checksumWorker = std::unique_ptr<ContentChecksumWorker>(new ContentChecksumWorker(_syncPal, "Content Checksum", "COCH",
    //    _liveSnapshot)); _checksumWorker->start();

    FileSystemObserverWorker::start();

    _folderWatcher->start();
}

void LocalFileSystemObserverWorker::stop() {
    _folderWatcher->stop();

    FileSystemObserverWorker::stop();

    //    _checksumWorker->stop();
    //    _checksumWorker->waitForExit();
}

ExitInfo LocalFileSystemObserverWorker::handleDeleteOp(const SyncPath &absolutePath, const SyncPath &relativePath,
                                                       bool &itemRemovedFromLocalSnapshot) {
    itemRemovedFromLocalSnapshot = false;

    // Check if `absolutePath` indicates an existing item that was already added to the local snapshot with the same nodeId.
    NodeId prevNodeId;

    if (const auto exitInfo = _liveSnapshot.getItemId(relativePath, prevNodeId); exitInfo) {
        // An item has been found with the same path.
        NodeId otherNodeId;
        bool itemExistsWithSameNodeId = false;
        if (auto checkError = IoError::Success;
            IoHelper::checkIfPathExistsWithSameNodeId(absolutePath, prevNodeId, itemExistsWithSameNodeId, otherNodeId, checkError,
                                                      IoHelper::PathCheckOption::Insensitive) &&
            !itemExistsWithSameNodeId) {
            if (!_liveSnapshot.removeItem(prevNodeId)) {
                LOGW_SYNCPAL_WARN(_logger, L"Failed to remove item from local snapshot: "
                                                   << Utility::formatSyncPath(absolutePath) << L" ("
                                                   << CommonUtility::s2ws(prevNodeId) << L")");
                return ExitCode::DataError;
            }

            itemRemovedFromLocalSnapshot = true;

            LOGW_SYNCPAL_DEBUG(_logger, L"Item removed from local snapshot: " << Utility::formatSyncPath(absolutePath) << L" ("
                                                                              << CommonUtility::s2ws(prevNodeId) << L")");
            return ExitCode::Ok;
        }
    } else {
        if (exitInfo.cause() == ExitCause::NotFound) return ExitCode::Ok;

        LOGW_SYNCPAL_WARN(_logger,
                          L"Error in Snapshot::getItemId: " << Utility::formatSyncPath(relativePath) << L" : " << exitInfo);
        return exitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo LocalFileSystemObserverWorker::processDetectedChanges(const std::list<std::pair<SyncPath, OperationType>> &changes) {
    const std::scoped_lock lock(_recursiveMutex);

    if (!_liveSnapshot.isValid()) return ExitCode::Ok;

    auto tmpChanges = changes;
    for (auto changeIt = tmpChanges.begin(); changeIt != tmpChanges.end(); ++changeIt) {
        const auto [path, opTypeFromOS] = std::move(*changeIt);

        if (stopAsked()) {
            _pendingFileEvents.clear();
            break;
        }

        const SyncPath absolutePath = path.native();
        auto isRelative = false;
        const SyncPath relativePath = CommonUtility::relativePath(_syncPal->localPath(), absolutePath, isRelative);

        if (!isRelative) {
            // Ignore events on the sync folder itself, or paths that are not under the sync folder
            continue;
        }

        if (CommonUtility::isSubDir(CacheDirectory::name(), relativePath)) {
            // Ignore events on the cache folder content
            continue;
        }

        sentry::pTraces::scoped::LFSOChangeDetected perfMonitor(syncDbId());
        // Raise flag _updating in order to wait 1sec without local changes before starting the sync
        setUpdateFlagValue(true);
        _needUpdateTimerStart = std::chrono::steady_clock::now();

        const std::string ext = CommonUtility::toLower(absolutePath.extension().string());
        if (std::find(slowWritingExtensions.begin(), slowWritingExtensions.end(), ext) != slowWritingExtensions.end()) {
            _useExtendedDelay = true;
        }

        _syncPal->removeItemFromTmpBlacklist(relativePath);

        if (opTypeFromOS == OperationType::Delete) {
            bool itemRemovedFromLocalSnapshot = false;
            if (const auto deleteOpExitInfo = handleDeleteOp(absolutePath, relativePath, itemRemovedFromLocalSnapshot);
                !deleteOpExitInfo)
                return deleteOpExitInfo;

            if (itemRemovedFromLocalSnapshot) continue;
        }

        // Get item FileStat
        FileStat fileStat;
        auto ioError = IoError::Success;
        if (!IoHelper::getFileStat(
                    absolutePath, &fileStat, ioError,
                    IoHelper::PathCheckOption::Sensitive)) { // Sensitive existence check is needed for MOVE operation
            LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::getFileStat: " << Utility::formatIoError(absolutePath, ioError));
            if (ioError == IoError::FileOrDirectoryCorrupted) {
                sendAccessUnknownError(relativePath, ioError);
                continue;
            }
            return ExitCode::SystemError;
        }

        if (ioError != IoError::Success) {
            LOGW_SYNCPAL_DEBUG(_logger,
                               L"IoHelper::getFileStat returned an IO error: " << Utility::formatIoError(absolutePath, ioError));
            if (const auto exitInfo = handleIoError(relativePath, ioError); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger,
                                  L"Error in handleIoError: " << Utility::formatSyncPath(absolutePath) << L" : " << exitInfo);
                return exitInfo;
            }
            continue;
        }

        NodeId nodeId = std::to_string(fileStat.inode);

        // Determines if the item is a link
        ItemType itemType;
        if (auto result = IoHelper::getItemTypeAndProcessIoError(absolutePath, itemType);
            !result || itemType.ioError != IoError::Success) {
            if (!result) {
                sendAccessUnknownError(relativePath, itemType.ioError);
                continue;
            }

            if (const auto exitInfo = handleIoError(relativePath, itemType.ioError); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger,
                                  L"Error in handleIoError: " << Utility::formatSyncPath(absolutePath) << L" : " << exitInfo);
                return exitInfo;
            }
            continue;
        }


        const auto nodeType = itemType.nodeType; // The actual type of the item, even if it is a link (e.g. a symlink to a
                                                 // directory will have NodeType::File).
        const auto isLink = itemType.linkType != LinkType::None;

        // Check if the item is excluded by a file exclusion rule
        if (bool isWarning = false; ExclusionTemplateCache::instance()->isExcluded(relativePath, isWarning)) {
            if (isWarning) {
                const Error error(_syncPal->syncDbId(), "", nodeId, nodeType, relativePath, ConflictType::None,
                                  InconsistencyType::None, CancelType::ExcludedByTemplate);
                _syncPal->addError(error);
            }

            // Check if the item exists in the liveSnapshot
            NodeId itemId;
            if (const auto exitInfo = _liveSnapshot.getItemId(relativePath, itemId); exitInfo) {
                // Remove it from liveSnapshot
                if (!_liveSnapshot.removeItem(itemId)) {
                    LOGW_SYNCPAL_WARN(_logger, L"Failed to remove item: " << Utility::formatSyncPath(absolutePath) << L" ("
                                                                          << CommonUtility::s2ws(itemId) << L")");
                    return ExitCode::DataError;
                }

                LOGW_SYNCPAL_DEBUG(_logger, L"Item removed from local snapshot: " << Utility::formatSyncPath(absolutePath)
                                                                                  << L" (" << CommonUtility::s2ws(itemId)
                                                                                  << L")");
            } else {
                if (exitInfo.cause() == ExitCause::NotFound) {
                    // OK, just continue
                } else {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in Snapshot::getItemId: " << Utility::formatSyncPath(relativePath)
                                                                                 << L" : " << exitInfo);
                    return exitInfo;
                }
            }

            LOGW_SYNCPAL_DEBUG(_logger, L"Item not processed because it is excluded: " << Utility::formatSyncPath(absolutePath));

            _syncPal->vfs()->exclude(absolutePath);
            continue;
        }

        if (opTypeFromOS == OperationType::Edit || opTypeFromOS == OperationType::Rights) {
            // Filter out hydration/dehydration
            if (_liveSnapshot.size(nodeId) == fileStat.size && _liveSnapshot.lastModified(nodeId) == fileStat.modificationTime &&
                _liveSnapshot.createdAt(nodeId) == fileStat.creationTime) {
#if defined(KD_WINDOWS)
                VfsStatus vfsStatus;
                if (ExitInfo exitInfo = _syncPal->vfs()->status(absolutePath, vfsStatus); !exitInfo) {
                    LOGW_SYNCPAL_WARN(_logger,
                                      L"Error in vfsStatus: " << Utility::formatSyncPath(absolutePath) << L" : " << exitInfo);
                    return ExitCode::DataError;
                }

                if (vfsStatus.isPlaceholder) {
                    const PinState pinState = _syncPal->vfs()->pinState(absolutePath);
                    if ((vfsStatus.isHydrated && pinState == PinState::OnlineOnly) ||
                        (!vfsStatus.isHydrated && pinState == PinState::AlwaysLocal)) {
                        // Change status in order to start hydration/dehydration
                        // TODO : FileSystemObserver should not change file status, it should only monitor file system
                        if (!_syncPal->vfs()->fileStatusChanged(absolutePath, SyncFileStatus::Syncing)) {
                            LOGW_SYNCPAL_WARN(_logger, L"Error in SyncPal::vfsFileStatusChanged: "
                                                               << Utility::formatSyncPath(absolutePath));
                            return ExitCode::DataError;
                        }
                    }
                }

#else
                if (ParametersCache::isExtendedLogEnabled()) {
                    LOGW_SYNCPAL_DEBUG(_logger, L"Ignoring spurious edit notification on file: "
                                                        << Utility::formatSyncPath(absolutePath) << L" ("
                                                        << CommonUtility::s2ws(nodeId) << L")");
                }
#endif

                continue;
            }
        }

        // Get parent node ID
        NodeId parentNodeId;
        if (relativePath.has_filename() && !relativePath.has_parent_path()) {
            parentNodeId = *_syncPal->syncDb()->rootNode().nodeIdLocal();
        } else {
            const auto parentPath = absolutePath.parent_path();
            if (!IoHelper::getNodeId(parentPath, parentNodeId)) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::getNodeId for " << Utility::formatSyncPath(parentPath));
                continue;
            }
        }

        if (const bool itemExistsInSnapshot = _liveSnapshot.exists(nodeId); !itemExistsInSnapshot) {
            if (opTypeFromOS == OperationType::Delete) {
                // The node ID of the deleted item is different from `nodeId`. The latter is the identifier of an item with
                // the same path as the deleted item and that exists on the file system at the time of the last check. This
                // situation happens for instance if a file is deleted while another file with the same path is created
                // shortly afterward. Typically, editors of the MS suite (xlsx, docx) or Adobe suite (pdf) perform a
                // Delete-followed-by-Create operation during a single edit.
                NodeId itemId;
                if (const auto exitInfo = _liveSnapshot.getItemId(relativePath, itemId); !exitInfo) {
                    if (exitInfo.cause() == ExitCause::NotFound) {
                        // The file does not exist anymore, ignore it
                        continue;
                    }

                    LOGW_SYNCPAL_WARN(_logger, L"Error in Snapshot::getItemId: " << Utility::formatSyncPath(relativePath)
                                                                                 << L" : " << exitInfo);
                    return exitInfo;
                }

                if (!_liveSnapshot.removeItem(itemId)) {
                    LOGW_SYNCPAL_WARN(_logger, L"Failed to remove item from local snapshot: "
                                                       << Utility::formatSyncPath(absolutePath) << L" ("
                                                       << CommonUtility::s2ws(itemId) << L")");
                    return ExitCode::DataError;
                }

                LOGW_SYNCPAL_DEBUG(_logger, L"Item removed from local snapshot: " << Utility::formatSyncPath(absolutePath)
                                                                                  << L" (" << CommonUtility::s2ws(itemId)
                                                                                  << L")");

                continue;
            }

            NodeId previousItemId;
            if (const auto exitInfo = _liveSnapshot.getItemId(relativePath, previousItemId); exitInfo) {
                // If an item with the same path already exists, remove it from snapshot because its ID might have changed
                // (i.e. the file has been downloaded in the tmp folder then moved to override the existing one). The item
                // will be inserted below anyway.
                if (!previousItemId.empty()) {
                    if (!_liveSnapshot.removeItem(previousItemId)) {
                        LOGW_SYNCPAL_WARN(_logger, L"Failed to remove item from local snapshot: "
                                                           << Utility::formatSyncPath(absolutePath) << L" ("
                                                           << CommonUtility::s2ws(previousItemId) << L")");
                        return ExitCode::DataError;
                    }

                    LOGW_SYNCPAL_DEBUG(_logger, L"Item removed from local snapshot: "
                                                        << Utility::formatSyncPath(absolutePath) << L" ("
                                                        << CommonUtility::s2ws(previousItemId) << L")");
                }
            } else {
                if (exitInfo.cause() == ExitCause::NotFound) {
                    // OK, just continue
                } else {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in Snapshot::getItemId: " << Utility::formatSyncPath(relativePath)
                                                                                 << L" : " << exitInfo);
                    return exitInfo;
                }
            }

            // This can be either Create, Move or Edit operation
            SnapshotItem item(nodeId, parentNodeId, absolutePath.filename().native(), fileStat.creationTime,
                              fileStat.modificationTime, nodeType, fileStat.size, isLink, true, true);

            if (!_liveSnapshot.updateItem(item)) {
                LOGW_SYNCPAL_WARN(_logger, L"Failed to insert item: " << Utility::formatSyncPath(absolutePath) << L" ("
                                                                      << CommonUtility::s2ws(nodeId) << L")");
                return ExitCode::DataError;
            }

            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(_logger, L"Item inserted in local snapshot: " << Utility::formatSyncPath(absolutePath) << L" ("
                                                                                 << CommonUtility::s2ws(nodeId) << L") at "
                                                                                 << fileStat.modificationTime);

                //                if (nodeType == NodeType::File) {
                //                    if (canComputeChecksum(absolutePath)) {
                //                        // Start asynchronous checkum generation
                //                        _checksumWorker->computeChecksum(nodeId, absolutePath);
                //                    }
                //                }
            }

            if (nodeType == NodeType::Directory) {
                // A new directory must be explored
                // NB: When a directory is moved while staying inside the sync directory, it is deleted & added to the
                // snapshot
                if (absolutePath.native().length() > CommonUtility::maxPathLength()) {
                    LOGW_SYNCPAL_WARN(_logger, L"Ignore item: " << Utility::formatSyncPath(absolutePath) << L" because size > "
                                                                << CommonUtility::maxPathLength());
                    continue;
                }

                if (const auto exitInfo = exploreDir(absolutePath, true); !exitInfo) {
                    // Error while exploring directory, we need to invalidate the liveSnapshot
                    LOGW_SYNCPAL_WARN(_logger, L"Error in LocalFileSystemObserverWorker::exploreDir for "
                                                       << Utility::formatSyncPath(absolutePath) << L" " << exitInfo);
                    return exitInfo;
                }
            }

            continue;
        }

#if defined(KD_MACOS)
        if (fileStat.modificationTime > _liveSnapshot.lastModified(nodeId)) {
            // This is an edit operation
            if (_syncPal->vfsMode() == VirtualFileMode::Mac) {
                // Exclude spurious operations (for example setIcon)
                bool valid = true;
                if (const auto exitCode = isEditValid(nodeId, absolutePath, fileStat.modificationTime, fileStat.size, valid);
                    exitCode != ExitCode::Ok) {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in LocalFileSystemObserverWorker::isEditValid code=" << exitCode);
                    return exitCode;
                }

                if (!valid) {
                    continue;
                }
            }
        }
#endif

        // Update liveSnapshot
        NodeId removedNodeId;
        if (_liveSnapshot.updateItem(SnapshotItem(nodeId, parentNodeId, absolutePath.filename().native(), fileStat.creationTime,
                                                  fileStat.modificationTime, nodeType, fileStat.size, isLink, true, true),
                                     removedNodeId)) {
            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(_logger, L"Item: " << Utility::formatSyncPath(absolutePath) << L" ("
                                                      << CommonUtility::s2ws(nodeId) << L") updated in local snapshot at "
                                                      << fileStat.modificationTime);
            }

            if (nodeType == NodeType::File) {
                //                if (canComputeChecksum(absolutePath)) {
                //                    // Start asynchronous checkum generation
                //                    _checksumWorker->computeChecksum(nodeId, absolutePath);
                //                }
            }

            if (!removedNodeId.empty()) {
                SyncPath removedPath;
                bool found = false;
                if (!_syncPal->syncDb()->path(ReplicaSide::Local, removedNodeId, removedPath, found)) {
                    LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::path");
                    return ExitCode::DbError;
                }
                if (found) {
                    // The update operation can lead to the replacement of an existing item in the snapshot (for example when
                    // a file is replaced by another one with the same name). If the removed item is still in the DB, we raise
                    // a Move operation to force the update of the snapshot.
                    LOGW_SYNCPAL_DEBUG(_logger, L"Raise a Move operation for item: "
                                                        << Utility::formatSyncPath(removedPath) << L" ("
                                                        << CommonUtility::s2ws(removedNodeId) << L")");
                    (void) tmpChanges.emplace_back(_syncPal->localPath() / removedPath, OperationType::Move);
                }
            }
        } else {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to update item: " << Utility::formatSyncPath(absolutePath) << L" ("
                                                                  << CommonUtility::s2ws(nodeId) << L")");
            return ExitCode::DataError;
        }
    }

    return ExitCode::Ok;
}


ExitInfo LocalFileSystemObserverWorker::changesDetected(const std::list<std::pair<SyncPath, OperationType>> &changes) {
    const std::scoped_lock lock(_recursiveMutex);

    // Warning: OperationType retrieved from FSEvent (macOS) seems to be unreliable in some cases. One event might contain
    // several operations. Only Delete event seems to be 100% reliable Move event from outside the synced dir to inside it
    // will be considered by the OS as move while must be considered by the synchronizer as Create.
    if (!_liveSnapshot.isValid()) {
        // Snapshot generation is ongoing, queue the events and process them later
        _pendingFileEvents.insert(_pendingFileEvents.end(), changes.begin(), changes.end());
        return ExitCode::Ok;
    }

    return processDetectedChanges(changes);
}

void LocalFileSystemObserverWorker::forceUpdate() {
    FileSystemObserverWorker::forceUpdate();
    _needUpdateTimerStart = std::chrono::steady_clock::now();
}

void LocalFileSystemObserverWorker::execute() {
    ExitInfo exitInfo = ExitCode::Ok;
    LOG_SYNCPAL_DEBUG(_logger, "Worker started: name=" << name());

    // Sync loop
    for (;;) {
        if (checkStopCondition(exitInfo)) break;

        // We never pause this thread
        if (!_liveSnapshot.isValid()) {
            exitInfo = generateInitialSnapshot();
            if (!exitInfo) {
                LOG_SYNCPAL_DEBUG(_logger, "Error in generateInitialSnapshot: " << exitInfo);
                break;
            }
        }

        if (checkAndClearUpdateDelay(exitInfo)) break;

        if (initializing()) setInitFlagValue(false);

        Utility::msleep(LOOP_EXEC_SLEEP_PERIOD);
    }
    LOG_SYNCPAL_DEBUG(_logger, "Worker stopped: name=" << name());
    setExitCause(exitInfo.cause());
    setDone(exitInfo.code());
}

bool LocalFileSystemObserverWorker::checkStopCondition(ExitInfo &exitInfo) {
    if (stopAsked()) {
        exitInfo = ExitCode::Ok;
        invalidateSnapshot();
        return true;
    }

    exitInfo = _syncPal->isRootFolderValid();
    if (!exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in isRootFolderValid: " << exitInfo);
        invalidateSnapshot();
        return true;
    }

    exitInfo = _folderWatcher->exitInfo();
    if (!exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in FolderWatcher: " << _folderWatcher->exitInfo());
        invalidateSnapshot();
        return true;
    }

    return false;
}

bool LocalFileSystemObserverWorker::checkAndClearUpdateDelay(ExitInfo &exitInfo) {
    std::chrono::steady_clock::time_point needUpdateTimerStart;
    bool updating_ = false;
    bool useExtendedDelay = false;

    {
        const std::scoped_lock lock(_recursiveMutex);
        updating_ = updating();
        useExtendedDelay = _useExtendedDelay;
        needUpdateTimerStart = _needUpdateTimerStart;
    }

    if (!updating_) return false;

    // Wait 1 sec after the last update or 5 if the file has a slow-writing extension, before starting the sync
    const auto diff_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - needUpdateTimerStart);
    const auto activeDelay = useExtendedDelay ? waitForUpdateDelayExtended : waitForUpdateDelay;
    if (diff_ms.count() <= activeDelay) return false;

    exitInfo = _syncPal->isRootFolderValid();
    if (!exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in isRootFolderValid: " << exitInfo);
        invalidateSnapshot();
        return true;
    }

    {
        const std::scoped_lock lock(_recursiveMutex);
        setUpdateFlagValue(false);
        _useExtendedDelay = false;
    }
    return false;
}

ExitInfo LocalFileSystemObserverWorker::generateInitialSnapshot() {
    LOG_SYNCPAL_INFO(_logger, "Starting local snapshot generation");
    const TimerUtility timer;
    auto perfMonitor = sentry::pTraces::scoped::LFSOGenerateInitialSnapshot(syncDbId());

    {
        const std::scoped_lock lock(_mutex);
        _liveSnapshot.init();
        _restartOngoingSnapshotGeneration.store(false);
    }
    setUpdateFlagValue(true);

    {
        const std::scoped_lock lock(_recursiveMutex);
        _pendingFileEvents.clear();
    }

    const auto exitInfo = exploreDir(_rootFolder);
    if (!exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Local snapshot generation failed after: " << timer.elapsed<DoubleSeconds>().count()
                                                                             << "s: " << exitInfo);
        setUpdateFlagValue(false);
        return exitInfo;
    }

    if (stopAsked()) {
        LOG_SYNCPAL_INFO(_logger, "Local snapshot generation stopped after: " << timer.elapsed<DoubleSeconds>().count() << "s");
        setUpdateFlagValue(false);
        return ExitCode::Ok;
    }

    if (!publishSnapshotIfNotRestarted()) {
        LOG_SYNCPAL_INFO(_logger, "Local snapshot generation discarded after: " << timer.elapsed<DoubleSeconds>().count() << "s");
        setUpdateFlagValue(false);
        return ExitCode::Ok;
    }

    LOG_SYNCPAL_INFO(_logger, "Local snapshot generated in: " << timer.elapsed<DoubleSeconds>().count() << "s for "
                                                              << _liveSnapshot.nbItems() << " items");

    perfMonitor.stop();

    return processPendingFileEvents();
}

ExitInfo LocalFileSystemObserverWorker::processPendingFileEvents() {
    const std::scoped_lock lock(_recursiveMutex);
    ExitInfo exitInfo = ExitCode::Ok;
    if (!_pendingFileEvents.empty()) {
        LOG_SYNCPAL_DEBUG(_logger, "Processing pending file events");
        exitInfo = processDetectedChanges(_pendingFileEvents);
        if (!exitInfo) {
            LOG_SYNCPAL_WARN(_logger, "Error in LocalFileSystemObserverWorker::changesDetected: " << exitInfo);
        }
        _pendingFileEvents.clear();
        LOG_SYNCPAL_DEBUG(_logger, "Pending file events processed");
    }

    setUpdateFlagValue(false);
    return exitInfo;
}

bool LocalFileSystemObserverWorker::canComputeChecksum(const SyncPath &absolutePath) {
    VfsStatus vfsStatus;
    if (const auto exitInfo = _syncPal->vfs()->status(absolutePath, vfsStatus); !exitInfo) {
        LOGW_WARN(_logger, L"Error in vfsStatus: " << Utility::formatSyncPath(absolutePath) << L" : " << exitInfo);
        return exitInfo;
    }

    return !vfsStatus.isPlaceholder || (vfsStatus.isHydrated && !vfsStatus.isSyncing);
}

#if defined(KD_MACOS)

ExitCode LocalFileSystemObserverWorker::isEditValid(const NodeId &nodeId, const SyncPath &path, SyncTime lastModifiedLocal,
                                                    int64_t sizeLocal, bool &valid) const {
    // If the item is a dehydrated placeholder, only metadata update are possible
    VfsStatus vfsStatus;
    if (!_syncPal->vfs()->status(path.native(), vfsStatus)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncPal::vfsStatus");
        return ExitCode::SystemError;
    }

    if (vfsStatus.isPlaceholder && !vfsStatus.isHydrated) {
        // Check if the local Edit is caused by the current sync (i.e. check in syncOps)
        const auto relativePath = CommonUtility::relativePath(_syncPal->localPath(), path);
        if (_syncPal->_syncOps->isLocalEditCausedBySync(nodeId, _syncPal->localPath(), relativePath, lastModifiedLocal,
                                                        sizeLocal)) {
            valid = true;
            return ExitCode::Ok;
        }

        // There is no sync in progress or the Edit does not correspond to a sync operation
        // If the date of the file on disk does not match the date in the DB, it is an invalid operation
        DbNodeId dbNodeId = 0;
        bool found = false;
        if (!_syncPal->syncDb()->dbId(ReplicaSide::Local, nodeId, dbNodeId, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
            return ExitCode::DbError;
        }
        if (!found) {
            LOGW_SYNCPAL_WARN(_logger, L"Node not found in node table for nodeId=" << CommonUtility::s2ws(nodeId));
            return ExitCode::DataError;
        }

        DbNode dbNode;
        if (!_syncPal->syncDb()->node(dbNodeId, dbNode, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::node");
            return ExitCode::DbError;
        }
        if (!found) {
            LOGW_SYNCPAL_WARN(_logger, L"Node not found in node table: nodeId=" << CommonUtility::s2ws(nodeId));
            return ExitCode::DataError;
        }

        auto lastModifiedRemote = dbNode.lastModifiedRemote();
        valid = (!lastModifiedRemote || *lastModifiedRemote == lastModifiedLocal);
    } else {
        valid = true;
    }

    return ExitCode::Ok;
}

#endif

void LocalFileSystemObserverWorker::sendAccessDeniedError(const SyncPath &relativePath) {
    if (ExclusionTemplateCache::instance()->isExcluded(relativePath)) {
        return;
    }
    if (const auto exitInfo = _syncPal->handleAccessDeniedItem(relativePath, true); !exitInfo) {
        // Do nothing, can happen if the sync is restarting
    }
}

void LocalFileSystemObserverWorker::sendAccessUnknownError(const SyncPath &relativePath, const IoError ioError) {
    if (ExclusionTemplateCache::instance()->isExcluded(relativePath)) {
        return;
    }
    const auto cause = ioError == IoError::FileOrDirectoryCorrupted ? ExitCause::FileOrDirectoryCorrupted : ExitCause::Unknown;
    if (const auto exitInfo = _syncPal->handleAccessUnknownErrorItem(relativePath, true, cause); !exitInfo) {
        // Do nothing, can happen if the sync is restarting
    }
}

ExitInfo LocalFileSystemObserverWorker::handleIoError(const SyncPath &relativePath, IoError ioError) {
    if (ioError == IoError::AccessDenied) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Item misses search permission: " << Utility::formatSyncPath(relativePath));
        sendAccessDeniedError(relativePath);
    } else if (ioError == IoError::NoSuchFileOrDirectory) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(relativePath));
        NodeId itemId;
        auto option = IoHelper::PathCheckOption::Sensitive;
#if defined(KD_MACOS)
        // On macOS, for a move to trash event, the file path "frequently" arrives in NFD normalization
        // On an APFS or HFS+ partition, it is not possible to have duplicates except for encoding, so we compare the
        // normalized names.
        if (CommonUtility::isAPFS(_syncPal->localPath()) || CommonUtility::isHFS(_syncPal->localPath())) {
            option = IoHelper::PathCheckOption::Insensitive;
        }
#endif
        if (const auto exitInfo = _liveSnapshot.getItemId(relativePath, itemId, option); !exitInfo) {
            if (exitInfo.cause() == ExitCause::NotFound) {
                // The file does not exist anymore, ignore it
                return ExitCode::Ok;
            }
            LOGW_SYNCPAL_WARN(_logger,
                              L"Error in Snapshot::getItemId: " << Utility::formatSyncPath(relativePath) << L" : " << exitInfo);
            return exitInfo;
        }

        if (!_liveSnapshot.removeItem(itemId)) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to remove item: " << Utility::formatSyncPath(relativePath) << L" ("
                                                                  << CommonUtility::s2ws(itemId) << L")");
            return ExitCode::DataError;
        }

        LOGW_SYNCPAL_DEBUG(_logger, L"Item removed from local snapshot: " << Utility::formatSyncPath(relativePath) << L" ("
                                                                          << CommonUtility::s2ws(itemId) << L")");
    } else {
        LOGW_SYNCPAL_WARN(_logger, L"IO error on item: " << Utility::formatIoError(relativePath, ioError));
        return ExitCode::SystemError;
    }

    return ExitCode::Ok;
}

ExitInfo LocalFileSystemObserverWorker::exploreDir(const SyncPath &absoluteParentDirPath, bool fromChangeDetected) {
    // Check if root dir exists
    ItemType itemType;
    if (auto result = IoHelper::getItemTypeAndProcessIoError(absoluteParentDirPath, itemType);
        !result || itemType.ioError != IoError::Success) {
        if (!result) {
            return ExitCode::SystemError;
        }

        if (itemType.ioError == IoError::NoSuchFileOrDirectory) {
            return {ExitCode::SystemError, Utility::exitCauseFromInaccessibleSyncDirectory(absoluteParentDirPath)};
        } else if (itemType.ioError == IoError::AccessDenied) {
            return {ExitCode::SystemError, ExitCause::SyncDirAccessError};
        } else {
            return ExitCode::SystemError;
        }
    }

    if (itemType.linkType != LinkType::None) {
        return ExitCode::Ok;
    }

    // Process all files
    auto ioError = IoError::Success;
    DirectoryEntry entry;
    IoHelper::DirectoryIterator dirIt;
    if (!IoHelper::getRecursiveDirectoryIterator(absoluteParentDirPath, ioError, dirIt, false)) {
        assert(ioError != IoError::Success && "Unexpected IoHelper::getDirectoryIterator return value.");
        LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::getDirectoryIterator: Local "
                                           << Utility::formatIoError(absoluteParentDirPath, ioError));
        if (ioError == IoError::AccessDenied) {
            return {ExitCode::SystemError, ExitCause::SyncDirAccessError};
        }
        return {ExitCode::SystemError, Utility::exitCauseFromInaccessibleSyncDirectory(absoluteParentDirPath)};
    }

    bool endOfDirectory = false;
    sentry::pTraces::counterScoped::LFSOExploreItem perfMonitor(fromChangeDetected, syncDbId());
    while (dirIt.next(entry, endOfDirectory, ioError) && !endOfDirectory) {
        perfMonitor.start();

        if (ParametersCache::isExtendedLogEnabled()) {
            LOGW_SYNCPAL_DEBUG(_logger, L"Item: " << Utility::formatSyncPath(entry.path()) << L" found");
        }

        if (stopAsked() || _restartOngoingSnapshotGeneration.load()) {
            return ExitCode::Ok;
        }

        const auto &absolutePath = entry.path();
        const auto relativePath = CommonUtility::relativePath(_syncPal->localPath(), absolutePath);

        if (auto result = IoHelper::getItemTypeAndProcessIoError(absolutePath, itemType);
            !result || itemType.ioError != IoError::Success) {
            if (!result) {
                dirIt.disableRecursionPending();
                sendAccessUnknownError(relativePath, itemType.ioError);
                continue;
            }

            switch (itemType.ioError) {
                case IoError::AccessDenied:
                    dirIt.disableRecursionPending();
                    sendAccessDeniedError(relativePath);
                    break;
                case IoError::NoSuchFileOrDirectory:
                default:
                    dirIt.disableRecursionPending();
                    continue;
            }
        }

        if (auto result = IoHelper::getItemTypeAndProcessIoError(absolutePath, itemType);
            !result || itemType.ioError != IoError::Success) {
            if (!result) {
                dirIt.disableRecursionPending();
                sendAccessUnknownError(relativePath, itemType.ioError);
                continue;
            }

            switch (itemType.ioError) {
                case IoError::AccessDenied:
                    dirIt.disableRecursionPending();
                    sendAccessDeniedError(relativePath);
                    break;
                case IoError::NoSuchFileOrDirectory:
                default:
                    dirIt.disableRecursionPending();
                    continue;
            }
        }

        bool toExclude = false;
        const bool isLink = itemType.linkType != LinkType::None;

        // Check if the directory entry is managed
        bool isManaged = false;
        auto entryIoError = IoError::Success;
        if (!Utility::checkIfDirEntryIsManaged(entry, isManaged, entryIoError, itemType)) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in Utility::checkIfDirEntryIsManaged: "
                                               << Utility::formatIoError(absoluteParentDirPath, entryIoError));
            dirIt.disableRecursionPending();
            continue;
        }
        if (entryIoError == IoError::NoSuchFileOrDirectory) {
            LOGW_SYNCPAL_DEBUG(_logger, L"Directory entry does not exist anymore: "
                                                << Utility::formatIoError(absoluteParentDirPath, entryIoError));
            dirIt.disableRecursionPending();
            continue;
        }
        if (entryIoError == IoError::AccessDenied) {
            LOGW_SYNCPAL_DEBUG(_logger, L"Directory misses search permission: "
                                                << Utility::formatIoError(absoluteParentDirPath, entryIoError));
            dirIt.disableRecursionPending();
            sendAccessDeniedError(relativePath);
            continue;
        }

        if (!isManaged) {
            LOGW_SYNCPAL_DEBUG(_logger, L"Directory entry is not managed: " << Utility::formatSyncPath(absolutePath));
            toExclude = true;
        }

        if (!toExclude) {
            // Check template exclusion
            if (ExclusionTemplateCache::instance()->isExcluded(relativePath)) {
                LOGW_SYNCPAL_INFO(_logger,
                                  L"Item: " << Utility::formatSyncPath(absolutePath) << L" rejected because it is excluded");
                toExclude = true;
            }
        }

        NodeId nodeId;
        FileStat fileStat;
        if (!toExclude) {
            if (!IoHelper::getFileStat(absolutePath, &fileStat, entryIoError, IoHelper::PathCheckOption::Insensitive)) {
                LOGW_SYNCPAL_DEBUG(_logger,
                                   L"Error in IoHelper::getFileStat: " << Utility::formatIoError(absolutePath, entryIoError));
                dirIt.disableRecursionPending();
                continue;
            }

            if (entryIoError == IoError::NoSuchFileOrDirectory) {
                LOGW_SYNCPAL_DEBUG(_logger, L"Directory entry does not exist anymore: " << Utility::formatSyncPath(absolutePath));
                dirIt.disableRecursionPending();
                continue;
            } else if (entryIoError == IoError::AccessDenied) {
                LOGW_SYNCPAL_INFO(_logger,
                                  L"Item: " << Utility::formatSyncPath(absolutePath) << L" rejected because access is denied");
                sendAccessDeniedError(relativePath);
                toExclude = true;
            }
            nodeId = std::to_string(fileStat.inode);
        }

        if (toExclude) {
            dirIt.disableRecursionPending();
            continue;
        }

        // Get parent folder id
        NodeId parentNodeId;
        if (relativePath.has_filename() && !relativePath.has_parent_path()) {
            parentNodeId = *_syncPal->syncDb()->rootNode().nodeIdLocal();
        } else {
            if (const auto exitInfo = _liveSnapshot.getItemId(relativePath.parent_path(), parentNodeId); !exitInfo) {
                if (exitInfo.cause() == ExitCause::NotFound) {
                    FileStat parentFileStat;
                    if (!IoHelper::getFileStat(absolutePath.parent_path(), &parentFileStat, entryIoError,
                                               IoHelper::PathCheckOption::Insensitive)) {
                        LOGW_WARN(_logger, L"Error in IoHelper::getFileStat: "
                                                   << Utility::formatIoError(absolutePath.parent_path(), entryIoError));
                        dirIt.disableRecursionPending();
                        continue;
                    }

                    if (entryIoError == IoError::NoSuchFileOrDirectory) {
                        LOGW_SYNCPAL_DEBUG(_logger, L"Directory doesn't exist anymore: "
                                                            << Utility::formatSyncPath(absolutePath.parent_path()));
                        dirIt.disableRecursionPending();
                        continue;
                    } else if (entryIoError == IoError::AccessDenied) {
                        LOGW_SYNCPAL_DEBUG(_logger, L"Directory misses search permission: "
                                                            << Utility::formatSyncPath(absolutePath.parent_path()));
                        dirIt.disableRecursionPending();
                        sendAccessDeniedError(relativePath);
                        continue;
                    }
                    parentNodeId = std::to_string(parentFileStat.inode);
                } else {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in Snapshot::getItemId: "
                                                       << Utility::formatSyncPath(relativePath.parent_path()) << L" : "
                                                       << exitInfo);
                    return exitInfo;
                }
            }
        }

        const SnapshotItem item(nodeId, parentNodeId, absolutePath.filename().native(), fileStat.creationTime,
                                fileStat.modificationTime, itemType.nodeType, fileStat.size, isLink, true, true);
        if (_liveSnapshot.updateItem(item)) {
            if (ParametersCache::isExtendedLogEnabled()) {
                LOGW_SYNCPAL_DEBUG(_logger, L"Item inserted in local snapshot: "
                                                    << Utility::formatSyncPath(absolutePath) << L" inode:"
                                                    << CommonUtility::s2ws(nodeId) << L" parent inode:"
                                                    << CommonUtility::s2ws(parentNodeId) << L" createdAt:"
                                                    << fileStat.creationTime << L" modificationTime:" << fileStat.modificationTime
                                                    << L" isDir:" << (itemType.nodeType == NodeType::Directory) << L" size:"
                                                    << fileStat.size << L" isLink:" << isLink);
            }
        } else {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to insert item: " << Utility::formatSyncPath(absolutePath.filename())
                                                                  << L" into local snapshot.");
        }
    }

    ExitInfo res = ExitCode::Ok;
    if (ioError != IoError::Success) {
        LOGW_SYNCPAL_WARN(Log::instance()->getLogger(), L"Error iterating directory with IoHelper::DirectoryIterator: "
                                                                << Utility::formatIoError(absoluteParentDirPath, ioError));
        res = IoHelper::toExitInfo(ioError);
    }

    if (!res) {
        _syncPal->addError(Error(_syncPal->syncDbId(), "", "", itemType.nodeType,
                                 CommonUtility::relativePath(_syncPal->localPath(), entry.path()), ConflictType::None,
                                 InconsistencyType::None, CancelType::None, "", res.code(), res.cause()));
    }
    return res;
}

} // namespace KDC
