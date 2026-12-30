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

#include "testexecutorworker.h"

#include "propagation/executor/executorworker.h"
#include "io/filestat.h"
#include "io/iohelper.h"
#include "keychainmanager/keychainmanager.h"
#include "mocks/mockkeychainstorage.h"
#include "mocks/libsyncengine/vfs/mockvfs.h"
#include "propagation/executor/filerescuer.h"
#include "requests/parameterscache.h"
#include "jobs/network/kDrive_API/upload/uploadjob.h"

#include "mocks/libcommonserver/db/mockdb.h"
#include "test_classes/testsituationgenerator.h"
#include "test_utility/testhelpers.h"
#include "test_utility/iohelpertestutilities.h"
#include "test_utility/localtemporarydirectory.h"
#include "test_utility/remotetemporarydirectory.h"

#include <memory>

namespace KDC {

namespace {
class LateCallbackJob final : public SyncJob {
    public:
        ExitInfo runJob() override { return ExitCode::Ok; }
};
} // namespace

void TestExecutorWorker::setUp() {
    TestBase::start();
    const testhelpers::TestVariables testVariables;

    const std::string localPathStr = _localTempDir.path().string();

    // Insert api token into keystore
    ApiToken apiToken;
    apiToken.setAccessToken(testVariables.apiToken);

    const std::string keychainKey("123");
    (void) KeyChainManager::instance(std::make_shared<MockKeyChainStorage>());
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    // Create parmsDb
    (void) ParmsDb::instance(_localTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);

    // Insert user, account, drive & sync
    int userId(12321);
    User user(1, userId, keychainKey);
    (void) ParmsDb::instance()->insertUser(user);

    int accountId(atoi(testVariables.accountId.c_str()));
    Account account(1, accountId, user.dbId(), "account1");
    (void) ParmsDb::instance()->insertAccount(account);

    _driveDbId = 1;
    int driveId = atoi(testVariables.driveId.c_str());
    Drive drive(_driveDbId, driveId, account.dbId(), std::string(), 0, std::string());
    (void) ParmsDb::instance()->insertDrive(drive);

    _sync = Sync(1, drive.dbId(), localPathStr, "", testVariables.remotePath);
    const auto syncDbPath = MockDb::makeDbName(userId, accountId, driveId, _sync.dbId());
    _sync.setDbPath(syncDbPath);
    (void) ParmsDb::instance()->insertSync(_sync);

    _mockVfs = std::make_shared<MockVfs<VfsOff>>(VfsSetupParams(Log::instance()->getLogger()));
    _syncPal = std::make_shared<SyncPal>(_mockVfs, _sync.dbId(), KDRIVE_VERSION_STRING);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers(std::chrono::seconds(0));
    _syncPal->syncDb()->setAutoDelete(true);

    _executorWorker = std::make_shared<ExecutorWorker>(_syncPal, "Executor", "EXEC");
}

void TestExecutorWorker::tearDown() {
    IoHelperTestUtilities::resetFunctions();
    ParmsDb::instance()->close();
    ParmsDb::reset();
    if (_syncPal && _syncPal->syncDb()) {
        _syncPal->syncDb()->close();
    }
    TestBase::stop();
}

void TestExecutorWorker::testCheckLiteSyncInfoForCreate() {
#if defined(KD_MACOS)
    _executorWorker = std::make_shared<ExecutorWorker>(_syncPal, "Executor", "EXEC");


    //   Setup dummy values. Test inputs are set in the callbacks defined below.
    const auto opPtr = std::make_shared<SyncOperation>();
    opPtr->setTargetSide(ReplicaSide::Remote);
    const auto node =
            std::make_shared<Node>(1, ReplicaSide::Local, Str2SyncName("test_file.txt"), NodeType::File, OperationType::None,
                                   "1234", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node->moveTo(_syncPal->updateTree(ReplicaSide::Local)->rootNode()));
    opPtr->setAffectedNode(node);
    // A hydrated placeholder.
    {
        auto mockStatus = []([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) {
            vfsStatus.isPlaceholder = true;
            vfsStatus.isHydrated = true;
            vfsStatus.isSyncing = false;
            vfsStatus.progress = 0;
            return ExitCode::Ok;
        };
        _mockVfs->setMockStatus(mockStatus);
        bool isDehydratedPlaceholder = false;
        _executorWorker->checkLiteSyncInfoForCreate(opPtr, "/", isDehydratedPlaceholder);

        CPPUNIT_ASSERT(!isDehydratedPlaceholder);
    }

    // A dehydrated placeholder.
    {
        auto mockStatus = []([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) {
            vfsStatus.isPlaceholder = true;
            vfsStatus.isHydrated = false;
            vfsStatus.isSyncing = false;
            vfsStatus.progress = 0;
            return ExitCode::Ok;
        };
        _mockVfs->setMockStatus(mockStatus);
        bool isDehydratedPlaceholder = false;
        _executorWorker->checkLiteSyncInfoForCreate(opPtr, "/", isDehydratedPlaceholder);

        CPPUNIT_ASSERT(isDehydratedPlaceholder);
    }

    // A partially hydrated placeholder (syncing item).
    {
        auto mockStatus = [&]([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) {
            vfsStatus.isPlaceholder = true;
            vfsStatus.isHydrated = false;
            vfsStatus.isSyncing = true;
            vfsStatus.progress = 30;
            return ExitCode::Ok;
        };
        _mockVfs->setMockStatus(mockStatus);
        bool isDehydratedPlaceholder = false;
        _executorWorker->checkLiteSyncInfoForCreate(opPtr, "/", isDehydratedPlaceholder);

        CPPUNIT_ASSERT(!isDehydratedPlaceholder);
    }

    // Not a placeholder.
    {
        auto mockStatus = [&]([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) {
            vfsStatus.isPlaceholder = false;
            vfsStatus.isHydrated = false;
            vfsStatus.isSyncing = false;
            vfsStatus.progress = 0;
            return ExitCode::Ok;
        };
        _mockVfs->setMockStatus(mockStatus);
        bool isDehydratedPlaceholder = false;
        _executorWorker->checkLiteSyncInfoForCreate(opPtr, "/", isDehydratedPlaceholder);

        CPPUNIT_ASSERT(!isDehydratedPlaceholder);
    }
#endif
}

SyncOpPtr TestExecutorWorker::generateSyncOperation(const DbNodeId dbNodeId, const SyncName &filename,
                                                    const OperationType opType) {
    _syncPal->updateTree(ReplicaSide::Local)->clear();
    _syncPal->updateTree(ReplicaSide::Remote)->clear();

    const auto node = std::make_shared<Node>(dbNodeId, ReplicaSide::Local, filename, NodeType::File, OperationType::None, "lid",
                                             testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node->moveTo(_syncPal->updateTree(ReplicaSide::Local)->rootNode()));
    const auto correspondingNode =
            std::make_shared<Node>(dbNodeId, ReplicaSide::Remote, filename, NodeType::File, OperationType::None, "rid",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(correspondingNode->moveTo(_syncPal->updateTree(ReplicaSide::Remote)->rootNode()));

    auto op = std::make_shared<SyncOperation>();
    op->setAffectedNode(node);
    op->setCorrespondingNode(correspondingNode);
    op->setType(opType);

    return op;
}


SyncOpPtr TestExecutorWorker::generateSyncOperationWithNestedNodes(const DbNodeId dbNodeId, const SyncName &parentFilename,
                                                                   const OperationType opType, const NodeType nodeType) {
    _syncPal->updateTree(ReplicaSide::Local)->clear();
    _syncPal->updateTree(ReplicaSide::Remote)->clear();

    auto parentNode = std::make_shared<Node>(dbNodeId, ReplicaSide::Local, parentFilename, NodeType::Directory,
                                             OperationType::None, "local_parent_id", testhelpers::defaultTime,
                                             testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(parentNode->moveTo(_syncPal->updateTree(ReplicaSide::Local)->rootNode()));

    auto node = std::make_shared<Node>(dbNodeId, ReplicaSide::Local, Str("test_file.txt"), nodeType, OperationType::None,
                                       "local_child_id", testhelpers::defaultTime, testhelpers::defaultTime,
                                       testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node->moveTo(parentNode));

    auto correspondingNode = std::make_shared<Node>(dbNodeId, ReplicaSide::Remote, Str("test_file.txt"), nodeType,
                                                    OperationType::None, "remote_child_id", testhelpers::defaultTime,
                                                    testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(correspondingNode->moveTo(_syncPal->updateTree(ReplicaSide::Remote)->rootNode()));

    SyncOpPtr op = std::make_shared<SyncOperation>();
    op->setAffectedNode(node);
    op->setCorrespondingNode(correspondingNode);
    op->setType(opType);

    return op;
}

class ExecutorWorkerMock : public ExecutorWorker {
    public:
        ExecutorWorkerMock(std::shared_ptr<SyncPal> syncPal, const std::string &name, const std::string &shortName) :
            ExecutorWorker(syncPal, name, shortName) {};

        using ArgsMap = std::map<std::shared_ptr<Node>, std::shared_ptr<Node>>;
        void setCorrespondingNodeInOtherTree(ArgsMap nodeMap) { _correspondingNodeInOtherTree = nodeMap; };

    protected:
        ArgsMap _correspondingNodeInOtherTree;
        virtual std::shared_ptr<Node> correspondingNodeInOtherTree(const std::shared_ptr<Node> node) {
            if (auto it = _correspondingNodeInOtherTree.find(node); it != _correspondingNodeInOtherTree.cend()) {
                return it->second;
            }

            return nullptr;
        };
};

void TestExecutorWorker::testIsValidDestination() {
    // Always true if the target side is local or unknown
    {
        SyncOpPtr op = generateSyncOperation(1, Str("test_file.txt"));
        CPPUNIT_ASSERT(_executorWorker->isValidDestination(op));
    }
    // Always true if the operation is not of type Create
    {
        SyncOpPtr op = generateSyncOperation(1, Str("test_file.txt"));
        op->setTargetSide(ReplicaSide::Remote);
        CPPUNIT_ASSERT(_executorWorker->isValidDestination(op));
    }
    // Always true if the item is created on the local replica at the root of the synchronisation folder
    {
        SyncOpPtr op = generateSyncOperation(1, Str("parent_dir"));
        op->setTargetSide(ReplicaSide::Remote);
        CPPUNIT_ASSERT(_executorWorker->isValidDestination(op));
    }

    const auto executorWorkerMock = std::shared_ptr<ExecutorWorkerMock>(new ExecutorWorkerMock(_syncPal, "Executor", "EXEC"));
    // False if the item created on the local replica is not at the root of the synchronisation folder and has no
    // corresponding parent node.
    {
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_file.txt"), OperationType::Create, NodeType::File);
        executorWorkerMock->setCorrespondingNodeInOtherTree({{op->affectedNode()->parentNode(), nullptr}});
        op->setTargetSide(ReplicaSide::Remote);
        CPPUNIT_ASSERT(!executorWorkerMock->isValidDestination(op));
    }

    const auto root = _syncPal->updateTree(ReplicaSide::Remote)->rootNode();

    // False if the item created on the local replica is a file and has Common Documents as corresponding parent node.
    {
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_file.txt"), OperationType::Create, NodeType::File);
        op->setTargetSide(ReplicaSide::Remote);

        const auto correspondingParentCommonDocsNode = std::make_shared<Node>(
                666, ReplicaSide::Remote, Utility::commonDocumentsFolderName(), NodeType::Directory, OperationType::None,
                "common_docs_id", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
        CPPUNIT_ASSERT(correspondingParentCommonDocsNode->moveTo(root));

        executorWorkerMock->setCorrespondingNodeInOtherTree(
                {{op->affectedNode()->parentNode(), correspondingParentCommonDocsNode}});
        CPPUNIT_ASSERT(!executorWorkerMock->isValidDestination(op));
    }

    // False if a file is created at root level on the local replica and the sync is an advanced sync with Common documents as
    // target remote folder.
    {
        _syncPal->_syncInfo.targetPath = Utility::commonDocumentsFolderPath();
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_file.txt"), OperationType::Create, NodeType::File);
        executorWorkerMock->setCorrespondingNodeInOtherTree({{op->affectedNode()->parentNode(), root}});
        op->setTargetSide(ReplicaSide::Remote);
        CPPUNIT_ASSERT(!executorWorkerMock->isValidDestination(op));
    }

    // True if a directory is created at root level on the local replica and the sync is an advanced sync with Common documents as
    // target remote folder.
    {
        _syncPal->_syncInfo.targetPath = Utility::commonDocumentsFolderPath();
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_directory"), OperationType::Create, NodeType::Directory);
        executorWorkerMock->setCorrespondingNodeInOtherTree({{op->affectedNode()->parentNode(), root}});
        op->setTargetSide(ReplicaSide::Remote);
        CPPUNIT_ASSERT(executorWorkerMock->isValidDestination(op));
    }

    // True if the item created on the local replica is a directory and has Common Documents as corresponding parent node.
    {
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_dir"), OperationType::Create, NodeType::Directory);
        op->setTargetSide(ReplicaSide::Remote);

        const auto correspondingParentCommonDocsNode = std::make_shared<Node>(
                666, ReplicaSide::Remote, Utility::commonDocumentsFolderName(), NodeType::Directory, OperationType::None,
                "common_docs_id", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
        CPPUNIT_ASSERT(correspondingParentCommonDocsNode->moveTo(root));

        executorWorkerMock->setCorrespondingNodeInOtherTree(
                {{op->affectedNode()->parentNode(), correspondingParentCommonDocsNode}});
        CPPUNIT_ASSERT(executorWorkerMock->isValidDestination(op));
    }

    // False if the item is created on the local replica is a file and has Shared as corresponding parent node.
    {
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_file.txt"), OperationType::Create, NodeType::File);
        op->setTargetSide(ReplicaSide::Remote);

        const auto correspondingParentSharedNode = std::make_shared<Node>(
                777, ReplicaSide::Remote, Utility::sharedFolderName(), NodeType::Directory, OperationType::None, "shared_id",
                testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
        CPPUNIT_ASSERT(correspondingParentSharedNode->moveTo(root));

        executorWorkerMock->setCorrespondingNodeInOtherTree({{op->affectedNode()->parentNode(), correspondingParentSharedNode}});
        CPPUNIT_ASSERT(!executorWorkerMock->isValidDestination(op));
    }

    // False if the item created on the local replica is a directory and has Shared as corresponding parent node.
    {
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_dir"), OperationType::Create, NodeType::Directory);
        op->setTargetSide(ReplicaSide::Remote);

        const auto correspondingParentSharedNode = std::make_shared<Node>(
                777, ReplicaSide::Remote, Utility::sharedFolderName(), NodeType::Directory, OperationType::None, "shared_id",
                testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
        CPPUNIT_ASSERT(correspondingParentSharedNode->moveTo(root));

        executorWorkerMock->setCorrespondingNodeInOtherTree({{op->affectedNode()->parentNode(), correspondingParentSharedNode}});
        CPPUNIT_ASSERT(!executorWorkerMock->isValidDestination(op));
    }

    // False if a file is created at root level on the local replica and the sync is an advanced sync with Shared as target
    // remote folder.
    {
        _syncPal->_syncInfo.targetPath = Utility::sharedFolderPath();
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_file.txt"), OperationType::Create, NodeType::File);
        executorWorkerMock->setCorrespondingNodeInOtherTree({{op->affectedNode()->parentNode(), root}});
        op->setTargetSide(ReplicaSide::Remote);
        CPPUNIT_ASSERT(!executorWorkerMock->isValidDestination(op));
    }
    // False if a directory is created at root level on the local replica and the sync is an advanced sync with Shared as target
    // remote folder.
    {
        _syncPal->_syncInfo.targetPath = Utility::sharedFolderPath();
        SyncOpPtr op = generateSyncOperationWithNestedNodes(1, Str("test_directory"), OperationType::Create, NodeType::Directory);
        executorWorkerMock->setCorrespondingNodeInOtherTree({{op->affectedNode()->parentNode(), root}});
        op->setTargetSide(ReplicaSide::Remote);
        CPPUNIT_ASSERT(!executorWorkerMock->isValidDestination(op));
    }
}

void TestExecutorWorker::testTerminatedJobsQueue() {
    TerminatedJobsQueue terminatedJobsQueue;

    int ended = 0; // count the number of ended threads

    // Function objects to be used in the thread
    std::function inserter = [&terminatedJobsQueue, &ended](const UniqueId id) {
        terminatedJobsQueue.push(id);
        ended++;
    };
    std::function popper = [&terminatedJobsQueue, &ended]() {
        terminatedJobsQueue.pop();
        ended++;
    };
    std::function fronter = [&terminatedJobsQueue, &ended]() {
        [[maybe_unused]] auto foo = terminatedJobsQueue.front();
        ended++;
    };
    std::function emptyChecker = [&terminatedJobsQueue, &ended]() {
        [[maybe_unused]] auto foo = terminatedJobsQueue.empty();
        ended++;
    };

    // Check that all functions are thread safe
    terminatedJobsQueue.lock(); // Lock the queue for the current thread

    std::thread t1(inserter, 1);
    Utility::msleep(10); // Give enough time for the thread to terminate
    CPPUNIT_ASSERT_EQUAL(0, ended);

    std::thread t2(fronter);
    Utility::msleep(10);
    CPPUNIT_ASSERT_EQUAL(0, ended);

    std::thread t3(popper);
    Utility::msleep(10);
    CPPUNIT_ASSERT_EQUAL(0, ended);

    std::thread t4(emptyChecker);
    Utility::msleep(10);
    CPPUNIT_ASSERT_EQUAL(0, ended);

    terminatedJobsQueue.unlock(); // Unlock the queue for the current thread
    Utility::msleep(10);
    CPPUNIT_ASSERT_EQUAL(4, ended);

    t1.join();
    t2.join();
    t3.join();
    t4.join(); // Wait for all threads to finish.
}

void TestExecutorWorker::testLateJobCallbacksAfterStop() {
    const auto job = std::make_shared<LateCallbackJob>();
    _executorWorker->setJobCallbacks(job);
    job->setMainCallback([]([[maybe_unused]] const UniqueId jobId) {});

    const std::weak_ptr<ExecutorWorker> weakExecutor = _executorWorker;
    _executorWorker.reset();
    _syncPal->clearProgressInfo();

    CPPUNIT_ASSERT(weakExecutor.expired());
    CPPUNIT_ASSERT(!_syncPal->setProgress(SyncPath("late-callback"), 1));

    // Both callbacks used to retain raw pointers into state released by SyncPal::stop().
    job->setProgress(1);
    CPPUNIT_ASSERT(job->runSynchronously());
}

void TestExecutorWorker::testPropagateConflictToDbAndTree() {
    bool propagateChange = false;
    const auto syncOp = generateSyncOperation(1, Str("test"));

    // Conflict types involving no special treatment, just propagate changes to DB.
    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::CreateParentDelete));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(true, propagateChange);

    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::MoveDelete));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(true, propagateChange);

    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::MoveParentDelete));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(true, propagateChange);

    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::MoveMoveCycle));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(true, propagateChange);

    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::None));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(true, propagateChange);

    /// EditDelete conflict : apply normal behavior only if the operation type is Delete.
    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::EditDelete));
    syncOp->setType(OperationType::Delete);
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(true, propagateChange);

