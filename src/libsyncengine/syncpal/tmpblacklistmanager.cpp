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
#include "syncpal.h"

#include <algorithm>

namespace KDC {

TmpBlacklistManager::TmpBlacklistManager(std::shared_ptr<SyncPal> syncPal) :
    _syncPal(syncPal) {
    LOG_SYNCPAL_DEBUG(Log::instance()->getLogger(), "TmpBlacklistManager created");
}

TmpBlacklistManager::~TmpBlacklistManager() {
    LOG_SYNCPAL_DEBUG(Log::instance()->getLogger(), "TmpBlacklistManager destroyed");
}

SyncDbId TmpBlacklistManager::syncDbId() const noexcept {
    assert(_syncPal);
    return _syncPal->syncDbId();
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
        (void) insertInBlacklist(nodeId, side);
    }

    sentry::Handler::captureMessage(sentry::Level::Warning, "TmpBlacklistManager::increaseErrorCount",
                                    "Blacklisting item temporarily to avoid infinite loop");
    const Error err(_syncPal->syncDbId(), "", nodeId, type, relativePath, ConflictType::None, InconsistencyType::None,
                    exitInfo ? CancelType::TmpBlacklisted : CancelType::None, "", exitInfo.code(), exitInfo.cause());
    _syncPal->addError(err);
}

ExitCode TmpBlacklistManager::blacklistItem(const NodeId &nodeId, const SyncPath &relativePath, const ReplicaSide side,
                                            const std::optional<SnapshotRevision> revision, const TmpBlacklistPolicy policy) {
    const std::scoped_lock lock(_mutex);
    auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    const TmpError entry{.path = relativePath, .revision = revision, .policy = policy};
    const auto [errorItem, inserted] = errors.try_emplace(nodeId, entry);
    if (inserted) {
        logMessage(L"Item added in error list", nodeId, side, relativePath);
    } else if (policy == TmpBlacklistPolicy::NoAutoExpire) {
        errorItem->second = entry;
    } else if (errorItem->second.policy == TmpBlacklistPolicy::AutoExpire) {
        errorItem->second.lastErrorTime = std::chrono::steady_clock::now();
        errorItem->second.revision = revision;
    }

    if (const auto code = insertInBlacklist(nodeId, side); code != ExitCode::Ok) return code;
    if (errorItem->second.policy == TmpBlacklistPolicy::NoAutoExpire) return ExitCode::Ok;

    std::list<NodeId> toBeRemoved;
    for (const auto &[id, error]: errors) {
        if (error.policy == TmpBlacklistPolicy::AutoExpire && CommonUtility::isDescendantOrEqual(error.path, relativePath) &&
            id != nodeId) {
            toBeRemoved.push_back(id);
        }
    }

    for (const auto &id: toBeRemoved) {
        removeItemFromTmpBlacklist(id, side);
    }
    return ExitCode::Ok;
}

bool TmpBlacklistManager::hasNonExpiringItems() const {
    const std::scoped_lock lock(_mutex);
    const auto nonExpiring = [](const auto &entry) { return entry.second.policy == TmpBlacklistPolicy::NoAutoExpire; };
    return std::ranges::any_of(_remoteErrors, nonExpiring) || std::ranges::any_of(_localErrors, nonExpiring);
}

void TmpBlacklistManager::clear(const TmpBlacklistClearPolicy policy) {
    const std::scoped_lock lock(_mutex);
    const auto shouldClear = [policy](const auto &entry) {
        return policy == TmpBlacklistClearPolicy::IncludeNoAutoExpire || entry.second.policy == TmpBlacklistPolicy::AutoExpire;
    };
    for (const auto side: std::array<ReplicaSide, 2>{ReplicaSide::Local, ReplicaSide::Remote}) {
        auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
        const auto blacklistType_ = blackListType(side);

        NodeSet tmp;
        if (SyncNodeCache::instance()->syncNodes(syncDbId(), blacklistType_, tmp) != ExitCode::Ok) continue;

        for (auto it = tmp.begin(); it != tmp.end();) {
            if (const auto error = errors.find(*it); error != errors.end() && !shouldClear(*error)) {
                ++it;
            } else {
                (void) _syncPal->forceUpdateLastChangeRevision(*it, side);
                it = tmp.erase(it);
            }
        }

        if (SyncNodeCache::instance()->update(syncDbId(), blacklistType_, tmp) == ExitCode::Ok) {
            (void) std::erase_if(errors, shouldClear);
        }
    }
}

