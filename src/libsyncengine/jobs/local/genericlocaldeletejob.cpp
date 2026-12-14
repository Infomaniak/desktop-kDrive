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

#include "genericlocaldeletejob.h"

#include "io/cachedirectory.h"

namespace KDC {

GenericLocalDeleteJob::GenericLocalDeleteJob(SyncPath syncRootPath, SyncPath absoluteLocalPath,
                                             const std::shared_ptr<CacheDirectory> cacheDirectory,
                                             ForceHardDelete forceHardDelete /*= ForceHardDelete::No*/) :
    _syncRootPath(std::move(syncRootPath)),
    _absoluteLocalPath(std::move(absoluteLocalPath)),
    _cacheDirectory(cacheDirectory),
    _forceHardDelete(forceHardDelete == ForceHardDelete::Yes) {}

ExitInfo GenericLocalDeleteJob::runJob() {
    if (!_forceHardDelete && ParametersCache::instance()->parameters().moveToTrash())
        return moveToTrashOrHardDeleteIfNeeded(_absoluteLocalPath);
    return hardDelete(absoluteLocalPath());
}

ExitInfo GenericLocalDeleteJob::moveToTrashOrHardDeleteIfNeeded(const SyncPath &path) {
    if (const bool moveToTrashSuccess = IoHelper::moveItemToTrash(path, _syncRootPath); !moveToTrashSuccess) {
        LOGW_WARN(_logger, L"Failed to move item: " << Utility::formatSyncPath(path) << L" to trash. Trying hard delete.");
        return hardDelete(path);
    }

    if (ParametersCache::isExtendedLogEnabled()) {
        LOGW_DEBUG(_logger, L"Item with " << Utility::formatSyncPath(path) << L" was moved to trash.");
    }

    return ExitCode::Ok;
}

ExitInfo GenericLocalDeleteJob::deleteFailureExitInfo(const ExitInfo &exitInfo) {
    // An item that cannot be deleted locally must not block the whole sync: an unclassified system error, e.g. an OS
    // error that the platform-specific error mapping does not know, is reported as a file access error, which the
    // executor handles by temporarily blacklisting the item and restarting the sync.
    if (exitInfo.code() == ExitCode::SystemError && exitInfo.cause() == ExitCause::Unknown) {
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    return exitInfo;
}

ExitInfo GenericLocalDeleteJob::hardDelete(const SyncPath &path) {
    LOGW_DEBUG(_logger, L"Try to hard delete item with " << Utility::formatSyncPath(path));

    if (const auto exitInfo = IoHelper::deleteItemAtomically(path, _cacheDirectory); !exitInfo) {
        LOGW_WARN(_logger, L"Failed to delete item with " << Utility::formatExitInfo(path, exitInfo));

        return deleteFailureExitInfo(exitInfo);
    }

    if (ParametersCache::isExtendedLogEnabled()) {
        LOGW_INFO(_logger, L"Item: " << Utility::formatSyncPath(path) << L" deleted.");
    }

    return ExitCode::Ok;
}

} // namespace KDC
