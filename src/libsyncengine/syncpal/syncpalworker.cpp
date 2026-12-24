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

#include "syncpalworker.h"
#include "update_detection/file_system_observer/filesystemobserverworker.h"
#include "update_detection/file_system_observer/remotefilesystemobserverworker.h"
#include "update_detection/file_system_observer/computefsoperationworker.h"
#include "update_detection/update_detector/updatetreeworker.h"
#include "reconciliation/platform_inconsistency_checker/platforminconsistencycheckerworker.h"
#include "reconciliation/conflict_finder/conflictfinderworker.h"
#include "reconciliation/conflict_resolver/conflictresolverworker.h"
#include "reconciliation/operation_generator/operationgeneratorworker.h"
#include "propagation/operation_sorter/operationsorterworker.h"
#include "propagation/executor/executorworker.h"
#include "requests/syncnodecache.h"
#include "libcommonserver/utility/utility.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/io/filestat.h"
#include "libcommon/utility/utility.h"
#include "libcommon/log/sentry/ptraces.h"
#include "libcommon/log/sentry/utility.h"

#include <log4cplus/loggingmacros.h>

#include <cmath>
#include "useractionscopedlock.h"

#define UPDATE_PROGRESS_DELAY 1

namespace KDC {

static constexpr auto snapshotMinSizeForDeleteAlert = 100; // 100 items

SyncPalWorker::SyncPalWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name, const std::string &shortName,
                             const std::chrono::seconds &startDelay) :
    ISyncWorker(syncPal, name, shortName, startDelay) {}

namespace {

bool hasSuccessfullyFinished(const SyncPalWorker::ReplicaWorkers &workers) {
    return std::ranges::none_of(
            workers, [](const auto &pair) { return pair.second.worker && pair.second.worker->exitCode() != ExitCode::Ok; });
}

bool shouldBeStoppedAndRestarted(const SyncPalWorker::ReplicaWorkers &workers) {
    const std::unordered_set interruptingExitCodes = {ExitCode::DataError, ExitCode::BackError, ExitCode::LogicError};

    return std::ranges::any_of(workers, [&interruptingExitCodes](const auto &pair) {
        return pair.second.worker && interruptingExitCodes.contains(pair.second.worker->exitCode());
    });
}

bool shouldBeStopped(const SyncPalWorker::ReplicaWorkers &workers) {
    const std::unordered_set stoppingExitCodes = {ExitCode::DbError,        ExitCode::SystemError,
                                                  ExitCode::UpdateRequired, ExitCode::InvalidSync,
                                                  ExitCode::InvalidToken,   ExitCode::TooManyDeleteOperations};

    const bool hasStoppingExitCode = std::ranges::any_of(workers, [&stoppingExitCodes](const auto &pair) {
        return pair.second.worker && stoppingExitCodes.contains(pair.second.worker->exitCode());
    });

    const bool hasDriveAccessError = std::ranges::any_of(workers, [](const auto &pair) {
        return pair.second.worker && pair.second.worker->exitCode() == ExitCode::BackError &&
               pair.second.worker->exitCause() == ExitCause::DriveAccessError;
    });

    return hasStoppingExitCode || hasDriveAccessError;
}

bool shouldExitWithoutError(const SyncPalWorker::ReplicaWorkers &workers) {
    const std::unordered_set exitCausesWithoutConsequences = {ExitCause::NotEnoughDiskSpace, ExitCause::FileAccessError,
                                                              ExitCause::TmpDirAccessError, ExitCause::SyncDirAccessError,
                                                              ExitCause::SyncDirDiskMissing};

    const auto hasExitCauseWithoutConsequences = std::ranges::any_of(workers, [&exitCausesWithoutConsequences](const auto &pair) {
        return pair.second.worker && pair.second.worker->exitCode() == ExitCode::SystemError &&
               exitCausesWithoutConsequences.contains(pair.second.worker->exitCause());
    });

    const auto hasTooManyDeleteOperations = std::ranges::any_of(workers, [](const auto &pair) {
        return pair.second.worker && pair.second.worker->exitCode() == ExitCode::TooManyDeleteOperations;
    });

    return hasExitCauseWithoutConsequences || hasTooManyDeleteOperations;
}

} // namespace

bool SyncPalWorker::shouldBePaused(const SyncPalWorker::ReplicaWorkers &workers) {
    const std::unordered_set blockingExitCauses = {ExitCause::Http5xx, ExitCause::HttpErr, ExitCause::MissingReplyData};
    const std::unordered_set syncDirNotAccessibleExitCauses = {ExitCause::SyncDirAccessError, ExitCause::SyncDirDiskMissing};
    resetPauseDuration();

    if (handleRateLimited(workers)) return true;

    bool networkIssue = false;
    bool httpBlockingError = false;
    bool syncDirNotAccessible = false;
    bool invalidOperation = false;
    bool rfsoError = false;

    for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote, ReplicaSide::Both}) {
        if (const bool hasWorker = workers.contains(side) && workers.at(side).worker; !hasWorker) continue;

        auto worker = workers.at(side).worker;

        if (worker->exitCode() == ExitCode::NetworkError) networkIssue = true;
        if (worker->exitCode() == ExitCode::BackError && blockingExitCauses.contains(worker->exitCause())) {
            httpBlockingError = true;
        }

        if (worker->exitCode() == ExitCode::SystemError &&
            syncDirNotAccessibleExitCauses.contains(workers.at(side).worker->exitCause())) {
            syncDirNotAccessible = true;
        }

        if (worker->exitCode() == ExitCode::InvalidOperation) invalidOperation = true;

        if (const auto rfsoWorker = std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(worker);
            rfsoWorker && rfsoWorker->exitCode() != ExitCode::Ok) {
            rfsoError = true;
        }
    }

    if (syncDirNotAccessible) {
        // The sync folder is inaccessible: the related errors will be resolved when the sync is unpaused, if the
        // folder is accessible again by then.
        _resolveSyncDirErrorsOnUnpause = true;
    }

    if (httpBlockingError || (rfsoError && !networkIssue)) {
        handleBackError();
        return true;
    }

    return networkIssue || syncDirNotAccessible || invalidOperation;
}

