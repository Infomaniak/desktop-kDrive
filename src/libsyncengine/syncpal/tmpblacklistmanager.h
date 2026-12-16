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

#include "utility/types.h"
#include "syncpal.h"
#include <list>
#include <mutex>
#include <optional>
#include <unordered_map>

namespace KDC {

class TmpBlacklistManager {
    public:
        struct TmpError {
                std::chrono::time_point<std::chrono::steady_clock> lastErrorTime = std::chrono::steady_clock::now();
                SyncPath path;
                std::optional<SnapshotRevision> revision; // Snapshot revision of the item when blacklisted (if known)
                NodeId protectedByRemoteId; // Set on both replicas when a remote name cannot be represented.
        };

        enum class RemoteValidation {
            Present,
            Removed
        };

        explicit TmpBlacklistManager(std::shared_ptr<SyncPal> syncPal);
        ~TmpBlacklistManager();

        void increaseErrorCount(const NodeId &nodeId, NodeType type, const SyncPath &relativePath, ReplicaSide side,
                                std::optional<SnapshotRevision> revision, ExitInfo exitInfo = ExitInfo());
        void blacklistItem(const NodeId &nodeId, const SyncPath &relativePath, ReplicaSide side,
                           std::optional<SnapshotRevision> revision);
        [[nodiscard]] ExitCode protectUnsupportedRemoteItem(const NodeId &remoteId, const SyncPath &remotePath,
                                                            const NodeId &localId, const SyncPath &localPath);
        void confirmRemoteItem(const NodeId &remoteId, RemoteValidation validation);
        void discardRemoteValidations();
        [[nodiscard]] bool hasRemoteNameProtection() const;
        void refreshBlacklist();

        // Remove the item from local and remote blacklist
        void clear();
        void removeItemFromTmpBlacklist(const SyncPath &relativePath);
        void removeItemFromTmpBlacklist(const NodeId &nodeId, ReplicaSide side);
        bool isTmpBlacklisted(const SyncPath &path, ReplicaSide side) const;

    private:
        // These helpers require _mutex to be held by the caller.
        using LocalRechecks = std::list<std::pair<SyncPath, OperationType>>;
        void removeItemFromTmpBlacklistLocked(const SyncPath &relativePath, ReplicaSide side,
                                              LocalRechecks *localRechecks = nullptr);
        void removeItemFromTmpBlacklistLocked(const NodeId &nodeId, ReplicaSide side, LocalRechecks *localRechecks = nullptr);
        void releaseRevalidatedRemoteItems(LocalRechecks &localRechecks);
        ExitCode insertInBlacklist(const NodeId &nodeId, ReplicaSide side) const;
        bool eraseSingleItemFromBlacklist(const NodeId &nodeId, ReplicaSide side, LocalRechecks *localRechecks = nullptr);
        SyncDbId syncDbId() const noexcept {
            assert(_syncPal);
            return _syncPal->syncDbId();
        };
        void logMessage(const std::wstring &msg, const NodeId &id, const ReplicaSide side, const SyncPath &path = "") const;
        static SyncNodeType blackListType(const ReplicaSide side) {
            return side == ReplicaSide::Local ? SyncNodeType::TmpLocalBlacklist : SyncNodeType::TmpRemoteBlacklist;
        }

        mutable std::mutex _mutex;
        std::unordered_map<NodeId, TmpError> _localErrors;
        std::unordered_map<NodeId, TmpError> _remoteErrors;
        std::unordered_map<NodeId, RemoteValidation> _revalidatedRemoteItems;
        std::shared_ptr<SyncPal> _syncPal;

        friend class TestSyncPal;
};

} // namespace KDC
