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

#pragma once

#include "syncenginelib.h"
#include "db/syncdb.h"
#include "io/cachedirectory.h"
#include "progress/progressinfo.h"
#include "syncpal/conflictingfilescorrector.h"
#include "syncpal/tmpblacklistmanager.h"
#include "update_detection/file_system_observer/snapshot/livesnapshot.h"
#include "update_detection/file_system_observer/snapshot/snapshot.h"
#include "update_detection/file_system_observer/fsoperationset.h"
#include "update_detection/update_detector/updatetree.h"
#include "reconciliation/conflict_finder/conflict.h"
#include "reconciliation/syncoperation.h"

#include "libcommon/utility/types.h"

#include "libcommonserver/log/log.h"
#include "libcommonserver/vfs/vfs.h"

#include "libparms/db/parmsdb.h"

#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_set>
#include <comm.h>

namespace KDC {

class BlacklistPropagator;
class ExcludeListPropagator;
class ConflictingFilesCorrector;

//! The IDs of the subtrees detached from the update trees for a blacklisted item, separated by replica: local and
//! remote node IDs are not part of a shared namespace.
struct BlacklistedSubtreeIds {
        NodeSet localIds;
        NodeSet remoteIds;
};

class SyncPalWorker;
class FileSystemObserverWorker;
class ComputeFSOperationWorker;
class UpdateTreeWorker;
class PlatformInconsistencyCheckerWorker;
class ConflictFinderWorker;
class ConflictResolverWorker;
class OperationGeneratorWorker;
class OperationSorterWorker;
class ExecutorWorker;

class DownloadJob;
class GetSizeJob;

#define SYNCDBID this->syncDbId()

#define LOG_SYNCDBID std::string("*" + std::to_string(SYNCDBID) + "*")

#define LOG_SYNCPAL_DEBUG(logger, logEvent) LOG_DEBUG(logger, LOG_SYNCDBID << " " << logEvent)
#define LOGW_SYNCPAL_DEBUG(logger, logEvent) LOGW_DEBUG(logger, CommonUtility::s2ws(LOG_SYNCDBID) << L" " << logEvent)

#define LOG_SYNCPAL_INFO(logger, logEvent) LOG_INFO(logger, LOG_SYNCDBID << " " << logEvent)
#define LOGW_SYNCPAL_INFO(logger, logEvent) LOGW_INFO(logger, CommonUtility::s2ws(LOG_SYNCDBID) << L" " << logEvent)

#define LOG_SYNCPAL_WARN(logger, logEvent) LOG_WARN(logger, LOG_SYNCDBID << " " << logEvent)
#define LOGW_SYNCPAL_WARN(logger, logEvent) LOGW_WARN(logger, CommonUtility::s2ws(LOG_SYNCDBID) << L" " << logEvent)

#define LOG_SYNCPAL_ERROR(logger, logEvent) LOG_ERROR(logger, LOG_SYNCDBID << " " << logEvent)
#define LOGW_SYNCPAL_ERROR(logger, logEvent) LOGW_ERROR(logger, CommonUtility::s2ws(LOG_SYNCDBID) << L" " << logEvent)

#define LOG_SYNCPAL_FATAL(logger, logEvent) LOG_FATAL(logger, LOG_SYNCDBID << " " << logEvent)
#define LOGW_SYNCPAL_FATAL(logger, logEvent) LOGW_FATAL(logger, CommonUtility::s2ws(LOG_SYNCDBID) << L" " << logEvent)

class SyncPal;

using SyncPalMap = std::unordered_map<SyncDbId, std::shared_ptr<SyncPal>>;

struct SyncPalInfo {
        SyncPalInfo() = default;
        SyncPalInfo(const DriveDbId driveDbId_, const SyncPath &localPath_, const SyncPath targetPath_ = {}) :
            driveDbId(driveDbId_),
            localPath(localPath_),
            targetPath(targetPath_) {}

        SyncDbId syncDbId{0};
        DriveDbId driveDbId{0};
        DriveId driveId{0};
        AccountDbId accountDbId{0};
        UserDbId userDbId{0};
        UserId userId{0};
        std::string driveName;
        SyncPath localPath;
        NodeId localNodeId;
        SyncPath targetPath;
        VirtualFileMode vfsMode{VirtualFileMode::Off};
        bool restart{false};
        bool updateTreesNeedToBeCleared{false};
        bool isPaused{false};
        bool syncHasFullyCompleted{false};

