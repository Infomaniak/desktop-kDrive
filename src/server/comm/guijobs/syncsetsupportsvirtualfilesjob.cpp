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

#include "syncsetsupportsvirtualfilesjob.h"
#include "libsyncengine/syncpal/useractionscopedlock.h"
#include "appserver.h"

#include "libcommon/utility/utility.h"
#include "libcommon/comm.h"
#include "libcommonserver/log/log.h"
#include "signalsyncupdatedjob.h"

// Input parameters keys
static const auto inParamsSyncDbId = "syncDbId";
static const auto inParamsValue = "value";

namespace KDC {

SyncSetSupportsVirtualFilesJob::SyncSetSupportsVirtualFilesJob(std::shared_ptr<CommManager> commManager, int requestId,
                                                               const Poco::DynamicStruct &inParams,
                                                               std::shared_ptr<AbstractCommChannel> channel) :
    AbstractGuiJob(commManager, requestId, inParams, channel) {
    _requestNum = RequestNum::SYNC_SETSUPPORTSVIRTUALFILES;
}

ExitInfo SyncSetSupportsVirtualFilesJob::deserializeInputParms() {
    constexpr auto logMessage = "Exception in SyncSetSupportsVirtualFilesJob::readParamValue: error=";
    try {
        readParamValue(inParamsSyncDbId, _syncDbId);
        readParamValue(inParamsValue, _value);
    } catch (const Poco::Exception &pocoException) {
        LOG_WARN(_logger, logMessage << pocoException.message());

        return ExitCode::LogicError;
    } catch (const CommonUtility::InvalidEnumerationValue &cuException) {
        LOG_WARN(_logger, logMessage << cuException.what());

        return ExitCode::LogicError;
    }

    return ExitCode::Ok;
}

ExitInfo SyncSetSupportsVirtualFilesJob::process() {
    std::shared_ptr<SyncPal> syncPal;
    if (ExitInfo exitInfo = getSyncPal(_syncDbId, syncPal); !exitInfo) {
        LOG_WARN(_logger, "Error in getSyncPal for syncDbId=" << _syncDbId << " : " << exitInfo);
        return exitInfo;
    }

    UserActionScopedLock lock;
    if (syncPal != nullptr && !lock.tryLock(syncPal, std::chrono::milliseconds(1000))) {
        LOG_WARN(_logger, "Could not acquire user action lock for syncDbId="
                                  << _syncDbId << ". Another user action is running. Aborting SyncSetSupportsVirtualFilesJob.");
        return ExitCode::OperationCanceled;
    }

    if (const auto exitInfo = setSupportsVirtualFiles(syncPal, _value); !exitInfo) {
        LOG_WARN(_logger, "Error in setSupportsVirtualFiles for syncDbId=" << _syncDbId);

        return exitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo SyncSetSupportsVirtualFilesJob::setSupportsVirtualFiles(const std::shared_ptr<SyncPal> syncPal, const bool value) {
    if (!syncPal) return ExitCode::LogicError;
    LOGW_INFO(_logger, L"Converting vfs mode of " << Utility::formatSyncPath(syncPal->localPath()) << L" to "
                                                  << (value ? L"VFS_ON" : L"VFS_OFF"));

    auto &appServer = _commManager->appServer();
    const std::scoped_lock lock(appServer.syncPalMapMutex);
    const auto syncPalMapIt = appServer.syncPalMap.find(syncPal->syncDbId());
    if (syncPalMapIt == appServer.syncPalMap.end() || syncPalMapIt->second != syncPal) {
        return ExitCode::OperationCanceled;
    }

    Sync sync;
    bool found = false;
    if (!ParmsDb::instance()->selectSync(syncPal->syncDbId(), sync, found)) {
        LOG_WARN(_logger, "Error in ParmsDb::selectSync");
        return {ExitCode::DbError, ExitCause::DbAccessError};
    }
    if (!found) {
        LOG_WARN(_logger, "Sync not found in sync table for syncDbId=" << syncPal->syncDbId());
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    // Check if sync is valid
    if (const auto exitInfo = _commManager->appServer().checkIfSyncIsValid(sync); !exitInfo) {
        LOG_WARN(_logger, "Error in checkIfSyncIsValid for syncDbId=" << sync.dbId() << " : " << exitInfo);
        addError(Error(sync.dbId(), ERR_ID, exitInfo));
        return exitInfo;
    }

    VirtualFileMode newMode = VirtualFileMode::Off;
    if (value && sync.virtualFileMode() == VirtualFileMode::Off) {
        newMode = KDC::bestAvailableVfsMode();
    }

    if (newMode != sync.virtualFileMode()) {
        // Stop sync
        syncPal->stop();

        // Stop Vfs
        if (const auto exitInfo = _commManager->appServer().stopVfs(syncPal->syncDbId(), true); !exitInfo) {
            LOG_WARN(_logger, "Error in stopVfs for syncDbId=" << sync.dbId() << " : " << exitInfo);
            return exitInfo;
        }

        if (newMode == VirtualFileMode::Off) {
#if defined(KD_WINDOWS)
            // Calling stopVfs with the unregister flag deletes all dehydrated placeholders in the sync folder.
            LOG_INFO(_logger, "Cancelling local deletes");
            if (!syncPal->syncDb()->revertAllLocalDeletes()) {
                LOG_WARN(_logger, "Error in SyncDB::revertAllLocalDeletes for syncDbId=" << sync.dbId());
                return ExitCode::DataError;
            }
#endif

            // Remove dehydrated placeholders from the file system (also done on Windows because the platform only provides
            // best-effort cleanup).
            if (const auto exitInfo = syncPal->wipeVirtualFiles(); !exitInfo) {
                LOG_WARN(_logger, "Error in SyncPal::wipeVirtualFiles for syncDbId=" << sync.dbId() << " : " << exitInfo);
                return exitInfo;
            }
        }

#if defined(KD_WINDOWS)
        if (newMode == VirtualFileMode::Win) {
            Utility::removeLegacySyncRootKeys(CommonUtility::s2ws(sync.navigationPaneClsid()));
        } else if (sync.virtualFileMode() == VirtualFileMode::Win) {
            Utility::addLegacySyncRootKeys(CommonUtility::s2ws(sync.navigationPaneClsid()), sync.localPath(), true);
        }
#endif

        // Update Vfs mode in sync
        sync.setVirtualFileMode(newMode);
        // Reset the VFS registration time: a new sync root registration is expected and must not trigger a revert of local
        // deletes.
        sync.setVfsRegisteredAt(0);

        if (!ParmsDb::instance()->updateSync(sync, found)) {
            LOG_WARN(_logger, "Error in ParmsDb::updateSync");
            return {ExitCode::DbError, ExitCause::DbAccessError};
        }
        if (!found) {
            LOG_WARN(_logger, "Sync not found in sync table for syncDbId=" << syncPal->syncDbId());
            return {ExitCode::DataError, ExitCause::DbEntryNotFound};
        }

        // Delete/create Vfs
        const std::scoped_lock lock2(_commManager->appServer().vfsMapMutex);
        (void) _commManager->appServer().vfsMap.erase(syncPal->syncDbId());

        ExitInfo mainExitInfo = ExitCode::Ok;
        bool startPostponed = false;
        if (const auto exitInfo = _commManager->appServer().tryCreateAndStartVfs(sync, startPostponed); !exitInfo) {
            LOG_WARN(_logger, "Error in tryCreateAndStartVfs: " << exitInfo);
            if (!Utility::isLiteSyncExtError(exitInfo)) {
                return exitInfo;
            }
            mainExitInfo = exitInfo;
        }

        // Update SyncPal
        std::shared_ptr<Vfs> vfs;
        {
            const std::scoped_lock lock3(_commManager->appServer().vfsMapMutex);
            if (const auto exitInfo = _commManager->appServer().getVfs(syncPal->syncDbId(), vfs); !exitInfo) {
                LOG_WARN(_logger, "Error in getVfs for syncDbId=" << syncPal->syncDbId() << " : " << exitInfo);
                return exitInfo;
            }
            syncPal->setVfs(vfs);
        }

        // Update sync info on client side
        _commManager->sendGuiSignal(std::make_shared<SignalSyncUpdatedJob>(sync));

        if (newMode != VirtualFileMode::Off && vfs) {
            // Clear file system
            vfs->convertDirContentToPlaceholder(SyncName2QStr(sync.localPath()), true);
        }

        if (!startPostponed) {
            // Re-start sync
            syncPal->start();
        }

        if (vfs) {
            if (ExitInfo exitInfo = vfs->setPinState("", value ? PinState::Unspecified : PinState::AlwaysLocal); !exitInfo) {
                LOG_WARN(_logger, "Error in vfsSetPinState for syncDbId=" << syncPal->syncDbId() << " : " << exitInfo);
                return exitInfo;
            }
        }
        return mainExitInfo;
    }

    return ExitCode::Ok;
}

} // namespace KDC
