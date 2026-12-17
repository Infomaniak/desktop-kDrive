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

#include "remotefilesystemobserverworker.h"
#include "jobs/syncjobmanager.h"
#include "syncpal/tmpblacklistmanager.h"

#include "jobs/network/jobexceptions.h"

#include "jobs/network/kDrive_API/apitranslator.h"
#include "jobs/network/kDrive_API/listing/continuefilelistwithcursorjob.h"
#include "jobs/network/kDrive_API/getfilessharedwithmejob.h"
#include "jobs/network/kDrive_API/listing/longpolljob.h"
#include "jobs/network/kDrive_API/getfileinfojob.h"
#include "libcommon/log/sentry/ptraces.h"
#include "libcommon/utility/utility.h"
#include "libcommon/utility/exponentialbackoff.h"
#include "libcommonserver/utility/utility.h"
#include "requests/syncnodecache.h"
#include "requests/parameterscache.h"
#include "requests/exclusiontemplatecache.h"
#include "libcommonserver/utility/jsonparserutility.h"

#if defined(KD_MACOS)
#include "utility/utility.h"
#endif

#include "utility/timerutility.h"


#include <log4cplus/loggingmacros.h>

#include <Poco/JSON/Object.h>
#include <Poco/JSON/Array.h>
#include <Poco/Dynamic/Var.h>

namespace KDC {

// Cursor validity window: listing cursors older than this many days will not be reused
static constexpr int32_t CURSOR_VALIDITY_DAYS = 3;

RemoteFileSystemObserverWorker::RemoteFileSystemObserverWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name,
                                                               const std::string &shortName) :
    FileSystemObserverWorker(syncPal, name, shortName, ReplicaSide::Remote),
    _driveDbId(syncPal->driveDbId()) {}

RemoteFileSystemObserverWorker::~RemoteFileSystemObserverWorker() {
    LOG_SYNCPAL_DEBUG(_logger, "~RemoteFileSystemObserverWorker");
}


void RemoteFileSystemObserverWorker::abortAndClearLongPollJob(std::shared_ptr<LongPollJob> &longPollJob) {
    if (longPollJob) longPollJob->abort();
    longPollJob = nullptr;
}