        // An advanced synchronisation targets a subdirectory of a remote drive
        bool isAdvancedSync() const { return !targetPath.empty(); }
};

struct SyncProgress {
        int64_t _currentFile{0};
        int64_t _totalFiles{0};
        int64_t _completedSize{0};
        int64_t _totalSize{0};
        int64_t _estimatedRemainingTime{0};

        bool operator==(const SyncProgress &other) const {
            return _currentFile == other._currentFile && _totalFiles == other._totalFiles &&
                   _completedSize == other._completedSize && _totalSize == other._totalSize &&
                   _estimatedRemainingTime == other._estimatedRemainingTime;
        }

        void toDynamicStruct(Poco::DynamicStruct &dstruct) const;
};

class SYNCENGINE_EXPORT SyncPal : public std::enable_shared_from_this<SyncPal> {
    public:
        enum class PauseCaller {
            User = 0,
            Sync,
            EnumEnd
        };

        enum class DbBehaviorAfterStop {
            Keep = 0,
            Remove,
            EnumEnd
        };

        SyncPal(std::shared_ptr<Vfs> vfs, const SyncPath &syncDbPath, const std::string &version, bool hasFullyCompleted);
        SyncPal(std::shared_ptr<Vfs> vfs, int syncDbId, const std::string &version);
        virtual ~SyncPal();

        void setAddErrorCallback(const std::function<void(const Error &)> &addError) { _addError = addError; }
        void setResolveSyncErrorsByExitCauseCallback(
                const std::function<void(SyncDbId syncDbId, ExitCause cause)> &resolveSyncErrors) {
            _resolveSyncErrors = resolveSyncErrors;
        }

        void setAddCompletedItemCallback(const std::function<void(int, const SyncFileItem &, bool)> &addCompletedItem) {
            _addCompletedItem = addCompletedItem;
        }

        inline void setSendManyDeletesNotification(
                const std::function<void(SyncDbId, TooManyDeletesNotificationType, const Count, const std::vector<SyncPath> &)>
                        &sendManyDeletesNotification) {
            _sendManyDeletesNotification = sendManyDeletesNotification;
        }

        void setVfs(std::shared_ptr<Vfs> vfs);
        [[nodiscard]] std::shared_ptr<Vfs> vfs() { return _vfs; }

        // SyncPalInfo
        [[nodiscard]] std::shared_ptr<SyncDb> syncDb() const { return _syncDb; }
        [[nodiscard]] const SyncPalInfo &syncInfo() const { return _syncInfo; }
        [[nodiscard]] SyncDbId syncDbId() const { return _syncInfo.syncDbId; }
        [[nodiscard]] DriveDbId driveDbId() const { return _syncInfo.driveDbId; }
        [[nodiscard]] DriveId driveId() const { return _syncInfo.driveId; }
        [[nodiscard]] AccountDbId accountDbId() const { return _syncInfo.accountDbId; }
        [[nodiscard]] UserDbId userDbId() const { return _syncInfo.userDbId; }
        [[nodiscard]] UserId userId() const { return _syncInfo.userId; }
        [[nodiscard]] const std::string &driveName() const { return _syncInfo.driveName; }
        [[nodiscard]] VirtualFileMode vfsMode() const { return _syncInfo.vfsMode; }
        [[nodiscard]] const SyncPath &localPath() const { return _syncInfo.localPath; }
        [[nodiscard]] const NodeId &localNodeId() const { return _syncInfo.localNodeId; }
        [[nodiscard]] bool restart() const { return _syncInfo.restart; }
        [[nodiscard]] bool updateTreesNeedToBeCleared() const { return _syncInfo.updateTreesNeedToBeCleared; }
        [[nodiscard]] bool isAdvancedSync() const { return _syncInfo.isAdvancedSync(); }