bool SyncPalWorker::handleRateLimited(const SyncPalWorker::ReplicaWorkers &workers) {
    bool shouldHandleRateLimit = false;

    for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote, ReplicaSide::Both}) {
        if (const bool hasWorker = workers.contains(side) && workers.at(side).worker; !hasWorker) continue;

        if (workers.at(side).worker->exitCode() == ExitCode::RateLimited) {
            shouldHandleRateLimit = true;

            if (const auto newPauseDuration = workers.at(side).worker->pauseDuration(); newPauseDuration != pauseDuration()) {
                LOG_SYNCPAL_INFO(_logger, "Changing pause duration to " << newPauseDuration << " ms due to rate limiting");
                setPauseDuration(newPauseDuration);
            }

            break;
        }
    }

    return shouldHandleRateLimit;
}

bool shouldRequireUpdate(const SyncPalWorker::ReplicaWorkers &workers) {
    return std::ranges::any_of(workers, [](const auto &pair) {
        return pair.second.worker && pair.second.worker->exitCode() == ExitCode::UpdateRequired;
    });
}

void SyncPalWorker::handleBackError() {
    const auto computedDelay = static_cast<int64_t>(
            backoffVariable::baseDelay *
            std::pow(backoffVariable::multiplicativeFactor, std::min(_syncPal->consecutiveBackErrors(), (int64_t) 10)));
    _syncPal->incrementConsecutiveBackErrors();

    const double jitterFactor = jitter(); // 40% of the computed delay
    const int64_t newPauseDuration =
            std::min(static_cast<int64_t>(static_cast<double>(computedDelay) * jitterFactor), backoffVariable::maxDelay);
    LOG_SYNCPAL_INFO(_logger, "Changing pause duration to " << newPauseDuration << " ms");
    setPauseDuration(newPauseDuration);
}

double SyncPalWorker::jitter() const {
    return static_cast<double>(CommonUtility::generateRandomNumber(1000, 1400)) / 1000.0;
}

void SyncPalWorker::checkForMassDeletions() const {
    const auto nbOfLocalDeleteOpsToPropagate = _syncPal->_syncOps->countOps(ReplicaSide::Local, OperationType::Delete);
    if (!nbOfLocalDeleteOpsToPropagate) return;

    // Cumulative count of local deletions that were propagated across successive synchronizations, none of which reached the idle
    // state.
    const auto totalCountOfLocalDeleteOps = _syncPal->nbOfPropagatedLocalDeleteOps() + nbOfLocalDeleteOpsToPropagate;

    // Approximation of the local snapshot size before deletions
    const auto totalCountOfLocalSnapshotItems = _syncPal->snapshot(ReplicaSide::Local)->nbItems() + totalCountOfLocalDeleteOps;

    // Calculate alert threshold = size / ln(size)
    Count alertThreshold = 0;
    if (totalCountOfLocalSnapshotItems > snapshotMinSizeForDeleteAlert) {
        static_assert(snapshotMinSizeForDeleteAlert > 1);
        alertThreshold = static_cast<Count>(static_cast<double>(totalCountOfLocalSnapshotItems) /
                                            log(static_cast<double>(totalCountOfLocalSnapshotItems)));
    }

    // Check for mass deletions
    if (alertThreshold && totalCountOfLocalDeleteOps >= alertThreshold) {
        LOG_SYNCPAL_WARN(_logger,
                         "Mass deletions detected: " << totalCountOfLocalDeleteOps << "/" << totalCountOfLocalSnapshotItems);
        sentry::Handler::captureMessage(sentry::Level::Warning, "SyncPalWorker::checkForMassDeletions",
                                        "Mass deletions detected: " + std::to_string(totalCountOfLocalDeleteOps) + "/" +
                                                std::to_string(totalCountOfLocalSnapshotItems));
    }
}

ExitInfo SyncPalWorker::ensureBlackListIsPropagated(int16_t trial) {
    LOG_DEBUG(_logger, "Ensure Blacklist is propagated (trial " << trial + 1 << ")");

    if (trial) {
        LOG_DEBUG(_logger, "Restarting blacklist propagator");
        UserActionScopedLock lock;
        const std::chrono::milliseconds timeout(5000);
        if (!lock.tryLock(_syncPal, timeout)) {
            LOG_SYNCPAL_WARN(Log::instance()->getLogger(),
                             "Could not acquire user action lock for propagateSyncIdSetChange. Another user action is "
                             "running, aborting.");
            return {ExitCode::DataError, ExitCause::BlackListPropagationError};
        }

        _isPaused = true;
        if (ExitInfo exitInfo = _syncPal->propagateSyncIdSetChange(false); !exitInfo) {
            LOG_SYNCPAL_WARN(_logger, "Error propagating blacklist changes");
            _isPaused = false;
            return exitInfo;
        }
        _isPaused = false;
    }

    // Check if any of the Blacklisted directory still in the db, if yes, restart the blacklist propagator.
    // It might happen if it as previously been stopped or encountered a locked directory / file.
    NodeSet blacklistedNodes;
    if (ExitInfo exitInfo = SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), SyncNodeType::BlackList, blacklistedNodes);
        !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncNodeCache::syncNodes");
        return exitInfo;
    }

    // Remove temporary blacklisted nodes from the list of blacklisted nodes.
    NodeSet tmpBlacklistedNodes;
    if (ExitInfo exitInfo =
                SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), SyncNodeType::TmpRemoteBlacklist, tmpBlacklistedNodes);
        !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncNodeCache::syncNodes");
        return exitInfo;
    }

    (void) std::erase_if(blacklistedNodes,
                         [&tmpBlacklistedNodes](const auto &value) { return tmpBlacklistedNodes.contains(value); });

    // Check if any of the blacklisted nodes are still in the db.
    std::function<ExitInfo(const NodeSet &, bool &)> areBlacklistedNodesStillInDb = [this](const NodeSet &nodes, bool &found) {
        found = false;
        for (const auto &nodeId: nodes) {
            DbNodeId dbNodeId = 0;
            if (!_syncPal->syncDb()->dbId(ReplicaSide::Remote, nodeId, dbNodeId, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
                return ExitInfo(ExitCode::DbError, ExitCause::DbAccessError);
            }

            if (found) return ExitInfo(ExitCode::Ok);
        }
        return ExitInfo(ExitCode::Ok);
    };

    bool found = false;
    if (ExitInfo exitInfo = areBlacklistedNodesStillInDb(blacklistedNodes, found); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error while checking if blacklisted nodes still exist in SyncDb");
        return exitInfo;
    }

    if (found) {
        LOG_SYNCPAL_WARN(_logger, "Blacklisted nodes still exist in SyncDb");
        if (trial >= 1) {
            return {ExitCode::DataError, ExitCause::BlackListPropagationError};
        }
        return ensureBlackListIsPropagated(trial + 1);
    }

    return ExitCode::Ok;
}


