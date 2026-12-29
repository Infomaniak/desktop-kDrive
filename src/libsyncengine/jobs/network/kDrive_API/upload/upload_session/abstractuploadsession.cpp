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

#include "abstractuploadsession.h"
#include "jobs/network/kDrive_API/upload/uploadhelpers.h"

#include "io/iohelper.h"
#include "jobs/network/jobexceptions.h"
#include "jobs/network/networkjobsparams.h"
#include "jobs/syncjobmanager.h"
#include "utility/timerutility.h"

#include "libcommonserver/log/log.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/utility/utility.h"
#include "libcommonserver/utility/jsonparserutility.h"

#include <log4cplus/loggingmacros.h>

#include <fstream>

#include <xxhash.h>

namespace KDC {

AbstractUploadSession::AbstractUploadSession(const SyncPath &syncRootPath, const SyncPath &relativeFilePath,
                                             const uint64_t nbParallelThread) :
    _logger(Log::instance()->getLogger()),
    _syncRootPath(syncRootPath),
    _absoluteFilePath(syncRootPath / relativeFilePath),
    _nbParallelThread(nbParallelThread) {
    auto ioError = IoError::Success;
    if (!IoHelper::getFileSize(_absoluteFilePath, _filesize, ioError)) {
        const std::wstring exceptionMessage =
                L"Error in IoHelper::getFileSize for " + Utility::formatIoError(_absoluteFilePath, ioError);
        LOGW_WARN(_logger, exceptionMessage);
        throw std::runtime_error(CommonUtility::ws2s(exceptionMessage).c_str());
    }

    if (ioError == IoError::NoSuchFileOrDirectory) {
        const std::wstring exceptionMessage = L"File does not exist: " + Utility::formatSyncPath(_absoluteFilePath);
        LOGW_WARN(_logger, exceptionMessage);
        throw std::runtime_error(CommonUtility::ws2s(exceptionMessage).c_str());
    }

    if (ioError == IoError::AccessDenied) {
        const std::wstring exceptionMessage = L"File search permission missing: " + Utility::formatSyncPath(_absoluteFilePath);
        LOGW_WARN(_logger, exceptionMessage);
        throw std::runtime_error(CommonUtility::ws2s(exceptionMessage).c_str());
    }

    assert(ioError == IoError::Success);
    if (ioError != IoError::Success) {
        const std::wstring exceptionMessage = L"Unable to read file size for " + Utility::formatSyncPath(_absoluteFilePath);
        LOGW_WARN(_logger, exceptionMessage);
        throw std::runtime_error(CommonUtility::ws2s(exceptionMessage).c_str());
    }

    _expectedNodeId = captureUploadFileIdentity(_logger, _absoluteFilePath);

    _isAsynchronous = _nbParallelThread > 1;

    setProgressExpectedFinalValue(static_cast<int64_t>(_filesize));
    setProgress(0);
}

AbstractUploadSession::~AbstractUploadSession() {
    abortChunkJobs();
}

ExitInfo AbstractUploadSession::checkSourcePath() const {
    return checkUploadPath(_logger, _absoluteFilePath, _syncRootPath);
}

ExitInfo AbstractUploadSession::runJob() {
    if (isExtendedLog()) {
        LOGW_DEBUG(_logger, L"Starting upload session " << jobId() << L" for file " << Path2WStr(_absoluteFilePath.filename())
                                                        << L" with " << _nbParallelThread << L" threads");
    }

    const TimerUtility timer;

    assert(_uploadSessionType != UploadSessionType::Unknown);

    (void) runJobInit();
    ExitInfo exitInfo;
    while (_state != StateFinished && !isAborted()) {
        switch (_state) {
            case StateInitChunk: {
                exitInfo = initChunks();
                _state = StateStartUploadSession;
                break;
            }
            case StateStartUploadSession: {
                exitInfo = startSession();
                _state = StateUploadChunks;
                break;
            }
            case StateUploadChunks: {
                exitInfo = sendChunks();
                _state = StateStopUploadSession;
                break;
            }
            case StateStopUploadSession: {
                exitInfo = closeSession();
                _state = StateFinished;
                break;
            }
            default:
                break;
        }

        if (!exitInfo) {
            abort();
        }
    }

    LOGW_DEBUG(_logger, L"Upload session job " << jobId() << (isAborted() ? L" aborted after " : L" finished after ")
                                               << timer.elapsed<DoubleSeconds>().count() << L"s");
    return exitInfo;
}

void AbstractUploadSession::uploadChunkCallback(const UniqueId jobId) {
    const std::scoped_lock lock(_mutex);
    const auto jobInfo = _ongoingChunkJobs.extract(jobId);
    if (!jobInfo.empty() && jobInfo.mapped()) {
        if (jobInfo.mapped()->hasHttpError() || !jobInfo.mapped()->exitInfo()) {
            LOGW_WARN(_logger, L"Failed to upload chunk " << jobInfo.mapped()->chunkNb() << L" of file "
                                                          << Path2WStr(_absoluteFilePath.filename()));
            _jobExecutionError = true;
            _chunkJobExitInfo = jobInfo.mapped()->exitInfo();
        }

        _threadCounter--;
        addProgress(static_cast<int64_t>(jobInfo.mapped()->chunkSize()));
        LOG_INFO(_logger,
                 "Session " << _sessionInfo.token << ", thread " << jobId << " finished. " << _threadCounter << " running");
    }
}

void AbstractUploadSession::abort() {
    LOG_DEBUG(_logger, "Aborting upload session job " << jobId());
    SyncJob::abort();
}

ExitInfo AbstractUploadSession::handleCancelJobResult(const std::shared_ptr<UploadSessionCancelJob> cancelJob) {
    if (cancelJob->hasHttpError()) {
        LOGW_WARN(_logger, L"Failed to cancel upload session for " << Utility::formatSyncPath(_absoluteFilePath.filename()));
        return ExitCode::DataError;
    }
    return ExitCode::Ok;
}

ExitInfo AbstractUploadSession::canRun() {
    if (_uploadSessionType == UploadSessionType::Unknown) {
        LOGW_ERROR(_logger, L"Upload session type is unknown");
        return ExitCode::DataError;
    }

    if (bypassCheck()) {
        return ExitCode::Ok;
    }

    // Check that the item still exist
    bool exists = false;
    auto ioError = IoError::Success;
    if (!IoHelper::checkIfPathExists(_absoluteFilePath, exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(_logger, L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(_absoluteFilePath, ioError));
        return ExitCode::SystemError;
    }
    if (ioError == IoError::AccessDenied) {
        LOGW_WARN(_logger, L"Access denied to " << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    if (!exists) {
        LOGW_DEBUG(_logger, L"Item does not exist anymore. Aborting current sync and restart "
                                    << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::DataError, ExitCause::NotFound};
    }

    return ExitCode::Ok;
}

ExitInfo AbstractUploadSession::initChunks() {
    _chunkSize = _filesize / optimalTotalChunks;
    if (_chunkSize < chunkMinSize) {
        _chunkSize = chunkMinSize;
    }
    if (_chunkSize > chunkMaxSize) {
        _chunkSize = chunkMaxSize;
    }

    _totalChunks = static_cast<uint64_t>(std::ceil(static_cast<double>(_filesize) / static_cast<double>(_chunkSize)));
    if (_totalChunks > maxTotalChunks) {
        LOGW_WARN(_logger,
                  L"Impossible to upload file " << Path2WStr(_absoluteFilePath.filename()) << L" because it is too big!");
        return ExitCode::DataError;
    }

    LOG_DEBUG(_logger, "Chunks initialized: File size: " << _filesize << " / chunk size: " << _chunkSize
                                                         << " / nb chunks: " << _totalChunks);

    return ExitCode::Ok;
}

ExitInfo AbstractUploadSession::startSession() {
    std::shared_ptr<UploadSessionStartJob> startJob = nullptr;
    try {
        startJob = createStartJob();
    } catch (const std::exception &e) {
        LOG_WARN(_logger, "Error in UploadSessionStartJob::UploadSessionStartJob: error=" << e.what());
        return exception2ExitCode(e);
    }
    startJob->setScope(scope());

    if (const auto exitInfo = startJob->runSynchronously(); startJob->hasHttpError() || exitInfo.code() != ExitCode::Ok) {
        LOGW_ERROR(_logger, L"Failed to start upload session for " << Utility::formatSyncPath(_absoluteFilePath.filename()));
        return startJob->exitInfo();
    }

    // Extract file ID
    if (!startJob->jsonRes()) {
        LOG_WARN(_logger, "jsonRes is NULL");
        return ExitCode::DataError;
    }

    const auto dataObj = startJob->jsonRes()->getObject(dataKey);
    if (!dataObj || !JsonParserUtility::extractValue(dataObj, tokenKey, _sessionInfo.token)) {
        LOG_WARN(_logger, "Failed to extract upload session token");
        return ExitCode::DataError;
    }

    // The v2 log upload session returns no upload URL: chunks go to the API URL.
    if (const bool uploadUrlMandatory = _uploadSessionType != UploadSessionType::Log;
        !JsonParserUtility::extractValue(dataObj, uploadUrlKey, _sessionInfo.url, uploadUrlMandatory)) {
        LOG_WARN(_logger, "Failed to extract upload session url");
        return ExitCode::DataError;
    }

    if (const auto exitInfo = handleStartJobResult(startJob, _sessionInfo.token); !exitInfo) {
        LOG_WARN(_logger, "Error in handleStartJobResult");
        return exitInfo;
    }

    _sessionStarted = true;

    if (_sessionInfo.token.empty()) {
        LOG_WARN(_logger, "Invalid upload session token!");
        return ExitCode::DataError;
    }
    return ExitCode::Ok;
}

ExitInfo AbstractUploadSession::sendChunks() {
    if (_sessionInfo.token.empty()) {
        LOG_WARN(_logger, "Impossible to upload chunks without a valid session token");
        return ExitCode::DataError;
    }

    if (const auto exitInfo = checkSourcePath(); !exitInfo) {
        (void) cancelSession();
        return exitInfo;
    }

    bool readError = false;
    bool checksumError = false;
    bool jobCreationError = false;
    bool sendChunksCanceled = false;

    // Some applications generate locked temporary files during save operations. To avoid spurious "access denied" errors,
    // we retry for 10 seconds, which is usually sufficient for the application to delete the tmp file. If the file is still
    // locked after 10 seconds, a file access error is displayed to the user. Proper handling is also implemented for
    // "file not found" errors.
    std::ifstream file;
    if (const auto exitInfo = IoHelper::openFile(_absoluteFilePath, file, 10); !exitInfo) {
        LOGW_WARN(_logger, L"Failed to open file " << Utility::formatSyncPath(_absoluteFilePath) << L" " << exitInfo);
        return exitInfo;
    }

    // The file is now opened: if its identity changed since the upload was planned (e.g. the path has been swapped to a
    // symbolic link), the content about to be read is not the planned one and the upload must not proceed.
    if (const auto exitInfo = checkUploadFileIdentity(_logger, _absoluteFilePath, _expectedNodeId); !exitInfo) {
        (void) cancelSession();
        return exitInfo;
    }

    // Create a hash state
    XXH3_state_t *const state = XXH3_createState();
    if (!state) {
        LOGW_WARN(_logger, L"Checksum computation " << jobId() << L" failed for file " << Path2WStr(_absoluteFilePath));
        return ExitCode::SystemError;
    }

    // Initialize state with selected seed
    if (XXH3_64bits_reset(state) == XXH_ERROR) {
        LOGW_WARN(_logger, L"Checksum computation " << jobId() << L" failed for file " << Path2WStr(_absoluteFilePath));
        return ExitCode::SystemError;
    }

    for (uint64_t chunkNb = 1; chunkNb <= _totalChunks; chunkNb++) {
        if (isAborted() || _jobExecutionError) {
            LOG_DEBUG(_logger, "Request " << jobId() << ": aborted");
            break;
        }

        const auto memblock = std::make_unique<char[]>(_chunkSize);
        (void) file.read(memblock.get(), static_cast<std::streamsize>(_chunkSize));
        if (file.bad() && !file.fail()) {
            // Read/writing error and not logical error
            LOGW_WARN(_logger, L"Failed to read chunk - path=" << Path2WStr(_absoluteFilePath));
            readError = true;
            break;
        }

        std::error_code ec; // Using noexcept signature of file_size.
        if (const auto actualFileSize = std::filesystem::file_size(_absoluteFilePath, ec); actualFileSize != _filesize) {
            LOG_ERROR(_logger, "File size has changed while uploading.");
            sentry::Handler::captureMessage(sentry::Level::Warning, "Upload chunk error", "File size has changed");
            readError = true;
            break;
        }

        const std::streamsize actualChunkSize = file.gcount();
        if (actualChunkSize <= 0) {
            LOG_ERROR(_logger, "Chunk size is 0");
            sentry::Handler::captureMessage(sentry::Level::Warning, "Upload chunk error", "Chunk size is 0");
            readError = true;
            break;
        }

        const auto chunkContent = std::string(memblock.get(), static_cast<size_t>(actualChunkSize));

        std::shared_ptr<UploadSessionChunkJob> chunkJob;
        try {
            chunkJob = createChunkJob(chunkContent, chunkNb, actualChunkSize);
        } catch (const std::exception &e) {
            LOG_ERROR(_logger, "Error in UploadSessionChunkJob::UploadSessionChunkJob: error=" << e.what());
            jobCreationError = true;
            break;
        }
        chunkJob->setScope(scope());

        if (XXH3_64bits_update(state, chunkJob->chunkHash().data(), chunkJob->chunkHash().length()) == XXH_ERROR) {
            LOGW_WARN(_logger, L"Checksum computation " << jobId() << L" failed for file " << Path2WStr(_absoluteFilePath));
            checksumError = true;
            break;
        }

        if (_isAsynchronous) {
            {
                const std::function<void(UniqueId)> callback = [this](const UniqueId jobId) { uploadChunkCallback(jobId); };

                const std::scoped_lock lock(_mutex);
                _threadCounter++;
                chunkJob->setAdditionalCallback(callback);
                SyncJobManagerSingleton::instance()->queueAsyncJob(chunkJob, Poco::Thread::PRIO_NORMAL);
                const auto &[_, inserted] = _ongoingChunkJobs.try_emplace(chunkJob->jobId(), chunkJob);
                if (!inserted) {
                    LOG_ERROR(_logger, "Session " << _sessionInfo.token << ", job " << chunkJob->jobId()
                                                  << " not inserted in ongoing job list because its ID already exists.");
                    sentry::Handler::captureMessage(sentry::Level::Warning, "Upload chunk error", "Job ID already exists");
                    jobCreationError = true;
                    break;
                }
                LOG_INFO(_logger, "Session " << _sessionInfo.token << ", job " << chunkJob->jobId() << " queued, "
                                             << _threadCounter << " jobs in queue");
            }

            waitForJobsToComplete(false);
        } else {
            LOG_INFO(_logger, "Session " << _sessionInfo.token << ", thread " << chunkJob->jobId() << " start.");

            _chunkJobExitInfo = chunkJob->runSynchronously();
            if (!_chunkJobExitInfo || chunkJob->hasHttpError()) {
                LOGW_WARN(_logger,
                          L"Failed to upload chunk " << chunkNb << L" of file " << Path2WStr(_absoluteFilePath.filename()));
                _jobExecutionError = true;
                break;
            }
            addProgress(actualChunkSize);
        }
    }

    file.close();
    if (file.bad()) {
        // Read/writing error or logical error
        LOG_WARN(_logger, "Request " << jobId() << ": error after closing file");
        readError = true;
    }

    sendChunksCanceled = isAborted() || readError || checksumError || jobCreationError || _jobExecutionError;

    if (!sendChunksCanceled) {
        // Produce the final hash value
        XXH64_hash_t const hash = XXH3_64bits_digest(state);
        _totalChunkHash = Utility::xxHashToStr(hash);
    }

    (void) XXH3_freeState(state);

    if (_isAsynchronous && !sendChunksCanceled) {
        waitForJobsToComplete(true);
        sendChunksCanceled = isAborted() || _jobExecutionError;
    }

    if (sendChunksCanceled) {
        (void) cancelSession();

        if (isAborted()) {
            // Upload aborted or canceled by the user
            return ExitCode::Ok;
        }
        if (_jobExecutionError) {
            // Job execution issue
            // exitCode & exitCause are those of the chunk that has failed
            return _chunkJobExitInfo;
        }
        if (readError) {
            // Read file issue
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
        if (checksumError || jobCreationError) {
            // Checksum computation or job creation issue
            return ExitCode::SystemError;
        }
    }
    return ExitCode::Ok;
}

ExitInfo AbstractUploadSession::closeSession() {
    if (_sessionInfo.token.empty()) {
        LOG_WARN(_logger, "Impossible to close upload session without a valid session token");
        return ExitCode::DataError;
    }

    std::shared_ptr<UploadSessionFinishJob> finishJob = nullptr;
    try {
        finishJob = createFinishJob();
    } catch (const std::exception &e) {
        LOG_WARN(_logger, "Error in UploadSessionFinishJob::UploadSessionFinishJob: error=" << e.what());
        return exception2ExitCode(e);
    }
    finishJob->setScope(scope());

    if (const auto exitInfo = finishJob->runSynchronously(); !exitInfo || finishJob->hasHttpError()) {
        LOGW_WARN(_logger, L"Error in UploadSessionFinishJob::runSynchronously: " << exitInfo << L" "
                                                                                  << Utility::formatSyncPath(_absoluteFilePath)
                                                                                  << L". Cancelling upload session.");
        // Cancelling the session is a backend requirement. Otherwise, subsequent upload attempts will fail.
        (void) cancelSession();
        return exitInfo;
    }

    if (const auto exitCode = handleFinishJobResult(finishJob); !exitCode) {
        LOGW_WARN(_logger, L"Error in handleFinishJobResult");
        return exitCode;
    }

    return ExitCode::Ok;
}

ExitInfo AbstractUploadSession::cancelSession() {
    abortChunkJobs();

    if (!_sessionStarted || _sessionCancelled) {
        return ExitCode::Ok;
    }

    LOG_DEBUG(_logger, "Cancelling upload session job " << jobId());
    _sessionCancelled = true;

    if (_sessionInfo.token.empty()) {
        LOG_WARN(_logger, "Impossible to cancel upload session without a valid session token");
        return ExitCode::DataError;
    }

    LOG_INFO(_logger, "Aborting upload session: " << _sessionInfo.token);
    std::shared_ptr<UploadSessionCancelJob> cancelJob = nullptr;
    try {
        cancelJob = createCancelJob();
    } catch (const std::exception &e) {
        LOG_WARN(_logger, "Error in UploadSessionCancelJob::UploadSessionCancelJob: error=" << e.what());
        return exception2ExitCode(e);
    }
    cancelJob->setScope(scope());

    if (const auto exitInfo = cancelJob->runSynchronously(); !exitInfo) {
        LOG_WARN(_logger, "Error in UploadSessionCancelJob::runSynchronously: " << exitInfo);
        return exitInfo;
    }

    if (const auto exitInfo = handleCancelJobResult(cancelJob); !exitInfo) {
        LOG_WARN(_logger, "Error in handleCancelJobResult");
        return exitInfo;
    }

    return ExitCode::Ok;
}

void AbstractUploadSession::abortChunkJobs() {
    decltype(_ongoingChunkJobs) chunkJobs;
    {
        const std::scoped_lock lock(_mutex);
        chunkJobs.swap(_ongoingChunkJobs);
        _threadCounter = 0;
    }

    for (const auto &[jobId, job]: chunkJobs) {
        if (!job) continue;

        // This waits for an executing callback and prevents any later callback from accessing this session.
        // Do not hold _mutex here: an executing callback may be waiting for it. Keep the jobs alive until detached,
        // including queued jobs, whose callbacks will never run if they are aborted before starting.
        job->setAdditionalCallback(nullptr);
        LOG_INFO(_logger, "Aborting chunk job " << jobId);
        job->abort();
    }
}

void AbstractUploadSession::waitForJobsToComplete(const bool all) {
    while (_threadCounter > (all ? 0 : _nbParallelThread - 1) && !isAborted() && !_jobExecutionError) {
        if (isExtendedLog()) {
            LOG_DEBUG(_logger, (all ? "Wait for all jobs to complete" : "Wait for some jobs to complete"));
        }
        Utility::msleep(200); // Sleep for 0.2s
    }

    if (isAborted()) {
        LOG_DEBUG(_logger, "Upload session job " << jobId() << " cancellation after abort");
    } else if (_jobExecutionError) {
        LOG_DEBUG(_logger, "Upload session job " << jobId() << " cancellation after an execution error of a chunk job");
    } else {
        if (isExtendedLog()) {
            LOG_DEBUG(_logger, "Upload session job " << jobId() << " wait end");
        }
    }
}

} // namespace KDC