    // EditDelete conflict : Do nothing if operation type is different from Delete.
    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::EditDelete));
    syncOp->setType(OperationType::Move);
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(false, propagateChange);

    // Conflict types involving special treatment
    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::EditEdit));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(false, propagateChange);

    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::CreateCreate));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(false, propagateChange);

    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::MoveCreate));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(false, propagateChange);

    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::MoveMoveDest));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(false, propagateChange);

    syncOp->setConflict(Conflict(syncOp->affectedNode(), syncOp->correspondingNode(), ConflictType::MoveMoveSource));
    _executorWorker->propagateConflictToDbAndTree(syncOp, propagateChange);
    CPPUNIT_ASSERT_EQUAL(false, propagateChange);
}

void TestExecutorWorker::testInitSyncFileItem() {
    (void) _syncPal->updateTree(ReplicaSide::Local)->deleteNode("lid");
    (void) _syncPal->updateTree(ReplicaSide::Remote)->deleteNode("rid");

    const auto localNode =
            std::make_shared<Node>(ReplicaSide::Local, Str("test_file.txt"), NodeType::File, OperationType::None, "lid",
                                   testhelpers::defaultTime, testhelpers::defaultTime + 1, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localNode->moveTo(_syncPal->updateTree(ReplicaSide::Local)->rootNode()));
    const auto remoteNode =
            std::make_shared<Node>(ReplicaSide::Remote, Str("test_file.txt"), NodeType::File, OperationType::None, "rid",
                                   testhelpers::defaultTime + 2, testhelpers::defaultTime + 3, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteNode->moveTo(_syncPal->updateTree(ReplicaSide::Remote)->rootNode()));

    // General case
    {
        auto syncOp = std::make_shared<SyncOperation>();
        syncOp->setAffectedNode(localNode);
        syncOp->setCorrespondingNode(remoteNode);
        syncOp->setType(OperationType::Create);
        syncOp->setTargetSide(ReplicaSide::Remote);

        SyncFileItem syncFileItem;
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(NodeType::File, syncFileItem.type());
        CPPUNIT_ASSERT_EQUAL(ConflictType::None, syncFileItem.conflict());
        CPPUNIT_ASSERT_EQUAL(testhelpers::defaultTime, syncFileItem.creationTime());
        CPPUNIT_ASSERT_EQUAL(testhelpers::defaultTime + 1, syncFileItem.modTime());
        CPPUNIT_ASSERT_EQUAL(testhelpers::defaultFileSize, syncFileItem.size());
        CPPUNIT_ASSERT_EQUAL(SyncPath("test_file.txt"), syncFileItem.path());
        CPPUNIT_ASSERT(!syncFileItem.newPath().has_value());
        CPPUNIT_ASSERT(syncFileItem.localNodeId().has_value());
        CPPUNIT_ASSERT_EQUAL(std::string("lid"), syncFileItem.localNodeId().value());
        CPPUNIT_ASSERT(syncFileItem.remoteNodeId().has_value());
        CPPUNIT_ASSERT_EQUAL(std::string("rid"), syncFileItem.remoteNodeId().value());
    }

    // Test SyncItem::instruction and SyncItem::direction
    {
        auto syncOp = std::make_shared<SyncOperation>();
        syncOp->setAffectedNode(localNode);
        syncOp->setCorrespondingNode(remoteNode);
        syncOp->setTargetSide(ReplicaSide::Remote);
        SyncFileItem syncFileItem;

        syncOp->setType(OperationType::Create);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Put,
                             syncFileItem.instruction()); // Local create to be propagated to remote
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Up, syncFileItem.direction());

        syncOp->setType(OperationType::Delete);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Remove,
                             syncFileItem.instruction()); // Local delete to be propagated to remote
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Up, syncFileItem.direction());

        syncOp->setType(OperationType::Edit);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Update,
                             syncFileItem.instruction()); // Local edit to be propagated to remote
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Up, syncFileItem.direction());

        localNode->setMoveOriginInfos(
                {Str("test_file2.txt"), _syncPal->updateTree(ReplicaSide::Local)->rootNode()->id().value()});
        syncOp->setType(OperationType::Move);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Move,
                             syncFileItem.instruction()); // Local move to be propagated to remote
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Up, syncFileItem.direction());

        syncOp->setType(OperationType::MoveEdit);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Move,
                             syncFileItem.instruction()); // Local move + edit to be propagated to remote
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Up, syncFileItem.direction());

        syncOp->setAffectedNode(remoteNode);
        syncOp->setCorrespondingNode(localNode);
        syncOp->setTargetSide(ReplicaSide::Local);

        syncOp->setType(OperationType::Create);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Get,
                             syncFileItem.instruction()); // Remote create to be propagated to local
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Down, syncFileItem.direction());

        syncOp->setType(OperationType::Delete);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Remove,
                             syncFileItem.instruction()); // Remote delete to be propagated to local
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Down, syncFileItem.direction());

        syncOp->setType(OperationType::Edit);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Update,
                             syncFileItem.instruction()); // Remote edit to be propagated to local
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Down, syncFileItem.direction());

        remoteNode->setMoveOriginInfos(
                {Str("test_file2.txt"), _syncPal->updateTree(ReplicaSide::Remote)->rootNode()->id().value()});
        syncOp->setType(OperationType::Move);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Move,
                             syncFileItem.instruction()); // Remote move to be propagated to local
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Down, syncFileItem.direction());

        syncOp->setType(OperationType::MoveEdit);
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(SyncFileInstruction::Move,
                             syncFileItem.instruction()); // Remote move + edit to be propagated to local
        CPPUNIT_ASSERT_EQUAL(SyncDirection::Down, syncFileItem.direction());
    }

    // Move special case
    {
        (void) _syncPal->updateTree(ReplicaSide::Local)->clear();
        (void) _syncPal->updateTree(ReplicaSide::Remote)->clear();

        const auto localParentNode =
                std::make_shared<Node>(ReplicaSide::Local, Str("parent_dir"), NodeType::Directory, OperationType::None, "lid",
                                       testhelpers::defaultTime, testhelpers::defaultTime + 1, testhelpers::defaultFileSize);
        CPPUNIT_ASSERT(localParentNode->moveTo(_syncPal->updateTree(ReplicaSide::Local)->rootNode()));
        const auto remoteParentNode =
                std::make_shared<Node>(ReplicaSide::Remote, Str("parent_dir"), NodeType::Directory, OperationType::None, "rid",
                                       testhelpers::defaultTime + 2, testhelpers::defaultTime + 3, testhelpers::defaultFileSize);
        CPPUNIT_ASSERT(remoteParentNode->moveTo(_syncPal->updateTree(ReplicaSide::Remote)->rootNode()));

        CPPUNIT_ASSERT(remoteNode->moveTo(remoteParentNode));

        // Local move from parent_dir/test_file.txt to /test_file.txt
        localNode->setMoveOriginInfos({"parent_dir/test_file.txt", localParentNode->id().value()});
        localNode->setChangeEvents(OperationType::Move);

        auto syncOp = std::make_shared<SyncOperation>();
        syncOp->setAffectedNode(localNode);
        syncOp->setCorrespondingNode(remoteNode);
        syncOp->setType(OperationType::Move);
        syncOp->setTargetSide(ReplicaSide::Remote);
        SyncFileItem syncFileItem;
        _executorWorker->initSyncFileItem(syncOp, syncFileItem);
        CPPUNIT_ASSERT_EQUAL(NodeType::File, syncFileItem.type());
        CPPUNIT_ASSERT_EQUAL(ConflictType::None, syncFileItem.conflict());
        CPPUNIT_ASSERT_EQUAL(testhelpers::defaultTime, syncFileItem.creationTime());
        CPPUNIT_ASSERT_EQUAL(testhelpers::defaultTime + 1, syncFileItem.modTime());
        CPPUNIT_ASSERT_EQUAL(testhelpers::defaultFileSize, syncFileItem.size());
        CPPUNIT_ASSERT_EQUAL(SyncPath("parent_dir/test_file.txt"), syncFileItem.path());
        CPPUNIT_ASSERT(syncFileItem.newPath().has_value());
        CPPUNIT_ASSERT_EQUAL(SyncPath("test_file.txt"), syncFileItem.newPath().value());
        CPPUNIT_ASSERT(syncFileItem.localNodeId().has_value());
        CPPUNIT_ASSERT_EQUAL(std::string("lid"), syncFileItem.localNodeId().value());
        CPPUNIT_ASSERT(syncFileItem.remoteNodeId().has_value());
        CPPUNIT_ASSERT_EQUAL(std::string("rid"), syncFileItem.remoteNodeId().value());
    }
}

