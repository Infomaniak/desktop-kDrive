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

#include "executorworker.h"

#include "filerescuer.h"
#include "jobs/local/localcreatedirjob.h"
#include "jobs/local/synclocaldeletejob.h"
#include "jobs/local/localmovejob.h"

#include "jobs/network/jobexceptions.h"

#include "jobs/network/kDrive_API/apitranslator.h"
#include "jobs/network/kDrive_API/createdirjob.h"
#include "jobs/network/kDrive_API/deletejob.h"
#include "jobs/network/kDrive_API/downloadjob.h"
#include "jobs/network/kDrive_API/movejob.h"
#include "jobs/network/kDrive_API/renamejob.h"
#include "jobs/network/kDrive_API/getfilesinrootdirjob.h"
#include "jobs/network/kDrive_API/getallfilesindirectoryjob.h"
#include "jobs/network/kDrive_API/upload/uploadjob.h"
#include "jobs/network/kDrive_API/upload/upload_session/driveuploadsession.h"

#include "jobs/syncjobmanager.h"

#include "reconciliation/platform_inconsistency_checker/platforminconsistencycheckerutility.h"
#include "update_detection/file_system_observer/filesystemobserverworker.h"
#include "update_detection/update_detector/updatetree.h"

#include "libcommon/log/sentry/handler.h"
#include "libcommon/log/sentry/ptraces.h"
#include "libcommonserver/io/filestat.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/utility/utility.h"
#include "libcommonserver/utility/jsonparserutility.h"

#include "requests/parameterscache.h"
#include "requests/syncnodecache.h"

#include <iostream>
#include <log4cplus/loggingmacros.h>

namespace KDC {
#define SNAPSHOT_INVALIDATION_THRESHOLD 100 // Changes

ExecutorWorker::ExecutorWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name, const std::string &shortName) :
    OperationProcessor(syncPal, name, shortName, false) {}

void ExecutorWorker::setJobCallbacks(const std::shared_ptr<SyncJob> &job) {
    const std::weak_ptr<ExecutorWorker> weakExecutor = weak_from_this();
    job->setAdditionalCallback([weakExecutor](const UniqueId jobId) {
        if (const auto executor = weakExecutor.lock()) executor->executorCallback(jobId);
    });

    // The callbacks must not keep either the job or its executor alive. Jobs can finish after a SyncPal stop has released its
    // workers and progress state.
    const std::weak_ptr<SyncJob> weakJob = job;

    const auto progressPercentCallback = [weakExecutor, weakJob]([[maybe_unused]] UniqueId, int16_t progress /* % */) {
        const auto executor = weakExecutor.lock();
        const auto currentJob = weakJob.lock();
        if (!executor || !currentJob) {
            return;
        }

        executor->updateJobProgress(currentJob, progress);
    };
    job->setProgressPercentCallback(progressPercentCallback);
}

void ExecutorWorker::updateJobProgress(const std::shared_ptr<SyncJob> &job, const int16_t progress) {
    if (!_syncPal->setProgress(job->affectedFilePath(), progress)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in SyncPal::setProgress: path=" << Utility::formatSyncPath(job->affectedFilePath())
                                                                           << L", progress=" << progress << L"%" << L", jobId="
                                                                           << job->jobId());
    }
}

void ExecutorWorker::executorCallback(const UniqueId jobId) {
    _terminatedJobs.push(jobId);
}

void ExecutorWorker::execute() {
    ExitInfo executorExitInfo = ExitCode::Ok;
    _snapshotToInvalidate = false;

    _jobToSyncOpMap.clear();

    LOG_SYNCPAL_DEBUG(_logger, "Worker started: name=" << name());

    // If the sync root (Windows) has been unregistered (e.g. shell extension uninstalled), the OS has deleted the
    // placeholders: these local deletions must not be propagated.
    if (_syncPal->vfs() && !_syncPal->vfs()->isRegistered()) {
        LOG_SYNCPAL_WARN(_logger, "Sync root is not registered anymore, stopping sync and VFS");
        _syncPal->vfs()->stop(false);
        setExitCause(ExitCause::UnableToStartVfs);
        setDone(ExitCode::SystemError);
        return;
    }

    // Keep a copy of the sorted list
    _opList = _syncPal->_syncOps->opSortedList();
    initProgressManager();
    uint64_t scheduledLocalChangesCounter = 0;

    // Create all the jobs
    sentry::pTraces::scoped::JobGeneration perfMonitor(syncDbId());
    while (!_opList.empty()) {
        if (const auto exitInfo = deleteFinishedAsyncJobs(); !exitInfo) {
            executorExitInfo = exitInfo;
            cancelAllOngoingJobs();
            break;
        }

        if (stopAsked()) {
            cancelAllOngoingJobs();
            break;
        }

        UniqueId opId = 0;
        _opListMutex.lock();
        if (!_opList.empty()) {
            opId = _opList.front();
            _opList.pop_front();
        }
        _opListMutex.unlock();
        if (!opId) break;

        SyncOpPtr syncOp = _syncPal->_syncOps->getOp(opId);
        if (!syncOp) {
            LOG_SYNCPAL_WARN(_logger, "Operation doesn't exist anymore: id=" << opId);
            continue;
        }

        // Count the number of local changes to be propagated to the local filesystem. If there are too many, we will force a
        // local snapshot reconstruction at the end of the execution. This is to avoid a situation where the OS stops sending
        // events after too many changes.
        if (syncOp->targetSide() == ReplicaSide::Local) ++scheduledLocalChangesCounter;

        syncOp->setPropagationStatus(SyncOperation::PropagationStatus::InProgress);

        std::shared_ptr<SyncJob> job = nullptr;
        bool ignored = false;
        bool bypassProgressComplete = false;
        bool hydrating = false;
        switch (syncOp->type()) {
            case OperationType::Create: {
                executorExitInfo = handleCreateOp(syncOp, job, ignored, hydrating);
                break;
            }
            case OperationType::Edit: {
                executorExitInfo = handleEditOp(syncOp, job, ignored);
                break;
            }
            case OperationType::Move: {
                executorExitInfo = handleMoveOp(syncOp, ignored, bypassProgressComplete);
                break;
            }
            case OperationType::Delete: {
                executorExitInfo = handleDeleteOp(syncOp, ignored, bypassProgressComplete);
                break;
            }
            default: {
                LOGW_SYNCPAL_WARN(_logger, L"Unknown operation type: "
                                                   << syncOp->type() << L" on file "
                                                   << Utility::formatSyncName(syncOp->affectedNode()->name()));
                executorExitInfo = ExitCode::DataError;
            }
        }

        syncOp->setPropagationStatus(SyncOperation::PropagationStatus::Propagated);

        // If an operation fails but is correctly handled by handleExecutorError, execution can proceed.
        if (executorExitInfo.cause() == ExitCause::OperationCanceled) {
            if (!bypassProgressComplete && ignored)
                setProgressComplete(syncOp, SyncFileStatus::Ignored);
            else if (!bypassProgressComplete)
                setProgressComplete(syncOp, SyncFileStatus::Error);
            continue;
        }

        if (!executorExitInfo) {
            executorExitInfo = handleExecutorError(syncOp, executorExitInfo);
            if (!executorExitInfo) { // If the error is not handled, stop the execution
                increaseErrorCount(syncOp, executorExitInfo);
                cancelAllOngoingJobs();
                break;
            }

            // If the error is handled, continue the execution
            if (!bypassProgressComplete) setProgressComplete(syncOp, SyncFileStatus::Error);
            continue;
        }

        if (job) {
            setJobCallbacks(job);

            SyncJobManagerSingleton::instance()->queueAsyncJob(job, Poco::Thread::PRIO_NORMAL);
            (void) _ongoingJobs.try_emplace(job->jobId(), job);
            (void) _jobToSyncOpMap.try_emplace(job->jobId(), syncOp);
        } else {
            if (!bypassProgressComplete) {
                if (ignored) {
                    setProgressComplete(syncOp, SyncFileStatus::Ignored);
                } else if (syncOp->affectedNode() && syncOp->affectedNode()->inconsistencyType() != InconsistencyType::None) {
                    setProgressComplete(syncOp, SyncFileStatus::Inconsistency);
                } else {
                    setProgressComplete(syncOp, hydrating ? SyncFileStatus::Syncing : SyncFileStatus::Success);
                }
            }
        }
    }

    perfMonitor.stop();
    sentry::pTraces::scoped::waitForAllJobsToFinish perfMonitorwaitForAllJobsToFinish(syncDbId());
    if (const auto exitInfo = waitForAllJobsToFinish(); !exitInfo) {
        executorExitInfo = exitInfo;
    }
    perfMonitorwaitForAllJobsToFinish.stop();


    _syncPal->_syncOps->clear();
    _syncPal->_remoteFSObserverWorker->forceUpdate();

    if (scheduledLocalChangesCounter > SNAPSHOT_INVALIDATION_THRESHOLD || _snapshotToInvalidate) {
        // If there are too many changes propagated on the local filesystem, the OS stops sending events at some point.
        // Also, on some specific errors, we want to force the snapshot reconstruction.
        LOG_SYNCPAL_INFO(_logger, "Forcing local snapshot invalidation.");
        _syncPal->_localFSObserverWorker->invalidateSnapshot();
    }

    (void) _syncPal->vfs()->cleanUpStatuses();

    setExitCause(executorExitInfo.cause());
    LOG_SYNCPAL_DEBUG(_logger, "Worker stopped: name=" << name() << " " << executorExitInfo);
    setDone(executorExitInfo.code());
}

void ExecutorWorker::initProgressManager() {
    sentry::pTraces::scoped::InitProgress perfMonitor(syncDbId());

    for (const auto syncOpId: _opList) {
        SyncFileItem syncItem;
        SyncOpPtr syncOp = _syncPal->_syncOps->getOp(syncOpId);
        if (!syncOp) {
            LOG_SYNCPAL_WARN(_logger, "Operation doesn't exist anymore: id=" << syncOpId);
            continue;
        }

        syncOp->setAffectedFilePath(syncOp->affectedNode()->getPath());

        if (syncOp->omit()) {
            continue; // Do not notify UI of progress in case of pseudo conflicts
        }

        initSyncFileItem(syncOp, syncItem);

        if (!_syncPal->initProgress(syncItem)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncPal::initProgress: id=" << syncOpId);
        }
    }
}

void ExecutorWorker::initSyncFileItem(SyncOpPtr syncOp, SyncFileItem &syncItem) {
    syncItem.setType(syncOp->affectedNode()->type());
    syncItem.setConflict(syncOp->conflict().type());
    syncItem.setInconsistency(syncOp->affectedNode()->inconsistencyType());
    syncItem.setSize(syncOp->affectedNode()->size());
    syncItem.setOperationId(syncOp->id());
    syncItem.setModTime(syncOp->affectedNode()->modificationTime().value_or(0));
    syncItem.setCreationTime(syncOp->affectedNode()->createdAt().value_or(0));

    if (bitWiseEnumToBool(syncOp->type() & OperationType::Move)) {
        syncItem.setInstruction(SyncFileInstruction::Move);
        syncItem.setPath(syncOp->affectedNode()->moveOriginInfos().path());
        syncItem.setNewPath(syncOp->affectedNode()->getPath());
    } else {
        syncItem.setPath(syncOp->affectedNode()->getPath());

        if (bitWiseEnumToBool(syncOp->type() & OperationType::Edit)) {
            syncItem.setInstruction(SyncFileInstruction::Update);
        } else if (bitWiseEnumToBool(syncOp->type() & OperationType::Delete)) {
            syncItem.setInstruction(SyncFileInstruction::Remove);
        }
    }

    if (syncOp->targetSide() == ReplicaSide::Local) {
        syncItem.setLocalNodeId(syncOp->correspondingNode() ? syncOp->correspondingNode()->id() : std::nullopt);
        syncItem.setRemoteNodeId(syncOp->affectedNode()->id());
        syncItem.setDirection(SyncDirection::Down);
        if (bitWiseEnumToBool(syncOp->type() & OperationType::Create)) {
            syncItem.setInstruction(SyncFileInstruction::Get);
        }
    } else {
        syncItem.setLocalNodeId(syncOp->affectedNode()->id());
        syncItem.setRemoteNodeId(syncOp->correspondingNode() ? syncOp->correspondingNode()->id() : std::nullopt);
        syncItem.setDirection(SyncDirection::Up);
        if (bitWiseEnumToBool(syncOp->type() & OperationType::Create)) {
            syncItem.setInstruction(SyncFileInstruction::Put);
        }
    }
}

void ExecutorWorker::setProgressComplete(const SyncOpPtr syncOp, SyncFileStatus status, const NodeId &newRemoteNodeId) {
    assert(syncOp);
    assert(syncOp->affectedNode());

    if (syncOp->hasConflict() && status == SyncFileStatus::Success &&
        (syncOp->conflict().type() == ConflictType::CreateCreate || syncOp->conflict().type() == ConflictType::EditEdit)) {
        status = SyncFileStatus::Conflict;
    }

    if (!_syncPal->setProgressComplete(syncOp->affectedFilePath(), status, newRemoteNodeId)) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Error in SyncPal::setProgressComplete: " << Utility::formatSyncPath(syncOp->affectedFilePath()));
    }
}

