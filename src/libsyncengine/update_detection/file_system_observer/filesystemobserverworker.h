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

#include "syncpal/isyncworker.h"
#include "syncpal/syncpal.h"
#include "snapshot/livesnapshot.h"
#include "db/syncdb.h"
#include "libcommon/utility/types.h"

#include <atomic>
#include <list>

namespace KDC {

class FileSystemObserverWorker : public ISyncWorker {
    public:
        FileSystemObserverWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name, const std::string &shortName,
                                 ReplicaSide side);

        void tryToInvalidateSnapshot();
        void invalidateSnapshot();
        void resetInvalidateCounter() { _invalidateCounter = 0; }
        virtual void forceUpdate();
        [[nodiscard]] bool updating() const;
        [[nodiscard]] bool initializing() const;

        [[nodiscard]] const LiveSnapshot &liveSnapshot() const { return _liveSnapshot; }
        bool forceUpdateLastChangeRevision(const NodeId &itemId) { return _liveSnapshot.forceUpdateLastChangeRevision(itemId); }

    protected:
        std::shared_ptr<SyncDb> _syncDb;
        LiveSnapshot _liveSnapshot;

        std::list<std::pair<SyncPath, OperationType>> _pendingFileEvents;
        std::atomic<bool> _restartOngoingSnapshotGeneration{false};

        std::atomic<bool> _updating{false};
        std::atomic<bool> _initializing{true};
        std::mutex _mutex;

        virtual ExitInfo generateInitialSnapshot() = 0;
        virtual ExitInfo processEvents(const NodeId &) { return ExitCode::Ok; }

        [[nodiscard]] virtual bool isFolderWatcherReliable() const { return true; }

        void init() override;

        void setUpdateFlagValue(bool isUpdating);
        void setInitFlagValue(bool isInitializing);
        bool publishSnapshotIfNotRestarted();

    private:
        [[nodiscard]] virtual ReplicaSide getSnapshotType() const = 0;

        int _invalidateCounter{false}; // A counter used to invalidate the snapshot only after a few attempt.
        friend class TestLocalFileSystemObserverWorker;
        friend class TestRemoteFileSystemObserverWorker;

        // These test classes need to simulate changes in the snapshot and therefore require non-const access to the live
        // snapshot.
        friend class TestComputeFSOperationWorker;
        friend class TestExecutorWorker;
        friend class TestOperationProcessor;
        friend class TestSituationGenerator;
        friend class TestSyncPal;
        friend class TestUpdateTreeWorker;
        friend class TestConflictResolverWorker;
        friend class InitialSituationSetter;
        friend class SyncpalTestHelper;

        friend class TestIntegration;
};

} // namespace KDC