void TestExecutorWorker::testDeleteOpNodes() {
    const auto syncOp = generateSyncOperation(1, Str("test"));
    syncOp->setTargetSide(ReplicaSide::Remote);

    {
        _syncPal->updateTree(ReplicaSide::Local)->insertNode(syncOp->affectedNode());
        _syncPal->updateTree(ReplicaSide::Remote)->insertNode(syncOp->correspondingNode());
        CPPUNIT_ASSERT(_executorWorker->deleteOpNodes(syncOp));
        CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Local)->exists(*syncOp->affectedNode()->id()));
        CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Remote)->exists(*syncOp->correspondingNode()->id()));
    }

    {
        // No corresponding node
        syncOp->setCorrespondingNode(nullptr);
        _syncPal->updateTree(ReplicaSide::Local)->insertNode(syncOp->affectedNode());
        CPPUNIT_ASSERT(_executorWorker->deleteOpNodes(syncOp));
        CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Local)->exists(*syncOp->affectedNode()->id()));
    }
}

void TestExecutorWorker::testHandleOpsFileNotFound() {
    _syncPal->_syncOps->clear();
    _syncPal->setRestart(false);
    const auto syncOp = generateSyncOperationWithNestedNodes(1, Str("parent"), OperationType::Create, NodeType::Directory);
    syncOp->setTargetSide(ReplicaSide::Remote);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(syncOp->affectedNode());
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(syncOp->correspondingNode());

    const auto child = std::make_shared<Node>(ReplicaSide::Local, Str("child.txt"), NodeType::File, OperationType::Create,
                                              "dependent-child-id", testhelpers::defaultTime, testhelpers::defaultTime,
                                              testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(child->moveTo(syncOp->affectedNode()));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(child);
    const auto dependentOp = std::make_shared<SyncOperation>();
    dependentOp->setAffectedNode(child);
    dependentOp->setTargetSide(ReplicaSide::Remote);
    dependentOp->setType(OperationType::Create);
    (void) _syncPal->_syncOps->pushOp(syncOp);
    (void) _syncPal->_syncOps->pushOp(dependentOp);
    _executorWorker->_opList = _syncPal->_syncOps->opSortedList();

    const auto exitInfo = _executorWorker->handleOpsFileNotFound(syncOp, {ExitCode::SystemError, ExitCause::NotFound});
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());

    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(!opsExist(dependentOp));
    CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Local)->exists(*syncOp->affectedNode()->id()));
    CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Remote)->exists(*syncOp->correspondingNode()->id()));
    CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Local)->exists(*child->id()));
}