        void setLocalPath(const SyncPath &path) { _syncInfo.localPath = path; }
        ExitInfo isRootFolderValid();
        ExitInfo setLocalNodeId(const NodeId &localNodeId);
        void setSyncHasFullyCompleted(const bool completed) { _syncInfo.syncHasFullyCompleted = completed; }
        void setRestart(const bool shouldRestart) { _syncInfo.restart = shouldRestart; }
        void setUpdateTreesNeedToBeCleared(const bool reset) { _syncInfo.updateTreesNeedToBeCleared = reset; }
        void setVfsMode(const VirtualFileMode mode) { _syncInfo.vfsMode = mode; }
        void setIsPaused(const bool paused) { _syncInfo.isPaused = paused; }

        [[nodiscard]] std::shared_ptr<SyncOperationList> syncOps() const { return _syncOps; }
        [[nodiscard]] std::shared_ptr<ConflictQueue> conflictQueue() const { return _conflictQueue; }

        // TODO : not ideal, to be refactored
        ExitInfo checkIfExistsOnServer(const SyncPath &path, bool &exists) const;
        ExitInfo checkIfCanShareItem(const SyncPath &path, bool &canShare) const;

        ExitInfo checkIfExistsOnServer(const NodeId &localNodeId, bool &exists) const;

        ExitCode fileRemoteIdFromLocalPath(const SyncPath &path, NodeId &nodeId) const;
        ExitCode syncIdSet(SyncNodeType type, NodeSet &nodeIdSet);
        ExitCode setSyncIdSet(SyncNodeType type, const NodeSet &nodeIdSet);
        ExitInfo propagateSyncIdSetChange(bool restartSync);
        // TODO: Remove this in favor of `propagateSyncIdSetChange`.
        // The asynchronous behavior is now handled by the new CommLayer design.
        ExitCode propagateSyncIdSetChangeAsync(bool restartSync);
        ExitInfo propagateExcludeListChange();
        // TODO: Remove this in favor of `propagateExcludeListChange`.
        // The asynchronous behavior is now handled by the new CommLayer design.
        ExitCode propagateExcludeListChangeAsync();
        ExitCode fixConflictingFiles(const std::vector<Error> &keepLocalErrorList, const std::vector<Error> &keepRemoteErrorList,
                                     std::vector<ErrorDbId> &removedErrorsDbIds);

        // TODO: Remove this in favor of `fixConflictingFiles`.
        // The asynchronous behavior is now handled by the new CommLayer design.
        ExitCode fixConflictingFilesAsync(const std::vector<Error> &keepLocalErrorList,
                                          const std::vector<Error> &keepRemoteErrorList);

        ExitCode fixCorruptedFile(const std::unordered_map<NodeId, SyncPath> &localFileMap);
        ExitCode fileStatus(ReplicaSide side, const SyncPath &path, SyncFileStatus &status) const;
        ExitCode fileSyncing(ReplicaSide side, const SyncPath &path, bool &syncing) const;
        ExitCode setFileSyncing(ReplicaSide side, const SyncPath &path, bool syncing);
        ExitCode path(ReplicaSide side, const NodeId &nodeId, SyncPath &path);
        ExitCode clearNodes();

        void syncPalStartCallback(UniqueId jobId);
        void handlePropagatorJobsCompletion(std::shared_ptr<AbstractJob> jobPtr);

        //! Start SyncPal.
        /*!
         \param startDelay represents the time (expressed in seconds) the SyncPalWorker must
         wait before starting.
         */
        void start(const std::chrono::seconds &startDelay = std::chrono::seconds(0));
        void stop(PauseCaller caller = PauseCaller::Sync, DbBehaviorAfterStop behavior = DbBehaviorAfterStop::Keep);


        /* The synchronization will be paused once the ongoing sync reach the Idle state.
         * It will automatically restart after one minute (triggered by the appserver).
         *
         * /!\ This pause mechanism is intended for internal use only, such as handling network
         * disconnections. If the user pauses synchronization, use the stop() method instead.
         */
        void pause();
        void unpause();
        std::chrono::time_point<std::chrono::steady_clock> pauseTime() const;
        int64_t pauseDuration() const;
        bool isPaused() const;
        bool pauseAsked() const;
        bool isIdle() const;
        bool isRunning() const;

        SyncStatus status() const;
        SyncStep step() const;

