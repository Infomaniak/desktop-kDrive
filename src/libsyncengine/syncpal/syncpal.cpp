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

#include "syncpal.h"
#include "comm.h"
#include "syncpal/virtualfilescleaner.h"
#include "syncpalworker.h"
#include "jobs/syncjobmanager.h"
#include "jobs/network/jobexceptions.h"
#include "libcommon/utility/logiffail.h"
#include "syncpal/excludelistpropagator.h"
#include "syncpal/conflictingfilescorrector.h"
#include "requests/exclusiontemplatecache.h"
#include "update_detection/file_system_observer/filesystemobserverworker.h"
#include "utility/kdexception.h"
#if defined(KD_WINDOWS)
#include "update_detection/file_system_observer/localfilesystemobserverworker_win.h"
#else
#include "update_detection/file_system_observer/localfilesystemobserverworker_unix.h"
#endif
#include "update_detection/file_system_observer/remotefilesystemobserverworker.h"
#include "update_detection/blacklist_changes_propagator/blacklistpropagator.h"
#include "update_detection/file_system_observer/computefsoperationworker.h"
#include "update_detection/update_detector/updatetreeworker.h"
#include "reconciliation/platform_inconsistency_checker/platforminconsistencycheckerworker.h"
#include "reconciliation/platform_inconsistency_checker/platforminconsistencycheckerutility.h"
#include "reconciliation/conflict_finder/conflictfinderworker.h"
#include "reconciliation/conflict_resolver/conflictresolverworker.h"
#include "reconciliation/operation_generator/operationgeneratorworker.h"
#include "propagation/operation_sorter/operationsorterworker.h"
#include "propagation/executor/executorworker.h"
#include "requests/syncnodecache.h"
#include "jobs/network/kDrive_API/downloadjob.h"
#include "jobs/network/kDrive_API/getfileinfojob.h"
#include "jobs/local/synclocaldeletejob.h"
#include "jobs/jobmanager.h"
#include "libcommon/utility/utility.h"
#include "libcommonserver/utility/utility.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/io/filestat.h"
#include "libparms/db/parmsdb.h"

#include "tmpblacklistmanager.h"
#include "jobs/network/kDrive_API/upload/upload_session/uploadsessioncanceljob.h"
#include "useractionscopedlock.h"

#define SYNCPAL_NEW_ERROR_MSG "Failed to create SyncPal instance!"


static const auto currentFile = "currentFile";
static const auto totalFiles = "totalFiles";
static const auto completedSize = "completedSize";
static const auto totalSize = "totalSize";
static const auto estimatedRemainingTime = "estimatedRemainingTime";

