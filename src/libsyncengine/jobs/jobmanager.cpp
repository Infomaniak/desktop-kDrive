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

#include "jobmanager.h"
#include "jobs/network/networkjobsparams.h"
#include "jobs/network/abstractnetworkjob.h"
#include "network/kDrive_API/downloadjob.h"
#include "network/kDrive_API/upload/upload_session/driveuploadsession.h"
#include "requests/parameterscache.h"

#include "libcommonserver/log/log.h"
#include "libcommonserver/utility/utility.h"

#include <algorithm> // std::max

#include <log4cplus/loggingmacros.h>

#include <Poco/Exception.h>
#include <Poco/ThreadPool.h>

namespace KDC {

namespace {
// Upper bound between two passes of the main loop when nothing wakes it up.
constexpr std::chrono::milliseconds mainLoopMaxPeriod{100};
// Short delay used after a job ended while its pool thread is not idle yet.
constexpr std::chrono::milliseconds threadReleaseRetryPeriod{2};
constexpr uint8_t maxThreadReleaseRetries = 5;
} // namespace

void JobManager::startMainThreadIfNeeded() {
    if (!_mainThread) {
        const std::function<void()> runFunction = std::bind_front(&JobManager::run, this);
        _mainThread = std::make_unique<StdLoggingThread>(runFunction);
    }
}

void JobManager::stop() {
    _stop = true;
    wakeUp();
    if (_mainThread) {
        if (_mainThread->joinable()) _mainThread->join();
        _mainThread = nullptr;
    }
}

void JobManager::clear() {
    _threadPool.stopAll();
    if (_mainThread) {
        if (_mainThread->joinable()) _mainThread->join();
        _mainThread = nullptr;
    }

    _data.clear();
    _stop = false;
}

void JobManager::queueAsyncJob(const std::shared_ptr<AbstractJob> job, const Poco::Thread::Priority priority) noexcept {
    startMainThreadIfNeeded();
    const std::function<void(const UniqueId)> callback = std::bind_front(&JobManager::eraseJob, this);
    job->setMainCallback(callback);
    _data.queue(job, priority);
    wakeUp();
}

void JobManager::queueAsyncJob(const std::shared_ptr<AbstractJob> job) noexcept {
    queueAsyncJob(job, job->jobPriority());
}

bool JobManager::isJobFinished(const UniqueId jobId) const {
    return !_data.isManaged(jobId);
}

std::shared_ptr<AbstractJob> JobManager::getJob(const UniqueId jobId) const {
    return _data.getJob(jobId);
}

void JobManager::setPoolCapacity(const int nbThread) {
    // Poco::ThreadPool throws an exception if the capacity is set to a
    // value less than then minimum capacity (2 by default).
    static_assert(threadPoolMinCapacity >= 2 && "Thread pool min capacity is too low.");

    _maxNbThread = std::max(nbThread, threadPoolMinCapacity);
    _threadPool.addCapacity(_maxNbThread - _threadPool.capacity());
    LOG_DEBUG(_logger, "Max number of thread changed to " << _maxNbThread << " threads");
}

void JobManager::decreasePoolCapacity() {
    if (_maxNbThread > threadPoolMinCapacity) {
        // Divide the maximum number of thread by 2 (rounded up) on each call.
        _maxNbThread -= static_cast<int>(std::ceil((_maxNbThread - threadPoolMinCapacity) / 2.0));
        setPoolCapacity(_maxNbThread);
    } else {
        sentry::Handler::captureMessage(sentry::Level::Warning, "JobManager::defaultCallback",
                                        "JobManager capacity cannot be decreased");
    }
}

JobManager::JobManager() :
    _logger(Log::instance()->getLogger()) {
    setPoolCapacity(std::min(static_cast<int>(std::thread::hardware_concurrency()), threadPoolMaxCapacity));

    LOG_DEBUG(_logger, "Network Job Manager started with max " << _maxNbThread << " threads");
}

void JobManager::run() noexcept {
    uint8_t threadReleaseRetries = 0;
    while (true) {
        if (_stop) {
            break;
        }

        bool jobStarted = false;
        auto availableThreads = availableThreadsInPool();
        // Always keep threads available for jobs with highest priority
        while (availableThreads > highPriorityCapacity() && !_stop && _data.hasQueuedJob()) {
            const auto [job, priority] = _data.pop();
            if (canRunJob(job)) {
                jobStarted = startJob(job, priority) || jobStarted;
            } else {
                addToPendingJobs(job, priority);
            }

            availableThreads = availableThreadsInPool();
        }

        // Start job with the highest priority
        if (_data.hasHighestPriorityJob()) {
            const auto [job, priority] = _data.pop();
            jobStarted = startJob(job, priority) || jobStarted;
        }

        const bool requeued = managePendingJobs();

        const bool hasQueuedJob = _data.hasQueuedJob();
        // More queued work can start right away: run another pass without waiting. Progress is required so that a
        // failing start does not spin.
        if (hasQueuedJob && availableThreadsInPool() > highPriorityCapacity() && (jobStarted || requeued)) continue;

        // A job wakes this loop from its own pool thread, just before that thread becomes idle again. While queued jobs
        // wait for a thread, check again shortly instead of waiting for the full period.
        const bool retrySoon = hasQueuedJob && threadReleaseRetries > 0;
        if (retrySoon) --threadReleaseRetries;

        if (waitForWakeUp(retrySoon ? threadReleaseRetryPeriod : mainLoopMaxPeriod)) {
            threadReleaseRetries = maxThreadReleaseRetries;
        }
    }
}

void JobManager::wakeUp() noexcept {
    {
        const std::scoped_lock lock(_wakeUpMutex);
        _wakeUpRequested = true;
    }
    _wakeUpCondition.notify_one();
}

// Returns true when woken up by `wakeUp()`, false when the timeout elapsed.
bool JobManager::waitForWakeUp(const std::chrono::milliseconds timeout) {
    std::unique_lock lock(_wakeUpMutex);
    const bool wokenUp = _wakeUpCondition.wait_for(lock, timeout, [this] { return _wakeUpRequested; });
    _wakeUpRequested = false;
    return wokenUp;
}

// Returns true if the job was handed to a pool thread.
bool JobManager::startJob(const std::shared_ptr<AbstractJob> job, const Poco::Thread::Priority priority) {
    try {
        if (job->isAborted()) {
            LOG_DEBUG(Log::instance()->getLogger(), "Job " << job->jobId() << " has been canceled");
            _data.erase(job->jobId());
        } else {
            LOG_DEBUG(Log::instance()->getLogger(), "Starting job " << job->jobId() << " with priority " << priority);
            _threadPool.startWithPriority(priority, *job);
            if (!_data.addToRunningJobs(job->jobId())) {
                LOG_WARN(Log::instance()->getLogger(), "Failed to insert job " << job->jobId() << " in _runningJobs map");
            }
            return true;
        }
    } catch (Poco::NoThreadAvailableException &) {
        LOG_DEBUG(Log::instance()->getLogger(), "No more thread available, job " << job->jobId() << " queued");
        _data.queue(job, priority);
    } catch (Poco::Exception &e) {
        LOG_WARN(Log::instance()->getLogger(), "Failed to start job: " << e.what());
    }
    return false;
}

void JobManager::eraseJob(const UniqueId jobId) {
    _data.erase(jobId);
    wakeUp();
}

void JobManager::addToPendingJobs(const std::shared_ptr<AbstractJob> job, const Poco::Thread::Priority priority) {
    if (!_data.addToPendingJobs(job->jobId(), job, priority)) {
        LOG_ERROR(Log::instance()->getLogger(), "Failed to insert job " << job->jobId() << " in pending jobs list!");
        return;
    }
    LOG_DEBUG(Log::instance()->getLogger(), "Job " << job->jobId() << " is pending (thread pool maximum capacity reached)");
}

bool JobManager::canRunJob(const std::shared_ptr<AbstractJob>) const {
    return true;
}

// Returns true if a pending job was queued again for execution.
bool JobManager::managePendingJobs() {
    bool requeued = false;
    const auto pendingJobs = _data.pendingJobs();
    for (const auto &[jobId, jobInfo]: pendingJobs) {
        const auto &job = jobInfo.first;
        const auto priority = jobInfo.second;

        if (canRunJob(job)) {
            if (job->isAborted()) {
                // The job is aborted, remove it completely from job manager
                _data.erase(job->jobId());
            } else {
                LOGW_DEBUG(Log::instance()->getLogger(), L"Queuing job " << job->jobId() << L" for execution");
                _data.queue(job, priority);
                requeued = true;
            }
            _data.removeFromPendingJobs(job->jobId());
        }
    }
    return requeued;
}

} // namespace KDC