ExitInfo ExecutorWorker::handleCreateOp(SyncOpPtr syncOp, std::shared_ptr<SyncJob> &job, bool &ignored, bool &hydrating) {
    // The execution of the create operation consists of three steps:
    // 1. If omit-flag is False, propagate the file or directory to target replica, because the object is missing there.
    // 2. Insert a new entry into the database, to avoid that the object is detected again by compute_ops() on the next
    // sync iteration.
    // 3. Update the update tree structures to ensure that follow-up operations can execute correctly, as they are based
    // on the information in these structures.
    ignored = false;

    SyncPath relativeLocalFilePath = syncOp->nodePath(ReplicaSide::Local);
    assert(!relativeLocalFilePath.empty());
    SyncPath absoluteLocalFilePath = _syncPal->localPath() / relativeLocalFilePath;
    if (isLiteSyncActivated() && !syncOp->omit()) {
        bool isDehydratedPlaceholder = false;
        if (const auto exitInfo = checkLiteSyncInfoForCreate(syncOp, absoluteLocalFilePath, isDehydratedPlaceholder); !exitInfo) {
            LOG_SYNCPAL_WARN(_logger, "Error in checkLiteSyncInfoForCreate " << exitInfo);
            return exitInfo;
        }

        if (isDehydratedPlaceholder) {
            LOGW_SYNCPAL_WARN(_logger,
                              L"Do not upload dehydrated placeholder " << Utility::formatSyncPath(absoluteLocalFilePath));
            return excludeFileFromSync(syncOp, absoluteLocalFilePath);
        }
    }

    if (syncOp->omit()) {
        // Do not generate job, only push changes in DB and update tree
        std::shared_ptr<Node> node;
        if (ExitInfo exitInfo = propagateCreateToDbAndTree(syncOp, syncOp->correspondingNode()->id().value_or(""),
                                                           syncOp->affectedNode()->createdAt(),
                                                           syncOp->affectedNode()->modificationTime(), node);
            !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to propagate changes in DB or update tree for "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" " << exitInfo);
            return exitInfo;
        }

        return ExitCode::Ok;
    }

    if (!isLiteSyncActivated() && !enoughLocalSpace(syncOp)) {
        _syncPal->addError(Error(_syncPal->syncDbId(), shortName(), ExitCode::SystemError, ExitCause::NotEnoughDiskSpace));
        return {ExitCode::SystemError, ExitCause::NotEnoughDiskSpace};
    }

    if (!isValidDestination(syncOp)) {
        bool exists = false;
        if (auto ioError = IoError::Success;
            !IoHelper::checkIfPathExists(absoluteLocalFilePath, exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
            LOGW_SYNCPAL_WARN(_logger,
                              L"Error in Utility::checkIfPathExists: " << Utility::formatSyncPath(absoluteLocalFilePath));
            return ExitCode::SystemError;
        }
        if (!exists) return {ExitCode::SystemError, ExitCause::NotFound};

        // Ignore operation
        if (const ExitInfo exitInfo = handleForbiddenAction(syncOp, relativeLocalFilePath, ignored); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in handleForbiddenAction: " << Utility::formatSyncPath(absoluteLocalFilePath)
                                                                           << L" " << exitInfo);
            return exitInfo;
        }
        LOGW_SYNCPAL_INFO(_logger,
                          L"Forbidden destination, operation ignored: " << Utility::formatSyncPath(absoluteLocalFilePath));
        return {ExitCode::Ok, ExitCause::OperationCanceled};
    }

    if (const auto exitInfo = generateCreateJob(syncOp, job, hydrating); !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to generate create job for: "
                                           << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" " << exitInfo);
        return exitInfo;
    }
    if (job) job->setScope(Scope::Sync);

    if (job && syncOp->affectedNode()->type() == NodeType::Directory) {
        bool bypassProgressComplete = false;
        if (const ExitInfo exitInfo = job->runSynchronously(); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to run create directory job for: "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" " << exitInfo);
        } else if (const ExitInfo conversionExitInfo =
                           convertToPlaceholder(relativeLocalFilePath, syncOp->targetSide() == ReplicaSide::Remote);
                   !conversionExitInfo) {
            // If the directory is created on the remote side, we need to convert it to a placeholder. In case of failure, we log
            // a warning but we do not stop the execution.
            LOGW_SYNCPAL_WARN(_logger, L"Failed to convert to placeholder for: "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" "
                                               << conversionExitInfo);
        }
        ExitInfo exitInfo = handleFinishedJob(job, syncOp, relativeLocalFilePath, ignored, bypassProgressComplete);
        job.reset();
        return exitInfo;
    }
    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::checkAlreadyExcluded(const SyncPath &absolutePath, const RemoteNodeId &parentId) {
    NodeId existingRemoteNodeId;
    return checkAlreadyExcluded(absolutePath, parentId, existingRemoteNodeId);
}

ExitInfo ExecutorWorker::checkAlreadyExcluded(const SyncPath &absolutePath, const RemoteNodeId &parentId,
                                              NodeId &existingRemoteNodeId) {
    constexpr auto maxNumberOfItemsParRequest = 1000;
    std::shared_ptr<FileListJob> job = nullptr;

    try {
        if (parentId == ApiTranslator::v2RootFolderRemoteId())
            job = std::make_shared<GetFilesInRootDirJob>(_syncPal->driveDbId());
        else {
            job = std::make_shared<GetAllFilesInDirectoryJob>(_syncPal->driveDbId(), parentId, TranslationMode::V2ToV3);
        }
    } catch (const JobException &jobException) {
        LOG_SYNCPAL_WARN(Log::instance()->getLogger(),
                         getFileListConstructorErrorMsg(job.get(), _syncPal->driveDbId(), parentId, jobException));
        return exception2ExitCode(jobException);
    } catch (const std::exception &e) {
        return exception2ExitCode(e);
    }

    job->setListingConf({.limit = maxNumberOfItemsParRequest});
    job->setScope(Scope::Sync);

    if (const auto exitInfo = job->runSynchronously(); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, getFileListExecErrorMsg(job.get(), _syncPal->driveDbId(), parentId, job->exitInfo()));
        return exitInfo;
    }

    RemoteNodeInfoList remoteNodeInfoList;
    if (const auto exitInfo = job->remoteNodeInfoList(remoteNodeInfoList); !exitInfo) return exitInfo;

    const auto it = std::ranges::find_if(remoteNodeInfoList, [&absolutePath](const NodeInfo &nodeInfo) {
        return QStr2SyncName(nodeInfo.name()) == absolutePath.filename();
    });

    if (it == remoteNodeInfoList.cend()) return ExitCode::Ok;

    existingRemoteNodeId = it->nodeId().toStdString();

    return {ExitCode::DataError, ExitCause::FileExists};
}

ExitInfo ExecutorWorker::generateCreateJob(SyncOpPtr syncOp, std::shared_ptr<SyncJob> &job, bool &hydrating) noexcept {
    // 1. If omit-flag is False, propagate the file or directory to replica Y, because the object is missing there.
    std::shared_ptr<Node> newCorrespondingParentNode = nullptr;
    if (affectedUpdateTree(syncOp)->rootNode() == syncOp->affectedNode()->parentNode()) {
        newCorrespondingParentNode = targetUpdateTree(syncOp)->rootNode();

        if (!newCorrespondingParentNode) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to get target root node");
            return ExitCode::DataError;
        }
    } else {
        newCorrespondingParentNode = correspondingNodeInOtherTree(syncOp->affectedNode()->parentNode());

        if (!newCorrespondingParentNode) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to get corresponding parent node: "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()));
            return ExitCode::DataError;
        }
    }

    if (syncOp->targetSide() == ReplicaSide::Local) {
        SyncPath relativeLocalFilePath = newCorrespondingParentNode->getPath() / syncOp->newName();
        SyncPath absoluteLocalFilePath = _syncPal->localPath() / relativeLocalFilePath;
        syncOp->setLocalCreationTargetPath(relativeLocalFilePath);

        bool placeholderCreation = isLiteSyncActivated() && syncOp->affectedNode()->type() == NodeType::File;
        if (placeholderCreation && syncOp->affectedNode()->id().has_value()) {
            const bool isLink = _syncPal->snapshot(ReplicaSide::Remote)->isLink(*syncOp->affectedNode()->id());
            placeholderCreation = !isLink;
        }

        if (placeholderCreation) {
            if (const auto exitInfo = createPlaceholder(relativeLocalFilePath); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger, L"Failed to create placeholder for: "
                                                   << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" "
                                                   << exitInfo);
                return exitInfo;
            }

            FileStat fileStat;
            IoError ioError = IoError::Success;
            if (!IoHelper::getFileStat(absoluteLocalFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive)) {
                LOGW_SYNCPAL_WARN(_logger,
                                  L"Error in IoHelper::getFileStat: " << Utility::formatIoError(absoluteLocalFilePath, ioError));
                return ExitCode::SystemError;
            }

            if (ioError == IoError::NoSuchFileOrDirectory) {
                LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(absoluteLocalFilePath));
                return {ExitCode::SystemError, ExitCause::NotFound};
            } else if (ioError == IoError::AccessDenied) {
                LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(absoluteLocalFilePath));
                return {ExitCode::SystemError, ExitCause::FileAccessError};
            }

            std::shared_ptr<Node> newNode = nullptr;
            if (ExitInfo exitInfo =
                        propagateCreateToDbAndTree(syncOp, std::to_string(fileStat.inode), syncOp->affectedNode()->createdAt(),
                                                   syncOp->affectedNode()->modificationTime(), newNode);
                !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger, L"Failed to propagate changes in DB or update tree for: "
                                                   << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" "
                                                   << exitInfo);
                return exitInfo;
            }

            PinState pinState = _syncPal->vfs()->pinState(absoluteLocalFilePath);
            hydrating = pinState == PinState::AlwaysLocal;

        } else {
            if (syncOp->affectedNode()->type() == NodeType::Directory) {
                job = std::make_shared<LocalCreateDirJob>(_syncPal->localPath(), absoluteLocalFilePath);
            } else {
                bool exists = false;
                IoError ioError = IoError::Success;
                if (!IoHelper::checkIfPathExists(absoluteLocalFilePath, exists, ioError,
                                                 IoHelper::PathCheckOption::Insensitive)) {
                    LOGW_WARN(_logger, L"Error in IoHelper::checkIfPathExists: "
                                               << Utility::formatIoError(absoluteLocalFilePath, ioError));
                    return ExitCode::SystemError;
                }
                if (ioError == IoError::AccessDenied) {
                    LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(absoluteLocalFilePath));
                    return {ExitCode::SystemError, ExitCause::FileAccessError};
                }

                if (exists) {
                    // Normal in lite sync mode
                    // or in case where a remote item and a local item have same name with different cases
                    // (ex: 'test.txt' on local replica needs to be uploaded, 'Text.txt' on remote replica needs to be
                    // downloaded)
                    if (ParametersCache::isExtendedLogEnabled()) {
                        LOGW_SYNCPAL_DEBUG(_logger, L"File: " << Utility::formatSyncPath(absoluteLocalFilePath)
                                                              << L" already exists on local replica");
                    }
                    // Do not propagate this file
                    return ExitCode::Ok;
                } else {
                    try {
                        job = std::make_shared<DownloadJob>(
                                _syncPal->vfs(), _syncPal->cacheDirectory(),
                                DownloadJob::FileDownloadInfo{_syncPal->driveDbId(), syncOp->affectedNode()->id().value_or(""),
                                                              absoluteLocalFilePath, syncOp->affectedNode()->size(),
                                                              syncOp->affectedNode()->createdAt().value_or(0),
                                                              syncOp->affectedNode()->modificationTime().value_or(0), true},
                                DownloadJob::DateTimePolicy::ApplyDateTime);
                    } catch (std::exception const &e) {
                        LOGW_SYNCPAL_WARN(_logger, L"Error in DownloadJob::DownloadJob for driveDbId="
                                                           << _syncPal->driveDbId() << L" : " << CommonUtility::s2ws(e.what()));
                        return ExitCode::DataError;
                    }

                    job->setAffectedFilePath(relativeLocalFilePath);
                }
            }
        }
    } else {
        SyncPath relativeLocalFilePath = syncOp->nodePath(ReplicaSide::Local);
        SyncPath absoluteLocalFilePath = _syncPal->localPath() / relativeLocalFilePath;
        if (syncOp->affectedNode()->type() == NodeType::Directory) {
            if (ExitInfo exitInfo = convertToPlaceholder(relativeLocalFilePath, syncOp->targetSide() == ReplicaSide::Remote);
                !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger, L"Failed to convert to placeholder for: "
                                                   << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" "
                                                   << exitInfo);
                _syncPal->setRestart(true);

                if (!_syncPal->updateTree(ReplicaSide::Local)->deleteNode(syncOp->affectedNode())) {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTree::deleteNode: node "
                                                       << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" "
                                                       << exitInfo);
                }

                return exitInfo;
            }

            try {
                job = std::make_shared<CreateDirJob>(_syncPal->driveDbId(), absoluteLocalFilePath,
                                                     newCorrespondingParentNode->id().value_or(""), syncOp->newName());
            } catch (std::exception const &e) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in CreateDirJob::CreateDirJob for driveDbId="
                                                   << _syncPal->driveDbId() << L" : " << CommonUtility::s2ws(e.what()));
                return ExitCode::DataError;
            }
        } else {
            // Refuse to process an item that is not located under the sync root or whose path traverses a symbolic link:
            // the content of an item located outside of the sync root could otherwise be uploaded. This check must be done
            // before any modification of the item or of its metadata, e.g. by convertToPlaceholder or forceStatus.
            if (const auto checkIfPathTraversesLinkError =
                        IoHelper::checkIfPathTraversesLink(absoluteLocalFilePath, _syncPal->localPath());
                checkIfPathTraversesLinkError != IoError::Success &&
                checkIfPathTraversesLinkError != IoError::NoSuchFileOrDirectory) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::checkIfPathTraversesLink: " << Utility::formatIoError(
                                                   absoluteLocalFilePath, checkIfPathTraversesLinkError));
                return {ExitCode::SystemError, ExitCause::PathContainsSymlink};
            }

#if defined(KD_WINDOWS)
            // Don't do this on macOS as status and pin state are set at the end of the upload
            if (ExitInfo exitInfo = convertToPlaceholder(relativeLocalFilePath, true); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger, L"Failed to convert to placeholder for: "
                                                   << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" "
                                                   << exitInfo);
                return exitInfo;
            }