        void addError(const Error &error);
        void addCompletedItem(SyncDbId syncDbId, const SyncFileItem &item);
        void resolveSyncErrorsByExitCause(ExitCause cause);
        void sendManyDeletesNotification(TooManyDeletesNotificationType notificationType, const Count nbDeletes,
                                         const std::vector<SyncPath> &filesPaths);

        bool wipeVirtualFiles();
        bool wipeOldPlaceholders();

        void loadProgress(SyncProgress &syncProgress) const;
        [[nodiscard]] bool getSyncFileItem(const SyncPath &path, SyncFileItem &item);

        void resetSnapshotInvalidationCounters();

        //! Adds a direct download job for the item at `absoluteLocalPath`.
        /*!
          \param relativePath is the path of the item, relative to the local folder of the sync.
          \param absoluteLocalPath is the absolute path of the item on the local file system.
          \param parentFolderPath is the absolute path of the parent folder of the item, when its hydration is monitored
          (\ref monitorFolderHydration), empty otherwise.
          \param observer is an optional completion observer, invoked with the job id and true if the download has
          succeeded, false otherwise. It is called on a job manager worker thread, while the direct download jobs map
          is locked, and must therefore not call any SyncPal method.
          \param progressObserver is an optional callback invoked with the download progress in percent each time the
          download job reports it.
          \param progressSizeObserver is an optional callback invoked with the downloaded amount in bytes and the total
          size of the item, each time the download job reports it (-1 for both while the total size is unknown).
          \param primeHydrationFetch is true when the download starts while no application has opened the item yet
          (the file opening flow): the download then primes the cfapi hydration fetch its transfers are acknowledged
          with (Windows only).
        */
        ExitInfo addDlDirectJob(const SyncPath &relativePath, const SyncPath &absoluteLocalPath, const SyncPath &parentFolderPath,
                                const std::function<void(UniqueId, bool)> &observer = nullptr,
                                const std::function<void(int16_t)> &progressObserver = nullptr,
                                const std::function<void(int64_t, int64_t)> &progressSizeObserver = nullptr,
                                bool primeHydrationFetch = false);
        /*! \brief  Prepare the hydration job of a direct download request: resolve the identity and the size of the
          item from the file system and the sync database, construct the job and wire its callbacks. The heavy
          lifting of \ref addDlDirectJob, kept out of its coalescing orchestration.
          \param relativePath is the path of the item relative to the sync root
          \param absoluteLocalPath is the absolute path of the item on the disk
          \param primeHydrationFetch is true when the download primes the cfapi hydration fetch its transfers are
          acknowledged with (Windows, the file opening flow)
          \param job receives the prepared job
          \returns ExitCode::Ok, or the error that prevented the preparation
        */
        ExitInfo prepareDirectDownloadJob(const SyncPath &relativePath, const SyncPath &absoluteLocalPath,
                                          [[maybe_unused]] bool primeHydrationFetch, std::shared_ptr<DownloadJob> &job);
        void monitorFolderHydration(const SyncPath &absoluteLocalPath);
        ExitCode cancelDlDirectJobs(const std::vector<SyncPath> &fileList);
        ExitCode cancelAllDlDirectJobs();
        ExitCode cleanOldUploadSessionTokens();
        bool isDownloadOngoing(const SyncPath &localPath);

        [[nodiscard]] bool syncHasFullyCompleted() const { return _syncInfo.syncHasFullyCompleted; }

        void fixInconsistentFileNames();

        void fixNodeTableDeleteItemsWithNullParentNodeId();

        virtual void increaseErrorCount(const NodeId &nodeId, NodeType type, const SyncPath &relativePath, ReplicaSide side,
                                        ExitInfo exitInfo = ExitInfo());
        virtual void blacklistTemporarily(
                const NodeId &nodeId, const SyncPath &relativePath, ReplicaSide side,
                TmpBlacklistManager::TmpBlacklistPolicy policy = TmpBlacklistManager::TmpBlacklistPolicy::AutoExpire);
        virtual bool isTmpBlacklisted(const SyncPath &relativePath, ReplicaSide side) const;

