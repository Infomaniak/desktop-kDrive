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
#include "update_detection/file_system_observer/localfilesystemobserverworker.h"

#include <algorithm>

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
        (void) insertInBlacklist(nodeId, side);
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

    if (insertInBlacklist(nodeId, side) != ExitCode::Ok) return;

    std::list<NodeId> toBeRemoved;
    for (const auto &[id, error]: errors) {
        if (error.protectedByRemoteId.empty() && CommonUtility::isDescendantOrEqual(error.path, relativePath) && id != nodeId) {
            toBeRemoved.push_back(id);
        }
    }

    for (const auto &id: toBeRemoved) {
        removeItemFromTmpBlacklistLocked(id, side);
    }
}

ExitCode TmpBlacklistManager::protectUnsupportedRemoteItem(const NodeId &remoteId, const SyncPath &remotePath,
                                                           const NodeId &localId, const SyncPath &localPath) {
    const std::scoped_lock lock(_mutex);
    (void) _revalidatedRemoteItems.erase(remoteId);
    _remoteErrors[remoteId] = TmpError{.path = remotePath, .protectedByRemoteId = remoteId};
    if (const auto code = insertInBlacklist(remoteId, ReplicaSide::Remote); code != ExitCode::Ok) return code;
    if (!localId.empty()) {
        _localErrors[localId] = TmpError{.path = localPath, .protectedByRemoteId = remoteId};
        return insertInBlacklist(localId, ReplicaSide::Local);
    }
    return ExitCode::Ok;
}

void TmpBlacklistManager::confirmRemoteItem(const NodeId &remoteId, const RemoteValidation validation) {
    const std::scoped_lock lock(_mutex);
    if (const auto it = _remoteErrors.find(remoteId); it != _remoteErrors.end() && !it->second.protectedByRemoteId.empty()) {
        (void) _revalidatedRemoteItems.insert_or_assign(remoteId, validation);
    }
}

void TmpBlacklistManager::discardRemoteValidations() {
    const std::scoped_lock lock(_mutex);
    _revalidatedRemoteItems.clear();
}

bool TmpBlacklistManager::hasRemoteNameProtection() const {
    const std::scoped_lock lock(_mutex);
    return std::ranges::any_of(_remoteErrors, [](const auto &entry) { return !entry.second.protectedByRemoteId.empty(); });
}

void TmpBlacklistManager::clear() {
    const std::scoped_lock lock(_mutex);
    for (const auto side: std::array<ReplicaSide, 2>{ReplicaSide::Local, ReplicaSide::Remote}) {
        auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
        const auto blacklistType_ = blackListType(side);

        // Force a new detection of changes for all the nodes that were blacklisted.
        NodeSet tmp;
        if (SyncNodeCache::instance()->syncNodes(syncDbId(), blacklistType_, tmp) != ExitCode::Ok) continue;

        for (auto it = tmp.begin(); it != tmp.end();) {
            if (const auto error = errors.find(*it); error != errors.end() && !error->second.protectedByRemoteId.empty()) {
                ++it;
            } else {
                (void) _syncPal->forceUpdateLastChangeRevision(*it, side);
                it = tmp.erase(it);
            }
        }

        if (SyncNodeCache::instance()->update(syncDbId(), blacklistType_, tmp) == ExitCode::Ok) {
            (void) std::erase_if(errors, [](const auto &entry) { return entry.second.protectedByRemoteId.empty(); });
        }
    }
}

void TmpBlacklistManager::releaseRevalidatedRemoteItems(LocalRechecks &localRechecks) {
    if (_revalidatedRemoteItems.empty() || _syncPal->_remoteFSObserverWorker->updating()) return;

    const auto &snapshot = _syncPal->liveSnapshot(ReplicaSide::Remote);
    if (!snapshot.isValid()) return;

    for (auto it = _revalidatedRemoteItems.begin(); it != _revalidatedRemoteItems.end();) {
        const auto &[remoteId, validation] = *it;
        const bool present = snapshot.exists(remoteId);
        if (present != (validation == RemoteValidation::Present) ||
            (present && (snapshot.type(remoteId) == NodeType::Unknown || snapshot.isOrphan(remoteId)))) {
            ++it;
            continue;
        }

        const auto localItem = std::ranges::find_if(
                _localErrors, [&remoteId](const auto &entry) { return entry.second.protectedByRemoteId == remoteId; });
        if ((localItem != _localErrors.end() &&
             !eraseSingleItemFromBlacklist(localItem->first, ReplicaSide::Local, &localRechecks)) ||
            !eraseSingleItemFromBlacklist(remoteId, ReplicaSide::Remote)) {
            ++it;
            continue;
        }
        it = _revalidatedRemoteItems.erase(it);
    }
}