#endif

            // update vfs status
            VfsStatus vfsStatus;
            vfsStatus.isHydrated = true;
            vfsStatus.isSyncing = true;
            vfsStatus.progress = 0;
            if (ExitInfo exitInfoForceStatus = _syncPal->vfs()->forceStatus(absoluteLocalFilePath, vfsStatus);
                !exitInfoForceStatus) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in vfsForceStatus : " << Utility::formatSyncPath(absoluteLocalFilePath)
                                                                         << L": " << exitInfoForceStatus);
            }

            uint64_t filesize = 0;
            if (ExitInfo exitInfo = getFileSize(absoluteLocalFilePath, filesize); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in ExecutorWorker::getFileSize for "
                                                   << Utility::formatSyncPath(absoluteLocalFilePath) << L" " << exitInfo);
                return exitInfo;
            }

            if (filesize > bigFileThreshold) {
                try {
                    const int uploadSessionParallelJobs = ParametersCache::instance()->parameters().uploadSessionParallelJobs();
                    job = std::make_shared<DriveUploadSession>(
                            _syncPal->driveDbId(), _syncPal->syncDb(), absoluteLocalFilePath, syncOp->affectedNode()->name(),
                            newCorrespondingParentNode->id().value_or(""), syncOp->affectedNode()->createdAt().value_or(0),
                            syncOp->affectedNode()->modificationTime().value_or(0), uploadSessionParallelJobs);
                } catch (std::exception const &e) {
                    LOGW_SYNCPAL_WARN(_logger,
                                      L"Error in DriveUploadSession::DriveUploadSession: " << CommonUtility::s2ws(e.what()));
                    return ExitCode::DataError;
                }
            } else {
                try {
                    job = std::make_shared<UploadJob>(
                            _syncPal->driveDbId(), absoluteLocalFilePath, syncOp->affectedNode()->name(),
                            newCorrespondingParentNode->id().value_or(""), syncOp->affectedNode()->createdAt().value_or(0),
                            syncOp->affectedNode()->modificationTime().value_or(0));
                } catch (std::exception const &e) {
                    LOGW_SYNCPAL_WARN(_logger, L"Error in UploadJob::UploadJob for driveDbId=" << _syncPal->driveDbId() << L" : "
                                                                                               << CommonUtility::s2ws(e.what()));
                    return ExitCode::DataError;
                }
            }

            job->setAffectedFilePath(relativeLocalFilePath);
        }
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::checkLiteSyncInfoForCreate(SyncOpPtr syncOp, const SyncPath &path, bool &isDehydratedPlaceholder) {
    isDehydratedPlaceholder = false;

    if (syncOp->targetSide() == ReplicaSide::Remote) {
        if (syncOp->affectedNode()->type() == NodeType::Directory) {
            return ExitCode::Ok;
        }

        VfsStatus vfsStatus;
        if (ExitInfo exitInfo = _syncPal->vfs()->status(path, vfsStatus); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in vfsStatus: " << Utility::formatSyncPath(path) << L" " << exitInfo);
            return exitInfo;
        }

        if (vfsStatus.isPlaceholder && !vfsStatus.isHydrated && !vfsStatus.isSyncing) {
            LOGW_SYNCPAL_INFO(_logger, L"Do not upload dehydrated placeholders: " << Utility::formatSyncPath(path));
            isDehydratedPlaceholder = true;
        }
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::createPlaceholder(const SyncPath &relativeLocalPath) {
    SyncFileItem syncItem;
    if (!_syncPal->getSyncFileItem(relativeLocalPath, syncItem)) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Failed to retrieve SyncFileItem associated to item: " << Utility::formatSyncPath(relativeLocalPath));
        return {ExitCode::DataError, ExitCause::InvalidSnapshot};
    }

    if (ExitInfo exitInfo = _syncPal->vfs()->createPlaceholder(relativeLocalPath, syncItem); !exitInfo) {
        return exitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::convertToPlaceholder(const SyncPath &relativeLocalPath, bool hydrated) {
    SyncFileItem syncItem;
    if (!_syncPal->getSyncFileItem(relativeLocalPath, syncItem)) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Failed to retrieve SyncFileItem associated to item: " << Utility::formatSyncPath(relativeLocalPath));
        return {ExitCode::DataError, ExitCause::InvalidSnapshot};
    }

    SyncPath absoluteLocalFilePath = _syncPal->localPath() / relativeLocalPath;

#if defined(KD_MACOS)
    // VfsMac::convertToPlaceholder needs only SyncFileItem::_dehydrated
    syncItem.setDehydrated(!hydrated);
#elif defined(KD_WINDOWS)
    // VfsWin::convertToPlaceholder needs only SyncFileItem::_localNodeId
    FileStat fileStat;
    IoError ioError = IoError::Success;
    if (!IoHelper::getFileStat(absoluteLocalFilePath, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::getFileStat: " << Utility::formatIoError(absoluteLocalFilePath, ioError));
        return ExitCode::SystemError;
    }
    if (ioError == IoError::NoSuchFileOrDirectory) {
        LOGW_SYNCPAL_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(absoluteLocalFilePath));
        return {ExitCode::SystemError, ExitCause::NotFound};
    } else if (ioError == IoError::AccessDenied) {
        LOGW_SYNCPAL_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(absoluteLocalFilePath));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    syncItem.setLocalNodeId(std::to_string(fileStat.inode));
#endif

    if (ExitInfo exitInfo = _syncPal->vfs()->convertToPlaceholder(absoluteLocalFilePath, syncItem); !exitInfo) {
        return exitInfo;
    }

    if (ExitInfo exitInfo =
                _syncPal->vfs()->setPinState(absoluteLocalFilePath, hydrated ? PinState::AlwaysLocal : PinState::OnlineOnly);
        !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in vfsSetPinState: " << Utility::formatSyncPath(absoluteLocalFilePath) << exitInfo);
        return exitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::handleEditOp(SyncOpPtr syncOp, std::shared_ptr<SyncJob> &job, bool &ignored) {
    // The execution of the edit operation consists of three steps:
    // 1. If omit-flag is False, propagate the file to replicaY, replacing the existing one.
    // 2. Insert a new entry into the database, to avoid that the object is detected again by compute_ops() on the next
    // sync iteration.
    // 3. If the omit flag is False, update the updatetreeY structure to ensure that follow-up operations can execute
    // correctly, as they are based on the information in this structure.

    ignored = false;
    SyncPath relativeLocalFilePath = syncOp->nodePath(ReplicaSide::Local);
    if (relativeLocalFilePath.empty()) {
        return ExitCode::DataError;
    }

    if (isLiteSyncActivated() && !syncOp->omit()) {
        SyncPath absoluteLocalFilePath = _syncPal->localPath() / relativeLocalFilePath;
        bool ignoreItem = false;
        bool isSyncing = false;
        if (ExitInfo exitInfo = checkLiteSyncInfoForEdit(syncOp, absoluteLocalFilePath, ignoreItem, isSyncing); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in checkLiteSyncInfoForEdit " << exitInfo);
            return exitInfo;
        }

        if (ignoreItem) {
            ignored = true;
            return ExitCode::Ok;
        }

        if (isSyncing) {
            return ExitCode::Ok;
        }
    }

    if (syncOp->omit()) {
        // Do not generate job, only push changes in DB and update tree
        std::shared_ptr<Node> node;
        if (const auto exitInfo = propagateEditToDbAndTree(syncOp, syncOp->correspondingNode()->id().value_or(""),
                                                           syncOp->affectedNode()->createdAt(),
                                                           syncOp->affectedNode()->modificationTime().value_or(0), node);
            !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to propagate changes in DB or update tree for "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()));
            return exitInfo;
        }
        return ExitCode::Ok;
    }

    if (!enoughLocalSpace(syncOp)) {
        _syncPal->addError(Error(_syncPal->syncDbId(), shortName(), ExitCode::SystemError, ExitCause::NotEnoughDiskSpace));
        return {ExitCode::SystemError, ExitCause::NotEnoughDiskSpace};
    }

    if (const auto exitInfo = generateEditJob(syncOp, job); !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to generate edit job for: " << Utility::formatSyncName(syncOp->affectedNode()->name())
                                                                        << L" " << exitInfo);
        return exitInfo;
    }
    job->setScope(Scope::Sync);
    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::generateEditJob(SyncOpPtr syncOp, std::shared_ptr<SyncJob> &job) {
    // 1. If omit-flag is False, propagate the file to replicaY, replacing the existing one.
    SyncPath relativeLocalFilePath;
    SyncPath absoluteLocalFilePath;
    if (syncOp->targetSide() == ReplicaSide::Local) {
        relativeLocalFilePath = syncOp->nodePath(ReplicaSide::Local);
        absoluteLocalFilePath = _syncPal->localPath() / relativeLocalFilePath;

        try {
            job = std::make_shared<DownloadJob>(
                    _syncPal->vfs(), _syncPal->cacheDirectory(),
                    DownloadJob::FileDownloadInfo{_syncPal->driveDbId(), syncOp->affectedNode()->id().value_or(""),
                                                  absoluteLocalFilePath, syncOp->affectedNode()->size(),
                                                  syncOp->affectedNode()->createdAt().value_or(0),
                                                  syncOp->affectedNode()->modificationTime().value_or(0), false},
                    DownloadJob::DateTimePolicy::ApplyDateTime);
        } catch (std::exception const &e) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in DownloadJob::DownloadJob for driveDbId=" << _syncPal->driveDbId() << L" : "
                                                                                           << CommonUtility::s2ws(e.what()));
            return ExitCode::DataError;
        }

        job->setAffectedFilePath(relativeLocalFilePath);
    } else {
        relativeLocalFilePath = syncOp->nodePath(ReplicaSide::Local);
        absoluteLocalFilePath = _syncPal->localPath() / relativeLocalFilePath;

        // Refuse to process an item that is not located under the sync root or whose path traverses a symbolic link: the
        // content of an item located outside of the sync root could otherwise be uploaded.
        if (const auto checkIfPathTraversesLinkError =
                    IoHelper::checkIfPathTraversesLink(absoluteLocalFilePath, _syncPal->localPath());
            checkIfPathTraversesLinkError != IoError::Success &&
            checkIfPathTraversesLinkError != IoError::NoSuchFileOrDirectory) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in IoHelper::checkIfPathTraversesLink: "
                                               << Utility::formatIoError(absoluteLocalFilePath, checkIfPathTraversesLinkError));
            return {ExitCode::SystemError, ExitCause::PathContainsSymlink};
        }

        uint64_t filesize;
        if (ExitInfo exitInfo = getFileSize(absoluteLocalFilePath, filesize); !exitInfo) {
            LOGW_WARN(_logger, L"Error in ExecutorWorker::getFileSize for " << Utility::formatSyncPath(absoluteLocalFilePath)
                                                                            << L" " << exitInfo);
            return exitInfo;
        }

        if (!syncOp->correspondingNode()->id()) {
            // Should not happen
            LOGW_SYNCPAL_WARN(_logger, L"Edit operation with empty corresponding node id for "
                                               << Utility::formatSyncPath(absoluteLocalFilePath));
            sentry::Handler::captureMessage(sentry::Level::Warning, "ExecutorWorker::generateEditJob",
                                            "Edit operation with empty corresponding node id");
            return ExitCode::DataError;
        }

        if (filesize > bigFileThreshold) {
            try {
                int uploadSessionParallelJobs = ParametersCache::instance()->parameters().uploadSessionParallelJobs();
                job = std::make_shared<DriveUploadSession>(_syncPal->driveDbId(), _syncPal->syncDb(), absoluteLocalFilePath,
                                                           syncOp->correspondingNode()->id().value_or(""),
                                                           syncOp->affectedNode()->modificationTime().value_or(0),
                                                           uploadSessionParallelJobs, syncOp->correspondingNode()->size());
            } catch (std::exception const &e) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in DriveUploadSession::DriveUploadSession: " << CommonUtility::s2ws(e.what()));
                return ExitCode::DataError;
            };
        } else {
            try {
                job = std::make_shared<UploadJob>(
                        _syncPal->driveDbId(), absoluteLocalFilePath, syncOp->correspondingNode()->id().value_or(""),
                        syncOp->affectedNode()->modificationTime().value_or(0), syncOp->correspondingNode()->size());
            } catch (std::exception const &e) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UploadJob::UploadJob for driveDbId=" << _syncPal->driveDbId() << L" : "
                                                                                           << CommonUtility::s2ws(e.what()));
                return ExitCode::DataError;
            }
        }

        job->setAffectedFilePath(relativeLocalFilePath);
    }

    // update vfs status
    VfsStatus vfsStatus;
    if (ExitInfo exitInfo = _syncPal->vfs()->status(absoluteLocalFilePath, vfsStatus); !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Error in vfsStatus : " << Utility::formatSyncPath(absoluteLocalFilePath) << L": " << exitInfo);
    } else {
        if (syncOp->targetSide() == ReplicaSide::Local && !vfsStatus.isHydrated) {
            LOGW_SYNCPAL_WARN(_logger, L"Remote edit operation should not lead to a download on a dehydrated placeholder: "
                                               << Utility::formatSyncPath(absoluteLocalFilePath));
        }

        if (syncOp->targetSide() == ReplicaSide::Remote) {
            vfsStatus.isHydrated = true;
        }

        vfsStatus.isSyncing = true;
        vfsStatus.progress = 0;
        if (ExitInfo exitInfoForceStatus = _syncPal->vfs()->forceStatus(absoluteLocalFilePath, vfsStatus); !exitInfoForceStatus) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in vfsForceStatus : " << Utility::formatSyncPath(absoluteLocalFilePath) << L": "
                                                                     << exitInfoForceStatus);
        }
    }
    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::checkLiteSyncInfoForEdit(SyncOpPtr syncOp, const SyncPath &absolutePath, bool &ignoreItem,
                                                  bool &isSyncing) {
    ignoreItem = false;

    VfsStatus vfsStatus;
    if (ExitInfo exitInfo = _syncPal->vfs()->status(absolutePath, vfsStatus); !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in vfsStatus: " << Utility::formatSyncPath(absolutePath) << L": " << exitInfo);
        return exitInfo;
    }
    isSyncing = vfsStatus.isSyncing;

    switch (syncOp->targetSide()) {
        case ReplicaSide::Remote:
            if (vfsStatus.isPlaceholder && !vfsStatus.isHydrated) {
                ignoreItem = true;
                LOGW_SYNCPAL_WARN(_logger, L"Do not upload dehydrated placeholder " << Utility::formatSyncPath(absolutePath));
                return excludeFileFromSync(syncOp, absolutePath);
            }
            break;
        case ReplicaSide::Local:
            if (vfsStatus.isPlaceholder && !isSyncing) {
                if (!vfsStatus.isHydrated) {
                    // Update metadata
                    if (const auto exitInfo = _syncPal->vfs()->updateMetadata(
                                absolutePath, syncOp->affectedNode()->createdAt().value_or(0),
                                syncOp->affectedNode()->modificationTime().value_or(0), syncOp->affectedNode()->size(),
                                syncOp->affectedNode()->id().value_or(""));
                        !exitInfo) {
                        return exitInfo;
                    }
                    syncOp->setOmit(true);
                } // else: the file is hydrated, we can proceed with download
            }
            break;
        default:
            LOGW_WARN(_logger, L"Invalid target side: " << syncOp->targetSide());
            return ExitCode::LogicError;
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::handleMoveOp(SyncOpPtr syncOp, bool &ignored, bool &bypassProgressComplete) {
    // The three execution steps are as follows:
    // 1. If omit-flag is False, move the object on replica Y (where it still needs to be moved) from uY to vY, changing
    // the name to nameX.
    // 2. Update the database entry, to avoid detecting the move operation again.
    // 3. If the omit flag is False, update the updatetreeY structure to ensure that follow-up operations can execute
    // correctly, as they are based on the information in this structure.
    ignored = false;
    bypassProgressComplete = false;
    if (syncOp->omit()) {
        // Do not generate job, only push changes in DB and update tree
        if (syncOp->hasConflict()) {
            bool propagateChange = true;
            if (ExitInfo exitInfo = propagateConflictToDbAndTree(syncOp, propagateChange); !propagateChange || !exitInfo) {
                return exitInfo;
            }
        }

        if (const auto exitInfo = propagateMoveToDbAndTree(syncOp); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to propagate changes in DB or update tree for: "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" " << exitInfo);
            return exitInfo;
        }
    } else if (syncOp->isRescueOperation()) {
        FileRescuer fileRescuer(_syncPal);
        if (const auto exitInfo = fileRescuer.executeRescueMoveJob(syncOp); !exitInfo) return exitInfo;
    } else {
        const auto exitInfo = generateMoveJob(syncOp, ignored, bypassProgressComplete);
        if (!exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to generate move job for: "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" " << exitInfo);
        }
        return exitInfo;
    }
    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::getPathFromDb(const std::shared_ptr<Node> node, SyncPath &path) {
    bool found = false;
    if (!_syncPal->syncDb()->path(node->side(), node->id().value(), path, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::path");
        return ExitCode::DbError;
    }
    if (!found) {
        LOGW_SYNCPAL_WARN(_logger, L"Path not in DB for item ID " << CommonUtility::s2ws(node->id().value()) << L" on side "
                                                                  << node->side());
        return {ExitCode::DataError, ExitCause::NotFound};
    }
    return ExitCode::Ok;
}

namespace {
bool checkIfAnyParentHasMoveOperation(const std::shared_ptr<Node> affectedNode) {
    bool res = false;
    auto parentNode = affectedNode->parentNode();
    while (parentNode) {
        if (parentNode->hasChangeEvent(OperationType::Move)) {
            res = true;
            break;
        }
        parentNode = parentNode->parentNode();
    }
    return res;
}
} // namespace

ExitInfo ExecutorWorker::generateMoveJob(SyncOpPtr syncOp, bool &ignored, bool &bypassProgressComplete) {
    bypassProgressComplete = false;

    // 1. If omit-flag is False, move the object on replica Y (where it still needs to be moved) from uY to vY, changing
    // the name to nameX.
    std::shared_ptr<SyncJob> job = nullptr;

    SyncPath relativeDestLocalFilePath;
    SyncPath absoluteDestLocalFilePath;
    SyncPath relativeOriginLocalFilePath;
    SyncPath absoluteOriginLocalFilePath;

    if (syncOp->targetSide() == ReplicaSide::Local) {
        // Target side is local, so corresponding node is on local side.
        std::shared_ptr<Node> correspondingNode = syncOp->correspondingNode();
        if (!correspondingNode) {
            LOGW_SYNCPAL_WARN(_logger, L"Corresponding node not found for item with "
                                               << Utility::formatSyncPath(syncOp->affectedNode()->getPath()));
            return ExitCode::DataError;
        }

        // Get the new parent node
        std::shared_ptr<Node> parentNode =
                syncOp->newParentNode() ? syncOp->newParentNode() : syncOp->affectedNode()->parentNode();
        if (!parentNode) {
            LOGW_SYNCPAL_WARN(_logger,
                              L"Parent node not found for item with " << Utility::formatSyncPath(correspondingNode->getPath()));
            return ExitCode::DataError;
        }

        relativeOriginLocalFilePath = correspondingNode->getPath();
        absoluteOriginLocalFilePath = _syncPal->localPath() / relativeOriginLocalFilePath;

        if (checkIfAnyParentHasMoveOperation(syncOp->affectedNode())) {
            // Get the parent corresponding node
            SyncPath relativeParentPath;
            if (const auto exitInfo = getPathFromDb(syncOp->affectedNode()->parentNode(), relativeParentPath); !exitInfo) {
                return exitInfo;
            }
            relativeDestLocalFilePath = relativeParentPath / syncOp->newName();
        } else {
            relativeDestLocalFilePath = parentNode->getPath() / syncOp->newName();
        }
        absoluteDestLocalFilePath = _syncPal->localPath() / relativeDestLocalFilePath;

        job = std::make_shared<LocalMoveJob>(_syncPal->localPath(), absoluteOriginLocalFilePath, absoluteDestLocalFilePath);
    } else {
        // Target side is remote, so affected node is on local side.
        std::shared_ptr<Node> correspondingNode = syncOp->correspondingNode();
        if (!correspondingNode) {
            LOGW_SYNCPAL_WARN(_logger, L"Corresponding node not found for item "
                                               << Utility::formatSyncPath(syncOp->affectedNode()->getPath()));
            return ExitCode::DataError;
        }

        // Get the new parent node
        std::shared_ptr<Node> parentNode =
                syncOp->newParentNode() ? syncOp->newParentNode() : syncOp->affectedNode()->parentNode();
        if (!parentNode) {
            LOGW_SYNCPAL_WARN(_logger,
                              L"Parent node not found for item " << Utility::formatSyncPath(correspondingNode->getPath()));
            return ExitCode::DataError;
        }

        relativeOriginLocalFilePath = correspondingNode->getPath();
        absoluteOriginLocalFilePath = _syncPal->localPath() / relativeOriginLocalFilePath;

        bool bypassCheck = true;
        if (checkIfAnyParentHasMoveOperation(syncOp->affectedNode())) {
            // Get the parent corresponding node
            SyncPath relativeParentPath;
            if (const auto exitInfo = getPathFromDb(syncOp->affectedNode()->parentNode(), relativeParentPath); !exitInfo) {
                return exitInfo;
            }
            relativeDestLocalFilePath = relativeParentPath / syncOp->newName();
            bypassCheck = true;
        } else {
            relativeDestLocalFilePath = parentNode->getPath() / syncOp->newName();
        }
        absoluteDestLocalFilePath = _syncPal->localPath() / relativeDestLocalFilePath;

        if (syncOp->isBreakingCycleOp() || absoluteOriginLocalFilePath.parent_path() == absoluteDestLocalFilePath.parent_path()) {
            // This is just a rename
            try {
                job = std::make_shared<RenameJob>(_syncPal->driveDbId(), correspondingNode->id().value_or(""),
                                                  absoluteDestLocalFilePath);
            } catch (std::exception const &e) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in RenameJob::RenameJob for driveDbId=" << _syncPal->driveDbId() << L" : "
                                                                                           << CommonUtility::s2ws(e.what()));
                return ExitCode::DataError;
            }
        } else {
            // This is a move

            // For all conflicts involving an "undo move" operation, the correct parent is already stored in the syncOp
            std::shared_ptr<Node> remoteParentNode = syncOp->conflict().type() == ConflictType::MoveParentDelete ||
                                                                     syncOp->conflict().type() == ConflictType::MoveMoveSource ||
                                                                     syncOp->conflict().type() == ConflictType::MoveMoveCycle
                                                             ? parentNode
                                                             : correspondingNodeInOtherTree(parentNode);
            if (!remoteParentNode) {
                LOGW_SYNCPAL_WARN(_logger,
                                  L"Parent node not found for item with " << Utility::formatSyncPath(parentNode->getPath()));
                return ExitCode::DataError;
            }

            const NodeId fileId = correspondingNode->id().value_or("");
            const NodeId destDirId = remoteParentNode->id().value_or("");
            try {
                job = std::make_shared<MoveJob>(_syncPal->driveDbId(), absoluteDestLocalFilePath, fileId, destDirId,
                                                syncOp->newName());
            } catch (const std::exception &e) {
                LOG_SYNCPAL_WARN(_logger, "Error in GetTokenFromAppPasswordJob::GetTokenFromAppPasswordJob: error=" << e.what());
                return ExitCode::DataError;
            }
        }

        if (syncOp->hasConflict() || syncOp->isBreakingCycleOp() || bypassCheck) {
            job->setBypassCheck(true);
        }
    }

    job->setScope(Scope::Sync);
    job->setAffectedFilePath(relativeDestLocalFilePath);
    job->runSynchronously();

    if (job->exitInfo().code() == ExitCode::Ok && syncOp->conflict().type() != ConflictType::None) {
        // Conflict fixing job finished successfully
        // Propagate changes to DB and update trees
        std::shared_ptr<Node> newNode = nullptr;
        if (ExitInfo exitInfo = handleFinishedJob(job, syncOp, relativeDestLocalFilePath, ignored, bypassProgressComplete);
            !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to handle finished job for: "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" " << exitInfo);
            return exitInfo;
        }

        switch (syncOp->conflict().type()) {
            case ConflictType::CreateCreate:
            case ConflictType::EditEdit:
            case ConflictType::MoveMoveSource:
            case ConflictType::MoveMoveDest:
            case ConflictType::MoveMoveCycle:
            case ConflictType::MoveCreate: {
                // Send conflict notification
                Error err(_syncPal->syncDbId(), *syncOp->localNode()->id(), *syncOp->remoteNode()->id(),
                          syncOp->localNode()->type(), syncOp->relativeOriginPath(), syncOp->conflict().type(),
                          InconsistencyType::None, CancelType::None, syncOp->relativeDestinationPath());
                _syncPal->addError(err);
                break;
            }
            default:
                // Do not show error message for other conflicts
                break;
        }
    }

    return handleFinishedJob(job, syncOp, relativeDestLocalFilePath, ignored, bypassProgressComplete);
}

ExitInfo ExecutorWorker::handleDeleteOp(SyncOpPtr syncOp, bool &ignored, bool &bypassProgressComplete) {
    // The three execution steps are as follows:
    // 1. If omit-flag is False, delete the file or directory on replicaY, because the objects till exists there
    // 2. Remove the entry from the database. If nX is a directory node, also remove all entries for each node n ∈ S. This
    // avoids that the object(s) are detected again by compute_ops() on the next sync iteration
    // 3. Update the update tree structures to ensure that follow-up operations can execute correctly, as they are based
    // on the information in these structures
    ignored = false;
    bypassProgressComplete = false;

    if (syncOp->omit()) {
        // Do not generate job, only push changes in DB and update tree
        if (syncOp->hasConflict()) { // Error message handled with move operation in case Edit-Delete conflict
            bool propagateChange = true;
            if (const auto exitInfo = propagateConflictToDbAndTree(syncOp, propagateChange); !propagateChange || !exitInfo) {
                return exitInfo;
            }
        }

        const auto exitInfo = propagateDeleteToDbAndTree(syncOp);
        if (!exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to propagate changes in DB or update tree for: "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()) << L" " << exitInfo);
        }

        return exitInfo;
    } else {
        return generateDeleteJob(syncOp, ignored, bypassProgressComplete);
    }
}

ExitInfo ExecutorWorker::generateDeleteJob(SyncOpPtr syncOp, bool &ignored, bool &bypassProgressComplete) {
    bypassProgressComplete = false;

    // 1. If omit-flag is False, delete the file or directory on replicaY, because the objects till exists there
    std::shared_ptr<SyncJob> job = nullptr;
    SyncPath relativeLocalFilePath = syncOp->nodePath(ReplicaSide::Local);
    SyncPath absoluteLocalFilePath = _syncPal->localPath() / relativeLocalFilePath;
    bool isDehydratedPlaceholder = false;
    if (syncOp->targetSide() == ReplicaSide::Local) {
        if (_syncPal->vfsMode() != VirtualFileMode::Off && syncOp->localNode()->type() == NodeType::File) {
            VfsStatus vfsStatus;
            if (ExitInfo exitInfo = _syncPal->vfs()->status(absoluteLocalFilePath, vfsStatus); !exitInfo) {
                LOGW_SYNCPAL_WARN(
                        _logger, L"Error in vfsStatus: " << Utility::formatSyncPath(absoluteLocalFilePath) << L" : " << exitInfo);
                return exitInfo;
            }
            isDehydratedPlaceholder = vfsStatus.isPlaceholder && !vfsStatus.isHydrated && !vfsStatus.isSyncing;
        }

        if (syncOp->isDehydratedPlaceholder() && !isDehydratedPlaceholder) {
            LOGW_SYNCPAL_INFO(_logger,
                              L"Placeholder is not dehydrated anymore for " << Utility::formatSyncPath(absoluteLocalFilePath));
            return ExitCode::DataError;
        }

        NodeId remoteNodeId = syncOp->affectedNode()->id().value_or("");
        if (remoteNodeId.empty()) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to retrieve node ID");
            return ExitCode::DataError;
        }
        job = std::make_shared<SyncLocalDeleteJob>(_syncPal, relativeLocalFilePath, isLiteSyncActivated(), remoteNodeId);
    } else {
        try {
            job = std::make_shared<DeleteJob>(_syncPal->driveDbId(), syncOp->correspondingNode()->id().value_or(""),
                                              syncOp->affectedNode()->id().value_or(""), absoluteLocalFilePath,
                                              syncOp->affectedNode()->type());
        } catch (std::exception const &e) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in DeleteJob::DeleteJob for driveDbId=" << _syncPal->driveDbId() << L" : "
                                                                                       << CommonUtility::s2ws(e.what()));
            return ExitCode::DataError;
        }
    }

    // If affected node has both create and delete events (node deleted and re-created with same name), then do not check
    job->setBypassCheck((syncOp->affectedNode()->hasChangeEvent(OperationType::Create) &&
                         syncOp->affectedNode()->hasChangeEvent(OperationType::Delete)) ||
                        syncOp->affectedNode()->isSharedFolder() ||
                        (syncOp->conflict().type() != ConflictType::None && isDehydratedPlaceholder));

    job->setScope(Scope::Sync);
    job->setAffectedFilePath(relativeLocalFilePath);
    job->runSynchronously();
    return handleFinishedJob(job, syncOp, relativeLocalFilePath, ignored, bypassProgressComplete);
}