void TestExecutorWorker::testHandleUnexpectedDehydratedPlaceholder() {
    // An upload rejected because the local file is a dehydrated placeholder (e.g. left over by an incomplete VFS_ON -> VFS_OFF
    // conversion): the placeholder must be removed from the disk and from the DB so that the file is downloaded again on the
    // next sync, instead of being uploaded as an empty file.
    mockIsDehydratedPlaceholder(true);
    const auto placeholder = setUpUnexpectedDehydratedPlaceholder(Str("placeholder.txt"));

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), handleUnexpectedDehydratedPlaceholder(placeholder.failedUploadOp));

    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(!opsExist(placeholder.dependentOp));
    CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Local)->exists(placeholder.localNodeId));
    CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Remote)->exists(*placeholder.remoteNode->id()));
    CPPUNIT_ASSERT(!std::filesystem::exists(placeholder.localFilePath));
    CPPUNIT_ASSERT(!dbNodeExists(placeholder.dbNodeId));
}

void TestExecutorWorker::testHandleUnexpectedDehydratedPlaceholderHydratedMeanwhile() {
    // The error is handled after the upload job completed: a file hydrated in the meantime holds user data and must be kept.
    mockIsDehydratedPlaceholder(false);
    const auto placeholder = setUpUnexpectedDehydratedPlaceholder(Str("hydrated_meanwhile.txt"));

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), handleUnexpectedDehydratedPlaceholder(placeholder.failedUploadOp));

    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(!opsExist(placeholder.dependentOp));
    CPPUNIT_ASSERT(std::filesystem::exists(placeholder.localFilePath));
    CPPUNIT_ASSERT(dbNodeExists(placeholder.dbNodeId));
    CPPUNIT_ASSERT(_syncPal->updateTree(ReplicaSide::Local)->exists(placeholder.localNodeId));
}

void TestExecutorWorker::testHandleUnexpectedDehydratedPlaceholderReplacedMeanwhile() {
    // A file replaced in the meantime by another one at the same path must be kept, even if it is a dehydrated placeholder.
    mockIsDehydratedPlaceholder(true);
    const auto placeholder = setUpUnexpectedDehydratedPlaceholder(Str("replaced_meanwhile.txt"));
    const SyncPath movedFilePath = _syncPal->localPath() / Str("moved_away.txt");
    std::filesystem::rename(placeholder.localFilePath, movedFilePath);
    testhelpers::generateOrEditTestFile(placeholder.localFilePath);

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), handleUnexpectedDehydratedPlaceholder(placeholder.failedUploadOp));

    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(std::filesystem::exists(placeholder.localFilePath));
    CPPUNIT_ASSERT(std::filesystem::exists(movedFilePath));
    CPPUNIT_ASSERT(dbNodeExists(placeholder.dbNodeId));
}

void TestExecutorWorker::testHandleUnexpectedDehydratedPlaceholderChangedBeforeDeletion() {
    // The item is checked again just before its deletion: if it was hydrated after the DB cleanup, it is kept and, no longer
    // being in the DB, it will be detected as a new local item.
    int32_t checkCount = 0;
    IoHelperTestUtilities::setIsDehydratedPlaceholderFunction(
            [&checkCount](const SyncPath &, bool &isDehydrated, IoError &ioError) {
                isDehydrated = ++checkCount == 1;
                ioError = IoError::Success;
                return true;
            });
    const auto placeholder = setUpUnexpectedDehydratedPlaceholder(Str("changed_before_deletion.txt"));

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), handleUnexpectedDehydratedPlaceholder(placeholder.failedUploadOp));

    CPPUNIT_ASSERT_EQUAL(static_cast<int32_t>(2), checkCount);
    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(std::filesystem::exists(placeholder.localFilePath));
    CPPUNIT_ASSERT(!dbNodeExists(placeholder.dbNodeId));
}

