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

#include "tmpblacklistmanager.h"

#include "requests/syncnodecache.h"

#include <unordered_set>

static constexpr int oneHour = 3600;

namespace KDC {

TmpBlacklistManager::TmpBlacklistManager(std::shared_ptr<SyncPal> syncPal) :
    _syncPal(syncPal) {
    LOG_SYNCPAL_DEBUG(Log::instance()->getLogger(), "TmpBlacklistManager created");
}

TmpBlacklistManager::~TmpBlacklistManager() {
    LOG_SYNCPAL_DEBUG(Log::instance()->getLogger(), "TmpBlacklistManager destroyed");
}

void TmpBlacklistManager::logMessage(const std::wstring &msg, const NodeId &id, const ReplicaSide side,
                                     const SyncPath &path) const {
    LOGW_SYNCPAL_INFO(Log::instance()->getLogger(), msg << L" - node ID='" << CommonUtility::s2ws(id) << L"' - side='" << side
                                                        << (path.empty() ? L"'" : (L"' - " + Utility::formatSyncPath(path))));
}

void TmpBlacklistManager::increaseErrorCount(const NodeId &nodeId, const NodeType type, const SyncPath &relativePath,
                                             const ReplicaSide side, const std::optional<SnapshotRevision> revision,
                                             ExitInfo exitInfo /*= ExitInfo()*/) {
    {
        const std::scoped_lock lock(_mutex);
        auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
        const auto [errorItem, inserted] = errors.try_emplace(nodeId, TmpError{.path = relativePath, .revision = revision});
        if (inserted) {
            logMessage(L"First time we try to blacklist this item, it is not blacklisted yet", nodeId, side, relativePath);
            return;
        }

        errorItem->second.lastErrorTime = std::chrono::steady_clock::now();
        errorItem->second.revision = revision;
        insertInBlacklist(nodeId, side);
    }

    sentry::Handler::captureMessage(sentry::Level::Warning, "TmpBlacklistManager::increaseErrorCount",
                                    "Blacklisting item temporarily to avoid infinite loop");
    const Error err(_syncPal->syncDbId(), "", nodeId, type, relativePath, ConflictType::None, InconsistencyType::None,
                    exitInfo ? CancelType::TmpBlacklisted : CancelType::None, "", exitInfo.code(), exitInfo.cause());
    _syncPal->addError(err);
}

void TmpBlacklistManager::blacklistItem(const NodeId &nodeId, const SyncPath &relativePath, const ReplicaSide side,
                                        const std::optional<SnapshotRevision> revision) {
    const std::scoped_lock lock(_mutex);
    auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    if (const auto &errorItem = errors.find(nodeId); errorItem != errors.end()) {
        // Reset error timer
        errorItem->second.lastErrorTime = std::chrono::steady_clock::now();
        errorItem->second.revision = revision;
    } else {
        TmpError error;
        error.path = relativePath;
        error.revision = revision;
        (void) errors.try_emplace(nodeId, error);
        logMessage(L"Item added in error list", nodeId, side, relativePath);
    }

    insertInBlacklist(nodeId, side);

    std::list<NodeId> toBeRemoved;
    for (const auto &[id, error]: errors) {
        if (CommonUtility::isDescendantOrEqual(error.path, relativePath) && id != nodeId) {
            toBeRemoved.push_back(id);
        }
    }

    for (const auto &id: toBeRemoved) {
        removeItemFromTmpBlacklistLocked(id, side);
    }
}

void TmpBlacklistManager::clear() {
    const std::scoped_lock lock(_mutex);
    for (const auto side: std::array<ReplicaSide, 2>{ReplicaSide::Local, ReplicaSide::Remote}) {
        auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
        auto errorIt = errors.begin();
        while (errorIt != errors.end()) {
            logMessage(L"Removing item from tmp blacklist", errorIt->first, side);
            errorIt = errors.erase(errorIt);
        }
        const auto blacklistType_ = blackListType(side);

        // Force a new detection of changes for all the nodes that were blacklisted.
        NodeSet tmp;
        SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), blacklistType_, tmp);
        for (const auto &nodeId: tmp) {
            (void) _syncPal->forceUpdateLastChangeRevision(nodeId, side);
        }

        // Clear the blacklist in cache
        NodeSet emptyNodeSet;
        SyncNodeCache::instance()->update(_syncPal->syncDbId(), blacklistType_, emptyNodeSet);
    }
}