bool ExecutorWorker::isValidDestination(const SyncOpPtr syncOp) {
    if (syncOp->targetSide() != ReplicaSide::Remote || syncOp->type() != OperationType::Create) return true;

    std::shared_ptr<Node> newCorrespondingParentNode = nullptr;
    if (affectedUpdateTree(syncOp)->rootNode() == syncOp->affectedNode()->parentNode()) {
        newCorrespondingParentNode = targetUpdateTree(syncOp)->rootNode();
    } else {
        newCorrespondingParentNode = correspondingNodeInOtherTree(syncOp->affectedNode()->parentNode());
    }

    if (!newCorrespondingParentNode || !newCorrespondingParentNode->id().has_value()) {
        LOGW_WARN(_logger, L"Failed to retrieve corresponding parent node for "
                                   << Utility::formatSyncPath(syncOp->affectedNode()->parentNode()->getPath()));
        return false;
    }

    if (newCorrespondingParentNode->isCommonDocumentsFolder() && syncOp->nodeType() != NodeType::Directory) {
        return false;
    }

    if (_syncPal->syncInfo().isAdvancedSync() && _syncPal->syncInfo().targetPath == Utility::commonDocumentsFolderPath() &&
        newCorrespondingParentNode->isRoot() && syncOp->nodeType() != NodeType::Directory) {
        return false;
    }

    if (newCorrespondingParentNode->isSharedFolder()) {
        return false;
    }

    if (_syncPal->syncInfo().isAdvancedSync() && _syncPal->syncInfo().targetPath == Utility::sharedFolderPath() &&
        newCorrespondingParentNode->isRoot()) {
        return false;
    }

    return true;
}


bool ExecutorWorker::enoughLocalSpace(SyncOpPtr syncOp) {
    if (syncOp->targetSide() != ReplicaSide::Local) {
        // This is not a download operation
        return true;
    }

    if (syncOp->affectedNode()->type() != NodeType::File) {
        return true;
    }

    int64_t newSize = syncOp->affectedNode()->size();
    if (syncOp->type() == OperationType::Edit) {
        // Keep only the difference between remote size and local size
        newSize -= syncOp->correspondingNode()->size();
    }

    const int64_t freeBytes = Utility::getFreeDiskSpace(_syncPal->localPath());
    if (freeBytes >= 0) {
        if (freeBytes < newSize + Utility::freeDiskSpaceLimit()) {
            LOGW_SYNCPAL_WARN(_logger, L"Disk almost full, only " << freeBytes << L"B available at "
                                                                  << Utility::formatSyncPath(_syncPal->localPath())
                                                                  << L". Synchronization canceled.");
            return false;
        }
    } else {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Could not determine free space available at " << Utility::formatSyncPath(_syncPal->localPath()));
    }
    return true;
}