namespace {
struct FullAccessState {
        std::mutex mutex;
        std::set<SyncPath> inProgress;
};
} // namespace

void SyncPalWorker::trySetFullAccess(const SyncPath &path) {
    static const auto state = std::make_shared<FullAccessState>();
    {
        const auto lock = std::scoped_lock(state->mutex);
        if (!state->inProgress.insert(path).second) return;
    }

    const auto release = [state = state, path]() {
        const auto lock = std::scoped_lock(state->mutex);
        (void) state->inProgress.erase(path);
    };

    bool exists = false;
    if (auto checkIfPathExistsError = IoError::Success;
        !IoHelper::checkIfPathExists(path, exists, checkIfPathExistsError, IoHelper::getDefaultPathCheckOption())) {
        LOGW_WARN(_logger, L"Failed to check if path exists - " << Utility::formatIoError(path, checkIfPathExistsError));
        release();
        return;
    }

    if (!exists) {
        release();
        return;
    }

    try {
        std::thread([path, release]() {
            try {
                // On Windows, rewriting a directory ACL re-propagates inherited ACEs to the whole subtree, which floods the
                // folder watcher with change notifications. Only rewrite it when access is actually missing.
                bool read = false;
                bool write = false;
                bool exec = false;
                if (IoHelper::getRights(path, read, write, exec) != IoError::Success || !read || !write) {
                    (void) IoHelper::setFullAccess(path);
                }
            } catch (...) {
                // Never let an exception escape a detached thread
            }
            release();
        }).detach();
    } catch (...) {
        release();
    }
}

void SyncPalWorker::ensureMinimumPermission() {
    if (!_syncPal->isAdvancedSync()) {
        trySetFullAccess(_syncPal->localPath() / Utility::commonDocumentsFolderName());
        trySetFullAccess(_syncPal->localPath() / Utility::sharedFolderName());
    }
}

void SyncPalWorker::startFSOWorker(Worker &fsoWorker) {
    LOG_SYNCPAL_DEBUG(_logger, "Start FSO worker " << fsoWorker.worker->name());
    fsoWorker.isInProgress = true;
    fsoWorker.worker->start();
}

void SyncPalWorker::adaptRFSOWorkerToSyncState(Worker &rfsoWorker, const SyncStep step) {
    LOG_IF_FAIL(rfsoWorker.worker && rfsoWorker.side == ReplicaSide::Remote)

    /* The RFSO is only active when the synchronization is in the Idle or UpdateDetection1 state.
     * It is stopped when the synchronization enters the UpdateDetection2 state and restarted when
     * the synchronization returns to the Idle state.
     *
     * Stopping the RFSO while the synchronization is in progress avoids repeatedly processing remote
     * events generated by the synchronization itself. These events are instead processed in a single
     * batch once the synchronization returns to the Idle state.
     *
     * To avoid the cost of restarting the RFSO (an additional listing continue request), it is not
     * stopped during UpdateDetection1, as this step does not necessarily lead to a synchronization
     * if no changes are detected.
     */

    switch (step) {
        case SyncStep::Idle:
        case SyncStep::UpdateDetection1: {
            if (rfsoWorker.isInProgress) return;

            LOG_DEBUG(_logger, "Resuming RFSO until the synchronization leaves the Idle/UpdateDetection1 state.");
            rfsoWorker.worker->start();
            rfsoWorker.isInProgress = true;

            break;
        }
        case SyncStep::UpdateDetection2: {
            if (!rfsoWorker.isInProgress) return;

            LOG_DEBUG(_logger, "Stopping RFSO as long as the synchronization does not reach the Done or Idle state.");
            stopAndWaitForExitOfWorker(rfsoWorker.worker);
            rfsoWorker.isInProgress = false;
            break;
        }
        default:
            return;
    }
}

void SyncPalWorker::adaptFSOWorkerActivityToSyncState(Worker &fsoWorker, bool &syncDirChanged) {
    auto worker = fsoWorker.worker;

    if (worker == nullptr || worker->isRunning()) return;

    if (fsoWorker.isInProgress) {
        LOG_SYNCPAL_DEBUG(_logger, "Stop FSO worker " << fsoWorker.worker->name());
        fsoWorker.isInProgress = false;
        stopAndWaitForExitOfWorker(fsoWorker.worker);
        if (shouldBePaused({{fsoWorker.side, fsoWorker}}) && !pauseAsked()) {
            pause();
            return;
        }

        syncDirChanged = worker->exitCode() == ExitCode::DataError && worker->exitCause() == ExitCause::SyncDirChanged;
        if (syncDirChanged) return;

        if (shouldBeStopped({{fsoWorker.side, fsoWorker}}) && !stopAsked()) stop();

    } else if (!pauseAsked() && fsoWorker.side == ReplicaSide::Remote) {
        adaptRFSOWorkerToSyncState(fsoWorker, _step);
    } else if (!pauseAsked()) {
        LOG_IF_FAIL(fsoWorker.side == ReplicaSide::Local);
        startFSOWorker(fsoWorker);
    }
}

void SyncPalWorker::startWorkers(bool &isStepInProgress, ReplicaWorkers &stepWorkers,
                                 ReplicaInputSharedObjects &inputSharedObject) {
    LOG_SYNCPAL_INFO(_logger, "***** Step " << stepName(_step) << " start");
    isStepInProgress = true;

    for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote, ReplicaSide::Both}) {
        if (inputSharedObject.contains(side) && inputSharedObject.at(side)) inputSharedObject.at(side)->startRead();
        if (stepWorkers.contains(side) && stepWorkers.at(side).worker) stepWorkers.at(side).worker->start();
    }
}

