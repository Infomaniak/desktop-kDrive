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
#include "propagation/executor/executorworker.h"
#include "test_utility/localtemporarydirectory.h"
#include "mocks/libsyncengine/vfs/mockvfs.h"

namespace KDC {

class TestExecutorWorker : public CppUnit::TestFixture, public TestBase {
        CPPUNIT_TEST_SUITE(TestExecutorWorker);
        CPPUNIT_TEST(testCheckLiteSyncInfoForCreate);
        CPPUNIT_TEST(testAffectedUpdateTree);
        CPPUNIT_TEST(testTargetUpdateTree);
        CPPUNIT_TEST(testRemoveDependentOps);
        CPPUNIT_TEST(testForbiddenCreateCancelsDependentOps);
        CPPUNIT_TEST(testIsValidDestination);
        CPPUNIT_TEST(testTerminatedJobsQueue);
        CPPUNIT_TEST(testPropagateConflictToDbAndTree);
        CPPUNIT_TEST(testDeleteOpNodes);
        CPPUNIT_TEST(testHandleOpsFileNotFound);
        CPPUNIT_TEST(testHandleUnexpectedDehydratedPlaceholder);
        CPPUNIT_TEST(testHandleUnexpectedDehydratedPlaceholderHydratedMeanwhile);
        CPPUNIT_TEST(testHandleUnexpectedDehydratedPlaceholderReplacedMeanwhile);
        CPPUNIT_TEST(testHandleUnexpectedDehydratedPlaceholderChangedBeforeDeletion);
        CPPUNIT_TEST(testHandleUnexpectedDehydratedPlaceholderNotInDb);
        CPPUNIT_TEST(testHandleUnexpectedDehydratedPlaceholderWithoutLocalNode);
        CPPUNIT_TEST(testInitSyncFileItem);
        CPPUNIT_TEST(testHandlePathContainsSymlinkError);
        CPPUNIT_TEST(testHandleLocalDeleteAccessError);
        CPPUNIT_TEST(testHandleLocalCreateAccessErrorWithEscalation);
        CPPUNIT_TEST(testHandleLocalCreateAccessErrorWithMovedDestination);
        CPPUNIT_TEST(testCheckAlreadyExcluded);
        CPPUNIT_TEST(testLateJobCallbacksAfterStop);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp() override;
        void tearDown() override;

    private:
        void testCheckLiteSyncInfoForCreate();
        void testAffectedUpdateTree();
        void testTargetUpdateTree();
        void testRemoveDependentOps();
        void testForbiddenCreateCancelsDependentOps();
        void testIsValidDestination();
        void testTerminatedJobsQueue();
        void testPropagateConflictToDbAndTree();
        void testInitSyncFileItem();
        void testDeleteOpNodes();
        void testHandleOpsFileNotFound();
        void testHandleUnexpectedDehydratedPlaceholder();
        void testHandleUnexpectedDehydratedPlaceholderHydratedMeanwhile();
        void testHandleUnexpectedDehydratedPlaceholderReplacedMeanwhile();
        void testHandleUnexpectedDehydratedPlaceholderChangedBeforeDeletion();
        void testHandleUnexpectedDehydratedPlaceholderNotInDb();
        void testHandleUnexpectedDehydratedPlaceholderWithoutLocalNode();
        void testHandlePathContainsSymlinkError();
        void testHandleLocalDeleteAccessError();
        void testHandleLocalCreateAccessErrorWithEscalation();
        void testHandleLocalCreateAccessErrorWithMovedDestination();
        void testCheckAlreadyExcluded();
        void testLateJobCallbacksAfterStop();

        bool opsExist(SyncOpPtr op);

        struct UnexpectedDehydratedPlaceholder {
                SyncPath localFilePath;
                NodeId localNodeId;
                DbNodeId dbNodeId = 0;
                std::shared_ptr<Node> remoteNode;
                SyncOpPtr failedUploadOp;
                SyncOpPtr dependentOp;
        };
        UnexpectedDehydratedPlaceholder setUpUnexpectedDehydratedPlaceholder(const SyncName &fileName);
        ExitInfo handleUnexpectedDehydratedPlaceholder(SyncOpPtr failedUploadOp);
        static void mockIsDehydratedPlaceholder(bool isDehydratedPlaceholder);
        bool dbNodeExists(DbNodeId dbNodeId) const;
        SyncOpPtr generateSyncOperation(const DbNodeId dbNodeId, const SyncName &filename,
                                        const OperationType opType = OperationType::None);
        SyncOpPtr generateSyncOperationWithNestedNodes(const DbNodeId dbNodeId, const SyncName &filename,
                                                       const OperationType opType, const NodeType nodeType);

        std::shared_ptr<SyncPal> _syncPal = nullptr;
        std::shared_ptr<MockVfs<VfsOff>> _mockVfs = nullptr;
        int _driveDbId = 0;
        Sync _sync;
        std::shared_ptr<ExecutorWorker> _executorWorker = nullptr;
        LocalTemporaryDirectory _localTempDir{"TestExecutorWorker"};
};

} // namespace KDC