ExitInfo ExecutorWorker::waitForAllJobsToFinish() {
    while (!_ongoingJobs.empty()) {
        if (stopAsked()) {
            cancelAllOngoingJobs();
            break;
        }

        if (ExitInfo exitInfo = deleteFinishedAsyncJobs(); !exitInfo) {
            cancelAllOngoingJobs();
            return exitInfo;
        }
        Utility::msleep(LOOP_EXEC_SLEEP_PERIOD);
    }
    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::deleteFinishedAsyncJobs() {
    ExitInfo exitInfo = ExitCode::Ok;
    while (!_terminatedJobs.empty()) {
        std::scoped_lock lock(_terminatedJobs);
        // Delete all terminated jobs
        if (exitInfo && _ongoingJobs.find(_terminatedJobs.front()) != _ongoingJobs.end()) {
            auto onGoingJobIt = _ongoingJobs.find(_terminatedJobs.front());
            if (onGoingJobIt == _ongoingJobs.end()) {
                LOGW_SYNCPAL_WARN(_logger, L"Terminated job not found");
                _terminatedJobs.pop();
                continue;
            }

            std::shared_ptr<SyncJob> job = onGoingJobIt->second;

            auto jobToSyncOpIt = _jobToSyncOpMap.find(job->jobId());
            if (jobToSyncOpIt == _jobToSyncOpMap.end()) {
                LOGW_SYNCPAL_WARN(_logger, L"Sync Operation not found");
                _ongoingJobs.erase(job->jobId());
                _terminatedJobs.pop();
                continue;
            }

            SyncOpPtr syncOp = jobToSyncOpIt->second;
            SyncPath relativeLocalPath = syncOp->nodePath(ReplicaSide::Local);
            bool ignored = false;
            bool bypassProgressComplete = false;
            exitInfo = handleFinishedJob(job, syncOp, relativeLocalPath, ignored, bypassProgressComplete);
            if (exitInfo) {
                if (!ignored && exitInfo.cause() == ExitCause::OperationCanceled) {
                    setProgressComplete(syncOp, SyncFileStatus::Error);
                    exitInfo = ExitCode::Ok;
                } else {
                    if (ignored) {
                        setProgressComplete(syncOp, SyncFileStatus::Ignored);
                    } else if (syncOp->type() == OperationType::Create && syncOp->targetSide() == ReplicaSide::Remote) {
                        std::shared_ptr<UploadJob> uploadJob = std::dynamic_pointer_cast<UploadJob>(job);
                        NodeId newRemoteNodeId;
                        if (uploadJob) newRemoteNodeId = uploadJob->nodeId();
                        setProgressComplete(syncOp, SyncFileStatus::Success, newRemoteNodeId);
                    } else {
                        setProgressComplete(syncOp, SyncFileStatus::Success);
                    }
                }
            } else {
                increaseErrorCount(syncOp, exitInfo);
            }

            // Delete job
            _ongoingJobs.erase(_terminatedJobs.front());
        }
        _terminatedJobs.pop();
    }
    return exitInfo;
}

ExitInfo ExecutorWorker::handleManagedBackError(const ExitInfo &jobExitInfo, const SyncOpPtr syncOp, const bool invalidName) {
    if (jobExitInfo.cause() == ExitCause::QuotaExceeded) {
        _syncPal->pause();
    } else if (jobExitInfo.cause() == ExitCause::NotFound) {
        // The file might have been already deleted, only increase error counter in this case.
        increaseErrorCount(syncOp, jobExitInfo);
    } else {
        // The item should be temporarily blacklisted
        _syncPal->blacklistTemporarily(syncOp->affectedNode()->id().value_or(""), syncOp->affectedNode()->getPath(),
                                       otherSide(syncOp->targetSide()));
    }

    // Clear update tree
    if (!deleteOpNodes(syncOp)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
        return ExitCode::DataError;
    }

    NodeId localNodeId;
    NodeId remoteNodeId;
    getNodeIdsFromOp(syncOp, localNodeId, remoteNodeId);

    Error error;
    if (invalidName) {
        error = Error(_syncPal->syncDbId(), localNodeId, remoteNodeId, syncOp->affectedNode()->type(), syncOp->affectedFilePath(),
                      ConflictType::None, InconsistencyType::ForbiddenChar);
    }

    if (jobExitInfo.cause() == ExitCause::InvalidLinkTarget) {
        error = Error(_syncPal->syncDbId(), localNodeId, remoteNodeId, syncOp->affectedNode()->type(), syncOp->affectedFilePath(),
                      ConflictType::None, InconsistencyType::None, CancelType::InvalidLinkTarget);
    } else if (jobExitInfo.cause() != ExitCause::NotFound) {
        error = Error(_syncPal->syncDbId(), localNodeId, remoteNodeId, syncOp->affectedNode()->type(), syncOp->affectedFilePath(),
                      ConflictType::None, InconsistencyType::None, CancelType::None, "", jobExitInfo.code(), jobExitInfo.cause());
    }
    _syncPal->addError(error);

    return {ExitCode::Ok, ExitCause::OperationCanceled};
}

namespace details {
bool isManagedBackError(const ExitCause exitCause) {
    static const std::set<ExitCause> managedExitCauses = {ExitCause::InvalidName,      ExitCause::ApiErr,
                                                          ExitCause::FileTooBig,       ExitCause::NotFound,
                                                          ExitCause::QuotaExceeded,    ExitCause::UploadNotTerminated,
                                                          ExitCause::InvalidLinkTarget};

    return managedExitCauses.contains(exitCause);
}
} // namespace details

ExitInfo ExecutorWorker::handleFinishedJob(std::shared_ptr<SyncJob> job, SyncOpPtr syncOp, const SyncPath &relativeLocalPath,
                                           bool &ignored, bool &bypassProgressComplete) {
    ignored = false;
    bypassProgressComplete = false;

    NodeId localNodeId;
    NodeId remoteNodeId;
    getNodeIdsFromOp(syncOp, localNodeId, remoteNodeId);

    auto networkJob(std::dynamic_pointer_cast<AbstractNetworkJob>(job));
    if (job->exitInfo().code() == ExitCode::BackError && details::isManagedBackError(job->exitInfo().cause())) {
        return handleManagedBackError(job->exitInfo(), syncOp, job->exitInfo().cause() == ExitCause::InvalidName);
    }

    if (job->exitInfo().code() != ExitCode::Ok) {
        if (networkJob && job->exitInfo().code() == ExitCode::RateLimited) {
            setPauseDuration(networkJob->sleepDuration());
        }

        if (networkJob &&
            (networkJob->getStatusCode() == Poco::Net::HTTPResponse::HTTP_FORBIDDEN ||
             networkJob->getStatusCode() == Poco::Net::HTTPResponse::HTTP_CONFLICT) &&
            job->exitInfo() != ExitInfo(ExitCode::BackError, ExitCause::FileLocked)) {
            if (ExitInfo exitInfo = handleForbiddenAction(syncOp, relativeLocalPath, ignored); !exitInfo) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in handleForbiddenAction for item: "
                                                   << Utility::formatSyncPath(relativeLocalPath) << L" " << exitInfo);
                return exitInfo;
            } else { // The error is managed and the execution can continue.
                LOGW_DEBUG(_logger, L"Error successfully managed: " << job->exitInfo() << L" on " << syncOp->type()
                                                                    << L" operation for "
                                                                    << Utility::formatSyncPath(relativeLocalPath));
                return {ExitCode::Ok, ExitCause::OperationCanceled};
            }
        } else if (const auto exitInfo = handleExecutorError(syncOp, job->exitInfo()); !exitInfo) {
            // Cancel all queued jobs
            LOGW_SYNCPAL_WARN(_logger, L"Cancelling jobs. " << job->exitInfo());
            cancelAllOngoingJobs();
            return exitInfo;
        } else { // The error is managed and the execution can continue.
            LOGW_DEBUG(_logger, L"Error successfully managed: " << job->exitInfo() << L" on " << syncOp->type()
                                                                << L" operation for "
                                                                << Utility::formatSyncPath(relativeLocalPath));
            return {ExitCode::Ok, ExitCause::OperationCanceled};
        }
    } else {
        // Propagate changes to DB and update trees
        std::shared_ptr<Node> newNode;
        if (ExitInfo exitInfo = propagateChangeToDbAndTree(syncOp, job, newNode); !exitInfo) {
            cancelAllOngoingJobs();
            return exitInfo;
        }

        bypassProgressComplete = syncOp->affectedNode()->hasChangeEvent(OperationType::Create) &&
                                 syncOp->affectedNode()->hasChangeEvent(OperationType::Delete);

        // update vfs status
        VfsStatus vfsStatus;
        SyncPath absoluteDestLocalFilePath = _syncPal->localPath() / relativeLocalPath;
        if (ExitInfo exitInfo = _syncPal->vfs()->status(absoluteDestLocalFilePath, vfsStatus); !exitInfo) {
            LOGW_SYNCPAL_WARN(
                    _logger, L"Error in vfsStatus : " << Utility::formatSyncPath(absoluteDestLocalFilePath) << L": " << exitInfo);
            return ExitCode::Ok; // Do not return error, as the job has finished successfully
        }

        bool isSyncing = !_syncPal->isLocalItemInSyncWithDb(absoluteDestLocalFilePath);
        vfsStatus.isSyncing = isSyncing;
        vfsStatus.progress = isSyncing ? vfsStatus.progress : 100;
        if (ExitInfo exitInfo = _syncPal->vfs()->forceStatus(absoluteDestLocalFilePath, vfsStatus); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Error in vfsForceStatus : " << Utility::formatSyncPath(absoluteDestLocalFilePath)
                                                                     << L": " << exitInfo);
            return ExitCode::Ok; // Do not return error, as the job has finished successfully
        }
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::handleForbiddenAction(SyncOpPtr syncOp, const SyncPath &relativeLocalPath, bool &ignored) {
    ignored = false;
    const SyncPath absoluteLocalFilePath = _syncPal->localPath() / relativeLocalPath;

    // Cancel dependent operations before detaching their nodes from the update trees.
    if (const auto exitInfo = removeDependentOps(syncOp); !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in ExecutorWorker::removeDependentOps for item: "
                                           << Utility::formatSyncPath(relativeLocalPath) << L" " << exitInfo);
        return exitInfo;
    }

    bool removeFromDb = true;
    CancelType cancelType = CancelType::None;
    switch (syncOp->type()) {
        case OperationType::Create: {
            // Just ignore the item
            cancelType = CancelType::Create;
            ignored = true;
            removeFromDb = false;

            LOGW_SYNCPAL_DEBUG(_logger, L"blacklisting item " << Utility::formatSyncPath(relativeLocalPath));
            _syncPal->blacklistTemporarily(syncOp->affectedNode()->id().value_or(""), relativeLocalPath,
                                           syncOp->affectedNode()->side());

            // Clear update tree
            if (!deleteOpNodes(syncOp)) {
                LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
                return ExitCode::DataError;
            }
            break;
        }
        case OperationType::Move: {
            if (const auto exitInfo = handleForbiddenMove(syncOp, relativeLocalPath, removeFromDb); !exitInfo) {
                return exitInfo;
            }
            cancelType = CancelType::Move;
            break;
        }
        case OperationType::Edit: {
            // Rename the file so as not to lose any information
            SyncPath newSyncPath;
            if (const auto exitInfo = PlatformInconsistencyCheckerUtility::renameLocalFile(
                        _syncPal->localPath(), absoluteLocalFilePath, PlatformInconsistencyCheckerUtility::SuffixType::Conflict,
                        &newSyncPath);
                !exitInfo) {
                return exitInfo;
            }

            // Exclude file from sync
            if (!_syncPal->vfs()->fileStatusChanged(newSyncPath, SyncFileStatus::Ignored)) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in SyncPal::vfsFileStatusChanged: " << Utility::formatSyncPath(newSyncPath));
            }

            cancelType = CancelType::Edit;
            break;
        }
        case OperationType::Delete: {
            cancelType = CancelType::Delete;
            break;
        }
        default: {
            break;
        }
    }

    if (SyncFileItem syncItem; _syncPal->getSyncFileItem(relativeLocalPath, syncItem)) {
        const Error err(_syncPal->syncDbId(), syncItem.localNodeId().value_or(""), syncItem.remoteNodeId().value_or(""),
                        syncItem.type(), syncItem.path(), syncItem.conflict(), syncItem.inconsistency(), cancelType,
                        syncOp->affectedNode()->hasChangeEvent(OperationType::Move) ? relativeLocalPath : "");
        _syncPal->addError(err);
    }

    if (removeFromDb) {
        //  Remove the node from DB and tree so it will be re-created at its
        //  original location on next sync
        _syncPal->setRestart(true);
        if (const auto exitInfo = propagateDeleteToDbAndTree(syncOp); !exitInfo) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to propagate changes in DB or update tree for "
                                               << Utility::formatSyncName(syncOp->affectedNode()->name()));
            return exitInfo;
        }
    }
    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::handleForbiddenMove(SyncOpPtr syncOp, const SyncPath &relativeLocalPath, bool &removeFromDb) {
    const SyncPath absoluteLocalFilePath = _syncPal->localPath() / relativeLocalPath;

    if (syncOp->affectedNode()->type() == NodeType::File &&
        _syncPal->isLocalItemInSyncWithDb(absoluteLocalFilePath, SyncPal::InSyncWithDbOption::IgnoreMove)) {
        const NodeId remoteNodeId = syncOp->correspondingNode()->id().value_or("");
        if (remoteNodeId.empty()) {
            LOGW_SYNCPAL_WARN(_logger, L"Failed to retrieve node ID for " << Utility::formatSyncPath(relativeLocalPath));
            return ExitCode::DataError;
        }

        SyncLocalDeleteJob deleteJob(_syncPal, relativeLocalPath, isLiteSyncActivated(), remoteNodeId);
        deleteJob.setBypassCheck(true);
        deleteJob.runSynchronously();
        return ExitCode::Ok;
    }

    const SyncPath originePath = _syncPal->localPath() / syncOp->affectedNode()->moveOriginInfos().path();
    LocalMoveJob moveJob(_syncPal->localPath(), absoluteLocalFilePath, originePath);
    removeFromDb = false;

    ExitInfo exitInfo = moveJob.runSynchronously();
    if (exitInfo.code() == ExitCode::Ok) {
        _syncPal->setRestart(true);
        if (const auto removeDependentOpsExitInfo = removeDependentOps(syncOp); !removeDependentOpsExitInfo) {
            LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::removeDependentOps");
            return removeDependentOpsExitInfo;
        }
        if (!deleteOpNodes(syncOp)) {
            LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
            return ExitCode::DataError;
        }
        return ExitCode::Ok;
    }

    LOGW_SYNCPAL_WARN(_logger, L"Failed to move file back to its original location: "
                                       << Utility::formatSyncPath(relativeLocalPath) << L" " << exitInfo);

    removeFromDb = true;
    FileRescuer fileRescuer(_syncPal);
    if (const auto fileRescuerExitInfo = fileRescuer.rescueItem(relativeLocalPath, syncOp->affectedNode()->type());
        !fileRescuerExitInfo) {
        LOGW_SYNCPAL_WARN(
                _logger, L"Failed to rescue item: " << Utility::formatSyncPath(relativeLocalPath) << L" " << fileRescuerExitInfo);
        return fileRescuerExitInfo;
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::propagateConflictToDbAndTree(SyncOpPtr syncOp, bool &propagateChange) {
    propagateChange = true;

    switch (syncOp->conflict().type()) {
        case ConflictType::EditEdit: // Edit conflict pattern
        case ConflictType::CreateCreate: // Name clash conflict pattern
        case ConflictType::MoveCreate: // Name clash conflict pattern
        case ConflictType::MoveMoveDest: // Name clash conflict pattern
        case ConflictType::MoveMoveSource: // Name clash conflict pattern
        {
            bool removeFromDB = true;
            if (syncOp->conflict().type() == ConflictType::CreateCreate) {
                // A new node is not in DB yet, so we don't need to remove it
                removeFromDB = false;
            } else if (syncOp->conflict().type() == ConflictType::MoveMoveSource) {
                // If the item is a dehydrated file, the local placeholder has been deleted, so we should remove the node from
                // DB In other cases, the local Move has been canceled, so we should not remove the node from DB
                removeFromDB = syncOp->isDehydratedPlaceholder();
            }

            if (removeFromDB) {
                if (const ExitInfo exitInfo = deleteFromDb(syncOp->conflict().localNode()); !exitInfo) {
                    if (exitInfo.code() == ExitCode::DataError && exitInfo.cause() == ExitCause::DbEntryNotFound) {
                        // The node was not found in DB, this is ok since we wanted to remove it anyway
                        LOGW_SYNCPAL_INFO(_logger,
                                          L"Node `" << Utility::formatSyncName(syncOp->conflict().localNode()->name())
                                                    << L" not found in DB. This is ok since we wanted to remove it anyway.");
                    } else {
                        // Remove local node from DB failed!
                        LOGW_SYNCPAL_WARN(_logger, L"deleteFromDb failed for "
                                                           << Utility::formatSyncName(syncOp->conflict().localNode()->name()));
                        propagateChange = false;
                        return exitInfo;
                    }
                }
            }

            // Remove node from update tree
            if (!_syncPal->updateTree(ReplicaSide::Local)->deleteNode(syncOp->conflict().localNode())) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTree::deleteNode: node "
                                                   << Utility::formatSyncName(syncOp->conflict().localNode()->name()));
            }

            if (!_syncPal->updateTree(ReplicaSide::Remote)->deleteNode(syncOp->conflict().remoteNode())) {
                LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTree::deleteNode: node "
                                                   << Utility::formatSyncName(syncOp->conflict().remoteNode()->name()));
            }

            propagateChange = false;
            break;
        }
        case ConflictType::EditDelete: // Delete conflict pattern
        {
            if (syncOp->type() == OperationType::Delete) {
                // Just apply normal behavior for delete operations
                break;
            }

            // Do nothing about the move operation since the nodes will be
            // removed from DB anyway
            propagateChange = false;
            break;
        }
        case ConflictType::CreateParentDelete: // Indirect conflict pattern
        case ConflictType::MoveDelete: // Delete conflict pattern
        case ConflictType::MoveParentDelete: // Indirect conflict pattern
        case ConflictType::MoveMoveCycle: // Name clash conflict pattern
        case ConflictType::None:
        default:
            // Just apply normal behavior
            break;
    }
    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::propagateChangeToDbAndTree(SyncOpPtr syncOp, std::shared_ptr<SyncJob> job, std::shared_ptr<Node> &node) {
    if (syncOp->hasConflict()) {
        bool propagateChange = true;
        ExitInfo exitInfo = propagateConflictToDbAndTree(syncOp, propagateChange);
        if (!propagateChange || !exitInfo) {
            return exitInfo;
        }
    }

    switch (syncOp->type()) {
        case OperationType::Create:
        case OperationType::Edit: {
            NodeId nodeId;
            SyncTime newCreationTime = 0;
            SyncTime newModificationTime = 0;
            int64_t newSize = -1;
            if (std::dynamic_pointer_cast<DownloadJob>(job)) {
                auto downloadJob(std::dynamic_pointer_cast<DownloadJob>(job));
                nodeId = downloadJob->localNodeId();
                newCreationTime = downloadJob->creationTime();
                newModificationTime = downloadJob->modificationTime();
                newSize = downloadJob->size();
            } else if (std::dynamic_pointer_cast<LocalCreateDirJob>(job)) {
                auto localCreateDirJob(std::dynamic_pointer_cast<LocalCreateDirJob>(job));
                nodeId = localCreateDirJob->nodeId();
                newCreationTime = localCreateDirJob->creationTime();
                newModificationTime = localCreateDirJob->modtime();
            } else if (std::dynamic_pointer_cast<UploadJob>(job)) {
                auto uploadJob(std::dynamic_pointer_cast<UploadJob>(job));
                nodeId = uploadJob->nodeId();
                newCreationTime = uploadJob->creationTime();
                newModificationTime = uploadJob->modificationTime();
                newSize = uploadJob->size();
            } else if (std::dynamic_pointer_cast<DriveUploadSession>(job)) {
                auto uploadSessionJob(std::dynamic_pointer_cast<DriveUploadSession>(job));
                nodeId = uploadSessionJob->nodeId();
                newCreationTime = uploadSessionJob->creationTime();
                newModificationTime = uploadSessionJob->modificationTime();
                newSize = uploadSessionJob->size();
            } else if (std::dynamic_pointer_cast<CreateDirJob>(job)) {
                auto castJob(std::dynamic_pointer_cast<CreateDirJob>(job));
                nodeId = castJob->nodeId();
                newCreationTime = syncOp->affectedNode()->createdAt().value_or(0);
                newModificationTime = castJob->modtime();
            } else {
                LOGW_SYNCPAL_WARN(_logger, L"Failed to cast upload job " << job->jobId());
                return ExitCode::SystemError;
            }

            if (syncOp->type() == OperationType::Create) {
                return propagateCreateToDbAndTree(syncOp, nodeId, newCreationTime, newModificationTime, node, newSize);
            } else {
                return propagateEditToDbAndTree(syncOp, nodeId, newCreationTime, newModificationTime, node, newSize);
            }
        }
        case OperationType::Move: {
            return propagateMoveToDbAndTree(syncOp);
        }
        case OperationType::Delete: {
            return propagateDeleteToDbAndTree(syncOp);
        }
        default: {
            LOGW_SYNCPAL_WARN(_logger, L"Unknown operation type " << syncOp->type() << L" on file "
                                                                  << Utility::formatSyncName(syncOp->affectedNode()->name()));
            return ExitCode::SystemError;
        }
    }
    return ExitCode::LogicError;
}

