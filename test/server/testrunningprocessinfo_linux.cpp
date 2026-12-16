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

#include "testrunningprocessinfo_linux.h"

#include "server/runningprocessinfo_linux.h"
#include "test_utility/localtemporarydirectory.h"

#include <algorithm>
#include <fstream>

#include <unistd.h>

namespace KDC {

namespace {

const std::string processName = "kDrive";
constexpr int64_t currentPid = 300;

void addProcess(const std::filesystem::path &procRoot, const std::string &pid, const std::string &name) {
    const auto processPath = procRoot / pid;
    (void) std::filesystem::create_directory(processPath);
    std::ofstream(processPath / "comm") << name << '\n';
}

void fillProcRoot(const std::filesystem::path &procRoot) {
    // Kept: an AppImage started through a link named kDrive gives its runtime process the same name as the app server.
    addProcess(procRoot, "100", processName);

    // Skipped: another name.
    addProcess(procRoot, "150", "bash");

    // Kept: the app server.
    addProcess(procRoot, "200", processName);

    // Skipped: the calling process itself.
    addProcess(procRoot, std::to_string(currentPid), processName);

    // Skipped: not a PID, like /proc/self.
    addProcess(procRoot, "self", processName);
}

} // namespace

void TestRunningProcessInfo::testReturnsEveryMatchingProcess() {
    const LocalTemporaryDirectory directory("TestRunningProcessInfo");
    fillProcRoot(directory.path());

    auto pids = runningProcessPids(processName, directory.path(), geteuid(), currentPid);
    (void) std::ranges::sort(pids);
    CPPUNIT_ASSERT((pids == std::vector<int64_t>{100, 200}));
}

void TestRunningProcessInfo::testSkipsOtherUsersProcesses() {
    const LocalTemporaryDirectory directory("TestRunningProcessInfo");
    fillProcRoot(directory.path());

    CPPUNIT_ASSERT(runningProcessPids(processName, directory.path(), geteuid() + 1, currentPid).empty());
}

void TestRunningProcessInfo::testSelectsTheCandidateHoldingItsPeer() {
    // The AppImage runtime (100) comes before the app server (200) and holds no peer.
    const auto appServerPid = findAppServerPid({100, 200}, [](const int64_t pid) { return pid == 200; });
    CPPUNIT_ASSERT(appServerPid.has_value());
    CPPUNIT_ASSERT_EQUAL(int64_t{200}, *appServerPid);
}

void TestRunningProcessInfo::testFindsNoAppServerWithoutPeer() {
    CPPUNIT_ASSERT(!findAppServerPid({100, 200}, [](int64_t) { return false; }).has_value());
}

} // namespace KDC