void SyncPalWorker::execute() {
    ExitCode exitCode(ExitCode::Unknown);
    LOG_SYNCPAL_INFO(_logger, "Worker " << name() << " started");

    // Ensure the pin states are coherent with hydration states.
    if (_syncPal->vfsMode() != VirtualFileMode::Off) {
#if defined(KD_WINDOWS)
        auto resetFunc = std::function<void()>([this]() { resetVfsFilesStatus(); });
        _resetVfsFilesStatusThread = std::make_unique<StdLoggingThread>(resetFunc);
#else
        resetVfsFilesStatus();
#endif
    }

    // Ensure blacklist is propagated
    if (ExitInfo exitInfo = ensureBlackListIsPropagated(); !exitInfo) {
        LOG_SYNCPAL_INFO(_logger, "Worker " << name() << " stopped");
        stopResetVfsFilesStatusThread();
        setExitCause(exitInfo.cause());
        setDone(exitInfo.code());
        return;
    }

    ensureMinimumPermission();

    // Wait before really starting
    bool awakenByStop = false;
    sleepUntilStartDelay(awakenByStop);
    if (awakenByStop) {
        // Exit
        exitCode = ExitCode::Ok;
        stopResetVfsFilesStatusThread();
        setDone(exitCode);
        return;
    }

    // Sync loop
    LOG_SYNCPAL_DEBUG(_logger, "Start sync loop");
    ReplicaWorkers fsoWorkers = {{ReplicaSide::Local, Worker(ReplicaSide::Local, _syncPal->_localFSObserverWorker)},
                                 {ReplicaSide::Remote, Worker(ReplicaSide::Remote, _syncPal->_remoteFSObserverWorker)}};

    bool isStepInProgress = false;
    ReplicaWorkers stepWorkers = {{ReplicaSide::Local, Worker(ReplicaSide::Local)},
                                  {ReplicaSide::Remote, Worker(ReplicaSide::Remote)}};

    ReplicaInputSharedObjects inputSharedObject = {{ReplicaSide::Local, nullptr}, {ReplicaSide::Remote, nullptr}};
    time_t lastEstimateUpdate = 0;

    for (;;) {
        // Check File System Observer workers status
        bool syncDirChanged = false;

        adaptFSOWorkerActivityToSyncState(fsoWorkers.at(ReplicaSide::Local), syncDirChanged);
        if (!syncDirChanged) adaptFSOWorkerActivityToSyncState(fsoWorkers.at(ReplicaSide::Remote));

        // Manage SyncDir change (might happen if the sync folder is deleted and recreated e.g., migration from another device).
        if (syncDirChanged && !tryToFixDbNodeIdsAfterSyncDirChange()) {
            LOG_SYNCPAL_INFO(_logger,
                             "Sync dir changed and we are unable to automatically fix syncDb, stopping all workers and exiting.");
            stopAndWaitForExitOfAllWorkers(fsoWorkers, stepWorkers);
            exitCode = ExitCode::DataError;
            setExitCause(ExitCause::SyncDirChanged);
            break;
        }

        // Manage stop
        if (stopAsked()) {
            stopAndWaitForExitOfAllWorkers(fsoWorkers, stepWorkers);
            exitCode = ExitCode::Ok;
            break;
        }

        // Manage pause
        while ((_pauseAsked || _isPaused) &&
               (_step == SyncStep::Idle ||
                _step == SyncStep::Propagation2)) { // Pause only if we are Idle or in Propagation2 (because it needs network)
            if (!_isPaused) {
                // Pause workers
                _pauseAsked = false;
                _isPaused = true;
                LOG_SYNCPAL_INFO(_logger, "***** Pause");
            }

            Utility::msleep(LOOP_PAUSE_SLEEP_PERIOD);

            // Manage unpause
            if (_unpauseAsked) {
                _isPaused = false;
                _unpauseAsked = false;
                LOG_SYNCPAL_INFO(_logger, "***** Resume");
                if (_resolveSyncDirErrorsOnUnpause) {
                    // The sync was paused because the sync folder was inaccessible. It may be accessible again (e.g.
                    // the volume was reconnected): resolve the obsolete errors before restarting the sync.
                    _resolveSyncDirErrorsOnUnpause = false;
                    resolveSyncDirErrorsIfAccessible();
                }
            }
        }

        // Manage progress info
        time_t currentTime = std::time(nullptr);
        if (currentTime > lastEstimateUpdate + UPDATE_PROGRESS_DELAY) {
            _syncPal->updateEstimates();
            lastEstimateUpdate = currentTime;
        }

        if (isStepInProgress) {
            if (_step == SyncStep::Idle) _syncPal->refreshTmpBlacklist();

            // Check workers status
            if (hasSuccessfullyFinished(stepWorkers)) {
                // Next step
                const SyncStep step = nextStep();
                if (step != _step) {
                    LOG_SYNCPAL_INFO(_logger, "***** Step " << stepName(_step) << " has finished");
                    waitForExitOfWorkers(stepWorkers);
                    adaptRFSOWorkerToSyncState(fsoWorkers.at(ReplicaSide::Remote), step);
                    initStep(step, stepWorkers, inputSharedObject);
                    isStepInProgress = false;
                }
            } else if (shouldBePaused(stepWorkers)) {
                LOG_SYNCPAL_INFO(_logger, "***** Step " << stepName(_step) << " has aborted");

                // Stop the step workers and pause sync
                stopAndWaitForExitOfWorkers(stepWorkers);
                isStepInProgress = false;
                pause();
                continue;
            } else if (shouldBeStoppedAndRestarted(stepWorkers)) {
                LOG_SYNCPAL_INFO(_logger, "***** Step " << stepName(_step) << " has aborted");

                // Stop the step workers and restart a full sync
                stopAndWaitForExitOfWorkers(stepWorkers);
                _syncPal->tryToInvalidateSnapshots();
                initStepFirst(stepWorkers, inputSharedObject, true);
                continue;
            } else if (shouldBeStopped(stepWorkers)) {
                LOG_SYNCPAL_INFO(_logger, "***** Step " << stepName(_step) << " has aborted");

                stopAndWaitForExitOfAllWorkers(fsoWorkers, stepWorkers);

                if (shouldExitWithoutError(stepWorkers)) {
                    exitCode = ExitCode::Ok;
                } else if (shouldRequireUpdate(stepWorkers)) {
                    exitCode = ExitCode::UpdateRequired;
                } else {
                    exitCode = ExitCode::FatalError;
                    setExitCause(ExitCause::WorkerExited);
                }
                break;
            }
        } else
            startWorkers(isStepInProgress, stepWorkers, inputSharedObject);


        if (exitCode != ExitCode::Unknown) break;

        Utility::msleep(LOOP_EXEC_SLEEP_PERIOD);
    }
    stopResetVfsFilesStatusThread();
    LOG_SYNCPAL_INFO(_logger, "Worker " << name() << " stopped");
    setDone(exitCode);
}