ExitInfo ExecutorWorker::propagateCreateToDbAndTree(SyncOpPtr syncOp, const NodeId &newNodeId,
                                                    std::optional<SyncTime> newCreationTime,
                                                    std::optional<SyncTime> newLastModificationTime, std::shared_ptr<Node> &node,
                                                    const int64_t newSize) {
    std::shared_ptr<Node> newCorrespondingParentNode = nullptr;
    if (affectedUpdateTree(syncOp)->rootNode() == syncOp->affectedNode()->parentNode()) {
        newCorrespondingParentNode = targetUpdateTree(syncOp)->rootNode();
    } else {
        newCorrespondingParentNode = correspondingNodeInOtherTree(syncOp->affectedNode()->parentNode());
    }

    if (!newCorrespondingParentNode) {
        LOG_SYNCPAL_WARN(_logger, "Corresponding parent node not found");
        return ExitCode::DataError;
    }

    // 2. Insert a new entry into the database, to avoid that the object is
    // detected again by compute_ops() on the next sync iteration.
    const int64_t size = newSize > -1 ? newSize : syncOp->affectedNode()->size();
    std::string localId = syncOp->targetSide() == ReplicaSide::Local ? newNodeId : (syncOp->affectedNode()->id().value_or(""));
    std::string remoteId = syncOp->targetSide() == ReplicaSide::Local ? (syncOp->affectedNode()->id().value_or("")) : newNodeId;
    SyncName localName = syncOp->targetSide() == ReplicaSide::Local ? syncOp->newName() : syncOp->nodeName(ReplicaSide::Local);
    SyncName remoteName = syncOp->targetSide() == ReplicaSide::Remote ? syncOp->newName() : syncOp->nodeName(ReplicaSide::Remote);

    if (localId.empty() || remoteId.empty()) {
        LOGW_SYNCPAL_WARN(_logger, L"Empty " << (localId.empty() ? L"local" : L"remote") << L" id for item "
                                             << Utility::formatSyncName(syncOp->affectedNode()->name()));
        return ExitCode::DataError;
    }

    DbNode dbNode(0, newCorrespondingParentNode->idb(), localName, remoteName, localId, remoteId, newCreationTime,
                  newLastModificationTime, newLastModificationTime, syncOp->affectedNode()->type(), size,
                  "" // TODO : change it once we start using content checksum
                  ,
                  syncOp->omit() ? SyncFileStatus::Success : SyncFileStatus::Unknown);

    if (ParametersCache::isExtendedLogEnabled()) {
        LOGW_SYNCPAL_DEBUG(_logger,
                           L"Inserting in DB: "
                                   << L" localName=" << Utility::quotedSyncName(localName) << L" / remoteName="
                                   << Utility::quotedSyncName(remoteName) << L" / DB ID=" << dbNode.nodeId() << L" / localId="
                                   << CommonUtility::s2ws(localId) << L" / remoteId=" << CommonUtility::s2ws(remoteId)
                                   << L" / parent DB ID=" << newCorrespondingParentNode->idb().value_or(-1) << L" / createdAt="
                                   << newCreationTime.value_or(-1) << L" / lastModTime=" << newLastModificationTime.value_or(-1)
                                   << L" / type=" << syncOp->affectedNode()->type() << L" / size=" << size);
    }

    if (dbNode.nameLocal().empty() || dbNode.nameRemote().empty() || !dbNode.nodeIdLocal().has_value() ||
        !dbNode.nodeIdRemote().has_value() || !dbNode.created().has_value() || !dbNode.lastModifiedLocal().has_value() ||
        !dbNode.lastModifiedRemote().has_value() || dbNode.type() == NodeType::Unknown) {
        LOG_SYNCPAL_ERROR(_logger, "Error inserting new node in DB!!!");
        assert(false);
    }

    DbNodeId newDbNodeId;
    bool constraintError = false;
    if (!_syncPal->syncDb()->insertNode(dbNode, newDbNodeId, constraintError)) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to insert node into DB:" << L" DB ID=" << dbNode.nodeId() << L", local ID: "
                                                                     << CommonUtility::s2ws(localId) << L", remote ID: "
                                                                     << CommonUtility::s2ws(remoteId) << L", local name: "
                                                                     << Utility::quotedSyncName(localName) << L", remote name: "
                                                                     << Utility::quotedSyncName(remoteName) << L", parent DB ID: "
                                                                     << (newCorrespondingParentNode->idb().value_or(-1)));

        if (!constraintError) {
            return {ExitCode::DbError, ExitCause::DbAccessError};
        }

        // Manage DELETE events not reported by the folder watcher
        // Some apps save files with DELETE + CREATE operations, but sometimes,
        // the DELETE operation is not reported
        // => The local snapshot will contain 2 nodes with the same remote id
        // => A unique constraint error on the remote node id will occur when
        // inserting the new node in DB
        DbNodeId dbNodeId;
        bool found = false;
        if (!_syncPal->syncDb()->dbId(ReplicaSide::Remote, remoteId, dbNodeId, found)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::dbId");
            return {ExitCode::DbError, ExitCause::DbAccessError};
        }
        if (found) {
            // Delete old node
            if (!_syncPal->syncDb()->deleteNode(dbNodeId, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::deleteNode");
                return {ExitCode::DbError, ExitCause::DbAccessError};
            }
        }

        // Create new node
        if (!_syncPal->syncDb()->insertNode(dbNode, newDbNodeId, constraintError)) {
            LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::insertNode");
            return {constraintError ? ExitCode::DataError : ExitCode::DbError, ExitCause::DbAccessError};
        }

        // The snapshot must be invalidated before the next sync
        _snapshotToInvalidate = true;
    }

    // 3. Update the update tree structures to ensure that follow-up operations
    // can execute correctly, as they are based on the information in these
    // structures.
    if (syncOp->omit()) {
        // Update existing nodes
        syncOp->affectedNode()->setIdb(newDbNodeId);
        syncOp->correspondingNode()->setIdb(newDbNodeId);
        node = syncOp->correspondingNode();
    } else {
        // insert new node
        node = std::make_shared<Node>(
                newDbNodeId, syncOp->targetSide() == ReplicaSide::Local ? ReplicaSide::Local : ReplicaSide::Remote, remoteName,
                syncOp->affectedNode()->type(), OperationType::None, newNodeId, newCreationTime, newLastModificationTime, size);

        if (node == nullptr) {
            std::cout << "Failed to allocate memory" << std::endl;
            LOG_SYNCPAL_ERROR(_logger, "Failed to allocate memory");
            return {ExitCode::SystemError, ExitCause::NotEnoughMemory};
        }

        if (!node->moveTo(newCorrespondingParentNode)) {
            LOGW_SYNCPAL_WARN(_logger,
                              L"Error in Node::moveTo: " << Node::formatNodeWithParent(node, newCorrespondingParentNode));
            return ExitCode::DataError;
        }

        std::shared_ptr<UpdateTree> updateTree = targetUpdateTree(syncOp);
        updateTree->insertNode(node);

        // Affected node does not have a valid DB ID yet, update it
        syncOp->affectedNode()->setIdb(newDbNodeId);
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::propagateEditToDbAndTree(SyncOpPtr syncOp, const NodeId &newNodeId,
                                                  std::optional<SyncTime> newCreationTime,
                                                  std::optional<SyncTime> newLastModificationTime, std::shared_ptr<Node> &node,
                                                  const int64_t newSize) {
    DbNode dbNode;
    bool found = false;
    if (!_syncPal->syncDb()->node(*syncOp->correspondingNode()->idb(), dbNode, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::node");
        return {ExitCode::DbError, ExitCause::DbAccessError};
    }
    if (!found) {
        LOG_SYNCPAL_DEBUG(_logger, "Failed to retrieve node for dbId=" << *syncOp->correspondingNode()->idb());
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    // 2. Update the database entry, to avoid detecting the edit operation again.
    std::string localId = syncOp->targetSide() == ReplicaSide::Local ? newNodeId : syncOp->affectedNode()->id().value_or("");
    std::string remoteId = syncOp->targetSide() == ReplicaSide::Local ? syncOp->affectedNode()->id().value_or("") : newNodeId;
    const SyncName localName = syncOp->nodeName(ReplicaSide::Local);
    const SyncName remoteName = syncOp->nodeName(ReplicaSide::Remote);

    if (localId.empty() || remoteId.empty()) {
        LOGW_SYNCPAL_WARN(_logger, L"Empty " << (localId.empty() ? L"local" : L"remote") << L" id for item "
                                             << Utility::formatSyncName(syncOp->affectedNode()->name()));
        return ExitCode::DataError;
    }

    // In case of Delete+Create, the encoding might have changed. Therefor, we update the name anyway.
    const int64_t size = newSize > -1 ? newSize : syncOp->affectedNode()->size();
    dbNode.setNameLocal(localName);
    dbNode.setNameRemote(remoteName);

    dbNode.setNodeIdLocal(localId);
    dbNode.setNodeIdRemote(remoteId);
    dbNode.setCreated(newCreationTime);
    dbNode.setLastModifiedLocal(newLastModificationTime);
    dbNode.setLastModifiedRemote(newLastModificationTime);
    dbNode.setSize(size);
    dbNode.setChecksum(""); // TODO : change it once we start using content checksum
    if (syncOp->omit()) {
        dbNode.setStatus(SyncFileStatus::Success);
    }

    if (ParametersCache::isExtendedLogEnabled()) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Updating DB: " << L" / localName=" << Utility::quotedSyncName(localName)
                                                     << L" / remoteName=" << Utility::quotedSyncName(remoteName) << L" / DB ID="
                                                     << dbNode.nodeId() << L" / localId=" << CommonUtility::s2ws(localId)
                                                     << L" / remoteId=" << CommonUtility::s2ws(remoteId) << L" / parent DB ID="
                                                     << dbNode.parentNodeId().value_or(-1) << L" / createdAt="
                                                     << newCreationTime.value_or(-1) << L" / lastModTime="
                                                     << newLastModificationTime.value_or(-1) << L" / type="
                                                     << syncOp->affectedNode()->type() << L" / size=" << size);
    }

    if (!_syncPal->syncDb()->updateNode(dbNode, found)) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to update node into DB: "
                                           << L" DB ID=" << dbNode.nodeId() << L", local ID: " << CommonUtility::s2ws(localId)
                                           << L", remote ID: " << CommonUtility::s2ws(remoteId) << L", local name: "
                                           << Utility::quotedSyncName(localName) << L", remote name: "
                                           << Utility::quotedSyncName(remoteName) << L", parent DB ID: "
                                           << dbNode.parentNodeId().value_or(-1));
        return {ExitCode::DbError, ExitCause::DbAccessError};
    }
    if (!found) {
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    // 3. If the omit flag is `false`, update the updatetreeY structure to ensure
    // that follow-up operations can execute correctly, as they are based on the
    // information in this structure
    if (!syncOp->omit()) {
        // ID might have changed in the case of a delete+create
        if (!_syncPal->updateTree(syncOp->targetSide())
                     ->updateNodeId(syncOp->correspondingNode(),
                                    syncOp->targetSide() == ReplicaSide::Local ? localId : remoteId)) {
            LOG_SYNCPAL_WARN(_logger, "Error in UpdateTreeWorker::updateNodeId");
            return ExitCode::DataError;
        }
        syncOp->correspondingNode()->setCreatedAt(newCreationTime);
        syncOp->correspondingNode()->setModificationTime(newLastModificationTime);
        syncOp->correspondingNode()->setSize(size);
    }
    node = syncOp->correspondingNode();

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::propagateMoveToDbAndTree(SyncOpPtr syncOp) {
    std::shared_ptr<Node> correspondingNode =
            syncOp->correspondingNode() ? syncOp->correspondingNode() : syncOp->affectedNode(); // No corresponding node => rename

    if (!correspondingNode || !correspondingNode->idb().has_value()) {
        LOG_SYNCPAL_WARN(_logger, "Invalid corresponding node");
        return ExitCode::DataError;
    }

    DbNode dbNode;
    bool found = false;
    if (!_syncPal->syncDb()->node(*correspondingNode->idb(), dbNode, found)) {
        LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::node");
        return {ExitCode::DbError, ExitCause::DbAccessError};
    }
    if (!found) {
        LOG_SYNCPAL_DEBUG(_logger, "Failed to retrieve node for dbId=" << *correspondingNode->idb());
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    // 2. Update the database entry, to avoid detecting the move operation again.
    std::shared_ptr<Node> parentNode =
            syncOp->newParentNode()
                    ? syncOp->newParentNode()
                    : (syncOp->correspondingNode() ? correspondingNodeInOtherTree(syncOp->affectedNode()->parentNode())
                                                   : correspondingNode->parentNode());
    if (!parentNode) {
        LOGW_SYNCPAL_DEBUG(
                _logger, L"Failed to get corresponding parent node: " << Utility::formatSyncName(syncOp->affectedNode()->name()));
        return ExitCode::DataError;
    }

    std::string localId = syncOp->targetSide() == ReplicaSide::Local ? correspondingNode->id().value_or("")
                                                                     : syncOp->affectedNode()->id().value_or("");
    std::string remoteId = syncOp->targetSide() == ReplicaSide::Local ? syncOp->affectedNode()->id().value_or("")
                                                                      : correspondingNode->id().value_or("");
    if (localId.empty() || remoteId.empty()) {
        LOGW_SYNCPAL_WARN(_logger, L"Empty " << (localId.empty() ? L"local" : L"remote") << L" id for item "
                                             << Utility::formatSyncName(syncOp->affectedNode()->name()));
        return ExitCode::DataError;
    }

    dbNode.setParentNodeId(parentNode->idb());
    dbNode.setNameLocal(syncOp->newName());
    dbNode.setNameRemote(syncOp->newName());
    if (syncOp->omit()) {
        dbNode.setStatus(SyncFileStatus::Success);
    }

    if (ParametersCache::isExtendedLogEnabled()) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Updating DB: " << L" localName=" << Utility::quotedSyncName(syncOp->newName())
                                                     << L" / remoteName=" << Utility::quotedSyncName(syncOp->newName())
                                                     << L" / DB ID=" << dbNode.nodeId() << L" / localId="
                                                     << CommonUtility::s2ws(localId) << L" / remoteId="
                                                     << CommonUtility::s2ws(remoteId) << L" / parent DB ID="
                                                     << dbNode.parentNodeId().value_or(-1) << L" / createdAt="
                                                     << syncOp->affectedNode()->createdAt().value_or(-1) << L" / lastModTime="
                                                     << syncOp->affectedNode()->modificationTime().value_or(-1) << L" / type="
                                                     << syncOp->affectedNode()->type());
    }

    if (!_syncPal->syncDb()->updateNode(dbNode, found)) {
        LOGW_SYNCPAL_WARN(_logger, L"Failed to update node into DB: "
                                           << L" DB ID=" << dbNode.nodeId() << L", local ID: " << CommonUtility::s2ws(localId)
                                           << L", remote ID: " << CommonUtility::s2ws(remoteId) << L", local name: "
                                           << Utility::quotedSyncName(syncOp->newName()) << L", remote name: "
                                           << Utility::quotedSyncName(syncOp->newName()) << L", parent DB ID: "
                                           << dbNode.parentNodeId().value_or(-1));
        return {ExitCode::DbError, ExitCause::DbAccessError};
    }
    if (!found) {
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    // 3. If the omit flag is False, update the updatetreeY structure to ensure
    // that follow-up operations can execute correctly, as they are based on the
    // information in this structure.
    if (!syncOp->omit()) {
        correspondingNode->setName(syncOp->newName());

        if (!correspondingNode->moveTo(parentNode)) {
            LOGW_SYNCPAL_WARN(_logger,
                              L"Error in Node::setParentNode: " << Node::formatNodeWithParent(correspondingNode, parentNode));
            return ExitCode::DataError;
        }
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::propagateDeleteToDbAndTree(SyncOpPtr syncOp) {
    // avoids that the object(s) are detected again by compute_ops() on the next
    // sync iteration
    if (const auto exitInfo = deleteFromDb(syncOp->correspondingNode()); !exitInfo) {
        return exitInfo;
    }

    // Clear update tree
    if (!deleteOpNodes(syncOp)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
        return ExitCode::DataError;
    }

    if (syncOp->affectedNode()->side() == ReplicaSide::Local && !syncOp->omit())
        _syncPal->incrementNbOfPropagatedLocalDeleteOps();

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::deleteFromDb(std::shared_ptr<Node> node) {
    if (!node->idb().has_value()) {
        LOGW_SYNCPAL_WARN(_logger, L"Node " << Utility::formatSyncName(node->name()) << L" does not have a DB ID");
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    // Remove item (and children by cascade) from DB
    bool found = false;
    if (!_syncPal->syncDb()->deleteNode(*node->idb(), found)) {
        LOG_SYNCPAL_WARN(_logger, "Failed to remove node " << *node->idb() << " from DB");
        return {ExitCode::DbError, ExitCause::DbAccessError};
    }
    if (!found) {
        LOG_SYNCPAL_WARN(_logger, "Node DB ID " << *node->idb() << " not found");
        return {ExitCode::DataError, ExitCause::DbEntryNotFound};
    }

    if (ParametersCache::isExtendedLogEnabled()) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Item " << Utility::formatSyncName(node->name()) << L" (DB ID=" << *node->idb()
                                             << L") removed from DB");
    }

    return ExitCode::Ok;
}

void ExecutorWorker::cancelAllOngoingJobs() {
    LOG_SYNCPAL_DEBUG(_logger, "Cancelling all queued executor jobs");

    const std::scoped_lock lock(_opListMutex);

    // First, abort all jobs that are not running yet to avoid starting them for
    // nothing
    std::list<std::shared_ptr<SyncJob>> remainingJobs;
    for (const auto &job: _ongoingJobs) {
        if (!job.second->isRunning()) {
            LOG_SYNCPAL_DEBUG(_logger, "Cancelling job: " << job.second->jobId());
            job.second->abort();
        } else {
            remainingJobs.push_back(job.second);
        }
    }

    // Then cancel jobs that are currently running
    for (const auto &job: remainingJobs) {
        LOG_SYNCPAL_DEBUG(_logger, "Cancelling job: " << job->jobId());
        job->abort();
    }
    _ongoingJobs.clear();
    _opList.clear();
    LOG_SYNCPAL_DEBUG(_logger, "All queued executor jobs cancelled.");
}

void ExecutorWorker::increaseErrorCount(const SyncOpPtr syncOp, const ExitInfo exitInfo /*= ExitInfo()*/) {
    if (exitInfo == ExitInfo(ExitCode::SystemError, ExitCause::SyncDirAccessError) ||
        exitInfo == ExitInfo(ExitCode::SystemError, ExitCause::SyncDirDiskMissing)) {
        return; // Ignore error if sync folder is not accessible.
    }

    if (syncOp->affectedNode() && syncOp->affectedNode()->id().has_value()) {
        _syncPal->increaseErrorCount(*syncOp->affectedNode()->id(), syncOp->affectedNode()->type(),
                                     syncOp->affectedNode()->getPath(), otherSide(syncOp->targetSide()), exitInfo);

        // Clear update tree
        if (!deleteOpNodes(syncOp)) {
            LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
        }
    }
}

ExitInfo ExecutorWorker::getFileSize(const SyncPath &path, uint64_t &size) {
    IoError ioError = IoError::Unknown;
    if (!IoHelper::getFileSize(path, size, ioError)) {
        LOGW_WARN(_logger, L"Error in IoHelper::getFileSize for " << Utility::formatIoError(path, ioError));
        return ExitCode::SystemError;
    }

    if (ioError == IoError::NoSuchFileOrDirectory) { // The synchronization will
                                                     // be re-started.
        LOGW_WARN(_logger, L"File doesn't exist: " << Utility::formatSyncPath(path));
        return {ExitCode::SystemError, ExitCause::NotFound};
    }

    if (ioError == IoError::AccessDenied) { // An action from the user is requested.
        LOGW_WARN(_logger, L"File search permission missing: " << Utility::formatSyncPath(path));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    assert(ioError == IoError::Success);
    if (ioError != IoError::Success) {
        LOGW_WARN(_logger, L"Unable to read file size for " << Utility::formatSyncPath(path));
        return ExitCode::SystemError;
    }

    return ExitCode::Ok;
}

bool ExecutorWorker::deleteOpNodes(const SyncOpPtr syncOp) {
    if (!affectedUpdateTree(syncOp)->deleteNode(syncOp->affectedNode())) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Error in UpdateTree::deleteNode: node " << Utility::formatSyncName(syncOp->affectedNode()->name()));
        return false;
    }

    if (syncOp->correspondingNode() && !targetUpdateTree(syncOp)->deleteNode(syncOp->correspondingNode())) {
        LOGW_SYNCPAL_WARN(_logger, L"Error in UpdateTree::deleteNode: node "
                                           << Utility::formatSyncName(syncOp->correspondingNode()->name()));
        return false;
    }

    return true;
}

ExitInfo ExecutorWorker::handleExecutorError(SyncOpPtr syncOp, const ExitInfo &opsExitInfo) {
    assert((syncOp && !opsExitInfo) && "syncOp is nullptr in ExecutorWorker::handleExecutorError");
    if (!syncOp) {
        LOG_SYNCPAL_WARN(_logger, "syncOp is nullptr in ExecutorWorker::handleExecutorError");
        return ExitCode::DataError;
    }
    if (opsExitInfo) {
        return opsExitInfo;
    }

    LOG_SYNCPAL_WARN(_logger, "Handling " << opsExitInfo << " in ExecutorWorker::handleExecutorError");

    if (opsExitInfo.cause() == ExitCause::NotFound || opsExitInfo.cause() == ExitCause::FileAccessError) {
        // Check that the root of the sync folder is still accessible
        bool exists = false;
        if (IoError ioError = IoError::Success;
            !IoHelper::checkIfPathExists(_syncPal->localPath(), exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
            LOGW_WARN(_logger,
                      L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(_syncPal->localPath(), ioError));
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
        if (!exists) {
            LOGW_DEBUG(_logger, L"Sync dir " << Utility::formatSyncPath(_syncPal->localPath()) << L" not accessible anymore");
            _snapshotToInvalidate = true; // The snapshot must be invalidated before the next sync
            return {ExitCode::SystemError, Utility::exitCauseFromInaccessibleSyncDirectory(_syncPal->localPath())};
        }
    }

    // Handle specific errors
    switch (static_cast<int32_t>(opsExitInfo)) {
        case static_cast<int32_t>(ExitInfo(ExitCode::BackError, ExitCause::FileLocked)):
        case static_cast<int32_t>(ExitInfo(ExitCode::SystemError, ExitCause::FileSystemNotSupported)):
        case static_cast<int32_t>(ExitInfo(ExitCode::SystemError, ExitCause::PathContainsSymlink)): {
            return handleOpsBlacklistRemoteFile(syncOp, opsExitInfo);
        }
        case static_cast<int32_t>(ExitInfo(ExitCode::SystemError, ExitCause::InvalidName)):
        case static_cast<int32_t>(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError)):
        case static_cast<int32_t>(ExitInfo(ExitCode::SystemError, ExitCause::HardlinkNotSupported)): {
            return handleOpsLocalFileAccessError(syncOp, opsExitInfo);
        }
        case static_cast<int32_t>(ExitInfo(ExitCode::SystemError, ExitCause::NotFound)): {
            return handleOpsFileNotFound(syncOp, opsExitInfo);
        }
        case static_cast<int32_t>(ExitInfo(ExitCode::BackError, ExitCause::FileExists)):
        case static_cast<int32_t>(ExitInfo(ExitCode::SystemError, ExitCause::FileExists)):
        case static_cast<int32_t>(ExitInfo(ExitCode::DataError, ExitCause::FileExists)): {
            return handleOpsAlreadyExistError(syncOp, opsExitInfo);
        }
        case static_cast<int32_t>(ExitInfo(ExitCode::SystemError, ExitCause::OperationCanceled)): {
            return ExitCode::Ok;
        }
        default: {
            break;
        }
    }
    LOG_SYNCPAL_WARN(_logger, "Unhandled error in ExecutorWorker::handleExecutorError: " << opsExitInfo);
    return opsExitInfo;
}

ExitInfo ExecutorWorker::handleOpsLocalFileAccessError(const SyncOpPtr syncOp, const ExitInfo &opsExitInfo) {
    // Remove the operations that depend on the failed item before the item is blacklisted: the pruning relies on the
    // ancestry of the update tree nodes, which SyncPal::handleAccessDeniedItem breaks when it detaches the blacklisted
    // subtrees.
    if (auto exitInfo = removeDependentOps(syncOp); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::removeDependentOps");
        return exitInfo;
    }

    // The IDs of the nodes detached from the update trees by handleAccessDeniedItem. The blacklist root can differ
    // from the failed item, e.g. when a parent directory denies the access and handleAccessDeniedItem escalates to
    // it: the operations queued on the whole detached subtrees must then be removed, not only those depending on the
    // failed item.
    BlacklistedSubtreeIds detachedIds;
    if (syncOp->targetSide() == ReplicaSide::Local && syncOp->type() == OperationType::Create) {
        // The item does not exist yet locally, we will only tmpBlacklist the remote item
        if (ExitInfo exitInfo =
                    _syncPal->handleAccessDeniedItem(syncOp->localCreationTargetPath(), false, opsExitInfo.cause(), detachedIds);
            !exitInfo) {
            return exitInfo;
        }
    } else {
        // Both local and remote item will be temporarily blacklisted
        const auto localNode = syncOp->targetSide() == ReplicaSide::Remote ? syncOp->affectedNode() : syncOp->correspondingNode();
        if (!localNode) return ExitCode::LogicError;

        if (ExitInfo exitInfo = _syncPal->handleAccessDeniedItem(localNode->getPath(), false, opsExitInfo.cause(), detachedIds);
            !exitInfo) {
            return exitInfo;
        }
    }
    _syncPal->setRestart(true);

    if (!detachedIds.localIds.empty() || !detachedIds.remoteIds.empty()) {
        if (auto exitInfo = removeDependentOps(syncOp, detachedIds); !exitInfo) {
            LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::removeDependentOps");
            return exitInfo;
        }
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::handleOpsFileNotFound(const SyncOpPtr syncOp, [[maybe_unused]] const ExitInfo &opsExitInfo) {
    _syncPal->setRestart(true);
    _syncPal->tryToInvalidateSnapshots(); // There is a file/dir missing; we need to recompute the snapshot.

    if (auto exitInfo = removeDependentOps(syncOp); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::removeDependentOps");
        return exitInfo;
    }

    // Clear update tree
    if (!deleteOpNodes(syncOp)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
        return ExitCode::DataError;
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::handleOpsBlacklistRemoteFile(SyncOpPtr syncOp, const ExitInfo &opsExitInfo) {
    // Add error
    NodeId localNodeId;
    NodeId remoteNodeId;
    getNodeIdsFromOp(syncOp, localNodeId, remoteNodeId);
    const auto affectedPath = syncOp->affectedNode()->getPath();
    const auto error =
            Error(_syncPal->syncDbId(), localNodeId, remoteNodeId, syncOp->affectedNode()->type(), affectedPath,
                  ConflictType::None, InconsistencyType::None, CancelType::None, "", opsExitInfo.code(), opsExitInfo.cause());
    _syncPal->addError(error);

    // Blacklist the item
    if (!localNodeId.empty() && syncOp->localNode()) {
        _syncPal->blacklistTemporarily(localNodeId, syncOp->localNode()->getPath(), ReplicaSide::Local);
    }

    if (!remoteNodeId.empty() && syncOp->remoteNode()) {
        _syncPal->blacklistTemporarily(remoteNodeId, syncOp->remoteNode()->getPath(), ReplicaSide::Remote);
    }

    if (auto exitInfo = removeDependentOps(syncOp); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::removeDependentOps");
        return exitInfo;
    }

    // Clear update tree
    if (!deleteOpNodes(syncOp)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
        return ExitCode::DataError;
    }

    _syncPal->setRestart(true);

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::handleOpsAlreadyExistError(const SyncOpPtr syncOp, const ExitInfo &opsExitInfo) {
    // If the item already exists either on local or remote side, we blacklist it.
    if (syncOp->type() != OperationType::Create &&
        syncOp->type() != OperationType::Move) { // The below handling is only for Create and Move/Rename operations.
        return opsExitInfo;
    }

    // A create operation targeting the remote side can be refused because an item with the same name already exists in the
    // destination directory although the local item is unknown to the sync. In this case, rename the local item with a
    // conflict suffix so that both items are propagated on the next sync, and continue the execution instead of
    // blacklisting the item and retrying the same failing operation on every sync.
    if (syncOp->type() == OperationType::Create && syncOp->targetSide() == ReplicaSide::Remote &&
        opsExitInfo.cause() == ExitCause::FileExists) {
        const ExitInfo resolutionExitInfo = resolveCreateDestinationAlreadyExists(syncOp);
        if (resolutionExitInfo != ExitInfo(ExitCode::DataError, ExitCause::FileExists)) {
            // The conflict has been resolved or an unexpected error occurred: either way, do not blacklist the item.
            return resolutionExitInfo;
        }
        // Otherwise, fall back to the blacklisting below.
    }

    // Check if the local item is already blacklisted
    const auto affectedPath = syncOp->affectedNode()->getPath();
    LOGW_SYNCPAL_DEBUG(_logger, L"blacklisting item " << Utility::formatSyncPath(affectedPath));
    _syncPal->blacklistTemporarily(syncOp->affectedNode()->id().value(), affectedPath, syncOp->affectedNode()->side());

    if (syncOp->correspondingNode()) {
        const auto correspondingPath = syncOp->affectedNode()->getPath();
        LOGW_SYNCPAL_DEBUG(_logger, L"blacklisting item " << Utility::formatSyncPath(correspondingPath));
        _syncPal->blacklistTemporarily(syncOp->correspondingNode()->id().value(), correspondingPath,
                                       syncOp->correspondingNode()->side());
    }

    // Add error
    NodeId localNodeId;
    NodeId remoteNodeId;
    getNodeIdsFromOp(syncOp, localNodeId, remoteNodeId);
    const auto error =
            Error(_syncPal->syncDbId(), localNodeId, remoteNodeId, syncOp->affectedNode()->type(), affectedPath,
                  ConflictType::None, InconsistencyType::None, CancelType::None, "", opsExitInfo.code(), opsExitInfo.cause());
    _syncPal->addError(error);

    if (auto exitInfo = removeDependentOps(syncOp); !exitInfo) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::removeDependentOps");
        return exitInfo;
    }

    // Clear update tree
    if (!deleteOpNodes(syncOp)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
        return ExitCode::DataError;
    }

    _syncPal->setRestart(true);

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::resolveCreateDestinationAlreadyExists(const SyncOpPtr syncOp) {
    const auto affectedNode = syncOp->affectedNode();
    const SyncPath relativeAffectedPath = affectedNode->getPath();
    const SyncPath absoluteAffectedPath = _syncPal->localPath() / relativeAffectedPath;

    // Retrieve the remote parent directory of the new item
    const auto remoteParentNode = correspondingNodeInOtherTree(affectedNode->parentNode());
    if (!remoteParentNode || !remoteParentNode->id().has_value()) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Failed to get corresponding remote parent node: " << Utility::formatSyncName(affectedNode->name()));
        return {ExitCode::DataError, ExitCause::FileExists};
    }

    // Check that an item with the same name still exists in the remote parent directory
    NodeId existingRemoteNodeId;
    if (const ExitInfo exitInfo = checkAlreadyExcluded(absoluteAffectedPath, *remoteParentNode->id(), existingRemoteNodeId);
        exitInfo != ExitInfo(ExitCode::DataError, ExitCause::FileExists)) {
        // The item is not listed in the remote directory (anymore) or the listing failed: fall back to the regular
        // handling.
        LOGW_SYNCPAL_DEBUG(_logger, L"No item with name " << Utility::formatSyncName(affectedNode->name())
                                                          << L" found in the remote parent directory.");
        return {ExitCode::DataError, ExitCause::FileExists};
    }

    // Check that the local item still exists
    bool exists = false;
    IoError ioError = IoError::Success;
    if (!IoHelper::checkIfPathExists(absoluteAffectedPath, exists, ioError, IoHelper::PathCheckOption::Insensitive) ||
        ioError != IoError::Success) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(absoluteAffectedPath, ioError));
        return {ExitCode::DataError, ExitCause::FileExists};
    }
    if (!exists) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(absoluteAffectedPath));
        return {ExitCode::DataError, ExitCause::FileExists};
    }

    // Rename the local item with a conflict suffix so that the two items can coexist and both be propagated
    SyncPath newAbsolutePath;
    if (const ExitInfo exitInfo = PlatformInconsistencyCheckerUtility::renameLocalFile(
                _syncPal->localPath(), absoluteAffectedPath, PlatformInconsistencyCheckerUtility::SuffixType::Conflict,
                &newAbsolutePath);
        !exitInfo) {
        LOGW_SYNCPAL_WARN(_logger,
                          L"Failed to rename item " << Utility::formatSyncPath(absoluteAffectedPath) << L" " << exitInfo);
        return {ExitCode::DataError, ExitCause::FileExists};
    }

    const SyncPath relativeNewPath = relativeAffectedPath.parent_path() / newAbsolutePath.filename();

    LOGW_SYNCPAL_INFO(_logger, L"Item " << Utility::formatSyncPath(absoluteAffectedPath) << L" renamed to "
                                        << Utility::formatSyncPath(newAbsolutePath)
                                        << L" because an item with the same name already exists on the remote side (node ID: '"
                                        << CommonUtility::s2ws(existingRemoteNodeId) << L"').");

    sentry::Handler::captureMessage(sentry::Level::Info, "ExecutorWorker::resolveCreateDestinationAlreadyExists",
                                    "Create operation refused because an item with the same name already exists on the "
                                    "remote side; local item renamed with a conflict suffix");

    const Error error(_syncPal->syncDbId(), affectedNode->id().value_or(""), existingRemoteNodeId, affectedNode->type(),
                      relativeAffectedPath, ConflictType::CreateCreate, InconsistencyType::None, CancelType::None,
                      relativeNewPath);
    _syncPal->addError(error);

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::removeDependentOps(const SyncOpPtr syncOp) {
    const auto localNode =
            syncOp->affectedNode()->side() == ReplicaSide::Local ? syncOp->affectedNode() : syncOp->correspondingNode();
    const auto remoteNode =
            syncOp->affectedNode()->side() == ReplicaSide::Remote ? syncOp->affectedNode() : syncOp->correspondingNode();

    return removeDependentOps(syncOp, localNode, remoteNode);
}

ExitInfo ExecutorWorker::removeDependentOps(const SyncOpPtr syncOp, const std::shared_ptr<Node> localNode,
                                            const std::shared_ptr<Node> remoteNode) {
    const auto logDependentOperation = [this, syncOp](const SyncOpPtr &otherSyncOp, const std::shared_ptr<Node> &node,
                                                      const SyncName &nodeName) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Removing " << otherSyncOp->type() << L" operation on " << Utility::formatSyncName(nodeName)
                                                 << L" because it depends on " << syncOp->type() << L" operation on "
                                                 << Utility::formatSyncName(node->name()) << L" which failed.");
    };

    const auto match = [&localNode, &remoteNode, &logDependentOperation](const SyncOpPtr &otherSyncOp) {
        const auto otherLocalNode = otherSyncOp->affectedNode()->side() == ReplicaSide::Local ? otherSyncOp->affectedNode()
                                                                                              : otherSyncOp->correspondingNode();
        const auto otherRemoteNode = otherSyncOp->affectedNode()->side() == ReplicaSide::Remote
                                             ? otherSyncOp->affectedNode()
                                             : otherSyncOp->correspondingNode();
        SyncName nodeName = otherLocalNode ? otherLocalNode->name() : SyncName();
        if (nodeName.empty()) nodeName = otherRemoteNode ? otherRemoteNode->name() : SyncName();

        if (localNode && otherLocalNode && (localNode->isParentOf(otherLocalNode) || localNode == otherLocalNode)) {
            logDependentOperation(otherSyncOp, localNode, nodeName);
            return true;
        }

        if (remoteNode && otherRemoteNode && (remoteNode->isParentOf(otherRemoteNode) || remoteNode == otherRemoteNode)) {
            logDependentOperation(otherSyncOp, remoteNode, nodeName);
            return true;
        }

        return false;
    };

    return removeDependentOpsIf(syncOp, match, true);
}

ExitInfo ExecutorWorker::removeDependentOps(const SyncOpPtr syncOp, const BlacklistedSubtreeIds &blacklistedSubtreeIds) {
    const auto match = [this, &blacklistedSubtreeIds](const SyncOpPtr &otherSyncOp) {
        const auto otherLocalNode = otherSyncOp->affectedNode()->side() == ReplicaSide::Local ? otherSyncOp->affectedNode()
                                                                                              : otherSyncOp->correspondingNode();
        const auto otherRemoteNode = otherSyncOp->affectedNode()->side() == ReplicaSide::Remote
                                             ? otherSyncOp->affectedNode()
                                             : otherSyncOp->correspondingNode();

        // Local and remote node IDs are not part of a shared namespace: compare each node against its own replica's set.
        const bool dependsOnBlacklistedSubtree =
                (otherLocalNode && otherLocalNode->id() && blacklistedSubtreeIds.localIds.contains(*otherLocalNode->id())) ||
                (otherRemoteNode && otherRemoteNode->id() && blacklistedSubtreeIds.remoteIds.contains(*otherRemoteNode->id()));
        if (!dependsOnBlacklistedSubtree) {
            return false;
        }

        SyncName nodeName = otherLocalNode ? otherLocalNode->name() : SyncName();
        if (nodeName.empty()) nodeName = otherRemoteNode ? otherRemoteNode->name() : SyncName();
        LOGW_SYNCPAL_DEBUG(_logger, L"Removing "
                                            << otherSyncOp->type() << L" operation on " << Utility::formatSyncName(nodeName)
                                            << L" because it depends on an item that has been detached from the update trees.");
        return true;
    };

    // The recursion also removes the operations that depend on the removed operations through a still-attached
    // counterpart, e.g. an upload under the destination of a removed move.
    return removeDependentOpsIf(syncOp, match, true);
}

ExitInfo ExecutorWorker::removeDependentOpsIf(SyncOpPtr syncOp, const std::function<bool(const SyncOpPtr &)> &match,
                                              bool recurseIntoRemovedOps) {
    const std::scoped_lock lock(_opListMutex);

    std::list<UniqueId> dependentOps;
    for (const auto &opId: _opList) {
        const SyncOpPtr otherSyncOp = _syncPal->_syncOps->getOp(opId);
        if (!otherSyncOp) {
            LOGW_SYNCPAL_WARN(_logger, L"Operation doesn't exist anymore: id=" << opId);
            continue;
        }

        if (otherSyncOp == syncOp) {
            continue; // Skip the operation that failed
        }

        if (match(otherSyncOp)) {
            dependentOps.push_back(opId);
        }
    }

    for (const auto &opId: dependentOps) {
        _opList.remove(opId);
    }

    if (recurseIntoRemovedOps) {
        for (const auto &opId: dependentOps) {
            removeDependentOps(_syncPal->_syncOps->getOp(opId));
        }
    }

    if (!dependentOps.empty()) {
        LOGW_SYNCPAL_DEBUG(_logger, L"Removed " << dependentOps.size() << L" dependent operations.");
    }

    return ExitCode::Ok;
}

ExitInfo ExecutorWorker::excludeFileFromSync(const SyncOpPtr syncOp, const SyncPath &absoluteLocalFilepath) {
    // Blacklist placeholder
    if (const auto exitInfo = PlatformInconsistencyCheckerUtility::renameLocalFile(
                _syncPal->localPath(), absoluteLocalFilepath, PlatformInconsistencyCheckerUtility::SuffixType::Blacklisted);
        !exitInfo) {
        return exitInfo;
    }

    // Clear update tree
    if (!deleteOpNodes(syncOp)) {
        LOG_SYNCPAL_WARN(_logger, "Error in ExecutorWorker::deleteOpNodes");
        return ExitCode::DataError;
    }

    if (syncOp->type() == OperationType::Edit) {
        // Clear node table
        const auto dbNodeId = syncOp->affectedNode()->idb();
        assert(dbNodeId.has_value());
        if (dbNodeId.has_value()) {
            bool found = false;
            if (!_syncPal->syncDb()->deleteNode(*dbNodeId, found)) {
                LOG_SYNCPAL_WARN(_logger, "Error in SyncDb::deleteNode");
                return {ExitCode::DbError, ExitCause::DbAccessError};
            }
        }
    }

    return ExitCode::Ok;
}

void ExecutorWorker::getNodeIdsFromOp(SyncOpPtr syncOp, NodeId &localNodeId, NodeId &remoteNodeId) {
    if (syncOp->targetSide() == ReplicaSide::Local) {
        if (syncOp->correspondingNode() && syncOp->correspondingNode()->id()) localNodeId = *syncOp->correspondingNode()->id();
        remoteNodeId = syncOp->affectedNode()->id().value_or("");
    } else {
        localNodeId = syncOp->affectedNode()->id().value_or("");
        if (syncOp->correspondingNode() && syncOp->correspondingNode()->id()) remoteNodeId = *syncOp->correspondingNode()->id();
    }
}

} // namespace KDC