void TmpBlacklistManager::refreshBlacklist() {
    LocalRechecks localRechecks;
    {
        const std::scoped_lock lock(_mutex);
        releaseRevalidatedRemoteItems(localRechecks);

        const auto now = std::chrono::steady_clock::now();
        for (const auto side: std::array<ReplicaSide, 2>{ReplicaSide::Local, ReplicaSide::Remote}) {
            const auto errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
            const auto &liveSnapshot = _syncPal->liveSnapshot(side);
            for (const auto &[nodeId, error]: errors) {
                if (!error.protectedByRemoteId.empty()) continue;

                if (now - error.lastErrorTime > std::chrono::hours(1)) {
                    logMessage(L"Removing item from tmp blacklist (timeout)", nodeId, side);
                    removeItemFromTmpBlacklistLocked(nodeId, side, &localRechecks);
                    continue;
                }

                if (!error.revision.has_value() || !liveSnapshot.isValid()) continue;

                if (!liveSnapshot.exists(nodeId)) {
                    logMessage(L"Removing item from tmp blacklist (no longer in snapshot)", nodeId, side);
                    removeItemFromTmpBlacklistLocked(nodeId, side, &localRechecks);
                } else if (liveSnapshot.lastChangeRevision(nodeId) > *error.revision) {
                    logMessage(L"Removing item from tmp blacklist (item changed)", nodeId, side);
                    removeItemFromTmpBlacklistLocked(nodeId, side, &localRechecks);
                }
            }
        }
    }

    // The local observer calls back into the blacklist manager while processing changes.
    if (!localRechecks.empty()) {
        const auto observer = std::dynamic_pointer_cast<LocalFileSystemObserverWorker>(_syncPal->_localFSObserverWorker);
        if (!observer) {
            LOG_SYNCPAL_WARN(Log::instance()->getLogger(), "Cannot reread expired local items without a local observer");
        } else if (const auto exitInfo = observer->changesDetected(localRechecks); !exitInfo) {
            LOG_SYNCPAL_WARN(Log::instance()->getLogger(), "Failed to reread expired local items: " << exitInfo);
            observer->invalidateSnapshot();
        }
    }
}

void TmpBlacklistManager::removeItemFromTmpBlacklist(const SyncPath &relativePath) {
    const std::scoped_lock lock(_mutex);
    removeItemFromTmpBlacklistLocked(relativePath, ReplicaSide::Local);
    removeItemFromTmpBlacklistLocked(relativePath, ReplicaSide::Remote);
}

void TmpBlacklistManager::removeItemFromTmpBlacklist(const NodeId &nodeId, const ReplicaSide side) {
    const std::scoped_lock lock(_mutex);
    removeItemFromTmpBlacklistLocked(nodeId, side);
}

void TmpBlacklistManager::removeItemFromTmpBlacklistLocked(const SyncPath &relativePath, const ReplicaSide side,
                                                           LocalRechecks *localRechecks) {
    const auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    for (const auto &[nodeId, error]: errors) {
        if (error.protectedByRemoteId.empty() && error.path == relativePath) {
            (void) eraseSingleItemFromBlacklist(nodeId, side, localRechecks);
            return;
        }
    }
}

void TmpBlacklistManager::removeItemFromTmpBlacklistLocked(const NodeId &nodeId, const ReplicaSide side,
                                                           LocalRechecks *localRechecks) {
    const auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    if (const auto it = errors.find(nodeId); it != errors.end() && it->second.protectedByRemoteId.empty()) {
        const auto path = it->second.path;
        if (eraseSingleItemFromBlacklist(nodeId, side, localRechecks)) {
            removeItemFromTmpBlacklistLocked(path, otherSide(side), localRechecks);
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
                                                       LocalRechecks *localRechecks) {
    const SyncNodeType blacklistType_ = blackListType(side);

    NodeSet tmp;
    if (SyncNodeCache::instance()->syncNodes(syncDbId(), blacklistType_, tmp) != ExitCode::Ok) return false;
    if (tmp.erase(nodeId) != 0 && SyncNodeCache::instance()->update(syncDbId(), blacklistType_, tmp) != ExitCode::Ok) {
        return false;
    }

    const bool itemInSnapshot = _syncPal->forceUpdateLastChangeRevision(nodeId, side);
    auto &errors = side == ReplicaSide::Local ? _localErrors : _remoteErrors;
    if (!itemInSnapshot && localRechecks && side == ReplicaSide::Local) {
        (void) localRechecks->emplace_back(_syncPal->localPath() / errors.at(nodeId).path, OperationType::Create);
    }
    logMessage(L"Item removed from tmp blacklist", nodeId, side);
    (void) errors.erase(nodeId);
    return true;
}

} // namespace KDC
