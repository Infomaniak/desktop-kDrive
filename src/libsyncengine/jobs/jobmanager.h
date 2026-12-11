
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

#include "syncjob.h"
#include "jobmanagerdata.h"
#include "libcommon/utility/utility.h"

#include <log4cplus/logger.h>

#include <Poco/Thread.h>
#include <Poco/ThreadPool.h>
#include <Poco/Net/HTTPSClientSession.h>
#include <Poco/ThreadPool.h>

#include <chrono>
#include <condition_variable>
#include <mutex>

namespace KDC {

class JobManager {
    public:
        JobManager();
        virtual ~JobManager() = default;
        JobManager(JobManager const &) = delete;
        void operator=(JobManager const &) = delete;

        void stop();
        void clear();

        /**
         * @brief Queue a job to be executed as soon as a thread is available in the thread pool.
         * @param job The job to be run asynchronously.
         * @param priority Job's priority level. Bypass the internal job's priority.
         */
        void queueAsyncJob(std::shared_ptr<AbstractJob> job, Poco::Thread::Priority priority) noexcept;
        /**
         * Queue a job to be executed as soon as a thread is available in the thread pool. The job's internal priority is used.
         * @param job The job to be run asynchronously.
         */
        void queueAsyncJob(std::shared_ptr<AbstractJob> job) noexcept;

        bool isJobFinished(const UniqueId jobId) const;
        std::shared_ptr<AbstractJob> getJob(const UniqueId jobId) const;

        void setPoolCapacity(int nbThread);
        void decreasePoolCapacity();
        uint64_t capacity() const { return static_cast<uint64_t>(_threadPool.capacity()); }
        uint64_t highPriorityCapacity() const { return 1; }
        uint64_t normalPriorityCapacity() const { return capacity() - highPriorityCapacity(); }

        const JobManagerData &data() const { return _data; }

    protected:
        uint64_t availableThreadsInPool() const {
            const auto availableThreads = _threadPool.available();
            return availableThreads > 0 ? static_cast<uint64_t>(availableThreads) : 0;
        }
        virtual bool canRunJob(const std::shared_ptr<AbstractJob> job) const;

    private:
        void startMainThreadIfNeeded();

        void run() noexcept;
        void wakeUp() noexcept;
        bool waitForWakeUp(std::chrono::milliseconds timeout);
        bool startJob(std::shared_ptr<AbstractJob> job, Poco::Thread::Priority priority);
        void eraseJob(UniqueId jobId);
        void addToPendingJobs(std::shared_ptr<AbstractJob> job, Poco::Thread::Priority priority);
        void managePendingJobs();

        JobManagerData _data;
        bool _stop{false};
        int _maxNbThread{0};
        Poco::ThreadPool _threadPool;

        std::mutex _wakeUpMutex;
        std::condition_variable _wakeUpCondition;
        bool _wakeUpRequested{false};

        log4cplus::Logger _logger;
        std::unique_ptr<StdLoggingThread> _mainThread{nullptr};

        friend class TestSyncJobManagerSingleton;
};

} // namespace KDC