ExitInfo RemoteFileSystemObserverWorker::updateLongPollJob(const RemoteNodeId &remoteDirId,
                                                           std::shared_ptr<LongPollJob> &longPollJob) {
    if (stopAsked() || initializing() || updating()) {
        abortAndClearLongPollJob(longPollJob);

        return ExitCode::Ok;
    }

    if (longPollJob && !SyncJobManagerSingleton::instance()->isJobFinished(longPollJob->jobId())) return ExitCode::Ok;

    bool hasChanges = false;
    if (const auto exitInfo = checkIfRemoteDirHasChanges(remoteDirId, ForcedUpdate::None, longPollJob, hasChanges); !exitInfo)
        return exitInfo;

    if (hasChanges) return ExitCode::Ok;

    // The long poll job has finished and no changes were detected: we can start a new long poll job for the watched
    // folder.
    longPollJob = nullptr;
    if (const auto exitInfo = createLongPollJob(remoteDirId, longPollJob); !exitInfo) return exitInfo;

    SyncJobManagerSingleton::instance()->queueAsyncJob(longPollJob, Poco::Thread::PRIO_LOW);

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::checkIfRemoteDirHasChanges(const RemoteNodeId &remoteDirId,
                                                                    const ForcedUpdate updateFlag,
                                                                    const std::shared_ptr<LongPollJob> &longPollJob,
                                                                    bool &hasChanges) {
    hasChanges = false;

    if (updateFlag == ForcedUpdate::Asked) {
        hasChanges = true;

        return ExitCode::Ok;
    }

    if (!longPollJob) {
        hasChanges = false;

        return ExitCode::Ok;
    }

    if (!SyncJobManagerSingleton::instance()->isJobFinished(longPollJob->jobId())) return ExitCode::Ok;

    const std::string dataMessage = "for driveDbId=" + std::to_string(_driveDbId) + ", remoteDirId=" + remoteDirId +
                                    " and cursor=" + longPollJob->cursor();
    if (!longPollJob->exitInfo()) {
        LOG_SYNCPAL_WARN(_logger, "Error in LongPollJob: " << longPollJob->exitInfo() << dataMessage);

        if (longPollJob->exitInfo() == ExitInfo(ExitCode::NetworkError, ExitCause::NetworkTimeout))
            _syncPal->addError(Error(_syncPal->syncDbId(), ERR_ID, longPollJob->exitInfo()));

        if (longPollJob->exitInfo() == ExitInfo(ExitCode::BackError, ExitCause::HttpErr)) {
            invalidateSnapshot();
            (void) clearSyncFolderListingCursor();
        }

        return longPollJob->exitInfo();
    }

    Poco::JSON::Object::Ptr resObj = longPollJob->jsonRes();
    if (!resObj) {
        LOG_SYNCPAL_DEBUG(_logger, "(Long poll) No JSON response. Notify changes request failed " << dataMessage);
        return {ExitCode::BackError, ExitCause::MissingReplyData};
    }

    if (!JsonParserUtility::extractValue(resObj, changesKey, hasChanges)) {
        LOG_SYNCPAL_DEBUG(_logger, "(Long poll) The key for changes is missing in JSON response. Notify changes request failed "
                                           << dataMessage);
        return {ExitCode::BackError, ExitCause::MissingReplyData};
    }

    return ExitCode::Ok;
}


ExitInfo RemoteFileSystemObserverWorker::processEvents(const RemoteNodeId &remoteDirId,
                                                       std::shared_ptr<LongPollJob> &longPollJob) {
    const ForcedUpdate updateFlag = initializing() || updating() ? ForcedUpdate::Asked : ForcedUpdate::None;

    bool hasChanges = false;
    if (const auto exitInfo = checkIfRemoteDirHasChanges(remoteDirId, updateFlag, longPollJob, hasChanges); !exitInfo)
        return exitInfo;
    if (hasChanges) {
        longPollJob = nullptr;
        if (const auto exitInfo = processEvents(remoteDirId); !exitInfo) {
            LOG_SYNCPAL_DEBUG(_logger, "Error in processEvents: remoteDirId=" << remoteDirId << ", ExitInfo: " << exitInfo);

            return exitInfo;
        }
    }

    setUpdateFlagValue(false); // A reset is required if the update has been forced by the Executor.

    return ExitCode::Ok;
}

void RemoteFileSystemObserverWorker::execute() {
    LOG_SYNCPAL_DEBUG(_logger, "Worker started: name=" << name());

    ExitInfo exitInfo = ExitCode::Ok;
    ApiTranslator::clearSharedCache(_syncPal->userDbId(), _syncPal->driveId());
    {
        const std::scoped_lock lock(_listingSyncFolderCursorCacheMutex);
        _listingSyncFolderCursorCache.reset();
    }

    // Check if the current remote snapshot can be reused (i.e. if it is still valid and if the listing cursors are not too old).
    // If not, invalidate it and clear all the listing cursors from the database.
    exitInfo = checkIfRemoteSnapshotCanBeReused();
    if (!exitInfo) {
        LOG_SYNCPAL_DEBUG(_logger, "Error in checkIfRemoteSnapshotCanBeReused: " << exitInfo);
        setExitCause(exitInfo.cause());
        setDone(exitInfo.code());

        return;
    }

    std::shared_ptr<LongPollJob> longPollJob;

    // We never pause this thread, but we stop it as soon as the synchronization leaves its Idle state, or if stop is asked.
    // The Remote File System Observer worker is restarted when the synchronization reaches the Done state.
    for (;;) {
        if (stopAsked()) {
            exitInfo = ExitCode::Ok;
            break;
        }

        if (!_liveSnapshot.isValid()) {
            // A rebuild clears blacklist entries that the current sync pass may still need.
            if (const auto step = _syncPal->step(); step != SyncStep::Idle && step != SyncStep::None) {
                Utility::msleep(LOOP_EXEC_SLEEP_PERIOD);
                continue;
            }
            _listingContinueBackoff.reset();
            exitInfo = generateInitialSnapshot();
            if (!exitInfo) {
                LOG_SYNCPAL_DEBUG(_logger, "Error in generateInitialSnapshot: " << exitInfo);
                break;
            }
        }

        RemoteNodeId watchedFolderRemoteId;
        exitInfo = getWatchedFolderRemoteId(watchedFolderRemoteId);
        if (!exitInfo) {
            LOG_SYNCPAL_DEBUG(_logger, "Error in getWatchedFolderRemoteId: " << exitInfo);
            break;
        }

        exitInfo = updateLongPollJob(watchedFolderRemoteId, longPollJob);
        if (!exitInfo) break;

        if (stopAsked()) {
            exitInfo = ExitCode::Ok;
            tryToInvalidateSnapshot();
            break;
        }

        exitInfo = processEvents(watchedFolderRemoteId, longPollJob);
        if (!exitInfo) break;

        setInitFlagValue(false);

        Utility::msleep(LOOP_EXEC_SLEEP_PERIOD);
    }

    LOG_SYNCPAL_DEBUG(_logger, "Worker stopped: name=" << name());
    abortAndClearLongPollJob(longPollJob);
    setExitCause(exitInfo.cause());
    setDone(exitInfo.code());
}


ExitInfo RemoteFileSystemObserverWorker::checkIfValidListingSyncFolderCursorExists(bool &validListingCursorsExist) const {
    validListingCursorsExist = false;

    CursorData cursorData;
    if (const auto exitInfo = getSyncFolderListingCursor(cursorData); !exitInfo) {
        LOG_SYNCPAL_DEBUG(_logger, "Error in RemoteFileSystemObserverWorker::getSyncFolderListingCursor: " << exitInfo);

        return exitInfo;
    }

    if (cursorData == CursorData{}) {
        LOG_SYNCPAL_DEBUG(_logger, "No valid listing cursor for the watched folder.");

        return ExitCode::Ok;
    }

    const auto timeStamp = cursorData.timestamp;
    const auto days = std::chrono::days(CURSOR_VALIDITY_DAYS);
    if (const SyncTime offset = std::chrono::duration_cast<std::chrono::seconds>(days).count();
        CommonUtility::getCurrentSyncTime() > timeStamp + offset) {
        LOG_SYNCPAL_DEBUG(_logger, "Listing cursor is too old. Timestamp: " << timeStamp);

        return ExitCode::Ok;
    }

    validListingCursorsExist = true;

    return ExitCode::Ok;
}

void RemoteFileSystemObserverWorker::forceUpdate() {
    FileSystemObserverWorker::forceUpdate();
    _listingContinueBackoff.reset();
}

ExitInfo RemoteFileSystemObserverWorker::handleRemoteSnapshotValidity(bool &remoteSnapshotCanBeReused) {
    remoteSnapshotCanBeReused = false;

    if (!_liveSnapshot.isValid()) return ExitCode::Ok;

    if (const auto exitInfo = checkIfValidListingSyncFolderCursorExists(remoteSnapshotCanBeReused); !exitInfo) {
        LOG_SYNCPAL_DEBUG(_logger, "Error in checkIfValidListingCursorsExist: " << exitInfo);

        return exitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::checkIfRemoteSnapshotCanBeReused() {
    const auto clearRemoteSnapshotData = [this]() {
        LOG_SYNCPAL_DEBUG(_logger, "No valid remote snapshot backup exists. Clearing all listing cursors from database.");
        (void) clearSyncFolderListingCursor();
        invalidateSnapshot();
    };

    // Retrieve the list of blacklisted folders (folders excluded by the user).
    bool backListHasChanged = false;
    if (const auto exitInfo = setBlackList(backListHasChanged); !exitInfo) return exitInfo;

    bool remoteSnapshotCanBeReused = !backListHasChanged;
    if (!backListHasChanged) {
        if (const auto exitInfo = handleRemoteSnapshotValidity(remoteSnapshotCanBeReused);
            !exitInfo || !remoteSnapshotCanBeReused) {
            clearRemoteSnapshotData();

            if (!exitInfo) return exitInfo;
        }
    }

    if (remoteSnapshotCanBeReused) {
        LOG_SYNCPAL_DEBUG(_logger, "A valid remote snapshot backup exists. No need to generate a new one.");

        return ExitCode::Ok;
    }

    LOG_SYNCPAL_DEBUG(_logger, "No valid remote snapshot backup exists. Clearing all listing cursors from database.");

    (void) clearSyncFolderListingCursor();
    invalidateSnapshot();

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::generateInitialSnapshot() {
    LOG_SYNCPAL_INFO(_logger, "Starting remote snapshot generation.");
    _liveSnapshot.init();
    _syncPal->clearTmpBlacklist(TmpBlacklistManager::TmpBlacklistClearPolicy::IncludeNoAutoExpire);

    const auto start = std::chrono::steady_clock::now();
    sentry::pTraces::scoped::RFSOGenerateInitialSnapshot perfMonitor(syncDbId());

    countListingRequests();

    setUpdateFlagValue(true);
    _liveSnapshot.setValid(true); // Allows to detect invalidation during the snapshot generation (e.g. if the user changes the
                                  // exclusion template).
    ExitInfo exitInfo = initWithCursor();

    const auto end = std::chrono::steady_clock::now();
    const std::chrono::duration<double> elapsedSeconds = end - start;

    if (exitInfo && !stopAsked()) {
        LOG_SYNCPAL_INFO(_logger, "Remote snapshot generated in: " << elapsedSeconds.count() << "s for "
                                                                   << _liveSnapshot.nbItems() << " items");
        perfMonitor.stop();
    } else {
        LOG_SYNCPAL_WARN(_logger, "Remote snapshot generation stopped or failed after: " << elapsedSeconds.count() << "s");
        invalidateSnapshot();

        switch (exitInfo.code()) {
            case ExitCode::NetworkError:
                _syncPal->addError(Error(ERR_ID, exitInfo));
                break;
            case ExitCode::LogicError:
            case ExitCode::InvalidSync:
                _syncPal->addError(Error(_syncPal->syncDbId(), shortName(), exitInfo));
                break;
            default:
                break;
        }
    }

    setUpdateFlagValue(false);

    return exitInfo;
}

ExitInfo RemoteFileSystemObserverWorker::processListingContinueResponse(const RemoteNodeId &remoteDirId,
                                                                        std::shared_ptr<ContinueFileListWithCursorJob> &job,
                                                                        CursorData &cursorData, bool &hasMore) {
    Poco::JSON::Object::Ptr resObj = job->jsonRes();
    if (!resObj) {
        LOG_SYNCPAL_WARN(_logger, "Continue cursor listing request failed for drive: " << std::to_string(_driveDbId).c_str()
                                                                                       << " and cursor: " << cursorData.cursor);
        return ExitCode::BackError;
    }

    Poco::JSON::Object::Ptr dataObj = resObj->getObject(dataKey);
    if (!dataObj) return {ExitCode::BackError, ExitCause::MissingReplyData};

    Cursor cursor;
    if (!JsonParserUtility::extractValue(resObj, cursorKey, cursor)) return {ExitCode::BackError, ExitCause::MissingReplyData};

    if (cursor != cursorData.cursor) {
        cursorData = CursorData{cursor, CommonUtility::now()};
        LOG_SYNCPAL_DEBUG(_logger, "Listing cursor for remoteDirId=" << remoteDirId << " updated: " << cursorData.cursor);
    }

    if (!JsonParserUtility::extractValue(resObj, hasMoreKey, hasMore)) return {ExitCode::BackError, ExitCause::MissingReplyData};

    // Look for new actions
    if (const auto exitInfo = processActions(dataObj->getArray(actionsKey), dataObj->getArray(actionsFilesKey)); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::processActions: " << exitInfo);
        invalidateSnapshot();

        return exitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::runListingContinueJob(const RemoteNodeId &remoteDirId,
                                                               std::shared_ptr<ContinueFileListWithCursorJob> &job,
                                                               const CursorData &cursorData) {
    if (cursorData.cursor.empty()) {
        LOG_SYNCPAL_WARN(_logger, "Cursor is empty for driveDbId=" << _driveDbId << " and remoteDirId=" << remoteDirId
                                                                   << ", invalidating remote snapshot.");
        invalidateSnapshot();

        return ExitCode::DataError;
    }

    try {
        job = std::make_shared<ContinueFileListWithCursorJob>(_driveDbId, remoteDirId, cursorData.cursor, blackList());
    } catch (const JobException &e) {
        LOG_SYNCPAL_WARN(_logger, "Error in ContinueFileListWithCursorJob::ContinueFileListWithCursorJob for driveDbId="
                                          << _driveDbId << ", error=" << e.what());
        return exception2ExitCode(e);
    }

    job->setScope(Scope::Sync);

    if (const auto exitInfo = job->runSynchronously(); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in ContinuousCursorListingJob::runSynchronously: " << exitInfo);

        return exitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::updateSharedFolderItem() {
    const SyncPath sharedFolderName = ApiTranslator::v3SpecialFolderNames.at(SpecialRemoteFolder::Shared);

    // Early exit for advanced sync with a non-root folder different from 'Shared': the 'Shared' folder is not synchronized in
    // this case, so we don't need to add it.
    if (syncIsAdvancedWithNonRootFolder() && rootFolderRemoteName() != sharedFolderName) return ExitCode::Ok;

    bool sharedFolderIsEmpty = false;
    if (const auto exitInfo = checkIfSharedFolderIsEmpty(sharedFolderIsEmpty); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::checkIfSharedFolderIsEmpty: " << exitInfo);

        return exitInfo;
    }

    RemoteNodeId sharedFolderRemoteId;
    const auto getItemIdExitInfo = _liveSnapshot.getItemId(sharedFolderName, sharedFolderRemoteId);
    if (!getItemIdExitInfo && getItemIdExitInfo != ExitInfo{ExitCode::DataError, ExitCause::NotFound}) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::getItemId for Shared folder: " << getItemIdExitInfo);

        return getItemIdExitInfo;
    }

    // Identify the case of an advanced sync with a non-root folder that is not the 'Shared' folder: in this case, we don't need
    // to add it.
    if (syncIsAdvancedWithNonRootFolder() && rootFolderRemoteId() != sharedFolderRemoteId) return ExitCode::Ok;

    bool sharedFolderIsExcluded = false;
    if (bool isWarning = false; ExclusionTemplateCache::instance()->isExcluded(sharedFolderName, isWarning)) {
        sharedFolderIsExcluded = true;
    }

    const bool sharedFolderShouldBeAddedToSnapshot = !getItemIdExitInfo && !sharedFolderIsEmpty && !sharedFolderIsExcluded;
    const bool sharedFolderShouldBeRemovedFromSnapshot = getItemIdExitInfo && (sharedFolderIsEmpty || sharedFolderIsExcluded);
    if (sharedFolderShouldBeAddedToSnapshot) { // 'Shared' folder does not exist in the snapshot, has some content and is not
                                               // excluded. We need to add it.
        RemoteSnapshotItem sharedFolderSnapshotItem;
        if (const auto exitInfo = ApiTranslator::getSharedFolderSnapshotItem(_syncPal->userDbId(), _syncPal->driveId(),
                                                                             sharedFolderSnapshotItem);
            !exitInfo)
            return exitInfo;

        (void) _liveSnapshot.updateItem(sharedFolderSnapshotItem);

    } else if (sharedFolderShouldBeRemovedFromSnapshot) { // 'Shared' folder exists in the snapshot, but it is now empty or
                                                          // excluded. We need to remove it.

        if (sharedFolderRemoteId.empty()) return ExitCode::LogicError;

        (void) _liveSnapshot.removeItem(sharedFolderRemoteId);
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::mainProcessingTask(const RemoteNodeId &remoteDirId, CursorData &cursorData,
                                                            bool &hasMore) {
    if (stopAsked()) return ExitCode::Ok;

    std::shared_ptr<ContinueFileListWithCursorJob> job = nullptr;
    if (const auto exitInfo = runListingContinueJob(remoteDirId, job, cursorData); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::runListingContinueJob: " << exitInfo);

        return exitInfo;
    }

    if (const auto exitInfo = processListingContinueResponse(remoteDirId, job, cursorData, hasMore); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::processListingContinueResponse: " << exitInfo);

        return exitInfo;
    }

    // Check if the 'Shared' folder needs to be added or removed from the snapshot.
    // An empty 'Shared' folder is not synchronized to avoid creating an empty 'Shared' folder in the local replica when the
    // user has no shared files.
    if (const auto exitInfo = updateSharedFolderItem(); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::updateSharedFolderItem: " << exitInfo);

        return exitInfo;
    }

    // Save the most recently used listing cursor now that the current page of `listing/continue` response has been fully
    // processed.
    if (const auto exitInfo = setSyncFolderListingCursor(cursorData); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::setSyncFolderListingCursor: " << exitInfo);
        tryToInvalidateSnapshot();

        return exitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::processEvents(const RemoteNodeId &remoteDirId) {
    assert(!remoteDirId.empty() && "Unexpected empty remote node ID.");

    if (stopAsked()) return ExitCode::Ok;

    // Get the most recently used listing cursor.
    CursorData cursorData;
    if (const auto exitInfo = getSyncFolderListingCursor(cursorData); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::getSyncFolderListingCursor: " << exitInfo);

        return exitInfo;
    }

    // Retrieve changes from the remote drive using the most recently used listing cursor. The `listing/continue` request may
    // return multiple pages of results, so we loop until all pages have been processed or until a maximum page count is reached.
    ExitInfo exitInfo = ExitCode::Ok;
    bool hasMore = true;
    constexpr Count maxListingPageCount = 100000; // To detect and avoid potential infinite loop.
    Count pageCount = 1;

    setUpdateFlagValue(true);

    while (!_listingContinueBackoff.waitUntilCanProceed(std::chrono::seconds(1))) {
        if (stopAsked()) return ExitCode::Ok;
    }

    while (hasMore && pageCount < maxListingPageCount) {
        if (stopAsked()) return ExitCode::Ok;

        hasMore = false;

        exitInfo = mainProcessingTask(remoteDirId, cursorData, hasMore);
        if (!exitInfo) {
            LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::mainProcessingTask: " << exitInfo);
            break;
        }

        ++pageCount;
    }

    setUpdateFlagValue(false);

    // Stop instead of treating a truncated or non-progressing listing as complete.
    if (hasMore && pageCount >= maxListingPageCount) {
        LOG_SYNCPAL_WARN(_logger, "Reached maximum listing page count ("
                                          << maxListingPageCount << ") for remoteDirId=" << remoteDirId
                                          << ". This may indicate excessive pagination or an issue with cursor progression.");
        invalidateSnapshot();
        return ExitCode::DataError;
    }

    if (!exitInfo) {
        // Clear the cursor if the listing request is invalid to avoid being stuck with a broken cursor.
        if (exitInfo == ExitInfo{ExitCode::BackError, ExitCause::HttpErr}) {
            invalidateSnapshot();
            (void) clearSyncFolderListingCursor();
        }
        return exitInfo;
    }

    return exitInfo;
}

bool RemoteFileSystemObserverWorker::syncIsAdvancedWithNonRootFolder() const {
    return _syncPal->isAdvancedSync() && ApiTranslator::v2RootFolderRemoteId() != rootFolderRemoteId();
}

ExitInfo RemoteFileSystemObserverWorker::initWithCursor() {
    if (stopAsked()) return ExitCode::Ok;

    RemoteNodeId watchedFolderRemoteId;
    if (const auto exitInfo = getWatchedFolderRemoteId(watchedFolderRemoteId); !exitInfo) {
        LOG_SYNCPAL_DEBUG(_logger, "Error in getWatchedFolderRemoteId: " << exitInfo);

        return exitInfo;
    }

    if (const auto exitInfo = getItemsInRemoteDir(watchedFolderRemoteId, CursorPersistence::Save); !exitInfo) return exitInfo;

    // Integrity check: remove orphan items from the remote snapshot.
    if (const auto exitInfo = deleteOrphans(); !exitInfo) return exitInfo;

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::exploreDirectory(const RemoteNodeId &nodeId) {
    const auto exitInfo = getItemsInRemoteDir(nodeId, CursorPersistence::None);

    // Directory exploration is done while processing the response of a continue listing request.
    // If this worker is stopped while processing the response, we need to invalidate the snapshot to avoid inconsistencies.
    if (stopAsked()) invalidateSnapshot();

    return exitInfo;
}

ExitInfo RemoteFileSystemObserverWorker::exploreDirectoryForListing(const NodeId &nodeId) {
    const auto exitInfo = exploreDirectory(nodeId);
    if (exitInfo != ExitInfo{ExitCode::BackError, ExitCause::NotFound}) return exitInfo;

    LOGW_SYNCPAL_WARN(_logger, L"Item not found during directory exploration triggered by a listing continue event for "
                                       << Utility::formatSyncName(_liveSnapshot.name(nodeId)) << L" ("
                                       << CommonUtility::s2ws(nodeId) << L")");
    return removeItemFromSnapshot(nodeId);
}

ExitInfo RemoteFileSystemObserverWorker::insertItemInRemoteSnapshot(const RemoteSnapshotItem &item, SyncNameSet &existingFiles) {
    // The "Private" folder of the v3 API is translated into the root folder of the remote drive: it is already represented
    // by the root item of the snapshot and must not be inserted into the snapshot.
    if (item.id() == _liveSnapshot.rootFolderId()) return ExitCode::Ok;

    // Do not synchronize the Shared folder (drive scope) if it is empty. This is to avoid creating an empty Shared folder in
    // the local replica when the user has actually no shared files.
    if (item.name() == ApiTranslator::v3SpecialFolderNames.at(SpecialRemoteFolder::Shared) &&
        item.parentId() == ApiTranslator::v2RootFolderRemoteId()) {
        bool sharedIsEmtpy = false;
        if (const auto exitInfo = checkIfSharedFolderIsEmpty(sharedIsEmtpy); !exitInfo || sharedIsEmtpy) return exitInfo;
    }

    if (bool isWarning = false; ExclusionTemplateCache::instance()->isExcluded(item.name(), isWarning)) {
        return ExitCode::Ok;
    }

    // Check unsupported characters
    if (const auto exitInfo = checkForUnsupportedCharacters(item.name(), item.id(), item.type()); !exitInfo) {
        if (exitInfo.cause() == ExitCause::TmpDirAccessError) return exitInfo;

        return ExitCode::Ok;
    }

    if (const auto &[_, inserted] = existingFiles.insert(Str2SyncName(item.parentId()) + item.name()); !inserted) {
        // An item with the exact same name already exists in the
        // parent folder.
        LOGW_SYNCPAL_DEBUG(_logger, L"Item with " << Utility::formatSyncName(item.name()) << L" already exists in directory with "
                                                  << Utility::formatSyncName(_liveSnapshot.name(item.parentId())));

        bool ignore = false;
        SyncPath path;
        (void) _liveSnapshot.path(item.parentId(), path, ignore);
        path /= item.name();

        Error err(_syncPal->syncDbId(), "", item.id(), NodeType::Directory, path, ConflictType::None, InconsistencyType::None,
                  CancelType::TmpBlacklisted);
        _syncPal->addError(err);

        return ExitCode::Ok;
    }

    // If the parent of an item is a file, we have an inconsistency in the remote snapshot. We will ignore this item.
    auto logAndSendSentryEvent = [this](const SnapshotItem &ignoredItem) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Item \"" << SyncName2WStr(ignoredItem.name()) << L"\" has a parent that is a file ("
                                               << CommonUtility::s2ws(ignoredItem.parentId()) << L"). Ignoring it.");
        sentry::Handler::captureMessage(sentry::Level::Error, "Parent is not a directory",
                                        "ID: " + ignoredItem.id() + ", parent ID: " + ignoredItem.parentId());
    };

    if (_liveSnapshot.type(item.parentId()) == NodeType::File) {
        logAndSendSentryEvent(item);
        return ExitCode::Ok;
    }

    if (_liveSnapshot.updateItem(item) && ParametersCache::isExtendedLogEnabled()) {
        assert(!item.name().empty());
        LOGW_SYNCPAL_DEBUG(_logger, L"Item inserted in remote snapshot: name:"
                                            << Utility::quotedSyncName(item.name()) << L", inode:"
                                            << CommonUtility::s2ws(item.id()) << L", parent inode:"
                                            << CommonUtility::s2ws(item.parentId()) << L", createdAt:" << item.createdAt()
                                            << L", modtime:" << item.lastModified() << L", isDir:"
                                            << (item.type() == NodeType::Directory) << L", size:" << item.size() << L", isLink:"
                                            << item.isLink());
    }

    if (item.type() == NodeType::File) {
        for (const auto &childItem: item.children()) {
            logAndSendSentryEvent(*childItem);
            (void) _liveSnapshot.removeItem(childItem->id());
        }
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::handleRemoteSnapshotItem(
        const RemoteSnapshotItem &item, SyncNameSet &existingFiles, ParsingIterationState &iterationState,
        sentry::pTraces::counterScoped::RFSOExploreItem &itemHandlingMonitor, std::vector<RemoteSnapshotItem> &ignoredItems) {
    if (iterationState.ignore) {
        // The fields of an ignored item are parsed before the ignore check, so that it can be reported once the reply
        // has been entirely parsed. An item must never be reported on the basis of an incomplete reply: the last record
        // of a reply truncated by a network error looks like a corrupted record, although the item it refers to is
        // usually a regular one.
        if (!item.id().empty() && !item.name().empty()) ignoredItems.push_back(item);
        return ExitCode::Ok;
    }

    if (iterationState.eof) return ExitCode::Ok;

    itemHandlingMonitor.start();

    ++iterationState.itemCount;
    if (iterationState.error) {
        LOG_SYNCPAL_WARN(_logger, "Logic error: failed to parse CSV reply.");

        return {ExitCode::LogicError, ExitCause::FullListParsingError};
    }

    if (stopAsked()) return ExitCode::Ok;

    return insertItemInRemoteSnapshot(item, existingFiles);
}

ExitInfo RemoteFileSystemObserverWorker::deleteOrphans() {
    NodeSet nodeIds;
    _liveSnapshot.ids(nodeIds);

    for (auto nodeIdIt = nodeIds.begin(); nodeIdIt != nodeIds.end(); ++nodeIdIt) {
        if (!_liveSnapshot.isOrphan(*nodeIdIt)) continue;

        const auto orphanItemName = _liveSnapshot.name(*nodeIdIt);
        LOGW_SYNCPAL_DEBUG(_logger, L"Node with " << Utility::formatSyncName(orphanItemName) << L" ("
                                                  << CommonUtility::s2ws(*nodeIdIt) << L") is an orphan. Removing it from "
                                                  << _liveSnapshot.side() << L" snapshot.");

        if (!_liveSnapshot.removeItem(*nodeIdIt)) {
            LOGW_SYNCPAL_WARN(_logger, L"Fail to remove item: " << Utility::formatSyncName(orphanItemName) << L" ("
                                                                << CommonUtility::s2ws(*nodeIdIt) << L")");
            invalidateSnapshot();
            return ExitCode::DataError;
        }
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::parseCsvReply(const CursorPersistence cursorPersistence,
                                                       std::shared_ptr<CsvFullFileListWithCursorJob> csvFullListingJob) {
    LOG_SYNCPAL_DEBUG(_logger,
                      "Start parsing of the CSV reply for directory with remote id=" << csvFullListingJob->remoteDirId() << ".");
    const TimerUtility timer;
    RemoteSnapshotItem item;
    SyncNameSet existingFiles;
    ParsingIterationState iterationState;
    std::vector<RemoteSnapshotItem> ignoredItems;

    sentry::pTraces::counterScoped::RFSOExploreItem itemHandlingMonitor(cursorPersistence == CursorPersistence::None, syncDbId());
    while (csvFullListingJob->getItem(item, iterationState.error, iterationState.ignore, iterationState.eof)) {
        if (const auto exitInfo =
                    handleRemoteSnapshotItem(item, existingFiles, iterationState, itemHandlingMonitor, ignoredItems);
            !exitInfo)
            return exitInfo;

        if (iterationState.eof) break;
        if (stopAsked()) {
            invalidateSnapshot();

            return ExitCode::Ok;
        }
    }

    if (!iterationState.eof) {
        // The reply is incomplete, most likely truncated by a network error. The whole listing will be retried: discard
        // the ignored items, as the incomplete trailing records must not be reported as items with unsupported characters.
        constexpr auto msg = "Failed to parse CSV reply: missing EOF delimiter";
        LOG_SYNCPAL_WARN(_logger, msg);
        sentry::Handler::captureMessage(sentry::Level::Warning, "RemoteFileSystemObserverWorker::parseCsvReply", msg);

        return {ExitCode::NetworkError, ExitCause::FullListParsingError};
    }

    // The reply is complete: report the items that had to be ignored, e.g. items whose name contains characters that
    // corrupt the CSV structure.
    for (const RemoteSnapshotItem &ignoredItem: ignoredItems) {
        SyncPath parentPath;
        if (bool dummy = false; !_liveSnapshot.path(ignoredItem.parentId(), parentPath, dummy)) {
            LOG_SYNCPAL_WARN(_logger, "Fail to get path for item: " << ignoredItem.parentId());
        }

        _syncPal->addError(Error(_syncPal->syncDbId(), "", ignoredItem.id(), ignoredItem.type(), parentPath / ignoredItem.name(),
                                 ConflictType::None, InconsistencyType::ForbiddenChar));
    }

    LOG_SYNCPAL_DEBUG(_logger, "End reply parsing in " << timer.elapsed<DoubleSeconds>().count() << "s for "
                                                       << iterationState.itemCount << " items");

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::createGetItemsInRemoteDirJob(
        const RemoteNodeId &remoteDirId, CsvFullFileListWithCursorJob::FolderType folderType,
        std::shared_ptr<CsvFullFileListWithCursorJob> &csvFullFileListWithCursorJob) {
    csvFullFileListWithCursorJob = nullptr;
    try {
        csvFullFileListWithCursorJob = std::make_shared<CsvFullFileListWithCursorJob>(
                _driveDbId, remoteDirId, folderType, blackList(), CsvFullFileListWithCursorJob::Zip::On);
    } catch (const std::bad_alloc &badAllocationException) {
        return exception2ExitCode(badAllocationException);
    } catch (const JobException &e) {
        LOG_SYNCPAL_WARN(_logger, "Error in CsvFullFileListWithCursorJob::CsvFullFileListWithCursorJob for driveDbId="
                                          << _driveDbId << " error=" << e.what());
        return exception2ExitCode(e);
    }

    RemoteNodeId sharedFolderRemoteId;
    if (const auto exitInfo = ApiTranslator::getSpecialFolderRemoteId(_syncPal->userDbId(), _syncPal->driveId(),
                                                                      SpecialRemoteFolder::Shared, sharedFolderRemoteId);
        !exitInfo)
        return exitInfo;

    // Special configuration for the remote "Shared" folder and for the listing of the root folder of the remote drive,
    // which includes it.
    if (remoteDirId == sharedFolderRemoteId || remoteDirId == ApiTranslator::v2RootFolderRemoteId())
        csvFullFileListWithCursorJob->setFileSharedWatcher();

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::handleCsvReplyCursor(
        const RemoteNodeId &remoteDirId, const CursorPersistence cursorPersistence,
        std::shared_ptr<CsvFullFileListWithCursorJob> csvFullFileListWithCursorJob) {
    if (cursorPersistence != CursorPersistence::Save) return ExitCode::Ok;

    const auto &cursor = csvFullFileListWithCursorJob->getCursor();

    CursorData cursorData;
    if (const auto exitInfo = getSyncFolderListingCursor(cursorData); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::getSyncFolderListingCursor: " << exitInfo);
        return exitInfo;
    }

    if (cursorData.cursor != cursor) {
        cursorData = CursorData{cursor, CommonUtility::now()};
        LOG_SYNCPAL_DEBUG(_logger, "Cursor for remoteDirId=" << remoteDirId << " updated: " << cursorData.cursor);
        if (const auto exitInfo = setSyncFolderListingCursor(cursorData); !exitInfo) {
            LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::setSyncFolderListingCursor");

            return exitInfo;
        }
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::getItemsInRemoteDir(const RemoteNodeId &remoteDirId,
                                                             const CursorPersistence cursorPersistence) {
    if (stopAsked()) return ExitCode::Ok;

    std::shared_ptr<CsvFullFileListWithCursorJob> job = nullptr;

    CsvFullFileListWithCursorJob::FolderType folderType = cursorPersistence == CursorPersistence::Save
                                                                  ? CsvFullFileListWithCursorJob::FolderType::SyncRoot
                                                                  : CsvFullFileListWithCursorJob::FolderType::Regular;

    if (const auto exitInfo = createGetItemsInRemoteDirJob(remoteDirId, folderType, job); !exitInfo) return exitInfo;

    // Send request and monitor its performance.
    sentry::pTraces::scoped::RFSOBackRequest perfMonitorBackRequest(cursorPersistence == CursorPersistence::None, syncDbId());


    SyncJobManagerSingleton::instance()->queueAsyncJob(job, Poco::Thread::PRIO_LOW);
    while (!SyncJobManagerSingleton::instance()->isJobFinished(job->jobId())) {
        if (stopAsked()) return ExitCode::Ok;
        Utility::msleep(100);
    }
    perfMonitorBackRequest.stop();

    if (!job->exitInfo()) {
        LOG_SYNCPAL_WARN(_logger, "Error in CsvFullFileListWithCursorJob::run: " << job->exitInfo());
        if (job->exitInfo().code() == ExitCode::RateLimited) setPauseDuration(job->sleepDuration());

        return job->exitInfo();
    }

    if (const auto exitInfo = parseCsvReply(cursorPersistence, job); !exitInfo) return exitInfo;

    return handleCsvReplyCursor(remoteDirId, cursorPersistence, job);
}

ExitInfo RemoteFileSystemObserverWorker::createLongPollJob(const RemoteNodeId &remoteDirId,
                                                           std::shared_ptr<LongPollJob> &longPollJob) {
    longPollJob = nullptr;
    CursorData cursorData;
    if (const auto exitInfo = getSyncFolderListingCursor(cursorData); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::getSyncFolderListingCursor: " << exitInfo);
        return exitInfo;
    }

    try {
        longPollJob = std::make_shared<LongPollJob>(_driveDbId, cursorData.cursor);
    } catch (const JobException &e) {
        LOG_SYNCPAL_WARN(_logger, "Exception thrown in LongPollJob::LongPollJob for driveDbId="
                                          << _driveDbId << " and remoteDirId=" << remoteDirId << ", error=" << e.what());
        return exception2ExitCode(e);
    }

    return ExitCode::Ok;
}

namespace {
bool shouldContainPath(const ActionCode actionCode) {
    // The absolute path "/Private" from API v3 is translated into the empty path "" via `ActionInfo::setPath`. We do
    // not record the `ActionInfo` of action acting on the "Private" root only.
    // However, we still want to process the `ActionInfo` if it is
    // - a trash action,
    // - a user access right removal action,
    // as the path is superfluous in this case and is actually dropped for the deleted or unauthorized remote folders located
    // at the root of `Common documents`.

    switch (actionCode) {
        case ActionCode::ActionCodeAccessRightUserRemove:
        case ActionCode::ActionCodeTrash:
            return false;
        default:
            return true;
    }
}

bool isRemovalAction(const ActionCode actionCode) {
    // These actions only remove the item from the snapshot by its ID: the item name is not used and may be empty (see
    // `shouldContainPath`).
    switch (actionCode) {
        case ActionCode::ActionCodeTrash:
        case ActionCode::ActionCodeAccessRightRemove:
        case ActionCode::ActionCodeAccessRightUserRemove:
        case ActionCode::ActionCodeAccessRightTeamRemove:
        case ActionCode::ActionCodeAccessRightMainUsersRemove:
        case ActionCode::ActionCodeRestoreFileShareDelete:
            return true;
        default:
            return false;
    }
}
} // namespace


ExitInfo RemoteFileSystemObserverWorker::createActionInfoList(const Poco::JSON::Array::Ptr actionArray,
                                                              ActionInfoList &actionInfoList) {
    actionInfoList.clear();
    for (auto it = actionArray->begin(); it != actionArray->end(); ++it) {
        if (stopAsked()) {
            invalidateSnapshot();

            return ExitCode::Ok;
        }

        const auto actionObj = it->extract<Poco::JSON::Object::Ptr>();
        ActionInfo actionInfo;
        if (const auto exitInfo = extractActionInfo(actionObj, actionInfo); !exitInfo) return exitInfo;

        // Skip actions with an empty path that corresponds to the "Private" root folder in API v3,
        // except for specific action codes where the path is optional (e.g. trash / access-right removal).
        if (actionInfo.path().empty() && shouldContainPath(actionInfo.actionCode)) continue;

        bool excluded = false;
        if (const auto exitInfo = handleExcludedItem(actionInfo, excluded); !exitInfo) return exitInfo;
        if (excluded) continue;

        SyncName name = actionInfo.snapshotItem.name();
        CommonUtility::fixUnsafeName(name);
        actionInfo.snapshotItem.setName(name);
        actionInfoList.push_back(actionInfo);
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::handleExcludedItem(const ActionInfo &actionInfo, bool &excluded) {
    excluded = false;

    bool isWarning = false;
    if (!ExclusionTemplateCache::instance()->isExcluded(actionInfo.snapshotItem.name(), isWarning)) return ExitCode::Ok;

    excluded = true;

    if (isWarning) {
        // Error paths are relative to the sync root: strip the leading separator kept by the V3 to V2 translation.
        SyncName path = actionInfo.path();
        if (CommonUtility::startsWith(path, Str("/"))) {
            (void) path.erase(0, 1);
        }
        Error error(_syncPal->syncDbId(), "", actionInfo.snapshotItem.id(), actionInfo.snapshotItem.type(), path,
                    ConflictType::None, InconsistencyType::None, CancelType::ExcludedByTemplate);
        _syncPal->addError(error);
    }

    // Remove it from liveSnapshot
    if (!_liveSnapshot.removeItem(actionInfo.snapshotItem.id())) {
        LOGW_SYNCPAL_WARN(_logger, L"Fail to remove item: " << SyncName2WStr(actionInfo.snapshotItem.name()) << L" ("
                                                            << CommonUtility::s2ws(actionInfo.snapshotItem.id()) << L")");
        invalidateSnapshot();
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::fillActionsFilesInfo(const Poco::JSON::Array::Ptr actionFilesArray,
                                                              ActionInfoList &actionInfoList) {
    assert(actionFilesArray && "Expected 'actions_files' array. Got nullptr.");
    LOG_IF_FAIL(actionFilesArray)

    if (!actionFilesArray) return ExitCode::LogicError;

    for (auto it = actionFilesArray->begin(); it != actionFilesArray->end(); ++it) {
        if (stopAsked()) {
            invalidateSnapshot();

            return ExitCode::Ok;
        }

        const auto actionFileObj = it->extract<Poco::JSON::Object::Ptr>();
        if (const auto exitInfo = extractActionFileInfo(actionFileObj, actionInfoList); !exitInfo) return exitInfo;
    }

    return ExitCode::Ok;
}

namespace {
bool shouldBeIgnored(const ActionCode actionCode) {
    switch (actionCode) {
        case ActionCode::ActionCodeAccess:
        case ActionCode::ActionCodeDelete:
        case ActionCode::ActionCodeRestoreFileShareCreate:
        case ActionCode::ActionCodeRestoreShareLinkCreate:
        case ActionCode::ActionCodeRestoreShareLinkDelete:
        case ActionCode::ActionCodeTrashInherited:
            return true;
        default:
            return false;
    }
}
} // namespace

ExitInfo RemoteFileSystemObserverWorker::handleMovedItems(const MoveItemMap &movedItems) {
    for (const auto &[nodeId, actionCode]: movedItems) {
        switch (actionCode) {
            case ActionCode::ActionCodeMoveIn: {
                if (_liveSnapshot.type(nodeId) != NodeType::Directory) break; // Do not explore if moved item is a file
                const sentry::pTraces::scoped::RFSOChangeDetected perfMonitor(syncDbId());
                if (const auto exitInfo = exploreDirectoryForListing(nodeId); !exitInfo) return exitInfo;
                break;
            }
            case ActionCode::ActionCodeMoveOut: {
                if (const auto exitInfo = removeItemFromSnapshot(nodeId); !exitInfo) return exitInfo;
                break;
            }
            default:
                break;
        }
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::processActions(const Poco::JSON::Array::Ptr actionArray,
                                                        const Poco::JSON::Array::Ptr actionsFilesArray) {
    if (!actionArray) return ExitCode::Ok;

    // The information about backend actions is split into two arrays
    // in the API reply: `actions` and `actions_files`. We need to
    // combine the information from these two arrays to be able to
    // process the actions.
    ActionInfoList actionInfoList;
    if (const auto exitInfo = createActionInfoList(actionArray, actionInfoList); !exitInfo) return exitInfo;
    if (const auto exitInfo = fillActionsFilesInfo(actionsFilesArray, actionInfoList); !exitInfo) return exitInfo;

    if (!initializing() && actionInfoList.empty()) {
        (void) _listingContinueBackoff.increase();

        LOG_SYNCPAL_DEBUG(
                _logger,
                "No actions to process for driveDbId="
                        << _driveDbId << " backing off listing continue for "
                        << std::chrono::duration_cast<std::chrono::seconds>(_listingContinueBackoff.remainingTime()).count()
                        << "s");
    } else if (!initializing()) {
        _listingContinueBackoff.reset();
    }

    // Filter out items
    // - whose actions should be ignored, or
    // - whose names contain unsupported characters, unless the action only removes the item.
    for (auto it = actionInfoList.begin(); it != actionInfoList.end();) {
        const auto &actionInfo = *it;
        if (shouldBeIgnored(actionInfo.actionCode)) {
            it = actionInfoList.erase(it);
        } else if (isRemovalAction(actionInfo.actionCode)) {
            ++it;
        } else if (const auto exitInfo = checkForUnsupportedCharacters(
                           actionInfo.snapshotItem.name(), actionInfo.snapshotItem.id(), actionInfo.snapshotItem.type());
                   !exitInfo) {
            if (exitInfo.cause() == ExitCause::TmpDirAccessError) return exitInfo;
            it = actionInfoList.erase(it);
        } else
            ++it;
    }

    MoveItemMap movedItems;
    for (auto &actionInfo: actionInfoList) {
        sentry::pTraces::scoped::RFSOChangeDetected perfMonitor(syncDbId());
        if (const auto exitInfo = processAction(actionInfo, movedItems); !exitInfo) {
            LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::processAction: " << exitInfo);
            return exitInfo;
        }
    }

    // Items remaining in "movedItems" have been either
    // blacklisted or whitelisted. A special handling is required for these items, as they have been moved in or out of the
    // watched folder.
    return handleMovedItems(movedItems);
}

ExitInfo RemoteFileSystemObserverWorker::extractActionInfo(const Poco::JSON::Object::Ptr actionObj, ActionInfo &actionInfo) {
    std::string tmpStr;
    if (!JsonParserUtility::extractValue(actionObj, actionKey, tmpStr)) return {ExitCode::BackError, ExitCause::MissingReplyData};

    actionInfo.actionCode = getActionCode(tmpStr);

    RemoteFileId tmpInt = 0;
    if (!JsonParserUtility::extractValue(actionObj, fileIdKey, tmpInt)) return {ExitCode::BackError, ExitCause::MissingReplyData};

    if (const auto exitInfo = actionInfo.snapshotItem.setV2Id(_syncPal->userDbId(), _syncPal->driveId(), std::to_string(tmpInt));
        !exitInfo)
        return exitInfo;

    if (!JsonParserUtility::extractValue(actionObj, parentIdKey, tmpInt))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    if (const auto exitInfo =
                actionInfo.snapshotItem.setV2ParentId(_syncPal->userDbId(), _syncPal->driveId(), std::to_string(tmpInt));
        !exitInfo)
        return exitInfo;

    SyncName tmpDestPathStr;
    if (!JsonParserUtility::extractValue(actionObj, destinationKey, tmpDestPathStr, false))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    if (!tmpDestPathStr.empty()) {
        // This is a move operation. Get the name from the `destination` field.
        actionInfo.snapshotItem.setName(tmpDestPathStr.substr(tmpDestPathStr.find_last_of('/') + 1)); // +1 to ignore the last "/"
        actionInfo.setPath(tmpDestPathStr);
    } else {
        // Otherwise, get the name from the `path` field.
        SyncName actionPath;
        if (!JsonParserUtility::extractValue(actionObj, pathKey, actionPath))
            return {ExitCode::BackError, ExitCause::MissingReplyData};

        actionInfo.setPath(actionPath);
        actionInfo.snapshotItem.setName(
                actionInfo.path().substr(actionInfo.path().find_last_of('/') + 1)); // +1 to ignore the last "/"
    }

    // Determine the type of the item (file or directory) based on the `file_type` field.
    // If it is not found in this `actionObj`, it will be determined later in `extractActionFileInfo`.
    if (std::string fileTypeString;
        JsonParserUtility::extractValue(actionObj, fileTypeKey, fileTypeString, false) && !fileTypeString.empty())
        actionInfo.snapshotItem.setType(fileTypeString == fileKey ? NodeType::File : NodeType::Directory);

    SyncTime tmpTime{0};
    if (!JsonParserUtility::extractValue(actionObj, createdAtKey, tmpTime, false))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    actionInfo.snapshotItem.setCreatedAt(tmpTime);

    if (!JsonParserUtility::extractValue(actionObj, lastModifiedAtKey, tmpTime, false))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    actionInfo.snapshotItem.setLastModified(tmpTime);

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::extractActionFileInfo(const Poco::JSON::Object::Ptr actionFileObj,
                                                               ActionInfoList &actionInfoList) {
    RemoteFileId fileId = 0;
    if (!JsonParserUtility::extractValue(actionFileObj, idKey, fileId)) return {ExitCode::BackError, ExitCause::MissingReplyData};

    std::string fileTypeString;
    if (!JsonParserUtility::extractValue(actionFileObj, typeKey, fileTypeString))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    uint64_t fileSize = 0;
    if (fileTypeString == fileKey && !JsonParserUtility::extractValue(actionFileObj, sizeKey, fileSize, false))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    SyncTime createdAtTime = 0;
    if (!JsonParserUtility::extractValue(actionFileObj, createdAtKey, createdAtTime, false))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    SyncTime lastModifiedAtTime = 0;
    if (!JsonParserUtility::extractValue(actionFileObj, lastModifiedAtKey, lastModifiedAtTime, false))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    std::string symbolicKeyString;
    if (!JsonParserUtility::extractValue(actionFileObj, symbolicLinkKey, symbolicKeyString, false))
        return {ExitCode::BackError, ExitCause::MissingReplyData};

    bool canWrite = false;
    if (auto capabilitiesObj = actionFileObj->getObject(capabilitiesKey); capabilitiesObj) {
        if (!JsonParserUtility::extractValue(capabilitiesObj, canWriteKey, canWrite))
            return {ExitCode::BackError, ExitCause::MissingReplyData};
    }

    for (auto &actionInfo: actionInfoList) {
        if (actionInfo.snapshotItem.id() != std::to_string(fileId)) continue;

        actionInfo.snapshotItem.setType(fileTypeString == fileKey ? NodeType::File : NodeType::Directory);
        actionInfo.snapshotItem.setSize(static_cast<int64_t>(fileSize));
        actionInfo.snapshotItem.setCreatedAt(createdAtTime);
        actionInfo.snapshotItem.setLastModified(lastModifiedAtTime);
        actionInfo.snapshotItem.setIsLink(!symbolicKeyString.empty());
        actionInfo.snapshotItem.setCanWrite(canWrite);
    }

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::processAction(ActionInfo &actionInfo, MoveItemMap &movedItems) {
    if (shouldBeIgnored(actionInfo.actionCode)) {
        LOG_IF_FAIL(false);
        return ExitCode::LogicError;
    }

    _syncPal->removeItemFromTmpBlacklist(actionInfo.snapshotItem.id(), ReplicaSide::Remote);

    // Process action
    switch (actionInfo.actionCode) {
        // Item added
        case ActionCode::ActionCodeAccessRightInsert:
        case ActionCode::ActionCodeAccessRightUpdate:
        case ActionCode::ActionCodeAccessRightUserInsert:
        case ActionCode::ActionCodeAccessRightUserUpdate:
        case ActionCode::ActionCodeAccessRightTeamInsert:
        case ActionCode::ActionCodeAccessRightTeamUpdate:
        case ActionCode::ActionCodeAccessRightMainUsersInsert:
        case ActionCode::ActionCodeAccessRightMainUsersUpdate: {
            bool rightsOk = false;
            if (const ExitInfo exitInfo =
                        checkRightsAndUpdateItem(actionInfo.snapshotItem.id(), rightsOk, actionInfo.snapshotItem);
                !exitInfo) {
                return exitInfo;
            }
            if (!rightsOk)
                break; // Current user does not have the right to
                       // access this item, ignore action.
            [[fallthrough]];
        }
        case ActionCode::ActionCodeMoveIn:
        case ActionCode::ActionCodeRestore:
        case ActionCode::ActionCodeCreate:
        case ActionCode::ActionCodeRename: {
            const bool directoryExplorationRequired = isDirectoryExplorationRequired(actionInfo,
                                                                                     movedItems); // Must be called before
                                                                                                  // updateItem
            (void) _liveSnapshot.updateItem(actionInfo.snapshotItem);
            if (directoryExplorationRequired) {
                // Retrieve all children
                const auto exitInfo = exploreDirectoryForListing(actionInfo.snapshotItem.id());
                if (exitInfo == ExitInfo{ExitCode::NetworkError, ExitCause::NetworkTimeout}) {
                    _syncPal->addError(Error(_syncPal->syncDbId(), ERR_ID, exitInfo));
                } else if (exitInfo == ExitInfo{ExitCode::LogicError, ExitCause::FullListParsingError}) {
                    _syncPal->addError(Error(_syncPal->syncDbId(), shortName(), exitInfo));
                }

                if (!exitInfo) return exitInfo;
            }
            if (actionInfo.actionCode == ActionCode::ActionCodeMoveIn) {
                keepTrackOfMovedItem(actionInfo, movedItems);
            }
            break;
        }

        case ActionCode::ActionCodeMoveOut:
            keepTrackOfMovedItem(actionInfo, movedItems);
            break;

        // Item edited
        case ActionCode::ActionCodeEdit:
            (void) _liveSnapshot.updateItem(actionInfo.snapshotItem);
            break;

        // Item removed
        case ActionCode::ActionCodeAccessRightRemove:
        case ActionCode::ActionCodeAccessRightUserRemove:
        case ActionCode::ActionCodeAccessRightTeamRemove:
        case ActionCode::ActionCodeAccessRightMainUsersRemove:
        case ActionCode::ActionCodeRestoreFileShareDelete: {
            bool rightsOk = false;
            if (const ExitInfo exitInfo =
                        checkRightsAndUpdateItem(actionInfo.snapshotItem.id(), rightsOk, actionInfo.snapshotItem);
                !exitInfo) {
                return exitInfo;
            }
            if (rightsOk)
                break; // Current user still have the right to access
                       // this item, ignore action.
            [[fallthrough]];
        }
        case ActionCode::ActionCodeTrash:
            if (const auto exitInfo = removeItemFromSnapshot(actionInfo.snapshotItem.id()); !exitInfo) return exitInfo;
            break;
        default:
            LOGW_SYNCPAL_DEBUG(_logger, L"Unknown action code received on item with "
                                                << Utility::formatSyncName(actionInfo.snapshotItem.name()) << L" ("
                                                << CommonUtility::s2ws(actionInfo.snapshotItem.id()) << L")");
    }

    return ExitCode::Ok;
}

void RemoteFileSystemObserverWorker::keepTrackOfMovedItem(const ActionInfo &actionInfo, MoveItemMap &movedItems) const {
    if (!movedItems.contains(actionInfo.snapshotItem.id())) {
        // Keep track of moved items
        (void) movedItems.try_emplace(actionInfo.snapshotItem.id(), actionInfo.actionCode);
    } else {
        // Move out event already received, no need to keep track
        // anymore
        (void) movedItems.erase(actionInfo.snapshotItem.id());
    }
}

bool RemoteFileSystemObserverWorker::isDirectoryExplorationRequired(const ActionInfo &actionInfo,
                                                                    const MoveItemMap &movedItems) const {
    if (actionInfo.snapshotItem.type() != NodeType::Directory) return false;
    if (_liveSnapshot.exists(actionInfo.snapshotItem.id()) || movedItems.contains(actionInfo.snapshotItem.id())) {
        // The item is already synchronized, exploration is not
        // required.
        return false;
    }

    if (actionInfo.actionCode == ActionCode::ActionCodeCreate) {
        // Create events are sent on each child, exploration is not
        // required.
        return false;
    }

    if (actionInfo.actionCode == ActionCode::ActionCodeMoveIn) {
        // Explore directory for move_in actions is managed later.
        return false;
    }

    return true;
}

ExitInfo RemoteFileSystemObserverWorker::removeItemFromSnapshot(const NodeId &id) {
    if (_liveSnapshot.removeItem(id)) return ExitCode::Ok;

    LOG_SYNCPAL_WARN(_logger, "Fail to remove item for ID: " << id);
    invalidateSnapshot();

    return ExitCode::BackError;
}

ExitInfo RemoteFileSystemObserverWorker::checkRightsAndUpdateItem(const NodeId &nodeId, bool &hasRights,
                                                                  SnapshotItem &snapshotItem) {
    std::unique_ptr<GetFileInfoJob> job;
    try {
        job = std::make_unique<GetFileInfoJob>(_syncPal->driveDbId(), nodeId);
    } catch (const std::exception &e) {
        LOG_WARN(Log::instance()->getLogger(),
                 "Error in GetFileInfoJob::GetFileInfoJob for "
                 "driveDbId="
                         << _syncPal->driveDbId() << " nodeId=" << nodeId.c_str() << " error=" << e.what());
        return exception2ExitCode(e);
    }
    job->setScope(Scope::Sync);

    job->runSynchronously();
    if (job->hasHttpError() || !job->exitInfo()) {
        if (job->getStatusCode() == Poco::Net::HTTPResponse::HTTP_FORBIDDEN ||
            job->getStatusCode() == Poco::Net::HTTPResponse::HTTP_NOT_FOUND) {
            hasRights = false;

            return ExitCode::Ok;
        }

        LOGW_SYNCPAL_WARN(_logger, L"Error while determining access rights on item: "
                                           << SyncName2WStr(snapshotItem.name()) << L" ("
                                           << CommonUtility::s2ws(snapshotItem.id()) << L")");
        tryToInvalidateSnapshot();

        return ExitCode::BackError;
    }

    snapshotItem.setCreatedAt(job->creationTime());
    snapshotItem.setLastModified(job->modificationTime());
    snapshotItem.setSize(job->size());
    snapshotItem.setIsLink(job->isLink());

    hasRights = true;

    return ExitCode::Ok;
}

void RemoteFileSystemObserverWorker::blacklistSyncedItemTemporarily(const NodeId &remoteNodeId) {
    // An item that is ignored here is missing from the remote snapshot. If it was already synchronized, this would be
    // interpreted as a remote deletion and its local copy would be deleted. Blacklist both replicas, using the paths stored
    // in the sync DB (the new remote name cannot be trusted), so that the item and its descendants are left untouched.
    bool found = false;
    DbNodeId dbNodeId = 0;
    if (!_syncPal->syncDb()->dbId(ReplicaSide::Remote, remoteNodeId, dbNodeId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId for nodeId=" << remoteNodeId);
        return;
    }
    if (!found) return; // Not synchronized yet: there is nothing to protect.

    SyncPath localPath;
    SyncPath remotePath;
    if (!_syncPal->syncDb()->path(dbNodeId, localPath, remotePath, found) || !found) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::path for dbNodeId=" << dbNodeId);
        return;
    }

    NodeId localNodeId;
    if (!_syncPal->syncDb()->correspondingNodeId(ReplicaSide::Remote, remoteNodeId, localNodeId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::correspondingNodeId for nodeId=" << remoteNodeId);
        return;
    }

    constexpr auto policy = TmpBlacklistManager::TmpBlacklistPolicy::NoAutoExpire;
    if (found && !localNodeId.empty()) {
        _syncPal->blacklistTemporarily(localNodeId, localPath, ReplicaSide::Local, policy);
    }
    _syncPal->blacklistTemporarily(remoteNodeId, remotePath, ReplicaSide::Remote, policy);
}

ExitInfo RemoteFileSystemObserverWorker::checkForUnsupportedCharacters(const SyncName &name, const NodeId &remoteNodeId,
                                                                       const NodeType type) {
    // Remote names are untrusted: reject, on all platforms, any name that cannot be safely appended to a local path
    // (e.g. "..\0x" is truncated at the NUL character by native APIs and resolves to the parent directory).
    if (!CommonUtility::isSafeItemName(name)) {
        LOGW_SYNCPAL_WARN(_logger, L"Unsafe remote item name: " << Utility::formatSyncName(name) << L", nodeId="
                                                                << CommonUtility::s2ws(remoteNodeId) << L". Item is ignored.");
        _syncPal->addError(
                Error(_syncPal->syncDbId(), "", remoteNodeId, type, name, ConflictType::None, InconsistencyType::ForbiddenChar));
        blacklistSyncedItemTemporarily(remoteNodeId);
        return {ExitCode::SystemError, ExitCause::InvalidName};
    }

    ExitInfo exitInfo = ExitCode::Ok;

#if defined(KD_MACOS)
    // Check that the name doesn't contain a character not yet
    // supported by the filesystem (ex: U+1FA77 on pre macOS 13.4).
    switch (type) {
        case NodeType::File:
            exitInfo = Utility::tryCreateTmpFile(_syncPal->cacheDirectory(), name);
            break;
        case NodeType::Directory:
            exitInfo = Utility::tryCreateTmpDir(_syncPal->cacheDirectory(), name);
            break;
        default:
            const std::string errorMsg = "Unknown NodeType for nodeId=" + remoteNodeId;
            LOG_MSG_IF_FAIL(false, errorMsg);
            exitInfo = ExitCode::LogicError;
    }

    if (exitInfo.cause() == ExitCause::TmpDirAccessError) {
        LOGW_SYNCPAL_ERROR(_logger, L"Cannot access tmp directory.");
        _syncPal->addError(Error(ERR_ID, exitInfo.code(), exitInfo.cause()));
    } else if (!exitInfo) {
        LOGW_SYNCPAL_DEBUG(_logger,
                           L"The file name or directory name contains a character not yet supported by the filesystem: exitInfo="
                                   << exitInfo << L", " << Utility::formatSyncName(name) << L". Item is ignored.");
        _syncPal->addError(Error(_syncPal->syncDbId(), "", remoteNodeId, type, name, ConflictType::None,
                                 InconsistencyType::NotYetSupportedChar));
        blacklistSyncedItemTemporarily(remoteNodeId);
        exitInfo = {ExitCode::SystemError, ExitCause::InvalidName};
    }
#endif

    return exitInfo;
}

void RemoteFileSystemObserverWorker::countListingRequests() {
    const auto listingFullTimerEnd = std::chrono::steady_clock::now();
    const std::chrono::duration<double> elapsedTime = listingFullTimerEnd - _listingFullTimer;
    bool resetTimer = elapsedTime.count() > 3600; // 1h
    if (listingFullCount() > 60) {
        // If there is more than 1 listing/full request per minute for
        // an hour -> send a sentry
        sentry::Handler::captureMessage(sentry::Level::Warning, "RemoteFileSystemObserverWorker::countListingRequests",
                                        "Too many listing/full requests, sync is looping");
        resetTimer = true;
    }

    if (resetTimer) {
        _listingFullCount.store(0);
        _listingFullTimer = listingFullTimerEnd;
    }

    (void) _listingFullCount.fetch_add(1);
}

void RemoteFileSystemObserverWorker::ActionInfo::setPath(const KDC::SyncName &remotePath) {
    SyncName translatedRemotePath = remotePath;
    ApiTranslator::translateV3ToV2(translatedRemotePath);
    _path = translatedRemotePath;
}

RemoteNodeId RemoteFileSystemObserverWorker::rootFolderRemoteId() const {
    return _syncPal->syncDb()->rootNode().nodeIdRemote().value();
}

SyncName RemoteFileSystemObserverWorker::rootFolderRemoteName() const {
    return _syncPal->syncDb()->rootNode().nameRemote();
}

ExitInfo RemoteFileSystemObserverWorker::getWatchedFolderRemoteId(RemoteNodeId &watchedFolderRemoteId) const {
    // For an advanced synchronization whose target folder is not the root folder of the remote drive, the watched folder is
    // the target folder of the synchronization. Otherwise, it is the root folder of the remote drive.
    watchedFolderRemoteId = syncIsAdvancedWithNonRootFolder() ? rootFolderRemoteId() : ApiTranslator::v2RootFolderRemoteId();

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::getSyncFolderListingCursor(CursorData &cursorData) const {
    const std::scoped_lock lock(_listingSyncFolderCursorCacheMutex);

    if (_listingSyncFolderCursorCache) {
        cursorData = *_listingSyncFolderCursorCache;

        return ExitCode::Ok;
    }

    if (const auto exitInfo = _syncPal->getRootFolderCursor(cursorData); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncPal::getRootFolderCursor: " << exitInfo);

        return exitInfo;
    }

    _listingSyncFolderCursorCache = cursorData;

    return ExitCode::Ok;
}

ExitInfo RemoteFileSystemObserverWorker::clearSyncFolderListingCursor() {
    const auto exitInfo = setSyncFolderListingCursor(CursorData{});
    if (!exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in RemoteFileSystemObserverWorker::setSyncFolderListingCursor: "
                                          << exitInfo << ". Failed to clear sync folder listing cursor.");
    }

    return exitInfo;
}

ExitInfo RemoteFileSystemObserverWorker::setSyncFolderListingCursor(const CursorData &cursorData) {
    const std::scoped_lock lock(_listingSyncFolderCursorCacheMutex);

    if (const auto exitInfo = _syncPal->setRootFolderCursor(cursorData); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncPal::setRootFolderCursor: " << exitInfo);

        return exitInfo;
    }

    _listingSyncFolderCursorCache = cursorData;

    return ExitCode::Ok;
}

void RemoteFileSystemObserverWorker::init() {
    ISyncWorker::init();

    // We force a `listing/continue` every time the worker is resumed, to ensure that we do not miss any remote change.
    setInitFlagValue(true);
}

ExitInfo RemoteFileSystemObserverWorker::setBlackList(bool &blacklistHasChanged) {
    blacklistHasChanged = false;

    const std::scoped_lock lock(_blackListMutex);

    // Retrieve the list of blacklisted folders.
    RemoteNodeIdSet newBlackList;
    if (const ExitInfo exitInfo =
                SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), SyncNodeType::BlackList, newBlackList);
        !exitInfo) {
        LOG_SYNCPAL_DEBUG(_logger, "Error in SyncNodeCache::syncNodes: " << exitInfo);

        return exitInfo;
    }

    blacklistHasChanged = _blackList != newBlackList;

    if (blacklistHasChanged) _blackList = newBlackList;

    return ExitCode::Ok;
};

RemoteNodeIdSet RemoteFileSystemObserverWorker::blackList() const {
    const std::scoped_lock lock(_blackListMutex);

    return _blackList;
};

ExitInfo RemoteFileSystemObserverWorker::checkIfSharedFolderIsEmpty(bool &empty) {
    empty = false;
    SyncTime sleepDuration = 0;

    if (const auto exitInfo =
                ApiJobUtility::checkIfSharedFolderIsEmpty(_syncPal->userDbId(), _syncPal->driveId(), empty, sleepDuration);
        !exitInfo) {
        if (exitInfo.code() == ExitCode::RateLimited) setPauseDuration(sleepDuration);

        return exitInfo;
    }

    return ExitCode::Ok;
}

} // namespace KDC
