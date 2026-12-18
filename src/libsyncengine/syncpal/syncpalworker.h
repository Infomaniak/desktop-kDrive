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

#include "isyncworker.h"
#include "libcommon/utility/types.h"

#include <ctime>
#include <atomic>

namespace backoffVariable {
constexpr double multiplicativeFactor = 2; // binary exponential backoff
constexpr int64_t baseDelay(60000); // 1 min
constexpr int64_t maxDelay(14400000); // 4 hour
} // namespace backoffVariable

namespace KDC {

class SyncPalWorker : public ISyncWorker {
    public:
        SyncPalWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name, const std::string &shortName,
                      const std::chrono::seconds &startDelay);

        void execute() override;
        void stop() override;
        void pause(); // The ongoing sync will be completed before pausing
        bool isPaused() const { return _isPaused; }
        bool pauseAsked() const { return _pauseAsked; }
        bool unpauseAsked() const { return _unpauseAsked; }
        void unpause();
        SyncStep step() const { return _step.load(); }
        std::chrono::time_point<std::chrono::steady_clock> pauseTime() const { return _pauseTime; }
        static std::string stepName(SyncStep step);

        struct Worker {
                explicit Worker(const ReplicaSide side, const std::shared_ptr<ISyncWorker> worker = nullptr) :
                    worker(worker),
                    side(side) {};
                std::shared_ptr<ISyncWorker> worker{nullptr};
                bool isInProgress{false};
                ReplicaSide side{ReplicaSide::Unknown};
        };

        using ReplicaWorkers = std::unordered_map<ReplicaSide, Worker>;

    protected:
        std::atomic<SyncStep> _step{SyncStep::Idle};
        virtual SyncStep nextStep() const;

    private:
        using ReplicaInputSharedObjects = std::unordered_map<ReplicaSide, std::shared_ptr<SharedObject>>;

        std::chrono::time_point<std::chrono::steady_clock> _pauseTime{std::chrono::time_point<std::chrono::steady_clock>()};
        bool _pauseAsked{false};
        bool _unpauseAsked{false};
        bool _isPaused{false};
        bool _resolveSyncDirErrorsOnUnpause{false};

        void stopResetVfsFilesStatusThread();
        void resetVfsFilesStatus();

        std::atomic_bool _stopResetVfsFilesStatusAsked{false};
#if defined(KD_WINDOWS)
        // On Windows, we have a dedicated thread to reset the VFS files status. On other platforms, this is done synchronously in
        // the syncpalworker thread.
        std::unique_ptr<StdLoggingThread> _resetVfsFilesStatusThread{nullptr};
#endif
        void initStep(SyncStep step, ReplicaWorkers &replicaWorkers, ReplicaInputSharedObjects &inputSharedObjects);
        void initStepFirst(ReplicaWorkers &workers, ReplicaInputSharedObjects &inputSharedObjects, bool reset);
        void stopAndWaitForExitOfWorker(std::shared_ptr<ISyncWorker> replicaWorker);
        void stopWorkers(ReplicaWorkers &workers);
        void waitForExitOfWorkers(ReplicaWorkers &workers);
        void stopAndWaitForExitOfWorkers(ReplicaWorkers &workers);
        void stopAndWaitForExitOfAllWorkers(ReplicaWorkers &fsoWorkers, ReplicaWorkers &stepWorkers);

        /* Returns true if the local item is in sync with its state in the SyncDb.
         * Returns false if the item is not in sync, or if an error occurred while trying to determine it
         * (e.g., file not found, I/O error, etc.).
         */
        bool isLocalItemInSyncWithDb(const SyncPath &localAbsolutePath, std::optional<NodeId> &outLocalNodeId);

        ExitInfo ensureBlackListIsPropagated(int16_t trial = 0);

        void ensureMinimumPermission();

        /**
         * @brief Attempts to repair local node IDs in the SyncDb after the sync directory has changed its node ID.
         *
         * This method is used when the sync directory has been moved between two filesystems or recreated (Apple
         * migration assistant), causing its inode to change.
         *
         * - It first loads the SyncDb cache if needed and retrieves all known nodes (in db).
         * - For each nodes, it verifies whether the file still exists, retrieves and save its new node ID.
         * - If all the nodes in db are present under the syncroot with the same path, the node IDs are updated in the
         * SyncDb. Else the process is aborted and false is returned.
         * - After all updates, the new local root node ID is saved.
         *
         * @note This is a best-effort operation and will return false at the first unrecoverable error (e.g., file
         * deleted/moved, missing entry in the SyncDb cache, unexpected ioError, etc.).
         *
         * @return true if the SyncDb was successfully updated to reflect the new node IDs,
         *         false otherwise.
         */
        bool tryToFixDbNodeIdsAfterSyncDirChange();

        void resolveSyncDirErrorsIfAccessible();

        bool shouldBePaused(const ReplicaWorkers &workers);
        bool handleRateLimited(const ReplicaWorkers &workers);
        void handleBackError();

        virtual double jitter() const;

        void checkForMassDeletions() const;
        void trySetFullAccess(const SyncPath &path);

        void startFSOWorker(Worker &fsoWorker);
        void adaptFSOWorkerActivityToSyncState(Worker &fsoWorker, bool &syncDirChanged);
        void adaptFSOWorkerActivityToSyncState(Worker &fsoWorker) {
            bool syncDirChanged = false;
            adaptFSOWorkerActivityToSyncState(fsoWorker, syncDirChanged);
        };
        void adaptRFSOWorkerToSyncState(Worker &rfsoWorker, SyncStep step);

        void startWorkers(bool &isStepInProgress, ReplicaWorkers &stepWorkers, ReplicaInputSharedObjects &inputSharedObject);

        friend class TestSyncPalWorker;
};
} // namespace KDC