        //! Returns true when the subtree rooted at `relativeLocalPath` contains a temporarily blacklisted item
        //! (fail-closed on lookup errors).
        virtual bool isSubtreeTmpBlacklisted(const SyncPath &relativeLocalPath) const;
        // IncludeNoAutoExpire requires the caller to invalidate the remote snapshot before clearing.
        virtual void clearTmpBlacklist(TmpBlacklistManager::TmpBlacklistClearPolicy policy =
                                               TmpBlacklistManager::TmpBlacklistClearPolicy::AutoExpireOnly);
        virtual void refreshTmpBlacklist();
        virtual void removeItemFromTmpBlacklist(const NodeId &nodeId, ReplicaSide side);
        virtual void removeItemFromTmpBlacklist(const SyncPath &relativePath);
        virtual bool forceUpdateLastChangeRevision(const NodeId &nodeId, ReplicaSide side);
        //! Returns the last change revision of an item, from the frozen snapshot if a sync is in progress, from the live one
        //! otherwise. Returns std::nullopt if the item is not found.
        std::optional<SnapshotRevision> itemSnapshotRevision(const NodeId &nodeId, ReplicaSide side) const;
        //! Handle an access denied error on an item on the local side.
        /*!
         \param relativeLocalPath is the local path of the item.
         \param cause is an optional exit cause returned by the operation that has failed. Used
         only to generate an error message tailored to the context.
         \param detachedIds is an optional output set, filled with the IDs of the blacklisted nodes and of all their
         descendants, per replica, before they are deleted from the update trees. The blacklisted item can be a parent
         of \p relativeLocalPath when the access error is caused by a parent directory: the caller can use the IDs to
         remove the operations that depend on the detached subtrees.
         \return The exit info of the function.
         */
        [[nodiscard]] ExitInfo handleAccessDeniedItem(
                const SyncPath &relativeLocalPath, bool deleteNodeLater, ExitCause cause = ExitCause::FileAccessError,
                std::optional<std::reference_wrapper<BlacklistedSubtreeIds>> detachedIds = std::nullopt);

        //! Resolve the local and remote node IDs of the item from the live snapshots, when available.
        [[nodiscard]] ExitInfo resolveAccessDeniedItemIds(const SyncPath &relativeLocalPath, NodeId &localNodeId,
                                                          NodeId &remoteNodeId) const;
        //! Resolve the local node ID of the item from the file system, and set \p escalateToParent when the access error
        //! is caused by a parent directory, in which case the caller must handle the parent item instead.
        [[nodiscard]] ExitInfo resolveLocalNodeIdFromDisk(const SyncPath &relativeLocalPath, NodeId &localNodeId,
                                                          bool &escalateToParent);
        //! Collect the IDs of the blacklisted subtrees and delete their nodes from the update trees. Does nothing when
        //! both node IDs are empty or when the update trees are not available.
        void detachBlacklistedNodes(const NodeId &localNodeId, const NodeId &remoteNodeId, bool deleteNodeLater,
                                    BlacklistedSubtreeIds *detachedIds);

        //! Handle an access unknown error on an item on the local side.
        /*!
         \param relativeLocalPath is the local path of the item.
         \return The exit info of the function.
         */
        [[nodiscard]] ExitInfo handleAccessUnknownErrorItem(const SyncPath &relativeLocalPath, bool deleteNodeLater);

        //! Makes copies of real-time snapshots to be used by synchronization workers.
        void copySnapshots();
        void freeSnapshotsCopies();
        void tryToInvalidateSnapshots();
        void forceInvalidateSnapshots();

        // Workers
        std::shared_ptr<ComputeFSOperationWorker> computeFSOperationsWorker() const { return _computeFSOperationsWorker; }
        void setComputeFSOperationsWorker(std::shared_ptr<ComputeFSOperationWorker> worker) {
            _computeFSOperationsWorker = worker;
        }

        void createSharedObjects();
        void freeSharedObjects();
        void initSharedObjects();
        void resetSharedObjects();

        std::shared_ptr<UpdateTree> updateTree(ReplicaSide side) const;

        // Returns a snapshot of the filesystem state at the start of the ongoing sync.
        // This snapshot is immutable and remains consistent throughout the sync.
        // Returns nullptr if no sync is currently in progress.
        std::shared_ptr<ConstSnapshot> snapshot(ReplicaSide side) const;

