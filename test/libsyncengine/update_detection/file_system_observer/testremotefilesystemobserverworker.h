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

#include "test_classes/syncpaltest.h"
#include "test_utility/localtemporarydirectory.h"

using namespace CppUnit;

namespace KDC {

class TestRemoteFileSystemObserverWorker : public CppUnit::TestFixture, public TestBase {
        CPPUNIT_TEST_SUITE(TestRemoteFileSystemObserverWorker);
        CPPUNIT_TEST(testGenerateRemoteInitialSnapshot);
        CPPUNIT_TEST(testUpdateSnapshot);
        CPPUNIT_TEST(testCheckSnapshotIntegrity);
        CPPUNIT_TEST(testParseCorruptedAndTruncatedCsvReplies);
        CPPUNIT_TEST(testInsertItemWithUnsafeName);
        CPPUNIT_TEST(testInsertSyncedItemWithUnsafeName);
        CPPUNIT_TEST(testProcessPathlessTrashAction);
        CPPUNIT_TEST(testMoveInAndDeleteInSameListingContinue);
        CPPUNIT_TEST(testExtractActionInfo);
        CPPUNIT_TEST(testCreateActionInfoListWithUnsafeName);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp() override;
        void tearDown() override;

    protected:
        void testGenerateRemoteInitialSnapshot();
        void testUpdateSnapshot();
        void testCheckSnapshotIntegrity();
        void testParseCorruptedAndTruncatedCsvReplies();
        void testInsertItemWithUnsafeName();
        void testInsertSyncedItemWithUnsafeName();
        void testProcessPathlessTrashAction();
        void testMoveInAndDeleteInSameListingContinue();
        void testExtractActionInfo();
        void testCreateActionInfoListWithUnsafeName();

    private:
        log4cplus::Logger _logger;
        std::shared_ptr<SyncPalTest> _syncPal;

        DriveDbId _driveDbId{0};
        UserDbId _userDbId{1}; // Valid default value
        DriveId _driveId{0};

        NodeId _testFolderId;
        NodeId _testFileId;

        LocalTemporaryDirectory _localTempDir{"testRemoteFileSystemObserverWorker"};
};

} // namespace KDC