void SyncPalWorker::stop() {
    _pauseAsked = false;
    _unpauseAsked = true;
    ISyncWorker::stop();
}


void SyncPalWorker::stopResetVfsFilesStatusThread() {
#if defined(KD_WINDOWS)
    if (_resetVfsFilesStatusThread && _resetVfsFilesStatusThread->joinable()) {
        LOG_SYNCPAL_DEBUG(_logger, "Stopping resetVfsFilesStatusThread");
        _stopResetVfsFilesStatusAsked.store(true);
        _resetVfsFilesStatusThread->join();
        _stopResetVfsFilesStatusAsked.store(false);
        LOG_SYNCPAL_DEBUG(_logger, "resetVfsFilesStatusThread stopped");
    }
#else
    // There is no thread _resetVfsFilesStatusThread on non-Windows platforms, so nothing to do here.
#endif
}

void SyncPalWorker::pause() {
    if (!isRunning()) {
        LOG_SYNCPAL_DEBUG(_logger, "Worker " << name() << " is not running");
        return;
    }
    _pauseTime = std::chrono::steady_clock::now();

    if (_isPaused || _pauseAsked) {
        LOG_SYNCPAL_DEBUG(_logger, "Worker " << name() << " is already paused");
        return;
    }

    LOG_SYNCPAL_DEBUG(_logger, "Worker " << name() << " pause");
    _pauseAsked = true;
    _unpauseAsked = false;
}

void SyncPalWorker::unpause() {
    if (!isRunning()) {
        LOG_SYNCPAL_DEBUG(_logger, "Worker " << name() << " is not running");
        return;
    }

    if ((!_isPaused && !_pauseAsked) || _unpauseAsked) {
        LOG_SYNCPAL_DEBUG(_logger, "Worker " << name() << " is already unpaused");
        return;
    }

    LOG_SYNCPAL_DEBUG(_logger, "Worker " << name() << " unpause");

    _unpauseAsked = true;
    _pauseAsked = false;
    _syncPal->setRestart(true);
}

std::string SyncPalWorker::stepName(SyncStep step) {
    return "<" + toString(step) + ">";
}

void SyncPalWorker::initStep(SyncStep step, ReplicaWorkers &workers, ReplicaInputSharedObjects &inputSharedObjects) {
    if (step == SyncStep::UpdateDetection1) {
        sentry::pTraces::basic::Sync(syncDbId()).start();
    }
    sentry::syncStepToPTrace(_step, syncDbId())->stop();
    sentry::syncStepToPTrace(step, syncDbId())->start();

    _step = step;

    workers = {{ReplicaSide::Local, Worker(ReplicaSide::Local)},
               {ReplicaSide::Remote, Worker(ReplicaSide::Remote)},
               {ReplicaSide::Both, Worker(ReplicaSide::Both)}};
    inputSharedObjects = {{ReplicaSide::Local, nullptr}, {ReplicaSide::Remote, nullptr}};

    switch (step) {
        case SyncStep::Idle:
            _syncPal->resetEstimateUpdates();
            _syncPal->freeSnapshotsCopies();
            _syncPal->syncDb()->cache().clear();
            _syncPal->resetConsecutiveBackErrors();
            break;
        case SyncStep::UpdateDetection1:
            workers.at(ReplicaSide::Local).worker = _syncPal->computeFSOperationsWorker();
            _syncPal->copySnapshots();
            LOG_IF_FAIL(_syncPal->syncDb()->cache().reloadIfNeeded());
            _syncPal->setRestart(false);
            break;
        case SyncStep::UpdateDetection2:
            workers.at(ReplicaSide::Local).worker = _syncPal->_localUpdateTreeWorker;
            workers.at(ReplicaSide::Remote).worker = _syncPal->_remoteUpdateTreeWorker;
            inputSharedObjects[ReplicaSide::Local] = _syncPal->operationSet(ReplicaSide::Local);
            inputSharedObjects[ReplicaSide::Remote] = _syncPal->operationSet(ReplicaSide::Remote);
            break;
        case SyncStep::Reconciliation1:
            workers.at(ReplicaSide::Both).worker = _syncPal->_platformInconsistencyCheckerWorker;
            inputSharedObjects[ReplicaSide::Remote] = _syncPal->updateTree(ReplicaSide::Remote);
            break;
        case SyncStep::Reconciliation2:
            workers.at(ReplicaSide::Both).worker = _syncPal->_conflictFinderWorker;
            break;
        case SyncStep::Reconciliation3:
            workers.at(ReplicaSide::Both).worker = _syncPal->_conflictResolverWorker;
            break;
        case SyncStep::Reconciliation4:
            workers.at(ReplicaSide::Both).worker = _syncPal->_operationsGeneratorWorker;
            break;
        case SyncStep::Propagation1:
            workers.at(ReplicaSide::Both).worker = _syncPal->_operationsSorterWorker;
            _syncPal->startEstimateUpdates();
            break;
        case SyncStep::Propagation2:
            workers.at(ReplicaSide::Both).worker = _syncPal->_executorWorker;
            _syncPal->syncDb()->cache().clear(); // Cache is not needed anymore, free resources
            break;
        case SyncStep::Done:
            _syncPal->stopEstimateUpdates();
            _syncPal->setManyDeleteOpsUserChoice(TooManyDeletesUserChoice::None);
            if (!_syncPal->restart()) {
                _syncPal->resetSnapshotInvalidationCounters();
                _syncPal->setSyncHasFullyCompletedInParams(true);
            }
            if (_syncPal->updateTreesNeedToBeCleared()) {
                LOG_SYNCPAL_DEBUG(_logger, "Clearing update trees");
                _syncPal->updateTree(ReplicaSide::Local)->clear();
                _syncPal->updateTree(ReplicaSide::Remote)->clear();
                _syncPal->setUpdateTreesNeedToBeCleared(false);
            }
            sentry::pTraces::basic::Sync(syncDbId()).stop();
            break;
        default:
            LOG_SYNCPAL_WARN(_logger, "Invalid status");
            break;
    }
}