void TmpBlacklistManager::refreshBlacklist() {
    const std::scoped_lock lock(_mutex);
    using namespace std::chrono;
    const auto now = steady_clock::now();
    for (const auto side: std::array<ReplicaSide, 2>{ReplicaSide::Local, ReplicaSide::Remote}) {
        const auto errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
        const auto &liveSnapshot = _syncPal->liveSnapshot(side);
        for (const auto &[nodeId, error]: errors) {
            if (const duration<double> elapsed_seconds = now - error.lastErrorTime; elapsed_seconds.count() > oneHour) {
                logMessage(L"Removing item from tmp blacklist (timeout)", nodeId, side);
                removeItemFromTmpBlacklistLocked(nodeId, side);
                continue;
            }

            if (!error.revision.has_value() || !liveSnapshot.isValid()) continue;

            if (!liveSnapshot.exists(nodeId)) {
                logMessage(L"Removing item from tmp blacklist (no longer in snapshot)", nodeId, side);
                removeItemFromTmpBlacklistLocked(nodeId, side);
            } else if (liveSnapshot.lastChangeRevision(nodeId) > *error.revision) {
                logMessage(L"Removing item from tmp blacklist (item changed)", nodeId, side);
                removeItemFromTmpBlacklistLocked(nodeId, side);
            }
        }
    }
}

void TmpBlacklistManager::removeItemFromTmpBlacklist(const SyncPath &relativePath) {
    const std::scoped_lock lock(_mutex);
    removeItemFromTmpBlacklistLocked(relativePath);
}

void TmpBlacklistManager::removeItemFromTmpBlacklist(const NodeId &nodeId, const ReplicaSide side) {
    const std::scoped_lock lock(_mutex);
    removeItemFromTmpBlacklistLocked(nodeId, side);
}

void TmpBlacklistManager::removeItemFromTmpBlacklistLocked(const SyncPath &relativePath) {
    NodeId remotedId;
    NodeId localId;

    // Find the node id of the item to be removed
    for (const auto &[nodeId, tmpInfo]: _localErrors) {
        if (CommonUtility::isDescendantOrEqual(tmpInfo.path, relativePath)) {
            localId = nodeId;
            break;
        }
    }

    for (const auto &[nodeId, tmpInfo]: _remoteErrors) {
        if (CommonUtility::isDescendantOrEqual(tmpInfo.path, relativePath)) {
            remotedId = nodeId;
            break;
        }
    }

    if (!localId.empty()) {
        eraseSingleItemFromBlacklist(localId, ReplicaSide::Local);
    }

    if (!remotedId.empty()) {
        eraseSingleItemFromBlacklist(remotedId, ReplicaSide::Remote);
    }
}

void TmpBlacklistManager::removeItemFromTmpBlacklistLocked(const NodeId &nodeId, const ReplicaSide side) {
    const auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    if (const auto it = errors.find(nodeId); it != errors.end()) {
        removeItemFromTmpBlacklistLocked(it->second.path);
    }
}

bool TmpBlacklistManager::isTmpBlacklisted(const SyncPath &path, const ReplicaSide side) const {
    const std::scoped_lock lock(_mutex);
    for (auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors; const auto &error: errors) {
        if (CommonUtility::isDescendantOrEqual(path, error.second.path)) return true;
    }

    return false;
}

void TmpBlacklistManager::insertInBlacklist(const NodeId &nodeId, const ReplicaSide side) const {
    const auto blacklistType_ = blackListType(side);

    NodeSet tmp;
    SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), blacklistType_, tmp);
    tmp.insert(nodeId);
    SyncNodeCache::instance()->update(_syncPal->syncDbId(), blacklistType_, tmp);

    logMessage(L"Item added in tmp blacklist", nodeId, side);
}

void TmpBlacklistManager::eraseSingleItemFromBlacklist(const NodeId &nodeId, const ReplicaSide side) {
    const SyncNodeType blacklistType_ = blackListType(side);

    NodeSet tmp;
    SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), blacklistType_, tmp);
    if (tmp.contains(nodeId)) {
        tmp.erase(nodeId);
        SyncNodeCache::instance()->update(_syncPal->syncDbId(), blacklistType_, tmp);
    }

    auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    errors.erase(nodeId);

    (void) _syncPal->forceUpdateLastChangeRevision(nodeId, side);
    logMessage(L"Item removed from tmp blacklist", nodeId, side);
}

} // namespace KDC