        /* Returns a reference to the live snapshot, which reflects the real-time state of the
         * filesystem. Unlike the immutable snapshot(), this one is continuously updated as
         * changes occur.
         *
         * /!\ Must not be called before SyncPal::createWorkers() or after
         * SyncPal::freeWorkers(), as the underlying data may not be initialized or may have
         * already been released.
         *
         * The live snapshot is intended to be modified only by the FSO workers.
         * Workers should always retrieve information from a ConstSnapshot (see
         * SyncPal::snapshot(ReplicaSide side)) There are a few exceptions where reading
         * directly from the liveSnapshot is necessary:
         * - To check if the filesystem has changed (liveSnapshot().updated()).
         * - To create a ConstSnapshot (ConstSnapshot(liveSnapshot())).
         * - When outside of a sync process (i.e., not in a worker), since no ConstSnapshot is
         * available. Ideally, we would query the filesystem directly in these situations.
         * However, for optimization purposes, it may be preferable to read from the live
         * snapshot, accepting the trade-off that it might lag slightly behind the actual state
         * of the filesystem.
         */
        const LiveSnapshot &liveSnapshot(ReplicaSide side) const;
        void removeLocalOperation(const NodeId &localNodeId, const OperationType operationType) {
            (void) _localOperationSet->removeOp(localNodeId, operationType);
        }

        // Return the approximate number of items managed by the sync.
        uint64_t nbManagedItems() const;

        // Local delete operations monitoring
        Count nbOfPropagatedLocalDeleteOps() const { return _nbOfPropagatedLocalDeleteOps; }
        void incrementNbOfPropagatedLocalDeleteOps() { _nbOfPropagatedLocalDeleteOps++; }
        void resetNbOfPropagatedLocalDeleteOps() { _nbOfPropagatedLocalDeleteOps = 0; }

        [[nodiscard]] std::shared_ptr<CacheDirectory> cacheDirectory() const { return _cacheDirectory; }

        int64_t consecutiveBackErrors() const { return _consecutiveBackErrors; }
        void incrementConsecutiveBackErrors() { _consecutiveBackErrors++; }
        void resetConsecutiveBackErrors() { _consecutiveBackErrors = 0; }
        std::timed_mutex &userActionsMutex() { return _userActionsMutex; }

        [[nodiscard]] TooManyDeletesUserChoice manyDeleteOpsUserChoice() const { return _manyDeleteOpsUserChoice; }
        void setManyDeleteOpsUserChoice(const TooManyDeletesUserChoice manyDeleteOpsUserChoice) {
            _manyDeleteOpsUserChoice = manyDeleteOpsUserChoice;
        }

        /* Returns true if the local item is in sync with its state in the SyncDb.
         * Returns false if the item is not in sync, or if an error occurred while trying to determine it
         * (e.g., file not found, I/O error, etc.).
         */
        enum class InSyncWithDbOption {
            None,
            IgnoreMove
        };
        [[nodiscard]] bool isLocalItemInSyncWithDb(const SyncPath &localAbsolutePath, InSyncWithDbOption options,
                                                   std::optional<NodeId> &outLocalNodeId);
        [[nodiscard]] bool isLocalItemInSyncWithDb(const SyncPath &localAbsolutePath,
                                                   InSyncWithDbOption options = InSyncWithDbOption::None);


    protected:
        virtual void createWorkers(const std::chrono::seconds &startDelay = std::chrono::seconds(0));

        SyncPalInfo _syncInfo;

        std::timed_mutex _userActionsMutex; // Mutex protecting the start/stop/pause/unpause/changeVFS/ operations to
                                            // ensure that
                                            // only one of these operations can be performed at a time.

        std::shared_ptr<ExcludeListPropagator> _excludeListPropagator = nullptr;
        std::shared_ptr<BlacklistPropagator> _blacklistPropagator = nullptr;
        std::shared_ptr<ConflictingFilesCorrector> _conflictingFilesCorrector = nullptr;

