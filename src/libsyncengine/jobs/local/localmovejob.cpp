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

#include "localmovejob.h"

#include "libcommon/utility/utility.h"

#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/utility/utility.h"

#include <log4cplus/loggingmacros.h>

namespace KDC {

LocalMoveJob::LocalMoveJob(const SyncPath &syncRootPath, const SyncPath &source, const SyncPath &dest) :
    _syncRootPath(syncRootPath),
    _source(source),
    _dest(dest) {}

ExitInfo LocalMoveJob::canRun() {
    if (bypassCheck()) {
        return ExitCode::Ok;
    }

    LOGW_DEBUG(_logger, L"Move from: " << Utility::formatSyncPath(_source) << L" to: " << Utility::formatSyncPath(_dest));

    NodeId sourceNodeId;
    if (!IoHelper::getNodeId(_source, sourceNodeId)) {
        bool exists = false;
        IoError ioError = IoError::Success;
        if (!IoHelper::checkIfPathExists(_source, exists, ioError, IoHelper::PathCheckOption::Insensitive) ||
            ioError != IoError::Success) {
            LOGW_WARN(_logger, L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(_source, ioError));
            return IoHelper::toExitInfo(ioError, {ExitCode::SystemError, ExitCause::FileAccessError});
        }

        if (exists) {
            LOGW_WARN(_logger, L"Access denied to item: " << Utility::formatSyncPath(_source));
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }

        LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(_source));
        return {ExitCode::SystemError, ExitCause::NotFound};
    }

    NodeId destNodeId;
    const bool destIdRetrieved = IoHelper::getNodeId(_dest, destNodeId);
    bool destExists = destIdRetrieved;
    if (!destIdRetrieved) {
        IoError ioError = IoError::Success;
        if (!IoHelper::checkIfPathExists(_dest, destExists, ioError, IoHelper::PathCheckOption::Insensitive) ||
            ioError != IoError::Success) {
            LOGW_WARN(_logger, L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(_dest, ioError));
            return IoHelper::toExitInfo(ioError, {ExitCode::SystemError, ExitCause::FileAccessError});
        }
    }

    if (destExists && (!destIdRetrieved || destNodeId != sourceNodeId)) {
        LOGW_WARN(_logger, L"Destination item already exists: " << Utility::formatSyncPath(_dest));
        return {ExitCode::DataError, ExitCause::FileExists};
    }

    return ExitCode::Ok;
}

ExitInfo LocalMoveJob::runJob() {
    if (const auto exitInfo = canRun(); !exitInfo) {
        return exitInfo;
    }

    if (const auto ioError = IoHelper::moveItem(_source, _dest, _syncRootPath); ioError != IoError::Success) {
        LOGW_WARN(_logger, L"Error in IoHelper::moveItem: " << Utility::formatIoError(_source, ioError));
        return IoHelper::toExitInfo(ioError, {ExitCode::SystemError, ExitCause::FileAccessError});
    }

    LOGW_INFO(_logger, L"Item with " << Utility::formatSyncPath(_source) << L" moved to " << Utility::formatSyncPath(_dest));
    return ExitCode::Ok;
}

} // namespace KDC
