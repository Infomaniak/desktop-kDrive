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

#include "testincludes.h"

namespace KDC {

class TestLinuxUpdater final : public CppUnit::TestFixture, public TestBase {
        CPPUNIT_TEST_SUITE(TestLinuxUpdater);
        CPPUNIT_TEST(testInstallTargetPath);
        CPPUNIT_TEST(testInstallReplacesPublishedName);
        CPPUNIT_TEST(testConsecutiveInstallsKeepOneAppImage);
        CPPUNIT_TEST(testHasEnoughSpace);
        CPPUNIT_TEST(testCheckMinOsVersion);
        CPPUNIT_TEST(testInstallUpdateRestarts);
        CPPUNIT_TEST(testRecoveredDownloadRestarts);
        CPPUNIT_TEST(testRelaunchFailureCanBeRetried);
        CPPUNIT_TEST(testOutdatedUpdateDoesNotRestart);
        CPPUNIT_TEST(testAutomaticInstallDefersRestart);
        CPPUNIT_TEST(testChannelChangeDoesNotInstall);
        CPPUNIT_TEST_SUITE_END();

    private:
        void testInstallTargetPath();
        void testInstallReplacesPublishedName();
        void testConsecutiveInstallsKeepOneAppImage();
        void testHasEnoughSpace();
        void testCheckMinOsVersion();
        void testInstallUpdateRestarts();
        void testRecoveredDownloadRestarts();
        void testRelaunchFailureCanBeRetried();
        void testOutdatedUpdateDoesNotRestart();
        void testAutomaticInstallDefersRestart();
        void testChannelChangeDoesNotInstall();
};

} // namespace KDC