void TmpBlacklistManager::refreshBlacklist() {
    LocalRediscoveryEvents localRediscoveryEvents;
    {
        const std::scoped_lock lock(_mutex);
        const auto now = std::chrono::steady_clock::now();
        for (const auto side: std::array<ReplicaSide, 2>{ReplicaSide::Local, ReplicaSide::Remote}) {
            const auto errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
            const auto &liveSnapshot = _syncPal->liveSnapshot(side);
            for (const auto &[nodeId, error]: errors) {
                if (error.policy == TmpBlacklistPolicy::NoAutoExpire) continue;

                if (now - error.lastErrorTime > std::chrono::hours(1)) {
                    logMessage(L"Removing item from tmp blacklist (timeout)", nodeId, side);
                    removeItemFromTmpBlacklist(nodeId, side, &localRediscoveryEvents);
                    continue;
                }

                if (!error.revision.has_value() || !liveSnapshot.isValid()) continue;

                if (!liveSnapshot.exists(nodeId)) {
                    logMessage(L"Removing item from tmp blacklist (no longer in snapshot)", nodeId, side);
                    removeItemFromTmpBlacklist(nodeId, side, &localRediscoveryEvents);
                } else if (liveSnapshot.lastChangeRevision(nodeId) > *error.revision) {
                    logMessage(L"Removing item from tmp blacklist (item changed)", nodeId, side);
                    removeItemFromTmpBlacklist(nodeId, side, &localRediscoveryEvents);
                }
            }
        }
    }

    // The local observer calls back into the blacklist manager while processing changes.
    _syncPal->rediscoverLocalItems(localRediscoveryEvents);
}

void TmpBlacklistManager::removeItemFromTmpBlacklist(const SyncPath &relativePath) {
    const std::scoped_lock lock(_mutex);
    removeItemFromTmpBlacklist(relativePath, ReplicaSide::Local, nullptr);
    removeItemFromTmpBlacklist(relativePath, ReplicaSide::Remote, nullptr);
}

void TmpBlacklistManager::removeItemFromTmpBlacklist(const NodeId &nodeId, const ReplicaSide side) {
    removeItemFromTmpBlacklist(nodeId, side, nullptr);
}

void TmpBlacklistManager::removeItemFromTmpBlacklist(const SyncPath &relativePath, const ReplicaSide side,
                                                     LocalRediscoveryEvents *localRediscoveryEvents) {
    const std::scoped_lock lock(_mutex);
    const auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    for (const auto &[nodeId, error]: errors) {
        if (error.policy == TmpBlacklistPolicy::AutoExpire && error.path == relativePath) {
            (void) eraseSingleItemFromBlacklist(nodeId, side, localRediscoveryEvents);
            return;
        }
    }
}

void TmpBlacklistManager::removeItemFromTmpBlacklist(const NodeId &nodeId, const ReplicaSide side,
                                                     LocalRediscoveryEvents *localRediscoveryEvents) {
    const std::scoped_lock lock(_mutex);
    const auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    if (const auto it = errors.find(nodeId); it != errors.end() && it->second.policy == TmpBlacklistPolicy::AutoExpire) {
        const auto path = it->second.path;
        if (eraseSingleItemFromBlacklist(nodeId, side, localRediscoveryEvents)) {
            removeItemFromTmpBlacklist(path, otherSide(side), localRediscoveryEvents);
        }
    }
}

bool TmpBlacklistManager::isTmpBlacklisted(const SyncPath &path, const ReplicaSide side) const {
    const std::scoped_lock lock(_mutex);
    for (auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors; const auto &error: errors) {
        if (CommonUtility::isDescendantOrEqual(path, error.second.path)) return true;
    }

    return false;
}