TestExecutorWorker::UnexpectedDehydratedPlaceholder TestExecutorWorker::setUpUnexpectedDehydratedPlaceholder(
        const SyncName &fileName) {
    _syncPal->_syncOps->clear();
    _syncPal->setRestart(false);

    UnexpectedDehydratedPlaceholder placeholder;
    placeholder.localFilePath = _syncPal->localPath() / fileName;
    testhelpers::generateOrEditTestFile(placeholder.localFilePath);
    CPPUNIT_ASSERT(IoHelper::getNodeId(placeholder.localFilePath, placeholder.localNodeId));

    bool constraintError = false;
    const DbNode dbNode(_syncPal->syncDb()->rootNode().nodeId(), fileName, fileName, placeholder.localNodeId,
                        "remote-" + placeholder.localNodeId, testhelpers::defaultTime, testhelpers::defaultTime,
                        testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(dbNode, placeholder.dbNodeId, constraintError));

    const auto localNode = std::make_shared<Node>(placeholder.dbNodeId, ReplicaSide::Local, fileName, NodeType::File,
                                                  OperationType::Edit, placeholder.localNodeId, testhelpers::defaultTime,
                                                  testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localNode->moveTo(_syncPal->updateTree(ReplicaSide::Local)->rootNode()));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localNode);
    placeholder.remoteNode =
            std::make_shared<Node>(placeholder.dbNodeId, ReplicaSide::Remote, fileName, NodeType::File, OperationType::None,
                                   "remote-" + placeholder.localNodeId, testhelpers::defaultTime, testhelpers::defaultTime,
                                   testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(placeholder.remoteNode->moveTo(_syncPal->updateTree(ReplicaSide::Remote)->rootNode()));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(placeholder.remoteNode);

    placeholder.failedUploadOp = std::make_shared<SyncOperation>();
    placeholder.failedUploadOp->setAffectedNode(localNode);
    placeholder.failedUploadOp->setCorrespondingNode(placeholder.remoteNode);
    placeholder.failedUploadOp->setTargetSide(ReplicaSide::Remote);
    placeholder.failedUploadOp->setType(OperationType::Edit);

    placeholder.dependentOp = std::make_shared<SyncOperation>();
    placeholder.dependentOp->setAffectedNode(localNode);
    placeholder.dependentOp->setCorrespondingNode(placeholder.remoteNode);
    placeholder.dependentOp->setTargetSide(ReplicaSide::Remote);
    placeholder.dependentOp->setType(OperationType::Move);

    (void) _syncPal->_syncOps->pushOp(placeholder.failedUploadOp);
    (void) _syncPal->_syncOps->pushOp(placeholder.dependentOp);
    _executorWorker->_opList = _syncPal->_syncOps->opSortedList();

    return placeholder;
}

ExitInfo TestExecutorWorker::handleUnexpectedDehydratedPlaceholder(const SyncOpPtr failedUploadOp) {
    const bool initialMoveToTrash = ParametersCache::instance()->parameters().moveToTrash();
    ParametersCache::instance()->parameters().setMoveToTrash(false);
    const auto exitInfo = _executorWorker->handleExecutorError(
            failedUploadOp, {ExitCode::SystemError, ExitCause::UnexpectedDehydratedPlaceholder});
    ParametersCache::instance()->parameters().setMoveToTrash(initialMoveToTrash);
    return exitInfo;
}

void TestExecutorWorker::mockIsDehydratedPlaceholder(const bool isDehydratedPlaceholder) {
    IoHelperTestUtilities::setIsDehydratedPlaceholderFunction(
            [isDehydratedPlaceholder](const SyncPath &, bool &isDehydrated, IoError &ioError) {
                isDehydrated = isDehydratedPlaceholder;
                ioError = IoError::Success;
                return true;
            });
}

bool TestExecutorWorker::dbNodeExists(const DbNodeId dbNodeId) const {
    bool found = false;
    DbNode dbNode;
    CPPUNIT_ASSERT(_syncPal->syncDb()->node(dbNodeId, dbNode, found));
    return found;
}

void TestExecutorWorker::testHandleUnexpectedDehydratedPlaceholderNotInDb() {
    // The upload of a newly detected item has no DB entry: only the local placeholder is removed.
    mockIsDehydratedPlaceholder(true);
    _syncPal->_syncOps->clear();
    _syncPal->setRestart(false);
    const bool initialMoveToTrash = ParametersCache::instance()->parameters().moveToTrash();
    ParametersCache::instance()->parameters().setMoveToTrash(false);

    const SyncName fileName = Str("new_placeholder.txt");
    const SyncPath localFilePath = _syncPal->localPath() / fileName;
    testhelpers::generateOrEditTestFile(localFilePath);
    NodeId localNodeId;
    CPPUNIT_ASSERT(IoHelper::getNodeId(localFilePath, localNodeId));

    const auto localNode =
            std::make_shared<Node>(ReplicaSide::Local, fileName, NodeType::File, OperationType::Create, localNodeId,
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localNode->moveTo(_syncPal->updateTree(ReplicaSide::Local)->rootNode()));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localNode);

    const auto failedUploadOp = std::make_shared<SyncOperation>();
    failedUploadOp->setAffectedNode(localNode);
    failedUploadOp->setTargetSide(ReplicaSide::Remote);
    failedUploadOp->setType(OperationType::Create);
    (void) _syncPal->_syncOps->pushOp(failedUploadOp);
    _executorWorker->_opList = _syncPal->_syncOps->opSortedList();

    const auto exitInfo = _executorWorker->handleExecutorError(
            failedUploadOp, {ExitCode::SystemError, ExitCause::UnexpectedDehydratedPlaceholder});
    ParametersCache::instance()->parameters().setMoveToTrash(initialMoveToTrash);

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);
    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Local)->exists(localNodeId));
    CPPUNIT_ASSERT(!std::filesystem::exists(localFilePath));
}

void TestExecutorWorker::testHandleUnexpectedDehydratedPlaceholderWithoutLocalNode() {
    _syncPal->_syncOps->clear();
    const auto syncOp = generateSyncOperation(1, Str("test"), OperationType::Edit);
    syncOp->setAffectedNode(syncOp->correspondingNode());
    syncOp->setCorrespondingNode(nullptr);
    syncOp->setTargetSide(ReplicaSide::Local);

    CPPUNIT_ASSERT_EQUAL(
            ExitInfo(ExitCode::DataError),
            _executorWorker->handleExecutorError(syncOp, {ExitCode::SystemError, ExitCause::UnexpectedDehydratedPlaceholder}));
}

void TestExecutorWorker::testHandlePathContainsSymlinkError() {
    _syncPal->_syncOps->clear();
    _syncPal->setRestart(false);

    const auto localRoot = _syncPal->updateTree(ReplicaSide::Local)->rootNode();
    const auto remoteRoot = _syncPal->updateTree(ReplicaSide::Remote)->rootNode();

    const auto localParent =
            std::make_shared<Node>(ReplicaSide::Local, Str("parent"), NodeType::Directory, OperationType::None, "local-parent-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localParent->moveTo(localRoot));
    const auto remoteParent = std::make_shared<Node>(ReplicaSide::Remote, Str("parent"), NodeType::Directory, OperationType::None,
                                                     "remote-parent-id", testhelpers::defaultTime, testhelpers::defaultTime,
                                                     testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteParent->moveTo(remoteRoot));

    const auto localChild =
            std::make_shared<Node>(ReplicaSide::Local, Str("child.txt"), NodeType::File, OperationType::None, "local-child-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localChild->moveTo(localParent));
    const auto remoteChild =
            std::make_shared<Node>(ReplicaSide::Remote, Str("child.txt"), NodeType::File, OperationType::None, "remote-child-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteChild->moveTo(remoteParent));

    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localParent);
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteParent);

    const auto failedMoveOp = std::make_shared<SyncOperation>();
    failedMoveOp->setAffectedNode(localParent);
    failedMoveOp->setCorrespondingNode(remoteParent);
    failedMoveOp->setTargetSide(ReplicaSide::Remote);
    failedMoveOp->setType(OperationType::Move);

    const auto dependentEditOp = std::make_shared<SyncOperation>();
    dependentEditOp->setAffectedNode(localChild);
    dependentEditOp->setCorrespondingNode(remoteChild);
    dependentEditOp->setTargetSide(ReplicaSide::Remote);
    dependentEditOp->setType(OperationType::Edit);

    (void) _syncPal->_syncOps->pushOp(failedMoveOp);
    (void) _syncPal->_syncOps->pushOp(dependentEditOp);
    _executorWorker->_opList = _syncPal->_syncOps->opSortedList();

    const ExitInfo exitInfo =
            _executorWorker->handleExecutorError(failedMoveOp, {ExitCode::SystemError, ExitCause::PathContainsSymlink});

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());
    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(localParent->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(remoteParent->getPath(), ReplicaSide::Remote));
    CPPUNIT_ASSERT(opsExist(failedMoveOp));
    CPPUNIT_ASSERT(!opsExist(dependentEditOp));
    CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Local)->exists(*localParent->id()));
    CPPUNIT_ASSERT(!_syncPal->updateTree(ReplicaSide::Remote)->exists(*remoteParent->id()));
}