        std::unordered_map<UniqueId, std::shared_ptr<DownloadJob>> _directDownloadJobsMap;
        std::unordered_map<SyncPath, std::unordered_set<SyncPath, PathHashFunction>,
                           PathHashFunction>
                _folderHydrationInProgress; // key: bundle path, value: bundle children paths
        std::unordered_map<SyncPath, UniqueId, PathHashFunction> _syncPathToDownloadJobMap;
        // Observers of the direct download jobs. Several file opening requests can observe the same in-flight
        // download: their requests are coalesced onto the running job, and each of them is notified of its progress
        // and of its completion (see SyncPal::addDlDirectJob).
        struct DirectDownloadObservers {
                std::vector<std::function<void(UniqueId, bool)>> completion;
                std::vector<std::function<void(int16_t)>> progress;
                std::vector<std::function<void(int64_t, int64_t)>> progressSize;
        };
        std::unordered_map<UniqueId, DirectDownloadObservers> _directDownloadObserversMap;
        std::mutex _directDownloadJobsMapMutex;

        // Cumulative count of local delete operations that were propagated across successive synchronization cycles since the
        // last time the synchronization was in the idle state.
        Count _nbOfPropagatedLocalDeleteOps{0};

        // Callbacks
        std::function<void(const Error &error)> _addError;
        std::function<void(SyncDbId syncDbId, ExitCause cause)> _resolveSyncErrors;
        std::function<void(SyncDbId syncDbId, const SyncFileItem &item, bool notify)> _addCompletedItem;
        std::function<void(SyncDbId syncDbId, TooManyDeletesNotificationType notificationType, const Count nbDeletes,
                           const std::vector<SyncPath> &filesPaths)>
                _sendManyDeletesNotification;
        std::shared_ptr<Vfs> _vfs;

        // DB
        std::shared_ptr<SyncDb> _syncDb{nullptr};

        // Shared objects
        std::shared_ptr<FSOperationSet> _localOperationSet{nullptr};
        std::shared_ptr<FSOperationSet> _remoteOperationSet{nullptr};
        std::shared_ptr<UpdateTree> _localUpdateTree{nullptr};
        std::shared_ptr<UpdateTree> _remoteUpdateTree{nullptr};
        std::shared_ptr<ConflictQueue> _conflictQueue{nullptr};
        std::shared_ptr<SyncOperationList> _syncOps{nullptr};
        std::shared_ptr<ProgressInfo> _progressInfo{nullptr};

        // Workers
        std::shared_ptr<SyncPalWorker> _syncPalWorker{nullptr};
        std::shared_ptr<FileSystemObserverWorker> _localFSObserverWorker{nullptr};
        std::shared_ptr<FileSystemObserverWorker> _remoteFSObserverWorker{nullptr};
        std::shared_ptr<ComputeFSOperationWorker> _computeFSOperationsWorker{nullptr};
        std::shared_ptr<UpdateTreeWorker> _localUpdateTreeWorker{nullptr};
        std::shared_ptr<UpdateTreeWorker> _remoteUpdateTreeWorker{nullptr};
        std::shared_ptr<PlatformInconsistencyCheckerWorker> _platformInconsistencyCheckerWorker{nullptr};
        std::shared_ptr<ConflictFinderWorker> _conflictFinderWorker{nullptr};
        std::shared_ptr<ConflictResolverWorker> _conflictResolverWorker{nullptr};
        std::shared_ptr<OperationGeneratorWorker> _operationsGeneratorWorker{nullptr};
        std::shared_ptr<OperationSorterWorker> _operationsSorterWorker{nullptr};
        std::shared_ptr<ExecutorWorker> _executorWorker{nullptr};
        std::shared_ptr<TmpBlacklistManager> _tmpBlacklistManager{nullptr};

        void freeWorkers();
        ExitCode setSyncPaused(bool value);
        bool createOrOpenDb(const SyncPath &syncDbPath, const std::string &version,
                            const std::string &targetNodeId = std::string());
        void setSyncHasFullyCompletedInParams(bool syncHasFullyCompleted);

        ExitInfo selectSync(Sync &sync);
        ExitInfo updateSync(const Sync &sync);

        ExitInfo setRootFolderCursor(const CursorData &cursorData);
        ExitInfo getRootFolderCursor(CursorData &cursorData);

        ExitCode updateSyncNode(SyncNodeType syncNodeType);
        ExitCode updateSyncNode();
        std::shared_ptr<FSOperationSet> operationSet(ReplicaSide side) const;