void SyncPalWorker::initStepFirst(ReplicaWorkers &workers, ReplicaInputSharedObjects &inputSharedObjects, bool reset) {
    LOG_SYNCPAL_DEBUG(_logger, "Restart sync");

    if (reset) _syncPal->resetSharedObjects();

    initStep(SyncStep::Idle, workers, inputSharedObjects);
}

SyncStep SyncPalWorker::nextStep() const {
    switch (_step) {
        case SyncStep::Idle: {
            const bool areLiveSnapshotsValid =
                    _syncPal->liveSnapshot(ReplicaSide::Local).isValid() && _syncPal->liveSnapshot(ReplicaSide::Remote).isValid();
            const bool areWorkersRunning =
                    _syncPal->_localFSObserverWorker->isRunning() && _syncPal->_remoteFSObserverWorker->isRunning();
            const bool areWorkersInitializing =
                    _syncPal->_localFSObserverWorker->initializing() || _syncPal->_remoteFSObserverWorker->initializing();
            const bool areWorkersUpdating =
                    _syncPal->_localFSObserverWorker->updating() || _syncPal->_remoteFSObserverWorker->updating();
            const bool areLiveSnapshotsUpdated =
                    _syncPal->liveSnapshot(ReplicaSide::Local).updated() || _syncPal->liveSnapshot(ReplicaSide::Remote).updated();

            if (areLiveSnapshotsValid && areWorkersRunning && !areWorkersInitializing && !areWorkersUpdating &&
                (areLiveSnapshotsUpdated || _syncPal->restart()))
                return SyncStep::UpdateDetection1;
            else {
                if (_syncPal->liveSnapshot(ReplicaSide::Local).updated() &&
                    !_syncPal->liveSnapshot(ReplicaSide::Remote).updated() && _syncPal->_remoteFSObserverWorker->updating()) {
                    // If the RFSO is backing off due to empty responses to previous listing continue requests, and we know that
                    // the local snapshot has been updated, we can reset the backoff to avoid delaying the processing of pending
                    // local changes.
                    if (const auto rfso =
                                std::static_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker)) {
                        rfso->resetListingContinueBackoff();
                    }
                }

                _syncPal->resetNbOfPropagatedLocalDeleteOps();
                return SyncStep::Idle;
            }
        }
        case SyncStep::UpdateDetection1: {
            auto logNbOps = [this](const ReplicaSide side) {
                const auto opsSet = _syncPal->operationSet(side);
                LOG_SYNCPAL_DEBUG(_logger, opsSet->nbOps()
                                                   << " " << side << " operations detected (# CREATE: "
                                                   << opsSet->nbOpsByType(OperationType::Create)
                                                   << ", # EDIT: " << opsSet->nbOpsByType(OperationType::Edit)
                                                   << ", # MOVE: " << opsSet->nbOpsByType(OperationType::Move)
                                                   << ", # DELETE: " << opsSet->nbOpsByType(OperationType::Delete) << ")");
            };
            logNbOps(ReplicaSide::Local);
            logNbOps(ReplicaSide::Remote);

            if (CommonUtility::isFileSizeMismatchDetectionEnabled() &&
                !_syncPal->computeFSOperationsWorker()->getFileSizeMismatchMap().empty()) {
                _syncPal->fixCorruptedFile(_syncPal->computeFSOperationsWorker()->getFileSizeMismatchMap());
                _syncPal->setRestart(true);
                return SyncStep::Idle;
            }

            return (_syncPal->operationSet(ReplicaSide::Local)->updated() ||
                    _syncPal->operationSet(ReplicaSide::Remote)->updated())
                           ? SyncStep::UpdateDetection2
                           : SyncStep::Done;
        }
        case SyncStep::UpdateDetection2:
            return (_syncPal->updateTree(ReplicaSide::Local)->updated() || _syncPal->updateTree(ReplicaSide::Remote)->updated())
                           ? SyncStep::Reconciliation1
                           : SyncStep::Done;
        case SyncStep::Reconciliation1:
            return SyncStep::Reconciliation2;
        case SyncStep::Reconciliation2:
            LOG_SYNCPAL_DEBUG(_logger, _syncPal->_conflictQueue->size() << " conflicts found")
            return _syncPal->_conflictQueue->empty() ? SyncStep::Reconciliation4 : SyncStep::Reconciliation3;
        case SyncStep::Reconciliation3:
            return SyncStep::Propagation2; // Go directly to the Executor step
        case SyncStep::Reconciliation4:
            LOG_SYNCPAL_DEBUG(_logger, _syncPal->_syncOps->size() << " operations generated")
            checkForMassDeletions();
            return SyncStep::Propagation1;
        case SyncStep::Propagation1:
            return SyncStep::Propagation2;
        case SyncStep::Propagation2:
            return SyncStep::Done;
        case SyncStep::Done:
            return SyncStep::Idle;
        default:
            LOG_SYNCPAL_WARN(_logger, "Invalid status")
            return SyncStep::Idle;
    }
}

void SyncPalWorker::stopAndWaitForExitOfWorker(std::shared_ptr<ISyncWorker> worker) {
    worker->stop();
    worker->waitForExit();
}

void SyncPalWorker::stopWorkers(ReplicaWorkers &workers) {
    for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote, ReplicaSide::Both}) {
        if (workers.contains(side) && workers.at(side).worker) workers.at(side).worker->stop();
    }
}

void SyncPalWorker::waitForExitOfWorkers(ReplicaWorkers &workers) {
    for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote, ReplicaSide::Both}) {
        if (workers.contains(side) && workers.at(side).worker) workers.at(side).worker->waitForExit();
    }
}

void SyncPalWorker::stopAndWaitForExitOfWorkers(ReplicaWorkers &workers) {
    stopWorkers(workers);
    waitForExitOfWorkers(workers);
}

