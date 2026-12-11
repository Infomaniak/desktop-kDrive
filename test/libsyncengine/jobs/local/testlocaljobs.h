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
#include "syncpal/syncpal.h"
#include "test_utility/localtemporarydirectory.h"

using namespace CppUnit;

namespace KDC {

class TestLocalJobs : public CppUnit::TestFixture, public TestBase {
    public:
        CPPUNIT_TEST_SUITE(TestLocalJobs);
        CPPUNIT_TEST(testLocalJobs);
        CPPUNIT_TEST(testLocalMoveJobThroughSymlink);
        CPPUNIT_TEST(testLocalDeleteJob);
        CPPUNIT_TEST(testDeleteFilesWithDuplicateNames);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        CPPUNIT_TEST(testDeleteExcludedDehydratedPlaceholderJob);
#endif
        CPPUNIT_TEST(testGenericLocalDeleteJobHardDelete);
        CPPUNIT_TEST(testGenericLocalDeleteJobWithUndeletableItem);
        CPPUNIT_TEST(testGenericLocalDeleteJobWithUnclassifiedDeleteFailure);
        CPPUNIT_TEST(testGenericLocalDeleteJobDeleteFailureExitInfo);
        CPPUNIT_TEST(testOpenFileJob);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp() override;
        void tearDown() override;

    protected:
        void testLocalJobs();
        void testLocalMoveJobThroughSymlink();
        void testLocalDeleteJob();
        void testDeleteFilesWithDuplicateNames();
        void testDeleteExcludedDehydratedPlaceholderJob();
        void testGenericLocalDeleteJobHardDelete();
        void testGenericLocalDeleteJobWithUndeletableItem();
        void testGenericLocalDeleteJobWithUnclassifiedDeleteFailure();
        void testGenericLocalDeleteJobDeleteFailureExitInfo();
        void testGenericLocalDeleteJobWithLinkedParent();
        void testHydratePlaceHolderJob();
        void testOpenFileJob();

    private:
        std::shared_ptr<SyncPal> _syncPal = nullptr;
        LocalTemporaryDirectory _localTempDir{"TestLocalJobs"};
};

} // namespace KDC
