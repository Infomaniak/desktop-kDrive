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

#include "utility/testutility.h"
#include "utility/testcertificateblocklist.h"
#include "db/testdb.h"
#include "data/testserverparameters.h"
#include "vfs/testvfs.h"

namespace KDC {
CPPUNIT_TEST_SUITE_REGISTRATION(TestUtility);
CPPUNIT_TEST_SUITE_REGISTRATION(TestCertificateBlocklist);
CPPUNIT_TEST_SUITE_REGISTRATION(TestDb);
CPPUNIT_TEST_SUITE_REGISTRATION(TestServerParameters);
CPPUNIT_TEST_SUITE_REGISTRATION(TestVfs);
} // namespace KDC

int main(int argc, char **argv) {
    return runTestSuite("_kDriveTestCommonServer.log", std::span(argv, argv + argc));
}