void SyncPalWorker::stopAndWaitForExitOfAllWorkers(ReplicaWorkers &fsoWorkers, ReplicaWorkers &stepWorkers) {
    LOG_SYNCPAL_INFO(_logger, "***** Stop");

    // Stop workers
    stopWorkers(fsoWorkers);
    stopWorkers(stepWorkers);

    // Wait for workers to exit
    waitForExitOfWorkers(fsoWorkers);
    waitForExitOfWorkers(stepWorkers);

    LOG_SYNCPAL_INFO(_logger, "***** Stop done");
}
bool SyncPalWorker::tryToFixDbNodeIdsAfterSyncDirChange() {
    LOG_SYNCPAL_INFO(_logger, "Trying to fix SyncDb node IDs after sync dir nodeId change...");

    NodeId newLocalRootNodeId;
    if (!IoHelper::getNodeId(_syncPal->localPath(), newLocalRootNodeId)) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Unable to get new local node ID for " << Utility::formatSyncPath(_syncPal->localPath()) << L".");
        sentry::Handler::instance()->captureMessage(KDC::sentry::Level::Warning, "Failed to get new local node ID for sync dir",
                                                    "Sync Dir migration failure");
        return false;
    }

    if (!_syncPal->syncDb()->tryToFixDbNodeIdsAfterSyncDirChange(_syncPal->localPath())) {
        LOGW_SYNCPAL_WARN(_logger, L"SyncDb could not be fixed after sync dir change.");
        sentry::Handler::instance()->captureMessage(
                KDC::sentry::Level::Warning, "Failed to fix SyncDb node IDs after sync dir change", "Sync Dir migration failure");
        return false;
    }

    if (const ExitInfo exitInfo = _syncPal->setLocalNodeId(newLocalRootNodeId); !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in setLocalNodeId: " << exitInfo);
        sentry::Handler::instance()->captureMessage(KDC::sentry::Level::Warning,
                                                    "Failed to set new local node ID after sync dir change",
                                                    "Sync Dir migration failure");
        return false;
    }

    _syncPal->resolveSyncErrorsByExitCause(ExitCause::SyncDirChanged);

    LOG_SYNCPAL_INFO(_logger, "SyncDb successfully fixed after sync dir change, new local node ID is " << newLocalRootNodeId);
    sentry::Handler::instance()->captureMessage(KDC::sentry::Level::Info, "SyncDb successfully fixed after sync dir change",
                                                "Sync Dir migration success");
    return true;
}

/**
 * @brief Resolves the errors related to an inaccessible sync folder, if the sync folder is accessible again.
 *
 * Called when the sync is unpaused after a pause caused by the sync folder being inaccessible (e.g. the sync folder
 * was located on a disconnected volume). Since the unpause itself does not prove that the folder can be read again,
 * both the folder lookup and its readability are verified before resolving the errors.
 *
 * This runs on the sync worker thread on purpose: on an unresponsive network volume, the file system operations below
 * can block for a long time and must never run on the main thread, nor while holding a lock on the sync map.
 */
void SyncPalWorker::resolveSyncDirErrorsIfAccessible() {
    bool exists = false;
    IoError ioError = IoError::Unknown;
    if (!IoHelper::checkIfPathExists(_syncPal->localPath(), exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Error in IoHelper::checkIfPathExists " << Utility::formatIoError(_syncPal->localPath(), ioError));
        return;
    }
    if (!exists || ioError != IoError::Success) {
        // The sync folder is still inaccessible, keep the errors.
        return;
    }

    // checkIfPathExists only proves that the folder can be looked up, not read: make sure a directory listing is
    // possible before declaring the folder accessible again.
    IoHelper::DirectoryIterator dirIterator(_syncPal->localPath(), /*recursive=*/false, ioError,
                                            /*skipPermissionDenied=*/false);
    if (ioError != IoError::Success) {
        LOGW_SYNCPAL_WARN(_logger, L"Cannot read the sync folder " << Utility::formatIoError(_syncPal->localPath(), ioError));
        return;
    }

    // The sync folder is accessible again: the related errors are obsolete and must not linger in the GUI.
    for (const ExitCause exitCause: {ExitCause::SyncDirAccessError, ExitCause::SyncDirDiskMissing}) {
        _syncPal->resolveSyncErrorsByExitCause(exitCause);
    }
}

void SyncPalWorker::resetVfsFilesStatus() {
    if (_syncPal->vfsMode() == VirtualFileMode::Off) return;
    sentry::pTraces::scoped::ResetStatus perfMonitor1(syncDbId());

    bool ok = true;
    IoError ioError = IoError::Success;
    IoHelper::DirectoryIterator dirIt;
    bool endOfDir = false;
    DirectoryEntry entry;

    if (!IoHelper::getRecursiveDirectoryIterator(_syncPal->localPath(), ioError, dirIt)) {
        LOGW_WARN(_logger, L"Error in IoHelper::getRecursiveDirectoryIterator: "
                                   << Utility::formatIoError(_syncPal->localPath(), ioError));
        return;
    }

    while (dirIt.nextUnsafe(entry, endOfDir, ioError) && !endOfDir) {
        bool stopAsked_ = stopAsked();
#ifdef KD_WINDOWS
        stopAsked_ |= _stopResetVfsFilesStatusAsked.load();
#endif

        if (stopAsked_) {
            LOGW_SYNCPAL_DEBUG(_logger, L"Stop asked in resetVfsFilesStatus");
            return;
        }

        std::error_code ec;
        const auto isSymlink = entry.is_symlink(ec);
        if (ec.value()) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in std::filesystem::directory_entry::is_symlink "
                                               << Utility::formatStdError(entry.path(), ec));
            dirIt.disableRecursionPending();
            continue;
        }

        bool isDirectory = false;
        if (!isSymlink) {
            isDirectory = entry.is_directory(ec);
            if (ec.value()) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in std::filesystem::directory_entry::is_directory "
                                                   << Utility::formatStdError(entry.path(), ec));
                dirIt.disableRecursionPending();
                continue;
            }
        }

        if (isDirectory) {
#ifdef KD_WINDOWS
            if (std::optional<NodeId> localNodeId;
                _syncPal->isLocalItemInSyncWithDb(entry.path(), SyncPal::InSyncWithDbOption::None, localNodeId)) {
                // Fix directories sync status if needed to avoid having directories in incorrect Syncing status.
                VfsStatus status;
                status.isSyncing = false;
                if (const ExitInfo exitInfo = _syncPal->vfs()->forceStatus(entry.path(), status); !exitInfo) {
                    LOGW_SYNCPAL_WARN(
                            _logger, L"Error in vfsForceStatus : " << Utility::formatSyncPath(entry.path()) << L": " << exitInfo);
                }
            }
#endif // KD_WINDOWS
            continue;
        }

        // Check if the directory entry is managed
        bool isManaged = true;
        auto managedEntryError = IoError::Success;
        if (!Utility::checkIfDirEntryIsManaged(entry, isManaged, managedEntryError)) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in Utility::checkIfDirEntryIsManaged : " << Utility::formatSyncPath(entry.path()));
            ok = false;
            dirIt.disableRecursionPending();
            continue;
        }

        if (managedEntryError == IoError::NoSuchFileOrDirectory) {
            LOGW_SYNCPAL_DEBUG(_logger, L"Directory entry does not exist anymore : " << Utility::formatSyncPath(entry.path()));
            dirIt.disableRecursionPending();
            continue;
        }

        if (managedEntryError == IoError::AccessDenied) {
            LOGW_SYNCPAL_DEBUG(_logger, L"Directory misses search permission : " << Utility::formatSyncPath(entry.path()));
            dirIt.disableRecursionPending();
            continue;
        }

        if (!isManaged) {
            LOGW_SYNCPAL_DEBUG(_logger, L"Directory entry is not managed : " << Utility::formatSyncPath(entry.path()));
            dirIt.disableRecursionPending();
            continue;
        }

        VfsStatus vfsStatus;
