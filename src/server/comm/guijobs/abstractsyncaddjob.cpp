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

#include "abstractsyncaddjob.h"
#include "appserver.h"
#include "requests/serverrequests.h"
#include "signalaccountaddedjob.h"
#include "signaldriveaddedjob.h"
#include "signalsyncaddedjob.h"
#include "signalsyncremovedjob.h"
#include "server/comm/guijobmanager.h"
#include "libcommon/utility/utility.h"
#include "libcommon/comm.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/log/log.h"
#include "libcommonserver/utility/utility.h"

#include <mutex>

// deserializeInputParms() reads: {
//   "localFolderPath":    CommString,
//   "serverFolderPath":   CommString,
//   "serverFolderNodeId": NodeId,
//   "liteSync":           bool,
//   "blackList":          NodeId[]
// }
static const auto inParamsLocalFolderPath = "localFolderPath";
static const auto inParamsServerFolderPath = "serverFolderPath";
static const auto inParamsServerFolderNodeId = "serverFolderNodeId";
static const auto inParamsLiteSync = "liteSync";
static const auto inParamsBlackList = "blackList";

// serializeOutputParms() writes: {
//   msgParamSyncInfo ("syncInfo"): Sync
// }

namespace KDC {

AbstractSyncAddJob::AbstractSyncAddJob(std::shared_ptr<CommManager> commManager, int requestId,
                                       const Poco::DynamicStruct &inParams, std::shared_ptr<AbstractCommChannel> channel) :
    AbstractGuiJob(commManager, requestId, inParams, channel) {}

ExitInfo AbstractSyncAddJob::deserializeInputParms() {
    try {
        CommString localFolderPath;
        readParamValue(inParamsLocalFolderPath, localFolderPath);
        _localFolderPath = SyncPath(localFolderPath);

        // The path stored in the database is compared byte by byte with the paths sent by the file system extensions,
        // which reflect the on-disk spelling of the folders. Resolve the requested path through the file system, so
        // that an existing folder with a different but equivalent spelling is stored as it is named on the disk.
        SyncPath canonicalLocalFolderPath;
        if (IoError ioError = IoHelper::getWeakCanonicalPath(_localFolderPath, canonicalLocalFolderPath);
            ioError == IoError::Success) {
            _localFolderPath = canonicalLocalFolderPath;
        } else {
            LOGW_WARN(_logger,
                      L"Error in IoHelper::getWeakCanonicalPath - " << Utility::formatIoError(_localFolderPath, ioError));
        }

        CommString serverFolderPath;
        readParamValue(inParamsServerFolderPath, serverFolderPath);
        _serverFolderPath = SyncPath(serverFolderPath);

        readParamValue(inParamsServerFolderNodeId, _serverFolderNodeId);
        readParamValue(inParamsLiteSync, _liteSync);
        readParamValues(inParamsBlackList, _blackList);
    } catch (const std::exception &e) {
        LOG_WARN(_logger, "Exception in AbstractSyncAddJob::readParamValue: error=" << e.what());
        return ExitCode::LogicError;
    }

    return ExitCode::Ok;
}

ExitInfo AbstractSyncAddJob::serializeOutputParms() {
    writeParamValue(msgParamSyncInfo, _sync, info2DynamicVar<Sync>);

    return ExitCode::Ok;
}

ExitInfo AbstractSyncAddJob::process(const Sync &sync) {
    auto &appServer = _commManager->appServer();

    // Check if sync is valid
    if (const auto exitInfo = appServer.checkIfSyncIsValid(sync); !exitInfo) {
        LOG_WARN(_logger, "Error in checkIfSyncIsValid for syncDbId=" << sync.dbId() << " : " << exitInfo);
        addError(Error(sync.dbId(), ERR_ID, exitInfo));
        return exitInfo;
    }

    // Create and start Vfs
    bool startPostponed = false;
    ExitInfo initExitInfo = ExitCode::Ok;
    {
        // Serialize VFS creation with permission-triggered resumption until the SyncPal is published.
        const std::scoped_lock lock(appServer.syncPalMapMutex);
        if (const auto exitInfo = appServer.tryCreateAndStartVfs(sync, startPostponed); !exitInfo) {
            LOG_WARN(_logger, "Error in tryCreateAndStartVfs for syncDbId=" << sync.dbId() << " : " << exitInfo);
            if (!Utility::isLiteSyncExtError(exitInfo)) {
                return exitInfo;
            }
        }

        // Create and start SyncPal
        NodeSet blackList(std::make_move_iterator(_blackList.begin()), std::make_move_iterator(_blackList.end()));
        initExitInfo = appServer.initSyncPal(sync, blackList, !startPostponed, std::chrono::seconds(0), false, true);
    }

    if (!initExitInfo) {
        (void) _commManager->appServer().stopSyncTask(sync.dbId());

        // Delete sync from DB
        if (const ExitInfo deleteExitInfo = ServerRequests::deleteSync(sync.dbId()); !deleteExitInfo) {
            LOG_WARN(_logger, "Error in Requests::deleteSync for syncDbId=" << sync.dbId() << " : " << deleteExitInfo);
            addError(Error(ERR_ID, initExitInfo));
        }

        return initExitInfo;
    }

#if defined(KD_MACOS)
    Utility::restartFinderExtension();
#endif

    _sync = sync;
    return ExitCode::Ok;
}

} // namespace KDC
