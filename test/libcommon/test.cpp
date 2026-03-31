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

#include "api_token/testapitoken.h"
#include "utility/testutility.h"
#include "utility/testtypes.h"
#include "log/sentry/testsentryhandler.h"
#include "utility/testurlhelper.h"
#include "utility/testcommjson.h"
#include "utility/testinfodynamicstruct.h"
#include "utility/testjsonparserutility.h"
#include "utility/testexponentialbackoff.h"
#include "log/testlog.h"
#include "io/testio.h"
#include "io/testcachedirectory.h"
#include "io/testdeleteitematomically.h"

#include <string_view>

namespace KDC {
CPPUNIT_TEST_SUITE_REGISTRATION(TestApiToken);
CPPUNIT_TEST_SUITE_REGISTRATION(TestUtility);
CPPUNIT_TEST_SUITE_REGISTRATION(TestTypes);
CPPUNIT_TEST_SUITE_REGISTRATION(TestSentryHandler);
CPPUNIT_TEST_SUITE_REGISTRATION(TestUrlHelper);
CPPUNIT_TEST_SUITE_REGISTRATION(TestCommJson);
CPPUNIT_TEST_SUITE_REGISTRATION(TestInfoDynamicStruct);
CPPUNIT_TEST_SUITE_REGISTRATION(TestJsonParserUtility);
CPPUNIT_TEST_SUITE_REGISTRATION(TestExponentialBackoff);
CPPUNIT_TEST_SUITE_REGISTRATION(TestLog);
CPPUNIT_TEST_SUITE_REGISTRATION(TestIo);
CPPUNIT_TEST_SUITE_REGISTRATION(TestCacheDirectory);
CPPUNIT_TEST_SUITE_REGISTRATION(TestDeleteItemAtomically);
} // namespace KDC

int main(int argc, char **argv) {
#if defined(KD_LINUX)
    // TestUtility::testApplicationDirPath restarts this binary through a symlink with this option: print the application
    // directory and exit instead of running the test suite.
    if (argc > 1 && std::string_view(argv[1]) == KDC::TestUtility::printApplicationDirPathOption) {
        return KDC::TestUtility::printApplicationDirPath();
    }
#else
    (void) argc;
    (void) argv;
#endif
    return runTestSuite("_kDriveTestCommon.log");
}