#ifdef KD_WINDOWS
        vfsStatus.fetchIsSyncing = true;
#endif // KD_WINDOWS

        if (const auto exitInfo = _syncPal->vfs()->status(entry.path(), vfsStatus); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in vfsStatus : " << Utility::formatSyncPath(entry.path()) << L": " << exitInfo);
            ok = false;
            dirIt.disableRecursionPending();
            continue;
        }


#if defined(KD_WINDOWS)
        std::optional<NodeId> localNodeId;
        if (!vfsStatus.isPlaceholder) {
            // Due to a bug introduced in kDrive 3.8.2.5, some files may have been reverted to regular files
            // (i.e., no longer placeholders) while still being considered in sync with the database.
            // As a corrective measure, we reconvert such files to placeholders when necessary to avoid misleading syncing
            // status
            bool inSync = _syncPal->isLocalItemInSyncWithDb(entry.path(), SyncPal::InSyncWithDbOption::None, localNodeId);
            SyncFileItem syncItem;
            if (!isSymlink && inSync && localNodeId.has_value()) {
                syncItem.setLocalNodeId(localNodeId.value());
                if (ExitInfo exitInfo = _syncPal->vfs()->convertToPlaceholder(entry.path(), syncItem); !exitInfo) {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in vfsConvertToPlaceholder : " << Utility::formatSyncPath(entry.path())
                                                                                      << L": " << exitInfo);
                }

                vfsStatus.isSyncing = false;
                if (ExitInfo exitInfo = _syncPal->vfs()->forceStatus(entry.path(), vfsStatus); !exitInfo) {
                    LOGW_SYNCPAL_WARN(
                            _logger, L"Error in vfsForceStatus : " << Utility::formatSyncPath(entry.path()) << L": " << exitInfo);
                }
            }
            continue;
        }

        // If the file is a placeholder and is marked as syncing by the OS checked if it is actually in sync with the database. If
        // it is, we reset the syncing status to avoid misleading syncing status.
        if (vfsStatus.isSyncing && _syncPal->isLocalItemInSyncWithDb(entry.path(), SyncPal::InSyncWithDbOption::None)) {
            vfsStatus.isSyncing = false;
            if (ExitInfo exitInfo = _syncPal->vfs()->forceStatus(entry.path(), vfsStatus); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger,
                                  L"Error in vfsForceStatus : " << Utility::formatSyncPath(entry.path()) << L": " << exitInfo);
            }
        }
#else
        if (!vfsStatus.isPlaceholder) {
            continue;
        }
#endif // KD_WINDOWS

        const PinState pinState = _syncPal->vfs()->pinState(entry.path());
#ifndef KD_WINDOWS // Handle by the API on windows.
        if (vfsStatus.isSyncing) {
            // Force status to dehydrate
            if (const ExitInfo exitInfo = _syncPal->vfs()->forceStatus(entry.path(), VfsStatus()); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger,
                                  L"Error in vfsForceStatus : " << Utility::formatSyncPath(entry.path()) << L": " << exitInfo);
                ok = false;
                dirIt.disableRecursionPending();
                continue;
            }
            vfsStatus.isHydrated = false;
        }

        bool hydrationOrDehydrationInProgress = false;
        const SyncPath relativePath =
                CommonUtility::relativePath(_syncPal->localPath(), entry.path()); // Get the relative path of the file
        (void) _syncPal->fileSyncing(ReplicaSide::Local, relativePath, hydrationOrDehydrationInProgress);
        if (hydrationOrDehydrationInProgress) {
            _syncPal->vfs()->cancelHydrate(
                    entry.path()); // Cancel any (de)hydration that could still be in progress on the OS side.
        }
#endif
        // Fix hydration state if needed.
        if ((vfsStatus.isHydrated && pinState == PinState::OnlineOnly) ||
            (!vfsStatus.isHydrated && pinState == PinState::AlwaysLocal)) {
            if (!_syncPal->vfs()->fileStatusChanged(entry.path(), SyncFileStatus::Syncing)) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in fileStatusChanged: " << Utility::formatSyncPath(entry.path()));
                ok = false;
                dirIt.disableRecursionPending();
                continue;
            }
        }
    }

    if (ioError != IoError::Success) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in DirectoryIterator: " << Utility::formatIoError(_syncPal->localPath(), ioError));
        ok = false;
    }

    if (ok) {
        if (!_syncPal->syncDb()->updateNodesSyncing(false)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::updateNodesSyncing for syncDbId=" << _syncPal->syncDbId());
        }
        LOG_SYNCPAL_DEBUG(_logger, "VFS files status reset");
        perfMonitor1.stop();
    } else {
        LOG_SYNCPAL_WARN(_logger, "Error in resetVfsFilesStatus");
    }
}

} // namespace KDC
