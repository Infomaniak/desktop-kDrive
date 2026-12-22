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

#include "testvfs.h"

#include "libcommonserver/log/log.h"
#include "libcommonserver/vfs/vfs.h"

#include <QCoreApplication>
#include <QEvent>
#include <QPointer>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace KDC {

namespace {

class TestableVfs : public VfsOff {
    public:
        using Vfs::startVfsWorkers;
        using Vfs::stopVfsWorkers;
        using VfsOff::VfsOff;

        VirtualFileMode mode() const override { return VirtualFileMode::Mac; }

        void hydrate(const SyncPath &) override {
            {
                const std::scoped_lock lock(_hydrationMutex);
                ++_hydratedItems;
            }
            _hydrationCondition.notify_all();
        }

        void enqueueHydration(const SyncPath &path) {
            auto &worker = _workerInfo[workerHydration];
            {
                const QMutexLocker lock(&worker._mutex);
                worker._queue.push_front(path);
            }
            worker._queueWC.wakeOne();
        }

        bool waitForHydrations(size_t expectedCount) {
            std::unique_lock lock(_hydrationMutex);
            return _hydrationCondition.wait_for(lock, std::chrono::seconds(5),
                                                [this, expectedCount] { return _hydratedItems >= expectedCount; });
        }

    private:
        std::mutex _hydrationMutex;
        std::condition_variable _hydrationCondition;
        size_t _hydratedItems{0};
};

} // namespace

void TestVfs::testFinishedWorkerThreadsRemainOwnedUntilStopped() {
    int argc = 1;
    char appName[] = "testVfs";
    char *argv[] = {appName, nullptr};
    QCoreApplication app(argc, argv);
    TestableVfs vfs(VfsSetupParams{Log::instance()->getLogger()});
    vfs.startVfsWorkers();

    std::vector<std::vector<QPointer<QtLoggingThread>>> threads;
    for (auto &worker: vfs._workerInfo) {
        threads.emplace_back();
        for (auto *thread: worker._threadList) {
            threads.back().emplace_back(thread);
        }
        {
            const QMutexLocker lock(&worker._mutex);
            worker._stop = true;
        }
        worker._queueWC.wakeAll();
        for (auto *thread: worker._threadList) {
            thread->quit();
        }
    }

    bool allFinished = true;
    for (const auto &workerThreads: threads) {
        for (const auto &thread: workerThreads) {
            if (!thread->wait(5000)) allFinished = false;
        }
    }

    QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    bool allStillOwned = true;
    for (size_t i = 0; i < threads.size(); ++i) {
        for (size_t j = threads[i].size(); j > 0; --j) {
            if (threads[i][j - 1].isNull()) {
                allStillOwned = false;
                vfs._workerInfo[i]._threadList.removeAt(static_cast<qsizetype>(j - 1));
            }
        }
    }

    std::thread stopThread([&vfs] { vfs.stopVfsWorkers(); });
    stopThread.join();

    bool allDestroyed = true;
    for (const auto &workerThreads: threads) {
        for (const auto &thread: workerThreads) {
            if (!thread.isNull()) allDestroyed = false;
        }
    }

    CPPUNIT_ASSERT(!threads.empty() && !threads.front().empty());
    CPPUNIT_ASSERT(allFinished);
    CPPUNIT_ASSERT(allStillOwned);
    CPPUNIT_ASSERT(allDestroyed);
}

void TestVfs::testMacWorkersRestartAfterStop() {
    int argc = 1;
    char appName[] = "testVfs";
    char *argv[] = {appName, nullptr};
    QCoreApplication app(argc, argv);
    TestableVfs vfs(VfsSetupParams{Log::instance()->getLogger()});
    bool installationDone = false;
    bool activationDone = false;
    bool connectionDone = false;

    CPPUNIT_ASSERT(vfs.start(installationDone, activationDone, connectionDone));
    vfs.enqueueHydration("before-stop");
    const bool firstHydrationCompleted = vfs.waitForHydrations(1);
    vfs.stop(false);
    vfs.enqueueHydration("queued-while-stopped");

    const ExitInfo restartResult = vfs.start(installationDone, activationDone, connectionDone);
    if (!restartResult) {
        vfs.stop(false);
        CPPUNIT_ASSERT(restartResult);
    }

    const bool restartedHydrationCompleted = vfs.waitForHydrations(2);
    vfs.stop(false);

    CPPUNIT_ASSERT(firstHydrationCompleted);
    CPPUNIT_ASSERT(restartedHydrationCompleted);
}

} // namespace KDC