bool TmpBlacklistManager::subtreeContainsTmpBlacklistedItem(const SyncPath &relativeLocalPath) const {
    const std::scoped_lock lock(_mutex);

    NodeSet tmpIds;
    if (SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), SyncNodeType::TmpLocalBlacklist, tmpIds) != ExitCode::Ok) {
        LOG_WARN(Log::instance()->getLogger(), "Error in SyncNodeCache::syncNodes");
        return true; // Fail closed: defer the deletion rather than risk destroying unsynced content.
    }

    const auto isInsideSubtree = [&relativeLocalPath](const SyncPath &candidatePath) {
        return CommonUtility::isDescendantOrEqual(candidatePath, relativeLocalPath);
    };

    for (const auto &nodeId: tmpIds) {
        // Resolve the current location of the blacklisted item through several sources, in decreasing order of
        // freshness: the path recorded at blacklisting time, the location reported by the file system observer
        // (e.g. after a local move of the item), and the last synced path. A new file is unknown to the database,
        // and the recorded path of a locally moved file predates the move: the deletion of the subtree containing
        // the item would destroy the only copy of its unsynced content, hence the fail closed behavior on
        // resolution errors.
        if (const auto errorIt = _localErrors.find(nodeId);
            errorIt != _localErrors.end() && isInsideSubtree(errorIt->second.path)) {
            return true;
        }

        SyncPath snapshotPath;
        bool ignore = false;
        if (_syncPal->liveSnapshot(ReplicaSide::Local).path(nodeId, snapshotPath, ignore) && !snapshotPath.empty() &&
            isInsideSubtree(snapshotPath)) {
            return true;
        }

        SyncPath dbPath;
        bool found = false;
        if (!_syncPal->syncDb()->path(ReplicaSide::Local, nodeId, dbPath, found)) {
            return true; // Fail closed: defer the deletion rather than risk destroying unsynced content.
        }
        if (found && isInsideSubtree(dbPath)) {
            return true;
        }
    }

    return false;
}

ExitCode TmpBlacklistManager::insertInBlacklist(const NodeId &nodeId, const ReplicaSide side) const {
    const auto blacklistType_ = blackListType(side);

    NodeSet tmp;
    if (const auto code = SyncNodeCache::instance()->syncNodes(syncDbId(), blacklistType_, tmp); code != ExitCode::Ok) {
        return code;
    }
    (void) tmp.insert(nodeId);
    if (const auto code = SyncNodeCache::instance()->update(syncDbId(), blacklistType_, tmp); code != ExitCode::Ok) {
        return code;
    }

    logMessage(L"Item added in tmp blacklist", nodeId, side);
    return ExitCode::Ok;
}

bool TmpBlacklistManager::eraseSingleItemFromBlacklist(const NodeId &nodeId, const ReplicaSide side,
                                                       LocalRediscoveryEvents *localRediscoveryEvents) {
    const SyncNodeType blacklistType_ = blackListType(side);

    NodeSet tmp;
    if (SyncNodeCache::instance()->syncNodes(syncDbId(), blacklistType_, tmp) != ExitCode::Ok) return false;
    if (tmp.erase(nodeId) != 0 && SyncNodeCache::instance()->update(syncDbId(), blacklistType_, tmp) != ExitCode::Ok) {
        return false;
    }

    // An item may have been temporarily blacklisted because it was inaccessible and could not be added to the snapshot.
    // To recover such items, we simulate a local FS create event, which adds the item to the snapshot if it still exists
    // on the filesystem and triggers a recursive exploreDir if needed.
    //
    // This is only necessary for local items. Inaccessible remote items are absent from both the snapshot and the CSV
    // and will be discovered through a subsequent listing continuation once they become accessible again.
    const bool itemInSnapshot = _syncPal->forceUpdateLastChangeRevision(nodeId, side);
    auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    if (!itemInSnapshot && localRediscoveryEvents && side == ReplicaSide::Local) {
        (void) localRediscoveryEvents->emplace_back(_syncPal->localPath() / errors.at(nodeId).path, OperationType::Create);
    }
    logMessage(L"Item removed from tmp blacklist", nodeId, side);
    (void) errors.erase(nodeId);
    return true;
}

} // namespace KDC
