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

#include "testincludes.h"

#if defined(KD_WINDOWS)
extern "C" {
#include <openssl/applink.c>
}
#endif

#if defined(KD_MACOS)
#include "vfs/mac/testlitesynccommclient.h"
#include "vfs/mac/testvfsmac.h"
#endif
#include "workers/testworkers.h"
#include "updater/testabstractupdater.h"
#if defined(KD_LINUX)
#include "testrunningprocessinfo_linux.h"
#include "updater/testlinuxupdater.h"
#endif
#if defined(KD_WINDOWS)
#include "updater/testwindowsupdater.h"
#include "vfs/win/testvfswinregistration.h"
#endif
#include "requests/testserverrequests.h"
#include "appserver/testappserver.h"
#include "fileopeninghandler/testfileopeninghandler.h"
#include "comm/guicommchannel/testguicommchannel.h"
#include "comm/testsocketcomm.h"
#if defined(KD_WINDOWS)
#include "comm/testpipecomm.h"
#endif
#include "comm/guijobs/testabstractguijob.h"
#include "comm/testguijobpriority.h"

namespace KDC {

#if defined(KD_MACOS)
CPPUNIT_TEST_SUITE_REGISTRATION(TestVfsMac);
CPPUNIT_TEST_SUITE_REGISTRATION(TestLiteSyncCommClient);
CPPUNIT_TEST_SUITE_REGISTRATION(TestLiteSyncRestart);
#endif
CPPUNIT_TEST_SUITE_REGISTRATION(TestWorkers);
CPPUNIT_TEST_SUITE_REGISTRATION(TestAbstractUpdater);
#if defined(KD_LINUX)
CPPUNIT_TEST_SUITE_REGISTRATION(TestLinuxUpdater);
CPPUNIT_TEST_SUITE_REGISTRATION(TestRunningProcessInfo);
#endif
#if defined(KD_WINDOWS)
CPPUNIT_TEST_SUITE_REGISTRATION(TestWindowsUpdater);
CPPUNIT_TEST_SUITE_REGISTRATION(TestVfsWinRegistration);
#endif
CPPUNIT_TEST_SUITE_REGISTRATION(TestServerRequests);
CPPUNIT_TEST_SUITE_REGISTRATION(TestAppServer);
CPPUNIT_TEST_SUITE_REGISTRATION(TestFileOpeningHandler);
CPPUNIT_TEST_SUITE_REGISTRATION(TestSocketComm);
#if defined(KD_WINDOWS)
CPPUNIT_TEST_SUITE_REGISTRATION(TestPipeComm);
#endif
CPPUNIT_TEST_SUITE_REGISTRATION(TestGuiCommChannel);
CPPUNIT_TEST_SUITE_REGISTRATION(TestAbstractGuiJob);
CPPUNIT_TEST_SUITE_REGISTRATION(TestGuiJobPriority);
} // namespace KDC

int main(int argc, char **argv) {
    return runTestSuite("_kDriveTestServer.log", std::span(argv, argv + argc));
}