void TestExecutorWorker::testHandleLocalDeleteAccessError() {
    _syncPal->_syncOps->clear();
    _syncPal->setRestart(false);

    const auto localRoot = _syncPal->updateTree(ReplicaSide::Local)->rootNode();
    const auto remoteRoot = _syncPal->updateTree(ReplicaSide::Remote)->rootNode();

    // A remote directory deletion to propagate locally, reproducing a real user-reported blocking issue: the local
    // folder could not be deleted and the sync was aborted instead of skipping the item.
    // The item exists on disk and the local node uses the ID reported by the file system, like in production, so
    // that the blacklisted node can be found in the update tree and the dependent operations removed.
    const SyncPath localDirPath = _localTempDir.path() / "dir";
    CPPUNIT_ASSERT(std::filesystem::create_directory(localDirPath));
    NodeId localDirId;
    CPPUNIT_ASSERT(IoHelper::getNodeId(localDirPath, localDirId));

    const auto localDir =
            std::make_shared<Node>(ReplicaSide::Local, Str("dir"), NodeType::Directory, OperationType::None, localDirId,
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localDir->moveTo(localRoot));
    const auto remoteDir =
            std::make_shared<Node>(ReplicaSide::Remote, Str("dir"), NodeType::Directory, OperationType::None, "remote-dir-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteDir->moveTo(remoteRoot));
    // Register the nodes in the update trees so that they can be found by ID, like in production.
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDir);
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteDir);
    // Insert the corresponding node IDs in the database, so that both replicas of the failed item are blacklisted and
    // their update tree nodes deleted, like in production.
    const DbNode dirDbNode(0, 1, Str("dir"), Str("dir"), localDirId, "remote-dir-id", testhelpers::defaultTime,
                           testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultDirSize);
    {
        bool constraintError = false;
        DbNodeId dirDbNodeId = 0;
        CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(dirDbNode, dirDbNodeId, constraintError));
    }

    const auto failedDeleteOp = std::make_shared<SyncOperation>();
    failedDeleteOp->setAffectedNode(remoteDir);
    failedDeleteOp->setCorrespondingNode(localDir);
    failedDeleteOp->setTargetSide(ReplicaSide::Local);
    failedDeleteOp->setType(OperationType::Delete);

    // A queued edit of a file inside the failed directory also depends on the deletion. Its node gets detached from
    // the update tree when the blacklisted directory is deleted, so the dependency must be pruned while the ancestry
    // is still intact.
    const auto localChildFile =
            std::make_shared<Node>(ReplicaSide::Local, Str("file.txt"), NodeType::File, OperationType::None, "local-child-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localChildFile->moveTo(localDir));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localChildFile);
    const auto remoteChildFile =
            std::make_shared<Node>(ReplicaSide::Remote, Str("file.txt"), NodeType::File, OperationType::None, "remote-child-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteChildFile->moveTo(remoteDir));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteChildFile);

    // An edit of the failed item itself depends on the deletion and must be dropped with it.
    const auto dependentEditOp = std::make_shared<SyncOperation>();
    dependentEditOp->setAffectedNode(localDir);
    dependentEditOp->setCorrespondingNode(remoteDir);
    dependentEditOp->setTargetSide(ReplicaSide::Remote);
    dependentEditOp->setType(OperationType::Edit);

    const auto dependentChildOp = std::make_shared<SyncOperation>();
    dependentChildOp->setAffectedNode(localChildFile);
    dependentChildOp->setCorrespondingNode(remoteChildFile);
    dependentChildOp->setTargetSide(ReplicaSide::Remote);
    dependentChildOp->setType(OperationType::Edit);

    (void) _syncPal->_syncOps->pushOp(failedDeleteOp);
    (void) _syncPal->_syncOps->pushOp(dependentEditOp);
    (void) _syncPal->_syncOps->pushOp(dependentChildOp);
    _executorWorker->_opList = _syncPal->_syncOps->opSortedList();

    // The error reported by a failed local deletion ({SystemError, FileAccessError} after remapping of the unclassified
    // error witnessed in the logs): the executor must blacklist the item and restart the sync, not abort it.
    const auto exitInfo =
            _executorWorker->handleExecutorError(failedDeleteOp, {ExitCode::SystemError, ExitCause::FileAccessError});

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());
    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(localDir->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(localDir->getPath(), ReplicaSide::Remote));
    CPPUNIT_ASSERT(!opsExist(dependentEditOp));
    CPPUNIT_ASSERT(!opsExist(dependentChildOp));
}

