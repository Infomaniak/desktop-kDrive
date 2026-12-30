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

#pragma once

#include "jobs/syncjob.h"
#include "utility/types.h"
#include "uploadsessionchunkjob.h"
#include "uploadsessionfinishjob.h"
#include "uploadsessionstartjob.h"
#include "uploadsessioncanceljob.h"
#include <log4cplus/logger.h>

#include <unordered_map>

namespace KDC {

class UploadSessionChunkJob;

class AbstractUploadSession : public SyncJob {
    public:
        enum UploadSessionState {
            StateInitChunk = 0,
            StateStartUploadSession,
            StateUploadChunks,
            StateStopUploadSession,
            StateFinished
        };

        AbstractUploadSession(const SyncPath &syncRootPath, const SyncPath &relativeFilePath, uint64_t nbParallelThread);
        ~AbstractUploadSession() override;
        void uploadChunkCallback(UniqueId jobId);
        void abort() override;
        UploadSessionType _uploadSessionType = UploadSessionType::Unknown;

        [[nodiscard]] UploadSessionState state() const { return _state; }

    protected:
        virtual std::shared_ptr<UploadSessionCancelJob> createCancelJob() = 0;
        virtual std::shared_ptr<UploadSessionStartJob> createStartJob() = 0;
        virtual std::shared_ptr<UploadSessionFinishJob> createFinishJob() = 0;
        virtual std::shared_ptr<UploadSessionChunkJob> createChunkJob(const std::string &chunkContent, uint64_t chunkNb,
                                                                      std::streamsize actualChunkSize) = 0;

        virtual ExitInfo runJobInit() = 0;
        virtual ExitInfo handleStartJobResult(const std::shared_ptr<UploadSessionStartJob> startJob,
                                              const std::string &uploadToken) = 0;
        virtual ExitInfo handleFinishJobResult(const std::shared_ptr<UploadSessionFinishJob> finishJob) = 0;
        virtual ExitInfo handleCancelJobResult(const std::shared_ptr<UploadSessionCancelJob> cancelJob);

        [[nodiscard]] const SyncPath &getAbsoluteFilePath() const { return _absoluteFilePath; }
        [[nodiscard]] ExitInfo checkSourcePath() const;
        [[nodiscard]] log4cplus::Logger &getLogger() { return _logger; }
        [[nodiscard]] uint64_t getTotalChunks() const { return _totalChunks; }
        [[nodiscard]] std::string getTotalChunkHash() const { return _totalChunkHash; }
        [[nodiscard]] uint64_t getFileSize() const { return _filesize; }
        [[nodiscard]] SessionInfo getSessionInfo() const { return _sessionInfo; }
        [[nodiscard]] std::string getSessionToken() const { return _sessionInfo.token; }
        [[nodiscard]] bool isCancelled() const noexcept { return _sessionCancelled; }

        [[nodiscard]] ExitInfo runJob() override;

    private:
        ExitInfo canRun() override;

        ExitInfo initChunks();
        ExitInfo startSession();
        ExitInfo sendChunks();
        ExitInfo closeSession();
        ExitInfo cancelSession();
        void abortChunkJobs();
        void waitForJobsToComplete(bool all);

        log4cplus::Logger _logger;
        UploadSessionState _state = StateInitChunk;

        const SyncPath _syncRootPath;
        const SyncPath _absoluteFilePath;
        NodeId _expectedNodeId; // Identity of the file to upload, captured when the upload session is created
        uint64_t _filesize = 0;
        uint64_t _nbParallelThread = 1;
        bool _isAsynchronous = false;
        bool _sessionStarted = false;
        bool _sessionCancelled = false;
        bool _jobExecutionError = false;
        ExitInfo _chunkJobExitInfo;

        SessionInfo _sessionInfo;

        uint64_t _chunkSize = 0;
        uint64_t _totalChunks = 0;
        std::string _totalChunkHash; // This is not a content checksum. It is the hash of all the chunk hash concatenated

        std::unordered_map<UniqueId, std::shared_ptr<UploadSessionChunkJob>> _ongoingChunkJobs;
        uint64_t _threadCounter = 0; // Number of running

        std::recursive_mutex _mutex;

        friend class TestNetworkJobs;
};

} // namespace KDC