        // Progress info management
        [[nodiscard]] std::shared_ptr<ProgressInfo> progressInfo() const;
        void setProgressInfo(std::shared_ptr<ProgressInfo> progressInfo);
        void clearProgressInfo();
        void createProgressInfo();
        void resetEstimateUpdates();
        void startEstimateUpdates();
        void stopEstimateUpdates();
        void updateEstimates();
        [[nodiscard]] bool initProgress(const SyncFileItem &item);
        [[nodiscard]] bool setProgress(const SyncPath &relativePath, int16_t progress);
        [[nodiscard]] bool setProgressComplete(const SyncPath &relativeLocalPath, SyncFileStatus status,
                                               const NodeId &newRemoteNodeId = {});

        // Direct download callback
        void directDownloadCallback(UniqueId jobId);

        // Register the observers of a coalesced request onto the in-flight download of `jobId`.
        // _directDownloadJobsMapMutex must be locked by the caller.
        void attachDirectDownloadObservers(const UniqueId jobId, const std::function<void(UniqueId, bool)> &observer,
                                           const std::function<void(int16_t)> &progressObserver,
                                           const std::function<void(int64_t, int64_t)> &progressSizeObserver);

    private:
        void rediscoverLocalItems(const std::list<std::pair<SyncPath, OperationType>> &events);

        // Frozen snapshots published at the start of each sync and protected by _snapshotsMutex.
        std::shared_ptr<ConstSnapshot> _localSnapshot;
        std::shared_ptr<ConstSnapshot> _remoteSnapshot;
        mutable std::mutex _snapshotsMutex;

        // Finalize the pin/hydration state of a direct download job and stop tracking it.
        // _directDownloadJobsMapMutex must be locked by the caller.
        void finalizeDirectDownload(const std::shared_ptr<DownloadJob> &downloadJob,
                                    const std::optional<ExitInfo> &cancelExitInfo = std::nullopt);

        void setUpBlacklistPropagator(bool restartSync);
        void setUpExcludelistPropagator();
        void setUpConflictingFilesCorrector(const std::vector<Error> &keepLocalErrorList,
                                            const std::vector<Error> &keepRemoteErrorList);

        log4cplus::Logger _logger;

        int64_t _consecutiveBackErrors{0};

        std::shared_ptr<CacheDirectory> _cacheDirectory;

        TooManyDeletesUserChoice _manyDeleteOpsUserChoice{TooManyDeletesUserChoice::None};

        std::chrono::steady_clock::time_point _lastTmpBlacklistRefreshTime;

        mutable std::mutex _progressInfoMutex;

        // TODO : Refactor to not use friend classes (should be reserved for test purpose).
        friend class SyncPalWorker;
        friend class FileSystemObserverWorker;
        friend class LocalFileSystemObserverWorker;
        friend class LocalFileSystemObserverWorker_unix;
        friend class LocalFileSystemObserverWorker_win;
        friend class RemoteFileSystemObserverWorker;
        friend class ComputeFSOperationWorker;
        friend class UpdateTreeWorker;
        friend class PlatformInconsistencyCheckerWorker;
        friend class OperationProcessor;
        friend class ConflictFinderWorker;
        friend class OperationGeneratorWorker;
        friend class OperationSorterWorker;
        friend class ExecutorWorker;

        friend class BlacklistPropagator;
        friend class ExcludeListPropagator;
        friend class ConflictingFilesCorrector;
        friend class TmpBlacklistManager;

        friend class TestSyncPal;
        friend class TestOperationProcessor;
        friend class TestLocalFileSystemObserverWorker;
        friend class TestRemoteFileSystemObserverWorker;
        friend class TestComputeFSOperationWorker;
        friend class TestUpdateTreeWorker;
        friend class TestPlatformInconsistencyCheckerWorker;
        friend class TestConflictFinderWorker;
        friend class TestConflictResolverWorker;
        friend class TestOperationGeneratorWorker;
        friend class TestOperationSorterWorker;
        friend class TestExecutorWorker;
        friend class TestSnapshot;
        friend class TestLocalJobs;
        friend class TestIntegration;
        friend class TestWorkers;
        friend class TestAppServer;
        friend class MockSyncPal;
        friend class TestSituationGenerator;
        friend class TestFileRescuer;
        friend class InitialSituationSetter;
        friend class OperationsExecutor;
        friend class SyncpalTestHelper;
};

} // namespace KDC