void TestExecutorWorker::testHandleLocalCreateAccessErrorWithEscalation() {
    // The access error that triggers the escalation is produced with POSIX permissions, which Windows cannot
    // reproduce: std::filesystem::permissions(perms::none) only sets the read-only attribute, ignored by the system
    // for directories, and a real denial would require ACL manipulation, unsupported by std::filesystem. The tested
    // escalation logic is platform independent and remains compiled on Windows.
#if defined(KD_MACOS) || defined(KD_LINUX)
    _syncPal->_syncOps->clear();
    _syncPal->setRestart(false);

    const auto localRoot = _syncPal->updateTree(ReplicaSide::Local)->rootNode();
    const auto remoteRoot = _syncPal->updateTree(ReplicaSide::Remote)->rootNode();

    // Creating `A/a` locally fails because the parent directory `A` denies the traversal:
    // SyncPal::handleAccessDeniedItem escalates to `A`, blacklists it on both replicas and detaches its whole
    // subtree from the update trees.
    const SyncPath localDirPath = _localTempDir.path() / "A";
    CPPUNIT_ASSERT(std::filesystem::create_directory(localDirPath));
    NodeId localDirId;
    CPPUNIT_ASSERT(IoHelper::getNodeId(localDirPath, localDirId));
    std::error_code ec;
    std::filesystem::permissions(localDirPath, std::filesystem::perms::none, ec);
    CPPUNIT_ASSERT(!ec);

    const auto localDir =
            std::make_shared<Node>(ReplicaSide::Local, Str("A"), NodeType::Directory, OperationType::None, localDirId,
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localDir->moveTo(localRoot));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDir);
    const auto remoteDir =
            std::make_shared<Node>(ReplicaSide::Remote, Str("A"), NodeType::Directory, OperationType::None, "remote-A-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteDir->moveTo(remoteRoot));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteDir);

    // The remote item whose local creation has failed.
    const auto remoteAItem =
            std::make_shared<Node>(ReplicaSide::Remote, Str("a"), NodeType::File, OperationType::None, "remote-a-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteAItem->moveTo(remoteDir));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteAItem);

    // A queued sibling item inside the failed directory: it depends on the detached directory, not on the failed item.
    const auto localSiblingFile =
            std::make_shared<Node>(ReplicaSide::Local, Str("b"), NodeType::File, OperationType::None, "local-b-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localSiblingFile->moveTo(localDir));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localSiblingFile);
    const auto remoteSiblingFile =
            std::make_shared<Node>(ReplicaSide::Remote, Str("b"), NodeType::File, OperationType::None, "remote-b-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteSiblingFile->moveTo(remoteDir));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteSiblingFile);

    // The remote counterpart of `A`, so that both replicas are blacklisted like in production.
    const DbNode dirDbNode(0, 1, Str("A"), Str("A"), localDirId, "remote-A-id", testhelpers::defaultTime,
                           testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultDirSize);
    {
        bool constraintError = false;
        DbNodeId dirDbNodeId = 0;
        CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(dirDbNode, dirDbNodeId, constraintError));
    }

    const auto failedCreateOp = std::make_shared<SyncOperation>();
    failedCreateOp->setTargetSide(ReplicaSide::Local);
    failedCreateOp->setType(OperationType::Create);
    failedCreateOp->setLocalCreationTargetPath(SyncPath("A") / "a");
    failedCreateOp->setAffectedNode(remoteAItem);

    const auto dependentSiblingOp = std::make_shared<SyncOperation>();
    dependentSiblingOp->setAffectedNode(localSiblingFile);
    dependentSiblingOp->setCorrespondingNode(remoteSiblingFile);
    dependentSiblingOp->setTargetSide(ReplicaSide::Remote);
    dependentSiblingOp->setType(OperationType::Edit);

    (void) _syncPal->_syncOps->pushOp(failedCreateOp);
    (void) _syncPal->_syncOps->pushOp(dependentSiblingOp);
    _executorWorker->_opList = _syncPal->_syncOps->opSortedList();

    // The error reported by the failed local creation: the executor must blacklist the escalated parent directory and
    // restart the sync, and drop the sibling operation that depends on it.
    const auto exitInfo =
            _executorWorker->handleExecutorError(failedCreateOp, {ExitCode::SystemError, ExitCause::FileAccessError});

    // Restore the permissions so that the temporary directory can be removed, whatever the assertions below do.
    std::filesystem::permissions(localDirPath, std::filesystem::perms::owner_all, ec);
    CPPUNIT_ASSERT(!ec);

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());
    CPPUNIT_ASSERT(_syncPal->restart());
    // The escalated parent directory is blacklisted, not the failed item itself.
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(localDir->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(localDir->getPath(), ReplicaSide::Remote));
    CPPUNIT_ASSERT(!opsExist(dependentSiblingOp));
#endif
}

void TestExecutorWorker::testHandleLocalCreateAccessErrorWithMovedDestination() {
    // The access error that triggers the escalation is produced with POSIX permissions, which Windows cannot
    // reproduce: std::filesystem::permissions(perms::none) only sets the read-only attribute, ignored by the system
    // for directories, and a real denial would require ACL manipulation, unsupported by std::filesystem. The tested
    // escalation logic is platform independent and remains compiled on Windows.
#if defined(KD_MACOS) || defined(KD_LINUX)
    _syncPal->_syncOps->clear();
    _syncPal->setRestart(false);

    const auto localRoot = _syncPal->updateTree(ReplicaSide::Local)->rootNode();
    const auto remoteRoot = _syncPal->updateTree(ReplicaSide::Remote)->rootNode();

    // Creating `A/a` locally fails because the parent directory `A` denies the traversal:
    // SyncPal::handleAccessDeniedItem escalates to `A`, blacklists it on both replicas and detaches its whole
    // subtree from the update trees.
    const SyncPath localDirPath = _localTempDir.path() / "A";
    CPPUNIT_ASSERT(std::filesystem::create_directory(localDirPath));
    NodeId localDirId;
    CPPUNIT_ASSERT(IoHelper::getNodeId(localDirPath, localDirId));
    std::error_code ec;
    std::filesystem::permissions(localDirPath, std::filesystem::perms::none, ec);
    CPPUNIT_ASSERT(!ec);

    const auto localDir =
            std::make_shared<Node>(ReplicaSide::Local, Str("A"), NodeType::Directory, OperationType::None, localDirId,
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localDir->moveTo(localRoot));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDir);
    const auto remoteDir =
            std::make_shared<Node>(ReplicaSide::Remote, Str("A"), NodeType::Directory, OperationType::None, "remote-A-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteDir->moveTo(remoteRoot));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteDir);

    // The remote item whose local creation has failed, and a remote sibling queued for a move to `B/b`.
    const auto remoteAItem =
            std::make_shared<Node>(ReplicaSide::Remote, Str("a"), NodeType::File, OperationType::None, "remote-a-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteAItem->moveTo(remoteDir));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteAItem);
    const auto remoteMovedItem =
            std::make_shared<Node>(ReplicaSide::Remote, Str("b"), NodeType::File, OperationType::None, "remote-b-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(remoteMovedItem->moveTo(remoteDir));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(remoteMovedItem);

    // The destination of the queued move, attached outside the blacklisted subtree, and the queued upload of a new
    // local item under it: its remote parent only exists once the move is propagated.
    const auto localDestinationDir =
            std::make_shared<Node>(ReplicaSide::Local, Str("B"), NodeType::Directory, OperationType::None, "local-B-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localDestinationDir->moveTo(localRoot));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDestinationDir);
    const auto localDestinationItem =
            std::make_shared<Node>(ReplicaSide::Local, Str("b"), NodeType::File, OperationType::None, "local-b-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localDestinationItem->moveTo(localDestinationDir));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDestinationItem);
    const auto localNewItem =
            std::make_shared<Node>(ReplicaSide::Local, Str("c"), NodeType::File, OperationType::None, "local-c-id",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(localNewItem->moveTo(localDestinationItem));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localNewItem);

    // The remote counterpart of `A`, so that both replicas are blacklisted like in production.
    const DbNode dirDbNode(0, 1, Str("A"), Str("A"), localDirId, "remote-A-id", testhelpers::defaultTime,
                           testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultDirSize);
    {
        bool constraintError = false;
        DbNodeId dirDbNodeId = 0;
        CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(dirDbNode, dirDbNodeId, constraintError));
    }

    const auto failedCreateOp = std::make_shared<SyncOperation>();
    failedCreateOp->setTargetSide(ReplicaSide::Local);
    failedCreateOp->setType(OperationType::Create);
    failedCreateOp->setLocalCreationTargetPath(SyncPath("A") / "a");
    failedCreateOp->setAffectedNode(remoteAItem);

    // A queued move whose source is inside the blacklisted subtree and whose destination is attached elsewhere.
    const auto dependentMoveOp = std::make_shared<SyncOperation>();
    dependentMoveOp->setTargetSide(ReplicaSide::Remote);
    dependentMoveOp->setType(OperationType::Move);
    dependentMoveOp->setAffectedNode(remoteMovedItem);
    dependentMoveOp->setCorrespondingNode(localDestinationItem);

    // An upload of a new local item under the destination of the move: it depends on the move, not on the
    // blacklisted subtree.
    const auto dependentUploadOp = std::make_shared<SyncOperation>();
    dependentUploadOp->setTargetSide(ReplicaSide::Remote);
    dependentUploadOp->setType(OperationType::Create);
    dependentUploadOp->setAffectedNode(localNewItem);

    (void) _syncPal->_syncOps->pushOp(failedCreateOp);
    (void) _syncPal->_syncOps->pushOp(dependentMoveOp);
    (void) _syncPal->_syncOps->pushOp(dependentUploadOp);
    _executorWorker->_opList = _syncPal->_syncOps->opSortedList();

    // The error reported by the failed local creation: the executor must blacklist the escalated parent directory,
    // restart the sync, and drop both the move and the upload that depends on it.
    const auto exitInfo =
            _executorWorker->handleExecutorError(failedCreateOp, {ExitCode::SystemError, ExitCause::FileAccessError});

    // Restore the permissions so that the temporary directory can be removed, whatever the assertions below do.
    std::filesystem::permissions(localDirPath, std::filesystem::perms::owner_all, ec);
    CPPUNIT_ASSERT(!ec);

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());
    CPPUNIT_ASSERT(_syncPal->restart());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(localDir->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(localDir->getPath(), ReplicaSide::Remote));
    CPPUNIT_ASSERT(!opsExist(dependentMoveOp));
    CPPUNIT_ASSERT(!opsExist(dependentUploadOp));
#endif
}

void TestExecutorWorker::testCheckAlreadyExcluded() {
    const testhelpers::TestVariables testVariables;
    const RemoteTemporaryDirectory remoteTmpDir(_driveDbId, testVariables.remoteDirId, "testCheckAlreadyExcluded");

    const SyncPath localFilePath1 = _localTempDir.path() / "abcd.txt";
    std::ofstream(localFilePath1).close();
    const SyncPath localFilePath2 = _localTempDir.path() / "䈀椀爀挀栀 鈁";
    std::ofstream(localFilePath2).close();

    // Upload file 1
    UploadJob uploadJob1(_driveDbId, localFilePath1, localFilePath1.filename(), remoteTmpDir.id(), 0, 0);
    uploadJob1.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, uploadJob1.exitInfo().code());

    ExitInfo exitInfo = _executorWorker->checkAlreadyExcluded(localFilePath1, remoteTmpDir.id());
    CPPUNIT_ASSERT(exitInfo == ExitInfo(ExitCode::DataError, ExitCause::FileExists));

    exitInfo = _executorWorker->checkAlreadyExcluded(localFilePath2, remoteTmpDir.id());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitInfo.code());

    // Upload file 2
    UploadJob uploadJob2(_driveDbId, localFilePath2, localFilePath2.filename(), remoteTmpDir.id(), 0, 0);
    uploadJob2.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, uploadJob2.exitInfo().code());

    exitInfo = _executorWorker->checkAlreadyExcluded(localFilePath2, remoteTmpDir.id());
    CPPUNIT_ASSERT(exitInfo == ExitInfo(ExitCode::DataError, ExitCause::FileExists));
}

void TestExecutorWorker::testAffectedUpdateTree() {
    // Normal cases
    auto syncOp = std::make_shared<SyncOperation>();
    syncOp->setTargetSide(ReplicaSide::Local);

    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, _executorWorker->affectedUpdateTree(syncOp)->side());

    syncOp->setTargetSide(ReplicaSide::Remote);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, _executorWorker->affectedUpdateTree(syncOp)->side());

    // ReplicaSide::Unknown case
    syncOp->setTargetSide(ReplicaSide::Unknown);
    CPPUNIT_ASSERT_EQUAL(std::shared_ptr<UpdateTree>(nullptr), _executorWorker->affectedUpdateTree(syncOp));
}

void TestExecutorWorker::testTargetUpdateTree() {
    // Normal cases
    auto syncOp = std::make_shared<SyncOperation>();
    syncOp->setTargetSide(ReplicaSide::Local);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, _executorWorker->targetUpdateTree(syncOp)->side());

    syncOp->setTargetSide(ReplicaSide::Remote);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, _executorWorker->targetUpdateTree(syncOp)->side());

    // ReplicaSide::Unknown case
    syncOp->setTargetSide(ReplicaSide::Unknown);
    CPPUNIT_ASSERT_EQUAL(std::shared_ptr<UpdateTree>(nullptr), _executorWorker->targetUpdateTree(syncOp));
}