namespace KDC {

void SyncProgress::toDynamicStruct(Poco::DynamicStruct &dstruct) const {
    CommonUtility::writeValueToStruct(dstruct, currentFile, _currentFile);
    CommonUtility::writeValueToStruct(dstruct, totalFiles, _totalFiles);
    CommonUtility::writeValueToStruct(dstruct, completedSize, _completedSize);
    CommonUtility::writeValueToStruct(dstruct, totalSize, _totalSize);
    CommonUtility::writeValueToStruct(dstruct, estimatedRemainingTime, _estimatedRemainingTime);
}

SyncPal::SyncPal(std::shared_ptr<Vfs> vfs, const SyncPath &syncDbPath, const std::string &version, const bool hasFullyCompleted) :
    _vfs(vfs),
    _logger(Log::instance()->getLogger()) {
    _syncInfo.syncHasFullyCompleted = hasFullyCompleted;
    LOGW_SYNCPAL_DEBUG(_logger, L"SyncPal init: " << Utility::formatSyncPath(syncDbPath));
    assert(_vfs);

    if (!createOrOpenDb(syncDbPath, version)) {
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
}

SyncPal::SyncPal(std::shared_ptr<Vfs> vfs, const int syncDbId_, const std::string &version) :
    _vfs(vfs),
    _logger(Log::instance()->getLogger()) {
    LOG_SYNCPAL_DEBUG(_logger, "SyncPal init");
    assert(_vfs);

    // Get sync
    Sync sync;
    bool found;
    if (!ParmsDb::instance()->selectSync(syncDbId_, sync, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::selectSync");
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Sync not found");
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
    _syncInfo.syncDbId = syncDbId_;
    _syncInfo.driveDbId = sync.driveDbId();
    if (const auto ioError = IoHelper::getWeakCanonicalPath(sync.localPath(), _syncInfo.localPath); ioError != IoError::Success) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Error in IoHelper::getWeakCanonicalPath: " << Utility::formatIoError(sync.localPath(), ioError));
        throw SyncPalInitException("Failed to get weak canonical path for localPath: " +
                                   CommonUtility::ws2s(Utility::formatIoError(sync.localPath(), ioError)));
    }
    (void) _syncInfo.localPath.make_preferred();
    _syncInfo.localNodeId = sync.localNodeId();
    _syncInfo.targetPath = sync.targetPath(); // targetPath is a server folder path. It does not need to be canonicalized.
    (void) _syncInfo.targetPath.make_preferred();

    _cacheDirectory = std::make_shared<CacheDirectory>(_syncInfo.localPath);

    // Get drive
    Drive drive;
    if (!ParmsDb::instance()->selectDrive(driveDbId(), drive, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::selectDrive");
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Drive not found for driveDbId=" << driveDbId());
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
    _syncInfo.driveId = drive.driveId();
    _syncInfo.accountDbId = drive.accountDbId();
    _syncInfo.driveName = drive.name();

    // Get account
    Account account;
    if (!ParmsDb::instance()->selectAccount(accountDbId(), account, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::selectAccount");
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Account not found for accountDbId=" << accountDbId());
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
    _syncInfo.userDbId = account.userDbId();

    // Get user
    User user;
    if (!ParmsDb::instance()->selectUser(userDbId(), user, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::selectUser");
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "User not found for userDbId=" << userDbId());
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }
    _syncInfo.userId = user.userId();

    if (sync.dbPath().empty()) {
        // Set Db path
        bool alreadyExist;
        SyncPath dbPath = Db::makeDbName(user.userId(), account.accountId(), drive.driveId(), syncDbId(), alreadyExist);
        if (dbPath.empty()) {
            LOG_SYNCPAL_WARN(_logger, "Error in Db::makeDbName");
            throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
        }

        if (alreadyExist) {
            // Old DB => delete it
            (void) IoHelper::deleteItem(dbPath);

            SyncPath dbPathShm(dbPath);
            dbPathShm.replace_filename(dbPathShm.filename().native() + Str("-shm"));
            (void) IoHelper::deleteItem(dbPathShm);

            SyncPath dbPathWal(dbPath);
            dbPathWal.replace_filename(dbPathWal.filename().native() + Str("-wal"));
            (void) IoHelper::deleteItem(dbPathWal);
        }

        sync.setDbPath(dbPath);

        if (!ParmsDb::instance()->updateSync(sync, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::updateSync");
            throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
        }
        if (!found) {
            LOG_SYNCPAL_WARN(_logger, "Sync not found");
            throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
        }
    }

    if (!createOrOpenDb(sync.dbPath(), version, sync.targetNodeId())) {
        throw std::runtime_error(SYNCPAL_NEW_ERROR_MSG);
    }

    fixInconsistentFileNames();
    fixNodeTableDeleteItemsWithNullParentNodeId();
}

SyncPal::~SyncPal() {
    SyncNodeCache::instance()->clear(syncDbId());
    LOG_SYNCPAL_DEBUG(_logger, "~SyncPal");
}

void SyncPal::setVfs(std::shared_ptr<Vfs> vfs) {
    assert(!isRunning());
    _vfs = vfs;
}

bool SyncPal::isRunning() const {
    return (_syncPalWorker && _syncPalWorker->isRunning());
}

SyncStatus SyncPal::status() const {
    if (!_syncPalWorker) {
        // Not started
        return SyncStatus::Stopped;
    } else {
        // Has started
        if (_syncPalWorker->isRunning()) {
            // Still running
            LOG_IF_FAIL(_localFSObserverWorker)
            LOG_IF_FAIL(_remoteFSObserverWorker)

            if (_syncPalWorker->isPaused()) {
                // Auto paused after a NON fatal error
                return SyncStatus::Paused;
            } else if (_syncPalWorker->stopAsked()) {
                // Stopping at the request of the user
                return SyncStatus::StopAsked;
            } else if (!_localFSObserverWorker || !_remoteFSObserverWorker) {
                return SyncStatus::Error;
            } else if (_syncPalWorker->step() == SyncStep::Idle && !restart() && !liveSnapshot(ReplicaSide::Local).updated() &&
                       !liveSnapshot(ReplicaSide::Remote).updated()) {
                // Sync pending
                return SyncStatus::Idle;
            } else {
                // Syncing
                return SyncStatus::Running;
            }
        } else {
            // Starting or exited
            if (_syncPalWorker->exitCode() == ExitCode::Unknown) {
                // Starting
                return SyncStatus::Starting;
            } else if (_syncPalWorker->exitCode() == ExitCode::Ok) {
                // Stopped at the request of the user
                return SyncStatus::Stopped;
            } else {
                // Stopped after a fatal error (DB access, system...)
                return SyncStatus::Error;
            }
        }
    }
}

SyncStep SyncPal::step() const {
    return (_syncPalWorker ? _syncPalWorker->step() : SyncStep::None);
}

ExitCode SyncPal::fileStatus(ReplicaSide side, const SyncPath &path, SyncFileStatus &status) const {
    if (_tmpBlacklistManager && _tmpBlacklistManager->isTmpBlacklisted(path, side)) {
        if (path == Utility::sharedFolderName()) {
            status = SyncFileStatus::Success;
        } else {
            status = SyncFileStatus::Ignored;
        }
        return ExitCode::Ok;
    }

    bool found;
    if (!_syncDb->status(side, path, status, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::status");
        return ExitCode::DbError;
    }
    if (!found) {
        status = SyncFileStatus::Unknown;
        return ExitCode::Ok;
    }

    return ExitCode::Ok;
}

ExitCode SyncPal::fileSyncing(ReplicaSide side, const SyncPath &path, bool &syncing) const {
    bool found;
    if (!_syncDb->syncing(side, path, syncing, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::syncing");
        return ExitCode::DbError;
    }
    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Node not found in node table: " << Utility::formatSyncPath(path));
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

ExitCode SyncPal::setFileSyncing(ReplicaSide side, const SyncPath &path, bool syncing) {
    bool found;
    if (!_syncDb->setSyncing(side, path, syncing, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::setSyncing");
        return ExitCode::DbError;
    }
    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Node not found in node table: " << Utility::formatSyncPath(path));
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

ExitCode SyncPal::path(ReplicaSide side, const NodeId &nodeId, SyncPath &path) {
    bool found;
    if (!_syncDb->path(side, nodeId, path, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::path");
        return ExitCode::DbError;
    }

    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Node not found in node table: " << Utility::formatSyncPath(path));
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

ExitCode SyncPal::clearNodes() {
    if (!_syncDb->clearNodes()) {
        return ExitCode::DbError;
    }
    return ExitCode::Ok;
}

void SyncPal::syncPalStartCallback([[maybe_unused]] UniqueId jobId) {
    handlePropagatorJobsCompletion(SyncJobManagerSingleton::instance()->getJob(jobId));
}

void SyncPal::handlePropagatorJobsCompletion(const std::shared_ptr<AbstractJob> jobPtr) {
    if (jobPtr) {
        if (jobPtr->exitInfo().code() != ExitCode::Ok) {
            LOG_SYNCPAL_WARN(_logger, "Error in PropagatorJob");
            addError(Error(syncDbId(), ERR_ID, jobPtr->exitInfo().code(), ExitCause::Unknown));
            return;
        }

        if (jobPtr->isAborted()) {
            LOG_SYNCPAL_INFO(_logger, "Job aborted, not restarting SyncPal");
            return;
        }
        std::shared_ptr<AbstractPropagatorJob> abstractJob = std::dynamic_pointer_cast<AbstractPropagatorJob>(jobPtr);
        if (abstractJob && abstractJob->restartSyncPal()) {
            LOG_SYNCPAL_INFO(_logger, "Restarting SyncPal");
            start();
        }

        if (std::dynamic_pointer_cast<BlacklistPropagator>(jobPtr)) {
            _blacklistPropagator = nullptr;
        } else if (std::dynamic_pointer_cast<ExcludeListPropagator>(jobPtr)) {
            _excludeListPropagator = nullptr;
        } else if (std::dynamic_pointer_cast<ConflictingFilesCorrector>(jobPtr)) {
            _conflictingFilesCorrector = nullptr;
        }
    }
}

void SyncPal::addError(const Error &error) {
    if (_addError) {
        _addError(error);
    }
}

void SyncPal::addCompletedItem(const SyncDbId syncDbId, const SyncFileItem &item) {
    if (_addCompletedItem) {
        _addCompletedItem(syncDbId, item, syncHasFullyCompleted());
    }
}

void SyncPal::resolveSyncErrorsByExitCause(const ExitCause cause) {
    if (_resolveSyncErrors) {
        _resolveSyncErrors(syncDbId(), cause);
    }
}

void SyncPal::sendManyDeletesNotification(const TooManyDeletesNotificationType notificationType, const Count nbDeletes,
                                          const std::vector<SyncPath> &filesPaths) {
    if (_sendManyDeletesNotification) {
        _sendManyDeletesNotification(syncDbId(), notificationType, nbDeletes, filesPaths);
    }
}

bool SyncPal::wipeVirtualFiles() {
    LOG_SYNCPAL_INFO(_logger, "Wiping virtual files");
    if (!vfs()) {
        addError(Error(syncDbId(), ERR_ID, ExitCode::LogicError, ExitCause::Unknown));
        return false;
    }
    VirtualFilesCleaner virtualFileCleaner(localPath(), _syncDb, vfs());
    if (!virtualFileCleaner.run()) {
        LOG_SYNCPAL_WARN(_logger, "Error in VirtualFilesCleaner::run");
        addError(Error(syncDbId(), ERR_ID, virtualFileCleaner.exitInfo()));
        return false;
    }
    return true;
}

bool SyncPal::wipeOldPlaceholders() {
    LOG_SYNCPAL_INFO(_logger, "Wiping old placeholders files");
    VirtualFilesCleaner virtualFileCleaner(localPath());
    std::vector<SyncPath> failedToRemovePlaceholders;
    if (!virtualFileCleaner.removeDehydratedPlaceholders(failedToRemovePlaceholders)) {
        LOG_SYNCPAL_WARN(_logger, "Error in VirtualFilesCleaner::removeDehydratedPlaceholders");
        for (auto &failedItem: failedToRemovePlaceholders) {
            addError(Error(syncDbId(), "", "", NodeType::File, failedItem, ConflictType::None, InconsistencyType::None,
                           CancelType::None, "", virtualFileCleaner.exitInfo().code(), virtualFileCleaner.exitInfo().cause()));
        }
        return false;
    }
    return true;
}

void SyncPal::loadProgress(SyncProgress &syncProgress) const {
    const auto currentProgressInfo = progressInfo();
    if (!currentProgressInfo) {
        syncProgress = {};
        return;
    }

    syncProgress._currentFile = currentProgressInfo->completedFiles();
    syncProgress._totalFiles = std::max(currentProgressInfo->completedFiles(), currentProgressInfo->totalFiles());
    syncProgress._completedSize = currentProgressInfo->completedSize();
    syncProgress._totalSize = std::max(currentProgressInfo->completedSize(), currentProgressInfo->totalSize());
    syncProgress._estimatedRemainingTime = currentProgressInfo->totalProgress().estimatedEta();
}

void SyncPal::createSharedObjects() {
    LOG_SYNCPAL_DEBUG(_logger, "Create shared objects");
    _localOperationSet = std::make_shared<FSOperationSet>(ReplicaSide::Local);
    _remoteOperationSet = std::make_shared<FSOperationSet>(ReplicaSide::Remote);
    _localUpdateTree = std::make_shared<UpdateTree>(ReplicaSide::Local, _syncDb->rootNode());
    _remoteUpdateTree = std::make_shared<UpdateTree>(ReplicaSide::Remote, _syncDb->rootNode());
    _conflictQueue = std::make_shared<ConflictQueue>(_localUpdateTree, _remoteUpdateTree);
    _syncOps = std::make_shared<SyncOperationList>();
    setProgressInfo(std::make_shared<ProgressInfo>(shared_from_this()));

    initSharedObjects();
}

void SyncPal::freeSharedObjects() {
    LOG_SYNCPAL_DEBUG(_logger, "Free shared objects");
    {
        const auto lock = std::scoped_lock(_snapshotsMutex);
        _localSnapshot.reset();
        _remoteSnapshot.reset();
    }
    _localOperationSet.reset();
    _remoteOperationSet.reset();
    _localUpdateTree.reset();
    _remoteUpdateTree.reset();
    _conflictQueue.reset();
    _syncOps.reset();
    clearProgressInfo();

    // Check that there is no memory leak
    {
        const auto lock = std::scoped_lock(_snapshotsMutex);
        LOG_IF_FAIL(_localSnapshot.use_count() == 0);
        LOG_IF_FAIL(_remoteSnapshot.use_count() == 0);
    }
    LOG_IF_FAIL(_localOperationSet.use_count() == 0);
    LOG_IF_FAIL(_remoteOperationSet.use_count() == 0);
    // LOG_IF_FAIL(_localUpdateTree.use_count() == 0); // Can happen if handleAccessDeniedItem is deleting a node
    // LOG_IF_FAIL(_remoteUpdateTree.use_count() == 0); // Can happen if handleAccessDeniedItem is deleting a node
    LOG_IF_FAIL(_conflictQueue.use_count() == 0);
    LOG_IF_FAIL(_syncOps.use_count() == 0);
    LOG_IF_FAIL(!progressInfo());
}

void SyncPal::initSharedObjects() {
    LOG_SYNCPAL_DEBUG(_logger, "Init shared objects");
    if (_localUpdateTree) _localUpdateTree->init();
    if (_remoteUpdateTree) _remoteUpdateTree->init();

    setSyncHasFullyCompleted(false);
}

void SyncPal::resetSharedObjects() {
    LOG_SYNCPAL_DEBUG(_logger, "Reset shared objects");
    if (_localOperationSet) _localOperationSet->clear();
    if (_remoteOperationSet) _remoteOperationSet->clear();
    if (_localUpdateTree) _localUpdateTree->clear();
    if (_remoteUpdateTree) _remoteUpdateTree->clear();
    if (_conflictQueue) _conflictQueue->clear();
    if (_syncOps) _syncOps->clear();

    initSharedObjects();

    LOG_SYNCPAL_DEBUG(_logger, "Reset shared objects done");
}

void SyncPal::createWorkers(const std::chrono::seconds &startDelay) {
    LOG_SYNCPAL_DEBUG(_logger, "Create workers");
#if defined(KD_WINDOWS)
    _localFSObserverWorker = std::shared_ptr<FileSystemObserverWorker>(
            new LocalFileSystemObserverWorker_win(shared_from_this(), "Local File System Observer", "LFSO"));
#else
    _localFSObserverWorker = std::shared_ptr<FileSystemObserverWorker>(
            new LocalFileSystemObserverWorker_unix(shared_from_this(), "Local File System Observer", "LFSO"));
#endif
    // The lifetime of the remote FS observer is the same as the lifetime of the SyncPal. It is not freed when the SyncPal is
    // stopped, as it keeps a backup of the last remote snapshot, which is needed for the next sync. The backup allows to perform
    // a lightweight listing request instead of a costly full listing request on the remote server. Its reference to the SyncPal
    // is released in freeWorkers() to avoid a shared_ptr reference cycle that would prevent the destruction of both objects; it
    // is re-armed here before the worker is restarted.
    if (!_remoteFSObserverWorker) {
        _remoteFSObserverWorker = std::shared_ptr<FileSystemObserverWorker>(
                new RemoteFileSystemObserverWorker(shared_from_this(), "Remote File System Observer", "RFSO"));
    } else {
        _remoteFSObserverWorker->setSyncPal(shared_from_this());
    }
    _computeFSOperationsWorker = std::shared_ptr<ComputeFSOperationWorker>(
            new ComputeFSOperationWorker(shared_from_this(), "Compute FS Operations", "COOP"));
    _localUpdateTreeWorker = std::shared_ptr<UpdateTreeWorker>(
            new UpdateTreeWorker(shared_from_this(), "Local Tree Updater", "LTRU", ReplicaSide::Local));
    _remoteUpdateTreeWorker = std::shared_ptr<UpdateTreeWorker>(
            new UpdateTreeWorker(shared_from_this(), "Remote Tree Updater", "RTRU", ReplicaSide::Remote));
    _platformInconsistencyCheckerWorker = std::shared_ptr<PlatformInconsistencyCheckerWorker>(
            new PlatformInconsistencyCheckerWorker(shared_from_this(), "Platform Inconsistency Checker", "PICH"));
    _conflictFinderWorker =
            std::shared_ptr<ConflictFinderWorker>(new ConflictFinderWorker(shared_from_this(), "Conflict Finder", "COFD"));
    _conflictResolverWorker =
            std::shared_ptr<ConflictResolverWorker>(new ConflictResolverWorker(shared_from_this(), "Conflict Resolver", "CORE"));
    _operationsGeneratorWorker = std::shared_ptr<OperationGeneratorWorker>(
            new OperationGeneratorWorker(shared_from_this(), "Operation Generator", "OPGE"));
    _operationsSorterWorker =
            std::shared_ptr<OperationSorterWorker>(new OperationSorterWorker(shared_from_this(), "Operation Sorter", "OPSO"));
    _executorWorker = std::shared_ptr<ExecutorWorker>(new ExecutorWorker(shared_from_this(), "Executor", "EXEC"));
    _syncPalWorker = std::shared_ptr<SyncPalWorker>(new SyncPalWorker(shared_from_this(), "Main", "MAIN", startDelay));

    _tmpBlacklistManager = std::shared_ptr<TmpBlacklistManager>(new TmpBlacklistManager(shared_from_this()));
}

void SyncPal::freeWorkers() {
    LOG_SYNCPAL_DEBUG(_logger, "Free workers");
    _localFSObserverWorker.reset();

    // The remote FS observer is not freed as it keeps a backup of the last remote snapshot, which is needed for the next sync.
    // This backup allows to perform a lightweight listing request instead of a costly full listing request on the remote server.
    // The remote FS observer will be freed when the SyncPal is destroyed.
    if (_remoteFSObserverWorker) {
        _remoteFSObserverWorker->stop();
        if (_tmpBlacklistManager && _tmpBlacklistManager->hasNonExpiringItems()) {
            // The replacement blacklist must never start empty against a snapshot that omitted protected items.
            _remoteFSObserverWorker->invalidateSnapshot();
        }
        // Break the SyncPal <-> remote FS observer shared_ptr reference cycle: the worker object is kept alive but must not keep
        // the SyncPal alive. Its reference to the SyncPal is restored in createWorkers() when the SyncPal is restarted.
        _remoteFSObserverWorker->setSyncPal(nullptr);
    } else {
        LOG_SYNCPAL_WARN(_logger, "Remote FS Observer worker is null. This should not happen.");
    }

    _computeFSOperationsWorker.reset();
    _localUpdateTreeWorker.reset();
    _remoteUpdateTreeWorker.reset();
    _platformInconsistencyCheckerWorker.reset();
    _conflictFinderWorker.reset();
    _conflictResolverWorker.reset();
    _operationsGeneratorWorker.reset();
    _operationsSorterWorker.reset();
    _executorWorker.reset();
    _syncPalWorker.reset();
    _tmpBlacklistManager.reset();
}

ExitCode SyncPal::setSyncPaused(bool value) {
    bool found = false;
    if (!ParmsDb::instance()->setSyncPaused(syncDbId(), value, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::setSyncPaused");
        return ExitCode::DbError;
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Sync not found");
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

bool SyncPal::createOrOpenDb(const SyncPath &syncDbPath, const std::string &version, const std::string &targetNodeId) {
    // Create/open sync DB
    try {
        _syncDb = std::shared_ptr<SyncDb>(new SyncDb(syncDbPath.string(), targetNodeId));
    } catch (std::exception const &e) {
        const auto exceptionMsg = CommonUtility::s2ws(std::string(e.what()));
        LOGW_SYNCPAL_WARN(
                _logger, L"Error in SyncDb::SyncDb: " << Utility::formatSyncPath(syncDbPath) << L", Exception: " << exceptionMsg);
        return false;
    }

    if (!_syncDb->init(version)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in SyncDb::init: " << Utility::formatSyncPath(syncDbPath));
        _syncDb.reset();
        return false;
    }

    // Init SyncNode table cache
    SyncNodeCache::instance()->initCache(syncDbId(), _syncDb);

    return true;
}

void SyncPal::resetEstimateUpdates() {
    if (const auto currentProgressInfo = progressInfo()) currentProgressInfo->reset();
}

void SyncPal::startEstimateUpdates() {
    if (const auto currentProgressInfo = progressInfo()) currentProgressInfo->setUpdate(true);
}

void SyncPal::stopEstimateUpdates() {
    if (const auto currentProgressInfo = progressInfo()) currentProgressInfo->setUpdate(false);
}

void SyncPal::updateEstimates() {
    if (const auto currentProgressInfo = progressInfo()) currentProgressInfo->updateEstimates();
}

bool SyncPal::initProgress(const SyncFileItem &item) {
    const auto currentProgressInfo = progressInfo();
    return currentProgressInfo && currentProgressInfo->initProgress(item);
}

bool SyncPal::setProgress(const SyncPath &relativePath, int16_t progress) {
    const auto currentProgressInfo = progressInfo();
    if (!currentProgressInfo) {
        return false;
    }

    if (!currentProgressInfo->setProgress(relativePath, progress)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ProgressInfo::setProgress");
        return false;
    }

    bool found = false;
    if (!_syncDb->setStatus(ReplicaSide::Remote, relativePath, SyncFileStatus::Syncing, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::setStatus");
        return false;
    }
    if (!found) {
        SyncFileItem item;
        if (!currentProgressInfo->getSyncFileItem(relativePath, item)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncPal::getSyncFileItem");
            return false;
        }
        if (item.instruction() != SyncFileInstruction::Get && item.instruction() != SyncFileInstruction::Put) {
            LOGW_SYNCPAL_WARN(_logger, L"Node not found: " << Utility::formatSyncPath(relativePath));
            return false;
        }
    }
    return true;
}

bool SyncPal::setProgressComplete(const SyncPath &relativeLocalPath, SyncFileStatus status, const NodeId &newRemoteNodeId) {
    const auto currentProgressInfo = progressInfo();
    if (!currentProgressInfo) {
        return false;
    }

    if (!newRemoteNodeId.empty()) {
        if (!currentProgressInfo->setSyncFileItemRemoteId(relativeLocalPath, newRemoteNodeId)) {
            LOG_SYNCPAL_WARN(_logger, "Error in ProgressInfo::setSyncFileItemRemoteId");
            // Continue anyway as this is not critical, the share menu on activities will not be available for this file
        }
    }

    if (!currentProgressInfo->setProgressComplete(relativeLocalPath, status)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ProgressInfo::setProgressComplete");
        return false;
    }

    vfs()->fileStatusChanged(localPath() / relativeLocalPath, status);

    bool found = false;
    if (!_syncDb->setStatus(ReplicaSide::Local, relativeLocalPath, status, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::setStatus");
        return false;
    }
    if (!found) {
        // Can happen for a dehydrated placeholder
        LOGW_SYNCPAL_DEBUG(_logger, L"Node not found: " << Utility::formatSyncPath(relativeLocalPath));
    }
    return true;
}

void SyncPal::directDownloadCallback(const UniqueId jobId) {
    const std::scoped_lock lock(_directDownloadJobsMapMutex);
    const auto directDownloadJobsMapIt = _directDownloadJobsMap.find(jobId);
    if (directDownloadJobsMapIt == _directDownloadJobsMap.end()) {
        // No need to send a warning, the job might have been canceled, and therefor not in the map anymore
        return;
    }

    const auto downloadJob = directDownloadJobsMapIt->second;
    finalizeDirectDownload(downloadJob);
}

void SyncPal::attachDirectDownloadObservers(const UniqueId jobId, const std::function<void(UniqueId, bool)> &observer,
                                            const std::function<void(int16_t)> &progressObserver,
                                            const std::function<void(int64_t, int64_t)> &progressSizeObserver) {
    // Registers the observers of a coalesced request onto the in-flight download of `jobId`, so that the request's
    // completion and progress mirrors the shared download. The caller must hold `_directDownloadJobsMapMutex`.
    auto &observers = _directDownloadObserversMap[jobId];
    if (observer) observers.completion.push_back(observer);
    if (progressObserver) observers.progress.push_back(progressObserver);
    if (progressSizeObserver) observers.progressSize.push_back(progressSizeObserver);
}

void SyncPal::finalizeDirectDownload(const std::shared_ptr<DownloadJob> &downloadJob,
                                     const std::optional<ExitInfo> &cancelExitInfo) {
    const auto localPath = downloadJob->localPath();
    bool downloadSucceeded = true;
    if (cancelExitInfo) {
        vfs()->cancelHydrate(localPath, *cancelExitInfo);
        downloadSucceeded = false;
    } else if (downloadJob->getStatusCode() == Poco::Net::HTTPResponse::HTTP_NOT_FOUND) {
        Error error;
        error.setLevel(ErrorLevel::Node);
        error.setSyncDbId(syncDbId());
        error.setRemoteNodeId(downloadJob->remoteNodeId());
        error.setPath(localPath);
        error.setExitCode(ExitCode::BackError);
        error.setExitCause(ExitCause::NotFound);
        addError(error);

        vfs()->cancelHydrate(localPath, {ExitCode::BackError, ExitCause::NotFound});
        downloadSucceeded = false;
    } else if (!downloadJob->exitInfo() || downloadJob->isAborted() ||
               downloadJob->exitInfo().cause() == ExitCause::OperationCanceled) {
        vfs()->cancelHydrate(localPath, downloadJob->exitInfo());
        downloadSucceeded = false;
    }

    PinState newPinState = downloadSucceeded ? PinState::AlwaysLocal : PinState::OnlineOnly;
    int16_t progress = downloadSucceeded ? 100 : 0;
    VfsStatus newVfsStatus(
            {.isHydrated = downloadSucceeded, .isSyncing = !isLocalItemInSyncWithDb(localPath), .progress = progress});

    if (const ExitInfo exitInfo = _vfs->setPinState(localPath, newPinState); !exitInfo) {
        LOGW_WARN(_logger, L"Error in vfsSetPinState: " << Utility::formatSyncPath(localPath) << L": " << exitInfo);
    }

    if (const ExitInfo exitInfo = _vfs->forceStatus(localPath, newVfsStatus); !exitInfo) {
        LOGW_WARN(_logger, L"Error in vfsForceStatus: " << Utility::formatSyncPath(localPath) << L": " << exitInfo);
    }

    SyncPath absoluteLocalPath = this->localPath() / downloadJob->affectedFilePath();
    (void) _syncPathToDownloadJobMap.erase(absoluteLocalPath);
    (void) _directDownloadJobsMap.erase(downloadJob->jobId());
    for (auto it = _folderHydrationInProgress.begin(); it != _folderHydrationInProgress.end();) {
        const auto &parentFolderPath = it->first;
        if (it->second.erase(absoluteLocalPath)) {
            LOGW_INFO(_logger, L"Download of item " << Utility::formatSyncPath(downloadJob->affectedFilePath())
                                                    << L" from parent folder " << Utility::formatSyncPath(parentFolderPath)
                                                    << L" terminated.");
        }
        if (it->second.empty()) {
            // Notify the LiteSync extension that the hydration of the folder is terminated.
            if (const auto exitInfo = _vfs->updateFetchStatus(parentFolderPath, "OK"); !exitInfo) {
                LOGW_WARN(_logger,
                          L"Error in vfsUpdateFetchStatus: " << Utility::formatSyncPath(parentFolderPath) << L" : " << exitInfo);
            } else {
                LOGW_INFO(_logger, L"Hydration of folder: " << Utility::formatSyncPath(parentFolderPath) << L" terminated.");
            }
            it = _folderHydrationInProgress.erase(it);
            continue;
        }
        it++;
    }

    // Notify the completion observers (if any). The observers are invoked while `_directDownloadJobsMapMutex` is
    // locked and must therefore not call any SyncPal method (see SyncPal::addDlDirectJob).
    if (const auto observersMapIt = _directDownloadObserversMap.find(downloadJob->jobId());
        observersMapIt != _directDownloadObserversMap.end()) {
        const auto completionObservers = std::move(observersMapIt->second.completion);
        (void) _directDownloadObserversMap.erase(observersMapIt);
        for (const auto &observer: completionObservers) {
            if (observer) observer(downloadJob->jobId(), downloadSucceeded);
        }
    }
}

bool SyncPal::getSyncFileItem(const SyncPath &path, SyncFileItem &item) {
    const auto currentProgressInfo = progressInfo();
    return currentProgressInfo && currentProgressInfo->getSyncFileItem(path, item);
}

void SyncPal::resetSnapshotInvalidationCounters() {
    _localFSObserverWorker->resetInvalidateCounter();
    _remoteFSObserverWorker->resetInvalidateCounter();
}

ExitInfo SyncPal::addDlDirectJob(const SyncPath &relativePath, const SyncPath &absoluteLocalPath,
                                 const SyncPath &parentFolderPath, const std::function<void(UniqueId, bool)> &observer,
                                 const std::function<void(int16_t)> &progressObserver,
                                 const std::function<void(int64_t, int64_t)> &progressSizeObserver, bool primeHydrationFetch) {
    // A direct download for this item is already in flight: do not start a competing one. This guards the file
    // opening flow against the download that its own fetch priming triggers through MAKE_AVAILABLE_LOCALLY_DIRECT:
    // the job feeding the fetch is registered here before it runs, so the check cannot race the priming. A second
    // request for the same item joins the in-flight download: its observers are attached to the running job, so its
    // window mirrors the shared progress and closes when the download completes.
    const std::scoped_lock lock(_directDownloadJobsMapMutex);
    if (const auto pathMapIt = _syncPathToDownloadJobMap.find(absoluteLocalPath); pathMapIt != _syncPathToDownloadJobMap.end()) {
        LOGW_INFO(_logger,
                  L"A direct download is already in flight for this item - " << Utility::formatSyncPath(absoluteLocalPath));
        attachDirectDownloadObservers(pathMapIt->second, observer, progressObserver, progressSizeObserver);
        // The coalesced request must still count as a pending child of the folder being hydrated (if any): the
        // folder is reported as hydrated only when the last pending child, this one included, terminates.
        if (!parentFolderPath.empty() && _folderHydrationInProgress.contains(parentFolderPath)) {
            (void) _folderHydrationInProgress[parentFolderPath].emplace(absoluteLocalPath);
        }
        return ExitCode::Ok;
    }

    // The job preparation runs under the lock: it only performs short file system and database reads and the
    // construction of the job — nothing that acquires this mutex or waits on another thread — so holding the lock
    // removes the need for a second in-flight check after the preparation.
    std::shared_ptr<DownloadJob> job = nullptr;
    if (const auto exitInfo = prepareDirectDownloadJob(relativePath, absoluteLocalPath, primeHydrationFetch, job); !exitInfo) {
        return exitInfo;
    }

    (void) _directDownloadJobsMap.try_emplace(job->jobId(), job);
    (void) _syncPathToDownloadJobMap.try_emplace(absoluteLocalPath, job->jobId());
    auto &observers = _directDownloadObserversMap[job->jobId()];
    if (observer) observers.completion.push_back(observer);
    if (progressObserver) observers.progress.push_back(progressObserver);
    if (progressSizeObserver) observers.progressSize.push_back(progressSizeObserver);
    if (!parentFolderPath.empty() && _folderHydrationInProgress.contains(parentFolderPath)) {
        (void) _folderHydrationInProgress[parentFolderPath].emplace(absoluteLocalPath);
    }

    // Queue job
    SyncJobManagerSingleton::instance()->queueAsyncJob(job, Poco::Thread::PRIO_HIGH);

    return ExitCode::Ok;
}

ExitInfo SyncPal::prepareDirectDownloadJob(const SyncPath &relativePath, const SyncPath &absoluteLocalPath,
                                           [[maybe_unused]] bool primeHydrationFetch, std::shared_ptr<DownloadJob> &job) {
    // Resolve the identity and the size of the item from the file system and the sync database, construct the
    // hydration job and wire its callbacks: the heavy lifting of addDlDirectJob, kept out of the coalescing
    // orchestration to keep both readable.
    // Get the nodeId from the File System (not from the DB).
    // It is possible that an element of the path has been renamed and that the change has not yet been synchronized.
    NodeId localNodeId;
    if (!IoHelper::getNodeId(absoluteLocalPath, localNodeId)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::getNodeId for " << Utility::formatSyncPath(absoluteLocalPath));
        return {ExitCode::SystemError, ExitCause::NotFound};
    }

    NodeId remoteNodeId;
    bool found = false;
    if (!_syncDb->correspondingNodeId(ReplicaSide::Local, localNodeId, remoteNodeId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::correspondingNodeId");
        return ExitCode::DbError;
    }
    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Node not found in node table for localNodeId=" << CommonUtility::s2ws(localNodeId));
        return {ExitCode::DataError, ExitCause::NotFound};
    }

    int64_t expectedSize = -1;
    if (!_syncDb->size(ReplicaSide::Local, localNodeId, expectedSize, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::size");
        return ExitCode::DbError;
    }
    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Node not found in node table for localNodeId=" << CommonUtility::s2ws(localNodeId));
        return {ExitCode::DataError, ExitCause::NotFound};
    }

    // Hydration job
    try {
        job = std::make_shared<DownloadJob>(
                vfs(), _cacheDirectory, DownloadJob::FileDownloadInfo{driveDbId(), remoteNodeId, absoluteLocalPath, expectedSize},
                DownloadJob::DateTimePolicy::IgnoreDateTime);
        if (!job) {
            LOG_SYNCPAL_WARN(_logger, "Memory allocation error");
            return ExitCode::SystemError;
        }
    } catch (const std::exception &e) {
        LOG_SYNCPAL_WARN(Log::instance()->getLogger(), "Error in DownloadJob::DownloadJob: error=" << e.what());
        addError(Error(syncDbId(), ERR_ID, ExitCode::Unknown, ExitCause::Unknown));
        return exception2ExitCode(e);
    }

    job->setAffectedFilePath(relativePath);
#if defined(KD_WINDOWS)
    job->setPrimeHydrationFetch(primeHydrationFetch);
#endif

    std::function<void(UniqueId)> callback = std::bind_front(&SyncPal::directDownloadCallback, this);
    job->setAdditionalCallback(callback);
    job->setScope(Scope::Extension);

    // Use a weak_ptr to avoid a reference cycle:
    // The job owns the progress callback, and capturing a shared_ptr<SyncJob> inside
    // the callback would create a cycle (job → callback → job).
    // This would prevent the job from being destroyed after completion and removal
    // from the job map, resulting in a memory leak.
    std::weak_ptr<SyncJob> weakJobPtr = job;
    const auto jobId = job->jobId();
    // The progress observers of every request coalesced onto this download live in the observers map: the callbacks
    // below fan the updates out to all of them (the initiating request and the coalesced ones alike).
    const auto progressPercentCallback = [this, weakJobPtr, jobId](UniqueId,
                                                                   int16_t progress // %
                                         ) {
        auto job = weakJobPtr.lock();
        if (!job) {
            LOG_SYNCPAL_WARN(_logger, "Job no longer exists in progress callback");
            return;
        }

        if (!setProgress(job->affectedFilePath(), progress)) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in SyncPal::setProgress: " << Utility::formatSyncPath(job->affectedFilePath()));
        }

        const std::scoped_lock lock(_directDownloadJobsMapMutex);
        if (const auto observersMapIt = _directDownloadObserversMap.find(jobId);
            observersMapIt != _directDownloadObserversMap.end()) {
            for (const auto &progressObserver: observersMapIt->second.progress) {
                if (progressObserver) progressObserver(progress);
            }
        }
    };

    job->setProgressPercentCallback(progressPercentCallback);
    job->setProgressSizeCallback([this, jobId](UniqueId, const int64_t receivedBytes, const int64_t totalBytes) {
        const std::scoped_lock lock(_directDownloadJobsMapMutex);
        if (const auto observersMapIt = _directDownloadObserversMap.find(jobId);
            observersMapIt != _directDownloadObserversMap.end()) {
            for (const auto &progressSizeObserver: observersMapIt->second.progressSize) {
                if (progressSizeObserver) progressSizeObserver(receivedBytes, totalBytes);
            }
        }
    });

    return ExitCode::Ok;
}

void SyncPal::monitorFolderHydration(const SyncPath &absoluteLocalPath) {
    const std::scoped_lock lock(_directDownloadJobsMapMutex);
    (void) _folderHydrationInProgress.try_emplace(absoluteLocalPath);
    LOGW_INFO(_logger, L"Monitoring folder hydration: " << Utility::formatSyncPath(absoluteLocalPath));
}

ExitCode SyncPal::cancelDlDirectJobs(const std::vector<SyncPath> &fileList) {
    for (const auto &filePath: fileList) {
        const std::scoped_lock lock(_directDownloadJobsMapMutex);

        if (const auto itId = _syncPathToDownloadJobMap.find(filePath); itId != _syncPathToDownloadJobMap.end()) {
            if (const auto itJob = _directDownloadJobsMap.find(itId->second); itJob != _directDownloadJobsMap.end()) {
                // Finalize now since an aborted job might be discarded by the job manager without its callback being called
                const auto downloadJob = itJob->second;
                downloadJob->abort();
                finalizeDirectDownload(downloadJob, ExitInfo(ExitCode::Ok, ExitCause::OperationCanceled));
            }
        }
        if (_folderHydrationInProgress.contains(filePath)) {
            _vfs->cancelHydrate(filePath);
            (void) _folderHydrationInProgress.erase(filePath);
        }
    }

    return ExitCode::Ok;
}

ExitCode SyncPal::cancelAllDlDirectJobs() {
    LOG_SYNCPAL_INFO(_logger, "Cancelling all direct download jobs");

    const std::scoped_lock<std::mutex> lock(_directDownloadJobsMapMutex);
    for (const auto &[parentFolderPath, _]: _folderHydrationInProgress) {
        _vfs->cancelHydrate(parentFolderPath);
    }
    _folderHydrationInProgress.clear();

    // Copy the map since finalizeDirectDownload removes the jobs from it
    const auto directDownloadJobsMap = _directDownloadJobsMap;
    for (const auto &[jobId, downloadJob]: directDownloadJobsMap) {
        LOG_SYNCPAL_DEBUG(_logger, "Cancelling download job " << jobId);
        downloadJob->abort();
        // Finalize now since an aborted job might be discarded by the job manager without its callback being called
        finalizeDirectDownload(downloadJob, ExitCode::SyncPaused);
    }

    LOG_SYNCPAL_INFO(_logger, "Cancelling all direct download jobs done");

    return ExitCode::Ok;
}

void SyncPal::setSyncHasFullyCompletedInParams(bool syncHasFullyCompleted) {
    setSyncHasFullyCompleted(syncHasFullyCompleted);

    bool found = false;
    if (!ParmsDb::instance()->setSyncHasFullyCompleted(syncDbId(), syncHasFullyCompleted, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::setSyncHasFullyCompleted");
        return;
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Sync not found");
    }
}

ExitInfo SyncPal::isRootFolderValid() {
    if (NodeId rootNodeId; IoHelper::getNodeId(localPath(), rootNodeId)) {
        if (rootNodeId.empty()) {
            LOGW_SYNCPAL_WARN(_logger, L"Unable to get root folder nodeId: " << Utility::formatSyncPath(localPath()));
            return {ExitCode::SystemError, Utility::exitCauseFromInaccessibleSyncDirectory(localPath())};
        }

        if (localNodeId().empty()) {
            if (ExitInfo exitInfo = setLocalNodeId(rootNodeId); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in SyncPal::setLocalNodeId: " << exitInfo);
                return exitInfo;
            }
            return ExitCode::Ok;
        }

        return localNodeId() == rootNodeId ? ExitInfo(ExitCode::Ok) : ExitInfo(ExitCode::DataError, ExitCause::SyncDirChanged);
    } else {
        LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::getNodeId for root folder: " << Utility::formatSyncPath(localPath()));
        return {ExitCode::SystemError, Utility::exitCauseFromInaccessibleSyncDirectory(localPath())};
    }
}

ExitInfo SyncPal::setLocalNodeId(const NodeId &localNodeId) {
    _syncInfo.localNodeId = localNodeId;
    Sync sync;
    bool found = false;
    if (!ParmsDb::instance()->selectSync(syncDbId(), sync, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::selectSync");
        return ExitCode::DbError;
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Sync not found");
        return ExitCode::DataError;
    }

    sync.setLocalNodeId(localNodeId);
    if (!ParmsDb::instance()->updateSync(sync, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::updateSync");
        return ExitCode::DbError;
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Sync not found");
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

ExitInfo SyncPal::selectSync(Sync &sync) {
    sync = {};
    bool found = false;

    if (!ParmsDb::instance()->selectSync(syncDbId(), sync, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::selectSync");
        return {ExitCode::DbError, ExitCause::DbAccessError};
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Sync not found");
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    return ExitCode::Ok;
}

ExitInfo SyncPal::updateSync(const Sync &sync) {
    bool found = false;

    if (!ParmsDb::instance()->updateSync(sync, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::updateSync");
        return {ExitCode::DbError, ExitCause::DbAccessError};
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Sync not found");
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    return ExitCode::Ok;
}

ExitInfo SyncPal::setRootFolderCursor(const CursorData &cursorData) {
    Sync sync;
    if (const auto exitInfo = selectSync(sync); !exitInfo) return exitInfo;

    sync.setRootFolderCursor(cursorData);

    return updateSync(sync);
}

ExitInfo SyncPal::getRootFolderCursor(CursorData &cursorData) {
    Sync sync;
    if (const auto exitInfo = selectSync(sync); !exitInfo) return exitInfo;

    cursorData = sync.rootFolderCursor();

    return ExitCode::Ok;
}

std::shared_ptr<ConstSnapshot> SyncPal::snapshot(const ReplicaSide side) const {
    LOG_IF_FAIL(side != ReplicaSide::Unknown);
    if (side == ReplicaSide::Unknown) {
        LOG_ERROR(_logger, "Call to SyncPal::snapshot with 'ReplicaSide::Unknown').");
        return nullptr;
    }
    const auto lock = std::scoped_lock(_snapshotsMutex);
    LOG_IF_FAIL(_localSnapshot);
    LOG_IF_FAIL(_remoteSnapshot);
    return (side == ReplicaSide::Local ? _localSnapshot : _remoteSnapshot);
}

const LiveSnapshot &SyncPal::liveSnapshot(ReplicaSide side) const {
    LOG_IF_FAIL(side != ReplicaSide::Unknown);
    LOG_IF_FAIL(_localFSObserverWorker);
    LOG_IF_FAIL(_remoteFSObserverWorker);
    return (side == ReplicaSide::Local ? _localFSObserverWorker->liveSnapshot() : _remoteFSObserverWorker->liveSnapshot());
}

uint64_t SyncPal::nbManagedItems() const {
    const auto lfso = _localFSObserverWorker;
    const auto rfso = _remoteFSObserverWorker;
    if (!lfso || !rfso) return 0;
    if (lfso->initializing())
        return lfso->liveSnapshot()
                .nbItems(); // lfso is always slower than rfso, so if it is still initializing, we return its count
    return std::max(lfso->liveSnapshot().nbItems(), rfso->liveSnapshot().nbItems());
}

std::shared_ptr<FSOperationSet> SyncPal::operationSet(ReplicaSide side) const {
    if (side == ReplicaSide::Unknown) {
        LOG_ERROR(_logger, "Call to SyncPal::operationSet with 'ReplicaSide::Unknown').");
        return nullptr;
    }
    return (side == ReplicaSide::Local ? _localOperationSet : _remoteOperationSet);
}

std::shared_ptr<UpdateTree> SyncPal::updateTree(ReplicaSide side) const {
    if (side == ReplicaSide::Unknown) {
        LOG_ERROR(_logger, "Call to SyncPal::updateTree with 'ReplicaSide::Unknown').");
        return nullptr;
    }
    return (side == ReplicaSide::Local ? _localUpdateTree : _remoteUpdateTree);
}

std::shared_ptr<ProgressInfo> SyncPal::progressInfo() const {
    const std::scoped_lock lock(_progressInfoMutex);
    return _progressInfo;
}

void SyncPal::setProgressInfo(std::shared_ptr<ProgressInfo> progressInfo) {
    const std::scoped_lock lock(_progressInfoMutex);
    _progressInfo = std::move(progressInfo);
}

void SyncPal::clearProgressInfo() {
    std::shared_ptr<ProgressInfo> progressInfoToRelease;
    {
        const std::scoped_lock lock(_progressInfoMutex);
        progressInfoToRelease = std::move(_progressInfo);
    }
}

void SyncPal::createProgressInfo() {
    setProgressInfo(std::make_shared<ProgressInfo>(shared_from_this()));
}

ExitCode SyncPal::fileRemoteIdFromLocalPath(const SyncPath &path, NodeId &nodeId) const {
    DbNodeId dbNodeId = -1;
    bool found = false;
    if (!_syncDb->dbId(ReplicaSide::Local, path, dbNodeId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
        return ExitCode::DbError;
    }
    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Node not found in node table: " << Utility::formatSyncPath(path));
        return ExitCode::DataError;
    }

    if (!_syncDb->id(ReplicaSide::Remote, dbNodeId, nodeId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::id");
        return ExitCode::DbError;
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Node not found in node table for ID=" << dbNodeId);
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

ExitInfo SyncPal::checkIfExistsOnServer(const SyncPath &path, bool &exists) const {
    exists = false;

    if (!isRunning() || !_remoteFSObserverWorker) return {ExitCode::SyncPaused};

    // Path is normalized on server side
    SyncPath normalizedPath;
    if (!Utility::normalizedSyncPath(path, normalizedPath)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in Utility::normalizedSyncPath: " << Utility::formatSyncPath(path));
        return ExitCode::SystemError;
    }

    NodeId nodeId;
    if (const auto exitInfo = liveSnapshot(ReplicaSide::Remote).getItemId(normalizedPath, nodeId); !exitInfo) {
        if (exitInfo.cause() == ExitCause::NotFound) {
            exists = false;
            return ExitCode::Ok;
        } else {
            return exitInfo;
        }
    }

    exists = true;
    return ExitCode::Ok;
}

ExitInfo SyncPal::checkIfCanShareItem(const SyncPath &path, bool &canShare) const {
    canShare = false;

    if (!isRunning() || !_remoteFSObserverWorker) return ExitCode::SyncPaused;

    // Path is normalized on server side
    SyncPath normalizedPath;
    if (!Utility::normalizedSyncPath(path, normalizedPath)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in Utility::normalizedSyncPath: " << Utility::formatSyncPath(path));
        return ExitCode::SystemError;
    }

    NodeId nodeId;
    if (const auto exitInfo = liveSnapshot(ReplicaSide::Remote).getItemId(normalizedPath, nodeId); !exitInfo) return exitInfo;
    canShare = liveSnapshot(ReplicaSide::Remote).canShare(nodeId);
    return ExitCode::Ok;
}

ExitInfo SyncPal::checkIfExistsOnServer(const NodeId &localNodeId, bool &exists) const {
    exists = false;

    if (!syncDb()) {
        LOG_WARN(_logger, "SyncDb is not available in checkIfExistsOnServer");
        return ExitCode::DataError;
    }

    NodeId remoteNodeId;
    if (!syncDb()->correspondingNodeId(ReplicaSide::Local, localNodeId, remoteNodeId, exists)) {
        LOG_WARN(_logger, "Error in SyncDb::correspondingNodeId");
        return ExitCode::DbError;
    }

    if (!exists) return ExitCode::Ok;

    if (isRunning() && _remoteFSObserverWorker && liveSnapshot(ReplicaSide::Remote).isValid()) {
        exists = liveSnapshot(ReplicaSide::Remote).exists(remoteNodeId);
        return ExitCode::Ok;
    }

    // If the sync is not running, we call the server to check if the node exists.
    // This is a costly operation, but it is necessary to ensure that we have the correct information.
    std::unique_ptr<GetFileInfoJob> job;
    try {
        job = std::make_unique<GetFileInfoJob>(driveDbId(), remoteNodeId);
    } catch (const JobException &e) {
        LOG_WARN(_logger, "Error in GetFileInfoJob constructor for nodeId=" << remoteNodeId << ": " << e.what());
        return ExitCode::DataError;
    }

    job->runSynchronously();

    if (job->exitInfo() && job->getStatusCode() == Poco::Net::HTTPResponse::HTTP_OK) {
        exists = true;
        return ExitCode::Ok;
    }

    if (job->getStatusCode() == Poco::Net::HTTPResponse::HTTP_FORBIDDEN) {
        exists = false;
        LOG_DEBUG(_logger, "Access forbidden for remote node ID: " << remoteNodeId << " ");
        return {ExitCode::BackError, ExitCause::FileAccessError};
    }

    if (job->getStatusCode() == Poco::Net::HTTPResponse::HTTP_NOT_FOUND) {
        exists = false;
        LOGW_DEBUG(_logger, L"Item not found on server for remote node ID: " << CommonUtility::s2ws(remoteNodeId));
        return ExitCode::Ok;
    }

    LOG_ERROR(_logger, "Error in GetFileInfoJob for remote node ID: " << remoteNodeId << ": " << job->exitInfo());
    return job->exitInfo();
}

ExitCode SyncPal::syncIdSet(SyncNodeType type, NodeSet &nodeIdSet) {
    ExitCode exitCode = SyncNodeCache::instance()->syncNodes(syncDbId(), type, nodeIdSet);
    if (exitCode != ExitCode::Ok) {
        LOG_SYNCPAL_WARN(Log::instance()->getLogger(), "Error in SyncNodeCache::syncNodes");
        return exitCode;
    }

    return ExitCode::Ok;
}

ExitCode SyncPal::setSyncIdSet(SyncNodeType type, const NodeSet &nodeIdSet) {
    ExitCode exitCode = SyncNodeCache::instance()->update(syncDbId(), type, nodeIdSet);
    if (exitCode != ExitCode::Ok) {
        LOG_SYNCPAL_WARN(Log::instance()->getLogger(), "Error in SyncNodeCache::syncNodes");
        return exitCode;
    }

    return ExitCode::Ok;
}

ExitInfo SyncPal::propagateSyncIdSetChange(const bool restartSync) {
    setUpBlacklistPropagator(restartSync);
    ExitInfo exitInfo = _blacklistPropagator->runSynchronously();
    handlePropagatorJobsCompletion(_blacklistPropagator);
    return exitInfo;
}

ExitCode SyncPal::propagateSyncIdSetChangeAsync(const bool restartSync) {
    setUpBlacklistPropagator(restartSync);
    _blacklistPropagator->setAdditionalCallback(std::bind_front(&SyncPal::syncPalStartCallback, this));
    SyncJobManagerSingleton::instance()->queueAsyncJob(_blacklistPropagator, Poco::Thread::PRIO_HIGHEST);
    return ExitCode::Ok;
}

ExitInfo SyncPal::propagateExcludeListChange() {
    setUpExcludelistPropagator();
    ExitInfo exitInfo = _excludeListPropagator->runSynchronously();
    handlePropagatorJobsCompletion(_excludeListPropagator);
    return exitInfo;
}

ExitCode SyncPal::propagateExcludeListChangeAsync() {
    setUpExcludelistPropagator();
    _excludeListPropagator->setAdditionalCallback(std::bind_front(&SyncPal::syncPalStartCallback, this));
    SyncJobManagerSingleton::instance()->queueAsyncJob(_excludeListPropagator, Poco::Thread::PRIO_HIGHEST);
    return ExitCode::Ok;
}

ExitCode SyncPal::fixConflictingFilesAsync(const std::vector<Error> &keepLocalErrorList,
                                           const std::vector<Error> &keepRemoteErrorList) {
    setUpConflictingFilesCorrector(keepLocalErrorList, keepRemoteErrorList);
    _conflictingFilesCorrector->setAdditionalCallback(std::bind_front(&SyncPal::syncPalStartCallback, this));
    SyncJobManagerSingleton::instance()->queueAsyncJob(_conflictingFilesCorrector, Poco::Thread::PRIO_HIGHEST);
    return ExitCode::Ok;
}

ExitCode SyncPal::fixConflictingFiles(const std::vector<Error> &keepLocalErrorList, const std::vector<Error> &keepRemoteErrorList,
                                      std::vector<ErrorDbId> &removedErrorsDbIds) {
    setUpConflictingFilesCorrector(keepLocalErrorList, keepRemoteErrorList);
    ExitInfo exitInfo = _conflictingFilesCorrector->runSynchronously();

    if (exitInfo) removedErrorsDbIds = _conflictingFilesCorrector->removedErrorsDbIds();

    handlePropagatorJobsCompletion(_conflictingFilesCorrector);
    if (!exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in ConflictingFilesCorrector::runSynchronously: " << exitInfo);
        return exitInfo;
    }
    return ExitCode::Ok;
}

void SyncPal::setUpConflictingFilesCorrector(const std::vector<Error> &keepLocalErrorList,
                                             const std::vector<Error> &keepRemoteErrorList) {
    bool restartSync = isRunning();
    if (restartSync) {
        stop();
    }

    if (_conflictingFilesCorrector) {
        LOG_SYNCPAL_INFO(_logger, "ConflictingFilesCorrector is already running, aborting the current process");
        _conflictingFilesCorrector->abort();
        restartSync = _conflictingFilesCorrector->restartSyncPal();
    }

    _conflictingFilesCorrector.reset(new ConflictingFilesCorrector(shared_from_this(), keepLocalErrorList, keepRemoteErrorList));
    _conflictingFilesCorrector->setRestartSyncPal(restartSync);
}

void SyncPal::setUpBlacklistPropagator(const bool restartSync) {
    bool shouldRestartSync = restartSync && isRunning();
    if (shouldRestartSync) {
        stop();
    }

    if (_blacklistPropagator) {
        LOG_SYNCPAL_WARN(_logger, "BlacklistPropagator is already running, aborting the current process.");
        _blacklistPropagator->abort();
        shouldRestartSync = _blacklistPropagator->restartSyncPal();
    }

    _blacklistPropagator.reset(new BlacklistPropagator(shared_from_this()));
    _blacklistPropagator->setRestartSyncPal(shouldRestartSync);
}

void SyncPal::setUpExcludelistPropagator() {
    bool restartSync = isRunning();
    if (restartSync) {
        stop();
    }

    if (_excludeListPropagator) {
        LOG_SYNCPAL_INFO(_logger, "ExcludeListPropagator is already running, aborting the current process.");
        _excludeListPropagator->abort();
        restartSync = _excludeListPropagator->restartSyncPal();
    }

    _excludeListPropagator.reset(new ExcludeListPropagator(shared_from_this()));
    _excludeListPropagator->setRestartSyncPal(restartSync);
}

ExitCode SyncPal::fixCorruptedFile(const std::unordered_map<NodeId, SyncPath> &localFileMap) {
    for (const auto &localFileInfo: localFileMap) {
        SyncPath destPath;
        if (ExitCode exitCode = PlatformInconsistencyCheckerUtility::renameLocalFile(
                    localPath(), localFileInfo.second, PlatformInconsistencyCheckerUtility::SuffixType::Conflict, &destPath);
            exitCode != ExitCode::Ok) {
            LOGW_SYNCPAL_WARN(_logger, L"Fail to rename " << Utility::formatSyncPath(localFileInfo.second) << L" into "
                                                          << Utility::formatSyncPath(destPath));

            return exitCode;
        }

        DbNodeId dbId = -1;
        bool found = false;
        if (!_syncDb->dbId(ReplicaSide::Local, localFileInfo.first, dbId, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId for nodeId=" << localFileInfo.first);
            return ExitCode::DbError;
        }
        if (found) {
            if (!_syncDb->deleteNode(dbId, found)) {
                LOG_SYNCPAL_ERROR(_logger, "Error in SyncDb::deleteNode for DB node ID=" << dbId);
                return ExitCode::DbError;
            }
        }

        // Ok if not found, we do not want this node in the DB anymore
    }

    return ExitCode::Ok;
}

void SyncPal::start(const std::chrono::seconds &startDelay) {
    LOG_SYNCPAL_DEBUG(_logger, "SyncPal start");

    // Load VFS mode
    Sync sync;
    bool found;
    if (!ParmsDb::instance()->selectSync(syncDbId(), sync, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::selectSync");
        addError(Error(syncDbId(), ERR_ID, ExitCode::DbError, ExitCause::Unknown));
        return;
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Sync not found in sync table for syncDbId=" << syncDbId());
        addError(Error(syncDbId(), ERR_ID, ExitCode::DataError, ExitCause::Unknown));
        return;
    }
    setVfsMode(sync.virtualFileMode());

    // When the Windows shell extension is uninstalled, the sync root is unregistered and all placeholders are deleted.
    // The sync root is then registered again (with a new registration time) on next VFS start. To avoid propagating those
    // deletions to the server, all local deletes are reverted if the registration time is later than the stored reference
    // (the last known registration time, or the DB migration time for syncs created before this field existed).
    // A stored reference of 0 (new sync or VFS mode change) means that the current registration is legitimate.
    // The stored reference is only updated once the revert succeeded, so that an interruption (e.g. app closed before
    // reaching this point) is handled on the next start.
    // An empty (0) registration time (macOS, VFS off, or unknown) means nothing to do.
    if (const SyncTime vfsRegisteredAt = vfs() ? vfs()->registeredAt() : 0;
        vfsRegisteredAt != 0 && vfsRegisteredAt != sync.vfsRegisteredAt()) {
        if (sync.vfsRegisteredAt() != 0 && vfsRegisteredAt > sync.vfsRegisteredAt()) {
            LOG_SYNCPAL_INFO(_logger, "VFS sync root registered at " << vfsRegisteredAt << ", after reference time "
                                                                     << sync.vfsRegisteredAt()
                                                                     << ", reverting all local deletes");
            if (!syncDb()->revertAllLocalDeletes()) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::revertAllLocalDeletes");
                addError(Error(syncDbId(), ERR_ID, ExitCode::SystemError, ExitCause::UnableToStartVfs));
                return;
            }
        }

        sync.setVfsRegisteredAt(vfsRegisteredAt);
        if (!ParmsDb::instance()->updateSync(sync, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in ParmsDb::updateSync");
        } else if (!found) {
            LOG_SYNCPAL_WARN(_logger, "Sync not found in sync table for syncDbId=" << syncDbId());
        }
    }

    // Clear tmp blacklist
    SyncNodeCache::instance()->update(syncDbId(), SyncNodeType::TmpRemoteBlacklist, NodeSet());
    SyncNodeCache::instance()->update(syncDbId(), SyncNodeType::TmpLocalBlacklist, NodeSet());

    // Create and init shared objects
    createSharedObjects();

    // Create workers
    createWorkers(startDelay);

    // Reset paused flag
    ExitCode exitCode = setSyncPaused(false);
    if (exitCode != ExitCode::Ok) {
        LOG_SYNCPAL_DEBUG(_logger, "Error in SyncPal::setSyncPaused");
        addError(Error(syncDbId(), ERR_ID, exitCode, ExitCause::Unknown));
        return;
    }

    exitCode = cleanOldUploadSessionTokens();
    if (exitCode != ExitCode::Ok) {
        LOG_SYNCPAL_DEBUG(_logger, "Error in SyncPal::cleanOldUploadSessionTokens");
        addError(Error(syncDbId(), ERR_ID, exitCode, ExitCause::Unknown));
    }

    // Start main worker
    _syncPalWorker->start();

    LOG_SYNCPAL_DEBUG(_logger, "SyncPal started");
}

void SyncPal::pause() {
    if (_syncPalWorker) {
        if (!_syncPalWorker->isRunning()) {
            LOG_SYNCPAL_DEBUG(_logger, "SyncPal is not running");
            return;
        }

        // Pause main worker
        _syncPalWorker->pause();

        setIsPaused(true);
    }
}

void SyncPal::unpause() {
    if (_syncPalWorker) {
        if (!_syncPalWorker->isRunning()) {
            LOG_SYNCPAL_DEBUG(_logger, "SyncPal is not running");
            return;
        }

        ExitCode exitCode = cleanOldUploadSessionTokens();
        if (exitCode != ExitCode::Ok) {
            LOG_SYNCPAL_DEBUG(_logger, "Error in SyncPal::cleanOldUploadSessionTokens");
            addError(Error(syncDbId(), ERR_ID, exitCode, ExitCause::Unknown));
        }

        // Unpause main worker
        _syncPalWorker->unpause();

        setIsPaused(false);
    }
}

std::chrono::time_point<std::chrono::steady_clock> SyncPal::pauseTime() const {
    if (_syncPalWorker) {
        return _syncPalWorker->pauseTime();
    }
    return std::chrono::steady_clock::now();
}

int64_t SyncPal::pauseDuration() const {
    if (_syncPalWorker) {
        return _syncPalWorker->pauseDuration();
    }
    return defaultPauseDuration; // Default: 1 min
}

void SyncPal::stop(PauseCaller caller, DbBehaviorAfterStop behavior) {
    if (_syncPalWorker) {
        if (_syncPalWorker->isRunning()) {
            // Stop main worker
            _syncPalWorker->stop();
            _syncPalWorker->waitForExit();
        }
    }

    // Stop direct download jobs
    (void) cancelAllDlDirectJobs();

    if (caller == PauseCaller::User) {
        // Set paused flag

        if (const auto exitCode = setSyncPaused(true); exitCode != ExitCode::Ok) {
            LOG_SYNCPAL_DEBUG(_logger, "Error in SyncPal::setSyncPaused");
            addError(Error(syncDbId(), ERR_ID, exitCode, ExitCause::Unknown));
        }
    }

    // Free workers
    freeWorkers();

    // The Remote File System Observer Worker has the lifetime of SyncPal.
    if (behavior == DbBehaviorAfterStop::Remove) _remoteFSObserverWorker.reset();

    // Free shared objects
    freeSharedObjects();

    _syncDb->setAutoDelete(behavior == DbBehaviorAfterStop::Remove);
}

bool SyncPal::isPaused() const {
    return _syncPalWorker && _syncPalWorker->isPaused();
}

bool SyncPal::pauseAsked() const {
    return _syncPalWorker && _syncPalWorker->pauseAsked();
}

bool SyncPal::isIdle() const {
    if (_syncPalWorker) {
        return (_syncPalWorker->step() == SyncStep::Idle && !restart());
    }
    return false;
}

ExitCode SyncPal::cleanOldUploadSessionTokens() {
    std::vector<UploadSessionToken> uploadSessionTokenList;
    if (!_syncDb->selectAllUploadSessionTokens(uploadSessionTokenList)) {
        LOG_WARN(_logger, "Error in SyncDb::selectAllUploadSessionTokens");
        return ExitCode::DbError;
    }

    for (auto &uploadSessionToken: uploadSessionTokenList) {
        try {
            auto job = std::make_shared<UploadSessionCancelJob>(UploadSessionType::Drive, driveDbId(), "",
                                                                uploadSessionToken.token());
            ExitCode exitCode = job->runSynchronously();
            if (exitCode != ExitCode::Ok) {
                LOG_SYNCPAL_WARN(_logger, "Error in UploadSessionCancelJob::runSynchronously: code=" << exitCode);
                if (exitCode == ExitCode::NetworkError) {
                    return exitCode;
                }
            }

            if (job->hasHttpError()) {
                LOG_SYNCPAL_WARN(_logger, "Upload Session Token: " << uploadSessionToken.token()
                                                                   << " has already been canceled or has expired.");
            }
        } catch (const std::exception &e) {
            LOG_WARN(_logger, "Error in UploadSessionCancelJob: error=" << e.what());
            return exception2ExitCode(e);
        }
    }

    if (!_syncDb->deleteAllUploadSessionToken()) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::selectAllUploadSessionTokens");
        return ExitCode::DbError;
    }

    return ExitCode::Ok;
}

bool SyncPal::isDownloadOngoing(const SyncPath &localPath) {
    if (_syncPathToDownloadJobMap.find(localPath) != _syncPathToDownloadJobMap.end()) {
        return true;
    }

    for (const auto &[path, _]: _syncPathToDownloadJobMap) {
        if (CommonUtility::isSubDir(localPath, path)) {
            return true;
        }
    }

    return false;
}

void SyncPal::fixInconsistentFileNames() {
    if (_syncDb->fromVersion().empty()) {
        // New DB
        return;
    }

    std::string dbFromVersionNumber = CommonUtility::dbVersionNumber(_syncDb->fromVersion());
    if (CommonUtility::isVersionLower(dbFromVersionNumber, "3.4.9")) {
        LOG_DEBUG(KDC::Log::instance()->getLogger(), "Fix inconsistent file names");

        std::vector<DbNode> dbNodeList;
        if (!_syncDb->selectAllRenamedNodes(dbNodeList, false)) {
            LOG_WARN(KDC::Log::instance()->getLogger(), "Error in SyncDb::selectAllRenamedNodes");
            return;
        }

        LOG_DEBUG(KDC::Log::instance()->getLogger(), "Delete " << dbNodeList.size() << " files");
        for (DbNode &dbNode: dbNodeList) {
            SyncPath oldLocalPath;
            SyncPath remotePath;
            bool found;
            if (!_syncDb->path(dbNode.nodeId(), oldLocalPath, remotePath, found)) {
                LOG_WARN(KDC::Log::instance()->getLogger(), "Error in SyncDb::path");
                continue;
            }
            if (!found) {
                LOG_WARN(KDC::Log::instance()->getLogger(), "Node not found for id=" << dbNode.nodeId());
                continue;
            }

            found = false;
            if (!_syncDb->deleteNode(dbNode.nodeId(), found)) {
                LOG_WARN(KDC::Log::instance()->getLogger(), "Node not found for id=" << dbNode.nodeId());
                continue;
            }
            if (!found) {
                LOG_WARN(KDC::Log::instance()->getLogger(), "Node not found for id=" << dbNode.nodeId());
                continue;
            }

            GenericLocalDeleteJob deleteJob(
                    localPath(), oldLocalPath, _cacheDirectory,
                    GenericLocalDeleteJob::ForceHardDelete::Yes); // Hard delete to make sure we do not put dehydrated placeholder
                                                                  // in the trash.
            deleteJob.runSynchronously();
        }
    }
}

void SyncPal::fixNodeTableDeleteItemsWithNullParentNodeId() {
    // Delete nodes with parentNodeId == NULL
    LOG_DEBUG(KDC::Log::instance()->getLogger(), "Delete nodes with parentNodeId == NULL");

    if (!_syncDb->deleteNodesWithNullParentNodeId()) {
        LOG_WARN(KDC::Log::instance()->getLogger(), "Error in SyncDb::deleteNodesWithNullParentNodeId");
        return;
    }
}

void SyncPal::increaseErrorCount(const NodeId &nodeId, const NodeType type, const SyncPath &relativePath, const ReplicaSide side,
                                 const ExitInfo exitInfo /*= ExitInfo()*/) {
    if (_tmpBlacklistManager)
        _tmpBlacklistManager->increaseErrorCount(nodeId, type, relativePath, side, itemSnapshotRevision(nodeId, side), exitInfo);
}

void SyncPal::blacklistTemporarily(const NodeId &nodeId, const SyncPath &relativePath, const ReplicaSide side,
                                   const TmpBlacklistManager::TmpBlacklistPolicy policy) {
    if (!_tmpBlacklistManager) {
        LOG_SYNCPAL_WARN(_logger, "Cannot blacklist node " << nodeId << " without a temporary blacklist manager");
        return;
    }

    (void) _tmpBlacklistManager->blacklistItem(nodeId, relativePath, side, itemSnapshotRevision(nodeId, side), policy);
}

bool SyncPal::isTmpBlacklisted(const SyncPath &relativePath, const ReplicaSide side) const {
    if (_tmpBlacklistManager) return _tmpBlacklistManager->isTmpBlacklisted(relativePath, side);
    return false;
}

bool SyncPal::isSubtreeTmpBlacklisted(const SyncPath &relativeLocalPath) const {
    if (_tmpBlacklistManager) return _tmpBlacklistManager->subtreeContainsTmpBlacklistedItem(relativeLocalPath);
    return false;
}

void SyncPal::clearTmpBlacklist(const TmpBlacklistManager::TmpBlacklistClearPolicy policy) {
    if (_tmpBlacklistManager) _tmpBlacklistManager->clear(policy);
}

void SyncPal::refreshTmpBlacklist() {
    // Refresh the temporary blacklist every 15 seconds, provided the local FS observer is valid and not updating.
    // The snapshots are needed to determine whether blacklisted items still exist in the live snapshot
    // and whether their revisions have changed.
    if (!_tmpBlacklistManager || !_localFSObserverWorker || _localFSObserverWorker->updating() || !_remoteFSObserverWorker ||
        _remoteFSObserverWorker->updating()) {
        return;
    }

    if (std::chrono::steady_clock::now() - _lastTmpBlacklistRefreshTime < std::chrono::seconds(15)) return;

    _lastTmpBlacklistRefreshTime = std::chrono::steady_clock::now();

    _tmpBlacklistManager->refreshBlacklist();
}

void SyncPal::removeItemFromTmpBlacklist(const NodeId &nodeId, const ReplicaSide side) {
    if (_tmpBlacklistManager) _tmpBlacklistManager->removeItemFromTmpBlacklist(nodeId, side);
}

void SyncPal::removeItemFromTmpBlacklist(const SyncPath &relativePath) {
    if (_tmpBlacklistManager) _tmpBlacklistManager->removeItemFromTmpBlacklist(relativePath);
}

void SyncPal::rediscoverLocalItems(const std::list<std::pair<SyncPath, OperationType>> &events) {
    if (events.empty()) return;

    const auto observer = std::dynamic_pointer_cast<LocalFileSystemObserverWorker>(_localFSObserverWorker);
    if (!observer) {
        LOG_SYNCPAL_WARN(_logger, "Cannot reread expired local items without a local observer");
    } else if (const auto exitInfo = observer->changesDetected(events); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Failed to reread expired local items: " << exitInfo);
        observer->invalidateSnapshot();
    }
}

bool SyncPal::forceUpdateLastChangeRevision(const NodeId &nodeId, ReplicaSide side) {
    if (side == ReplicaSide::Unknown) {
        LOG_ERROR(_logger, "Call to SyncPal::forceUpdateLastChangeRevision with 'ReplicaSide::Unknown').");
        return false;
    }

    if (side == ReplicaSide::Local) {
        LOG_IF_FAIL(_localFSObserverWorker)
        if (!_localFSObserverWorker) return false;
        return _localFSObserverWorker->forceUpdateLastChangeRevision(nodeId);
    } else if (side == ReplicaSide::Remote) {
        LOG_IF_FAIL(_remoteFSObserverWorker)
        if (!_remoteFSObserverWorker) return false;
        return _remoteFSObserverWorker->forceUpdateLastChangeRevision(nodeId);
    }
    return false;
}

std::optional<SnapshotRevision> SyncPal::itemSnapshotRevision(const NodeId &nodeId, const ReplicaSide side) const {
    if (side == ReplicaSide::Unknown || nodeId.empty()) return std::nullopt;

    // If a sync is in progress, use the frozen snapshot
    {
        const auto lock = std::scoped_lock(_snapshotsMutex);
        if (const auto &frozenSnapshot = side == ReplicaSide::Local ? _localSnapshot : _remoteSnapshot; frozenSnapshot) {
            if (!frozenSnapshot->exists(nodeId)) return std::nullopt;
            return frozenSnapshot->lastChangeRevision(nodeId);
        }
    }

    const auto fsoWorker = side == ReplicaSide::Local ? _localFSObserverWorker : _remoteFSObserverWorker;
    if (!fsoWorker) return std::nullopt;
    const auto &live = fsoWorker->liveSnapshot();
    if (!live.isValid() || !live.exists(nodeId)) return std::nullopt;
    return live.lastChangeRevision(nodeId);
}


namespace {

// Same maximum depth as UpdateTree::deleteNode, which also walks whole subtrees.
constexpr int32_t maxSubtreeDepth = 1000;

void collectSubtreeNodeIds(const std::shared_ptr<Node> &node, NodeSet &ids, int32_t depth = 1) {
    if (!node) {
        return;
    }
    if (depth > maxSubtreeDepth) {
        LOG_WARN(Log::instance()->getLogger(), "Update tree depth is too big to collect the node IDs");
        return;
    }
    if (node->id()) {
        (void) ids.insert(*node->id());
    }
    const auto children = node->children(); // Copy: the original map is mutated when the nodes are detached.
    for (const auto &[_, child]: children) {
        collectSubtreeNodeIds(child, ids, depth + 1);
    }
}

} // namespace

ExitInfo SyncPal::resolveAccessDeniedItemIds(const SyncPath &relativeLocalPath, NodeId &localNodeId, NodeId &remoteNodeId) const {
    if (_localFSObserverWorker && _remoteFSObserverWorker) {
        if (const auto exitInfo = liveSnapshot(ReplicaSide::Local).getItemId(relativeLocalPath, localNodeId);
            !exitInfo && exitInfo.cause() != ExitCause::NotFound) {
            return exitInfo;
        }

        // The live snapshots report the identity currently seen on the file system, which may differ from the
        // database one, e.g. for a locally replaced file. The database is authoritative: blacklisting under the
        // database identity ensures that the id based skips of the operation set computation match. Keep the
        // snapshot identity when the database has no node for the path (e.g. a not yet synced item), and leave
        // the ID empty when the snapshots do not report the item, so that the caller can escalate to the
        // inaccessible parent.
        if (!localNodeId.empty()) {
            bool found = false;
            std::optional<NodeId> localId;
            if (!_syncDb->id(ReplicaSide::Local, relativeLocalPath, localId, found)) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in SyncDb::id");
                return {ExitCode::DbError, ExitCause::DbAccessError};
            }
            if (found && localId) {
                localNodeId = *localId;
            }
        }

        // The remote identity is derived from the database correspondence when the local item is known: the same
        // path on the remote replica can have been taken by another item, e.g. after a remote rename, and
        // blacklisting it would silence an innocent item. The same path match is only used as a fallback when the
        // local item is unknown to the database.
        if (!localNodeId.empty()) return ExitCode::Ok;

        if (const auto exitInfo = liveSnapshot(ReplicaSide::Remote).getItemId(relativeLocalPath, remoteNodeId);
            !exitInfo && exitInfo.cause() != ExitCause::NotFound) {
            return exitInfo;
        }
    }

    return ExitCode::Ok;
}

ExitInfo SyncPal::resolveLocalNodeIdFromDisk(const SyncPath &relativeLocalPath, NodeId &localNodeId, bool &escalateToParent) {
    const SyncPath absolutePath = localPath() / relativeLocalPath;
    if (IoHelper::getNodeId(absolutePath, localNodeId)) {
        return ExitCode::Ok;
    }

    bool exists = false;
    IoError ioError = IoError::Success;
    if (!IoHelper::checkIfPathExists(absolutePath, exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(_logger, L"IoHelper::checkIfPathExists failed with: " << Utility::formatIoError(absolutePath, ioError));
        return ExitCode::SystemError;
    }
    if (ioError == IoError::AccessDenied) { // A parent of the file does not have sufficient right
        escalateToParent = true;
    }

    return ExitCode::Ok;
}

void SyncPal::detachBlacklistedNodes(const NodeId &localNodeId, const NodeId &remoteNodeId, bool deleteNodeLater,
                                     BlacklistedSubtreeIds *detachedIds) {
    if (localNodeId.empty() && remoteNodeId.empty()) {
        return;
    }

    // Copy the update trees shared ptrs to protect their access
    auto localUpdateTree = updateTree(ReplicaSide::Local);
    auto remoteUpdateTree = updateTree(ReplicaSide::Remote);
    if (!localUpdateTree || !remoteUpdateTree) {
        // Can happen if the sync is restarting
        return;
    }

    // Log the blacklisted node that is about to be removed from one of the update trees, to ease debugging.
    const auto logDetachedNode = [this](const NodeId &nodeId, const std::shared_ptr<Node> &node, ReplicaSide side) {
        if (!node) {
            // Can happen if the node has been deleted by a concurrent worker
            return;
        }
        LOGW_SYNCPAL_INFO(_logger, L"Removing blacklisted node " << CommonUtility::s2ws(nodeId) << L" ("
                                                                 << Utility::formatSyncPath(node->getPath()) << L") from the "
                                                                 << (side == ReplicaSide::Local ? L"local" : L"remote")
                                                                 << L" update tree");
    };

    // deleteNode can fail if the UpdateTreeWorker has never been launched or the node has been deleted by a concurrent worker
    if (!localNodeId.empty()) {
        const auto localNode = localUpdateTree->getNodeById(localNodeId);
        if (detachedIds) {
            collectSubtreeNodeIds(localNode, detachedIds->localIds);
        }
        logDetachedNode(localNodeId, localNode, ReplicaSide::Local);
        (void) localUpdateTree->deleteNode(localNodeId, deleteNodeLater);
    }

    if (!remoteNodeId.empty()) {
        const auto remoteNode = remoteUpdateTree->getNodeById(remoteNodeId);
        if (detachedIds) {
            collectSubtreeNodeIds(remoteNode, detachedIds->remoteIds);
        }
        logDetachedNode(remoteNodeId, remoteNode, ReplicaSide::Remote);
        (void) remoteUpdateTree->deleteNode(remoteNodeId, deleteNodeLater);
    }
}

ExitInfo SyncPal::handleAccessDeniedItem(const SyncPath &relativeLocalPath, bool deleteNodeLater, ExitCause cause,
                                         std::optional<std::reference_wrapper<BlacklistedSubtreeIds>> detachedIds) {
    if (relativeLocalPath.empty()) {
        LOG_SYNCPAL_WARN(_logger, "Access error on root folder");
        return ExitInfo(ExitCode::SystemError, Utility::exitCauseFromInaccessibleSyncDirectory(localPath()));
    }

    NodeId localNodeId;
    NodeId remoteNodeId;
    if (const auto exitInfo = resolveAccessDeniedItemIds(relativeLocalPath, localNodeId, remoteNodeId); !exitInfo) {
        return exitInfo;
    }

    // File type cannot be fetched for an access denied item, using File as default.
    const Error error(syncDbId(), localNodeId, remoteNodeId, NodeType::File, relativeLocalPath, ConflictType::None,
                      InconsistencyType::None, CancelType::None, "", ExitCode::SystemError, cause);
    addError(error);

    if (localNodeId.empty()) {
        bool escalateToParent = false;
        if (const auto exitInfo = resolveLocalNodeIdFromDisk(relativeLocalPath, localNodeId, escalateToParent); !exitInfo) {
            return exitInfo;
        }
        if (escalateToParent) {
            LOGW_DEBUG(_logger, L"A parent of " << Utility::formatSyncPath(relativeLocalPath)
                                                << L"does not have sufficient right, blacklisting the parent item.");
            return handleAccessDeniedItem(relativeLocalPath.parent_path(), deleteNodeLater, cause, detachedIds);
        }
    }

    LOGW_SYNCPAL_DEBUG(_logger, L"Item " << Utility::formatSyncPath(relativeLocalPath) << L" (NodeId: "
                                         << CommonUtility::s2ws(localNodeId)
                                         << L" is blacklisted temporarily because of a denied access.");

    if (bool found = false; remoteNodeId.empty() && !localNodeId.empty() &&
                            !_syncDb->correspondingNodeId(ReplicaSide::Local, localNodeId, remoteNodeId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::correspondingNodeId");
        return {ExitCode::DbError, ExitCause::Unknown};
    }

    if (!_tmpBlacklistManager) {
        // Can happen if the sync is restarting
        return ExitCode::Ok;
    }

    // Tmp blacklist the item
    if (!localNodeId.empty()) {
        (void) _tmpBlacklistManager->blacklistItem(localNodeId, relativeLocalPath, ReplicaSide::Local,
                                                   itemSnapshotRevision(localNodeId, ReplicaSide::Local));
    }

    if (!remoteNodeId.empty()) {
        (void) _tmpBlacklistManager->blacklistItem(remoteNodeId, relativeLocalPath, ReplicaSide::Remote,
                                                   itemSnapshotRevision(remoteNodeId, ReplicaSide::Remote));
    }

    BlacklistedSubtreeIds *const detachedIdsPtr = detachedIds ? &detachedIds->get() : nullptr;
    detachBlacklistedNodes(localNodeId, remoteNodeId, deleteNodeLater, detachedIdsPtr);

    return ExitCode::Ok;
}

ExitInfo SyncPal::handleAccessUnknownErrorItem(const SyncPath &relativeLocalPath, bool deleteNodeLater) {
    if (relativeLocalPath.empty()) {
        LOG_SYNCPAL_WARN(_logger, "Access error on root folder");
        return ExitInfo(ExitCode::SystemError, Utility::exitCauseFromInaccessibleSyncDirectory(localPath()));
    }

    // Get the node ids from the DB if possible, otherwise get the local node id from the file system and the remote node id
    // from the DB
    NodeId localNodeId;
    NodeId remoteNodeId;
    if (_localFSObserverWorker && _remoteFSObserverWorker) {
        if (const auto exitInfo = liveSnapshot(ReplicaSide::Local).getItemId(relativeLocalPath, localNodeId);
            !exitInfo && exitInfo.cause() != ExitCause::NotFound) {
            return exitInfo;
        }
        if (const auto exitInfo = liveSnapshot(ReplicaSide::Remote).getItemId(relativeLocalPath, remoteNodeId);
            !exitInfo && exitInfo.cause() != ExitCause::NotFound) {
            return exitInfo;
        }
    }

    const SyncPath absolutePath = localPath() / relativeLocalPath;
    if (localNodeId.empty()) {
        if (!IoHelper::getNodeId(absolutePath, localNodeId)) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::getNodeId for " << Utility::formatSyncPath(absolutePath));
            return {ExitCode::SystemError, ExitCause::NotFound};
        }
    }

    if (auto found = false; remoteNodeId.empty() && !localNodeId.empty() &&
                            !_syncDb->correspondingNodeId(ReplicaSide::Local, localNodeId, remoteNodeId, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::correspondingNodeId");
        return {ExitCode::DbError, ExitCause::Unknown};
    }

    bool isCorruptedAlias = false;
#if defined(KD_MACOS)
    // Check if the file is a corrupted alias
    if (auto ioError = IoError::Unknown; !IoHelper::checkForCorruptedAlias(absolutePath, isCorruptedAlias, ioError)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in checkForCorruptedAlias: " << Utility::formatIoError(relativeLocalPath, ioError));
        return ExitCode::SystemError;
    }
#endif

    auto tmpBlacklistItem = false;
    if (isCorruptedAlias && !remoteNodeId.empty()) {
        //
        // Delete the file & clear the DB to allow the alias to be re-downloaded
        //

        // Delete the file
        SyncLocalDeleteJob job(shared_from_this(), absolutePath);
        job.setBypassCheck(true);
        job.runSynchronously();
        if (!job.exitInfo()) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to remove item with " << Utility::formatExitInfo(absolutePath, job.exitInfo())
                                                                      << L" (" << CommonUtility::s2ws(localNodeId)
                                                                      << L"), it will be temporarily blacklisted.");
            tmpBlacklistItem = true;
        } else {
            LOGW_SYNCPAL_DEBUG(_logger, L"Item with " << Utility::formatSyncPath(absolutePath) << L" ("
                                                      << CommonUtility::s2ws(localNodeId) << L") removed from local replica.");

            // Remove the file node from DB
            DbNodeId dbNodeId = -1;
            auto found = false;
            if (!_syncDb->dbId(ReplicaSide::Local, relativeLocalPath, dbNodeId, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
                return {ExitCode::DbError, ExitCause::Unknown};
            }

            if (found) {
                if (!_syncDb->deleteNode(dbNodeId, found)) {
                    LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::deleteNode");
                    return {ExitCode::DbError, ExitCause::Unknown};
                }

                LOGW_SYNCPAL_DEBUG(_logger, L"Node with " << Utility::formatSyncPath(absolutePath) << L" ("
                                                          << CommonUtility::s2ws(localNodeId) << L") removed from DB.");
            }
        }
    } else {
        tmpBlacklistItem = true;
    }

    if (tmpBlacklistItem) {
        //
        // Notifies the user and tmp blacklists the file
        //

        const Error error(syncDbId(), localNodeId, remoteNodeId,
                          NodeType::File, // File type cannot be fetched for an unknown error, using NodeType::File as default.
                          relativeLocalPath, ConflictType::None, InconsistencyType::None, CancelType::None, "",
                          ExitCode::SystemError, ExitCause::Unknown);
        addError(error);

        // Tmp blacklist the item
        if (!_tmpBlacklistManager) {
            // Can happen if the sync is restarting
            return ExitCode::Ok;
        }

        if (!localNodeId.empty()) {
            (void) _tmpBlacklistManager->blacklistItem(localNodeId, relativeLocalPath, ReplicaSide::Local,
                                                       itemSnapshotRevision(localNodeId, ReplicaSide::Local));
        }

        if (!remoteNodeId.empty()) {
            (void) _tmpBlacklistManager->blacklistItem(remoteNodeId, relativeLocalPath, ReplicaSide::Remote,
                                                       itemSnapshotRevision(remoteNodeId, ReplicaSide::Remote));
        }

        LOGW_SYNCPAL_DEBUG(_logger, L"Item " << Utility::formatSyncPath(relativeLocalPath) << L" (NodeId: "
                                             << CommonUtility::s2ws(localNodeId)
                                             << L" is blacklisted temporarily because of an unknown error.");
    }

    // Delete nodes from update trees
    if (!localNodeId.empty() || !remoteNodeId.empty()) {
        // Copy the update trees shared ptrs to protect their access
        auto localUpdateTree = updateTree(ReplicaSide::Local);
        auto remoteUpdateTree = updateTree(ReplicaSide::Remote);
        if (!localUpdateTree || !remoteUpdateTree) {
            // Can happen if the sync is restarting
            return ExitCode::Ok;
        }

        // deleteNode can fail if the UpdateTreeWorker has never been launched or the node has been deleted by a concurrent
        // worker
        if (!localNodeId.empty()) {
            (void) localUpdateTree->deleteNode(localNodeId, deleteNodeLater);
        }

        if (!remoteNodeId.empty()) {
            (void) remoteUpdateTree->deleteNode(remoteNodeId, deleteNodeLater);
        }
    }

    return ExitCode::Ok;
}

bool SyncPal::isLocalItemInSyncWithDb(const SyncPath &localAbsolutePath, const InSyncWithDbOption options) {
    std::optional<NodeId> localNodeId;
    return isLocalItemInSyncWithDb(localAbsolutePath, options, localNodeId);
}

bool SyncPal::isLocalItemInSyncWithDb(const SyncPath &localAbsolutePath, InSyncWithDbOption options,
                                      std::optional<NodeId> &outLocalNodeId) {
    // Ideally, this logic should be shared with ComputeFSOperationWorker::inferChangeFromDbNode,
    // but for now it would require some refactoring to make it reusable, so we duplicate it here.
    outLocalNodeId.reset();
    FileStat fileStat;
    IoError ioError = IoError::Success;
    if (!IoHelper::getFileStat(localAbsolutePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::getFileStat: " << Utility::formatIoError(localAbsolutePath, ioError));
        return false;
    }
    if (ioError == IoError::NoSuchFileOrDirectory) {
        LOGW_SYNCPAL_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(localAbsolutePath));
        return false;
    } else if (ioError == IoError::AccessDenied) {
        LOGW_SYNCPAL_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(localAbsolutePath));
        return false;
    } else if (ioError != IoError::Success) {
        LOGW_SYNCPAL_WARN(_logger, L"Error accessing item: " << Utility::formatSyncPath(localAbsolutePath) << L": "
                                                             << Utility::formatIoError(ioError));
        return false;
    }

    outLocalNodeId = std::to_string(fileStat.inode);

    DbNode dbNode;
    bool found = false;
    if (!syncDb()->node(ReplicaSide::Local, std::to_string(fileStat.inode), dbNode, found)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in SyncDb::node for " << Utility::formatSyncPath(localAbsolutePath));
        return false;
    }

    if (!found) {
        return false;
    }

    if (dbNode.type() != fileStat.nodeType) {
        return false;
    }

    if (options != InSyncWithDbOption::IgnoreMove) {
        SyncPath localDbRelativePath;
        SyncPath remoteDbRelativePath;
        if (!syncDb()->path(dbNode.nodeId(), localDbRelativePath, remoteDbRelativePath, found)) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in SyncDb::path for DbNodeID " << dbNode.nodeId());
            return false;
        }

        if (!found) {
            LOG_SYNCPAL_WARN(_logger, "dbNodeId " << dbNode.nodeId() << " not found in SyncDb");
            return false;
        }

        const SyncPath localRelativePath = CommonUtility::relativePath(localPath(), localAbsolutePath);

        if (localDbRelativePath.lexically_normal() != localRelativePath.lexically_normal()) {
            return false;
        }
    }

    if (fileStat.nodeType == NodeType::Directory) {
        return true;
    }

    const bool sameModifiedTime = CommonUtility::modificationTimesAreEqual(localPath(), dbNode.lastModifiedLocal().value_or(0),
                                                                           fileStat.modificationTime);

    if (dbNode.size() == fileStat.size && sameModifiedTime &&
        (!dbNode.created().has_value() || dbNode.created().value() == fileStat.creationTime)) {
        return true;
    }

    return false;
}

void SyncPal::copySnapshots() {
    LOG_IF_FAIL(_localFSObserverWorker)
    LOG_IF_FAIL(_remoteFSObserverWorker)

    auto &localSnapshot = liveSnapshot(ReplicaSide::Local);
    auto &remoteSnapshot = liveSnapshot(ReplicaSide::Remote);

    const auto lock = std::scoped_lock(localSnapshot.mutex(), remoteSnapshot.mutex());

    {
        const auto snapshotsLock = std::scoped_lock(_snapshotsMutex);
        _localSnapshot = std::make_shared<ConstSnapshot>(localSnapshot);
        _remoteSnapshot = std::make_shared<ConstSnapshot>(remoteSnapshot);
    }
    localSnapshot.startRead();
    remoteSnapshot.startRead();
}

void SyncPal::freeSnapshotsCopies() {
    const auto lock = std::scoped_lock(_snapshotsMutex);
    assert(_localSnapshot.use_count() <= 1);
    assert(_remoteSnapshot.use_count() <= 1);
    _localSnapshot.reset();
    _remoteSnapshot.reset();
}

void SyncPal::tryToInvalidateSnapshots() {
    if (_localFSObserverWorker)
        _localFSObserverWorker->tryToInvalidateSnapshot();
    else {
        LOG_SYNCPAL_DEBUG(_logger, "Invalidation requested for local snapshot, but local FS observer worker is not available.");
    }

    if (_remoteFSObserverWorker) {
        _remoteFSObserverWorker->forceUpdate();
        _remoteFSObserverWorker->tryToInvalidateSnapshot();
    } else {
        LOG_SYNCPAL_DEBUG(_logger, "Invalidation requested for remote snapshot, but remote FS observer worker is not available.");
    }
}

void SyncPal::forceInvalidateSnapshots() {
    if (_localFSObserverWorker)
        _localFSObserverWorker->invalidateSnapshot();
    else {
        LOG_SYNCPAL_DEBUG(_logger, "Invalidation requested for local snapshot, but local FS observer worker is not available.");
    }

    if (_remoteFSObserverWorker) {
        _remoteFSObserverWorker->forceUpdate();
        _remoteFSObserverWorker->invalidateSnapshot();
    } else {
        LOG_SYNCPAL_DEBUG(_logger, "Invalidation requested for remote snapshot, but remote FS observer worker is not available.");
    }
}

} // namespace KDC