void TestExecutorWorker::testRemoveDependentOps() {
    {
        // Nested create.
        _syncPal->_syncOps->clear();

        auto op1Create = std::make_shared<SyncOperation>(); // a/ is created.
        auto op2Create = std::make_shared<SyncOperation>(); // a/b/ is created.
        auto op3Create = std::make_shared<SyncOperation>(); // a/b/c/ is created.
        auto affectedNode1 = std::make_shared<Node>(ReplicaSide::Remote, Str2SyncName("an1"), NodeType::Unknown,
                                                    OperationType::None, "idAn1", 1234, 1234, 1);
        auto affectedNode2 = std::make_shared<Node>(ReplicaSide::Remote, Str2SyncName("an2"), NodeType::Unknown,
                                                    OperationType::None, "idAn2", 1234, 1234, 1);
        auto affectedNode3 = std::make_shared<Node>(ReplicaSide::Remote, Str2SyncName("an3"), NodeType::Unknown,
                                                    OperationType::None, "idAn3", 1234, 1234, 1);
        auto affectedNode4 = std::make_shared<Node>(ReplicaSide::Remote, Str2SyncName("an4"), NodeType::Unknown,
                                                    OperationType::None, "idAn4", 1234, 1234, 1);

        (void) affectedNode4->moveTo(affectedNode3);
        (void) affectedNode3->moveTo(affectedNode2);
        (void) affectedNode2->moveTo(affectedNode1);

        op1Create->setAffectedNode(affectedNode2);
        op2Create->setAffectedNode(affectedNode3);
        op3Create->setAffectedNode(affectedNode4);

        _syncPal->_syncOps->pushOp(op1Create);
        _syncPal->_syncOps->pushOp(op2Create);
        _syncPal->_syncOps->pushOp(op3Create);

        _executorWorker->_opList = _syncPal->_syncOps->opSortedList();
        _executorWorker->removeDependentOps(op1Create); // op1Create failed, we should remove op2Create and op3Create.

        CPPUNIT_ASSERT(opsExist(op1Create));
        CPPUNIT_ASSERT(!opsExist(op2Create));
        CPPUNIT_ASSERT(!opsExist(op3Create));
    }

    {
        // Nested Move.
        _syncPal->_syncOps->clear();

        auto op1Create = std::make_shared<SyncOperation>(); // a/ is created.
        auto op2Move = std::make_shared<SyncOperation>(); // b/ is moved to a/b/.

        auto affectedNode1 = std::make_shared<Node>(ReplicaSide::Remote, Str2SyncName("an1"), NodeType::Unknown,
                                                    OperationType::None, "idAn1", 1234, 1234, 1); // a/
        auto affectedNode2 = std::make_shared<Node>(ReplicaSide::Remote, Str2SyncName("an2"), NodeType::Unknown,
                                                    OperationType::None, "idAn2", 1234, 1234, 1); // a/b

        auto correspondingNode2 = std::make_shared<Node>(ReplicaSide::Local, Str2SyncName("cn2"), NodeType::Unknown,
                                                         OperationType::None, "idCn2", 1234, 1234, 1); // b/

        (void) affectedNode2->moveTo(affectedNode1);

        op1Create->setAffectedNode(affectedNode1);
        op2Move->setAffectedNode(affectedNode2);
        op2Move->setCorrespondingNode(correspondingNode2);

        _syncPal->_syncOps->pushOp(op1Create);
        _syncPal->_syncOps->pushOp(op2Move);

        _executorWorker->_opList = _syncPal->_syncOps->opSortedList();
        _executorWorker->removeDependentOps(op1Create); // op2Move failed, we should remove op2Edit.
        CPPUNIT_ASSERT(opsExist(op1Create));
        CPPUNIT_ASSERT(!opsExist(op2Move));
    }

    {
        // Double Move.
        _syncPal->_syncOps->clear();

        auto op1Move = std::make_shared<SyncOperation>(); // a is moved to b.
        auto op2Move = std::make_shared<SyncOperation>(); // y is moved to b/y.

        auto affectedNode1 = std::make_shared<Node>(ReplicaSide::Remote, Str2SyncName("an1"), NodeType::Unknown,
                                                    OperationType::None, "idAn1", 1234, 1234, 1); // b
        auto affectedNode2 = std::make_shared<Node>(ReplicaSide::Remote, Str2SyncName("an2"), NodeType::Unknown,
                                                    OperationType::None, "idAn2", 1234, 1234, 1); // b/y

        auto correspondingNode1 = std::make_shared<Node>(ReplicaSide::Local, Str2SyncName("cn1"), NodeType::Unknown,
                                                         OperationType::None, "idCn1", 1234, 1234, 1); // a
        auto correspondingNode2 = std::make_shared<Node>(ReplicaSide::Local, Str2SyncName("cn2"), NodeType::Unknown,
                                                         OperationType::None, "idCn2", 1234, 1234, 1); // y

        (void) affectedNode2->moveTo(affectedNode1);

        op1Move->setAffectedNode(affectedNode1);
        op1Move->setCorrespondingNode(correspondingNode1);

        op2Move->setAffectedNode(affectedNode2);
        op2Move->setCorrespondingNode(correspondingNode2);

        _syncPal->_syncOps->pushOp(op1Move);
        _syncPal->_syncOps->pushOp(op2Move);

        _executorWorker->_opList = _syncPal->_syncOps->opSortedList();
        _executorWorker->removeDependentOps(op1Move); // op2Move failed, we should remove op2Edit.
        CPPUNIT_ASSERT(opsExist(op1Move));
        CPPUNIT_ASSERT(!opsExist(op2Move));
    }
}

void TestExecutorWorker::testForbiddenCreateCancelsDependentOps() {
    for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote}) {
        _syncPal->_syncOps->clear();
        _syncPal->clearTmpBlacklist();

        const auto tree = _syncPal->updateTree(side);
        const auto parent = std::make_shared<Node>(side, Str("parent"), NodeType::Directory, OperationType::Create, "parent-id",
                                                   1234, 1234, 0);
        const auto child =
                std::make_shared<Node>(side, Str("child"), NodeType::Directory, OperationType::Create, "child-id", 1234, 1234, 0);
        const auto grandchild = std::make_shared<Node>(side, Str("grandchild"), NodeType::File, OperationType::Create,
                                                       "grandchild-id", 1234, 1234, 1);
        const auto sibling =
                std::make_shared<Node>(side, Str("sibling"), NodeType::File, OperationType::Create, "sibling-id", 1234, 1234, 1);
        CPPUNIT_ASSERT(parent->moveTo(tree->rootNode()));
        CPPUNIT_ASSERT(child->moveTo(parent));
        CPPUNIT_ASSERT(grandchild->moveTo(child));
        CPPUNIT_ASSERT(sibling->moveTo(tree->rootNode()));

        const auto makeCreateOp = [this, tree, side](const std::shared_ptr<Node> &node) {
            tree->insertNode(node);
            auto op = std::make_shared<SyncOperation>();
            op->setAffectedNode(node);
            op->setType(OperationType::Create);
            op->setTargetSide(side == ReplicaSide::Local ? ReplicaSide::Remote : ReplicaSide::Local);
            CPPUNIT_ASSERT(_syncPal->_syncOps->pushOp(op));
            return op;
        };
        const auto parentOp = makeCreateOp(parent);
        const auto childOp = makeCreateOp(child);
        const auto grandchildOp = makeCreateOp(grandchild);
        const auto siblingOp = makeCreateOp(sibling);
        _executorWorker->_opList = _syncPal->_syncOps->opSortedList();

        const SyncPath parentPath = parent->getPath();
        const SyncPath grandchildPath = grandchild->getPath();
        bool ignored = false;
        CPPUNIT_ASSERT(_executorWorker->handleForbiddenAction(parentOp, parentPath, ignored));

        CPPUNIT_ASSERT(ignored);
        CPPUNIT_ASSERT(!opsExist(childOp));
        CPPUNIT_ASSERT(!opsExist(grandchildOp));
        CPPUNIT_ASSERT(opsExist(siblingOp));
        CPPUNIT_ASSERT(!tree->getNodeById("parent-id"));
        CPPUNIT_ASSERT(!tree->getNodeById("child-id"));
        CPPUNIT_ASSERT(!tree->getNodeById("grandchild-id"));
        CPPUNIT_ASSERT(tree->getNodeById("sibling-id"));
        CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(parentPath, side));
        CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(grandchildPath, side));
        CPPUNIT_ASSERT(!_syncPal->isTmpBlacklisted(sibling->getPath(), side));
    }
}

bool TestExecutorWorker::opsExist(SyncOpPtr op) {
    for (const auto &opId: _executorWorker->_opList) {
        if (_syncPal->_syncOps->getOp(opId) == op) {
            return true;
        }
    }

    return false;
}

} // namespace KDC
