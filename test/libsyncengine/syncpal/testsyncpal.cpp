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

#include "testsyncpal.h"
#include "syncpal/tmpblacklistmanager.h"
#include "update_detection/file_system_observer/filesystemobserverworker.h"

#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/keychainmanager/keychainmanager.h"
#include "libcommonserver/utility/utility.h"
#include "libsyncengine/jobs/network/kDrive_API/movejob.h"
#include "libsyncengine/requests/syncnodecache.h"

#include "mocks/libcommonserver/db/mockdb.h"
#include "mocks/mockkeychainstorage.h"

#include "test_utility/testhelpers.h"

#include <cstdlib>
#include <future>
#include <sstream>
#include <string_view>
#include <vector>

using namespace CppUnit;

namespace KDC {

void TestSyncPal::setUp() {
    TestBase::start();
    const testhelpers::TestVariables testVariables;

    // Insert api token into keystore
    ApiToken apiToken;
    apiToken.setAccessToken(testVariables.apiToken);

    std::string keychainKey("123");
    (void) KeyChainManager::instance(std::make_shared<MockKeyChainStorage>());
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    // Create parmsDb
    (void) ParmsDb::instance(_localParmsDbTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);

    // Insert user, account, drive & sync
    int userId = atoi(testVariables.userId.c_str());
    User user(1, userId, keychainKey);
    (void) ParmsDb::instance()->insertUser(user);

    int accountId(atoi(testVariables.accountId.c_str()));
    Account account(1, accountId, user.dbId(), "account1");
    (void) ParmsDb::instance()->insertAccount(account);

    _driveDbId = 1;
    int driveId = atoi(testVariables.driveId.c_str());
    Drive drive(_driveDbId, driveId, account.dbId(), std::string(), 0, std::string());
    (void) ParmsDb::instance()->insertDrive(drive);

    _localPath = _localTempDir.path() / "." / "subdirectory" / "..";
    _remotePath = testVariables.remotePath;
    Sync sync(1, drive.dbId(), _localPath, "", _remotePath);
    const auto syncDbPath = MockDb::makeDbName(userId, accountId, driveId, sync.dbId());
    sync.setDbPath(syncDbPath);
    (void) ParmsDb::instance()->insertSync(sync);


    _mockVfs = std::make_shared<MockVfs<VfsOff>>(VfsSetupParams(Log::instance()->getLogger()));
    _syncPal = std::make_shared<SyncPal>(_mockVfs, sync.dbId(), KDRIVE_VERSION_STRING);
    _syncPal->setLocalPath(std::filesystem::weakly_canonical(_localPath));
    _syncPal->syncDb()->setAutoDelete(true);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers();
    _syncPal->_tmpBlacklistManager = std::make_shared<TmpBlacklistManager>(_syncPal);
}

void TestSyncPal::tearDown() {
    // Stop SyncPal and delete sync DB
    if (_syncPal) {
        _syncPal->stop(SyncPal::PauseCaller::Sync, SyncPal::DbBehaviorAfterStop::Remove);
    }
    ParmsDb::instance()->close();
    ParmsDb::reset();
    TestBase::stop();
}

void TestSyncPal::testUpdateTree() {
    auto updateTree = _syncPal->updateTree(ReplicaSide::Local);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, updateTree->side());

    updateTree = _syncPal->updateTree(ReplicaSide::Remote);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, updateTree->side());

    updateTree = _syncPal->updateTree(ReplicaSide::Unknown);
    CPPUNIT_ASSERT_EQUAL(std::shared_ptr<UpdateTree>(nullptr), updateTree);
}

void TestSyncPal::testSnapshot() {
    auto &localLiveSnapshot = _syncPal->liveSnapshot(ReplicaSide::Local);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, localLiveSnapshot.side());

    auto &remoteLiveSnapshot = _syncPal->liveSnapshot(ReplicaSide::Remote);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, remoteLiveSnapshot.side());

    _syncPal->copySnapshots();
    LogIfFailSettings::assertEnabled = false;
    auto snapshot = _syncPal->snapshot(ReplicaSide::Unknown);
    LogIfFailSettings::assertEnabled = true;
    CPPUNIT_ASSERT_EQUAL(std::shared_ptr<ConstSnapshot>(nullptr), snapshot);

    auto localSnapshot = _syncPal->snapshot(ReplicaSide::Local);
    CPPUNIT_ASSERT(localSnapshot);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, localSnapshot->side());

    auto remoteSnapshot = _syncPal->snapshot(ReplicaSide::Remote);
    CPPUNIT_ASSERT(remoteSnapshot);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, remoteSnapshot->side());
}

void TestSyncPal::testOperationSet() {
    auto operationSet = _syncPal->operationSet(ReplicaSide::Local);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, operationSet->side());

    operationSet = _syncPal->operationSet(ReplicaSide::Remote);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, operationSet->side());

    operationSet = _syncPal->operationSet(ReplicaSide::Unknown);
    CPPUNIT_ASSERT_EQUAL(std::shared_ptr<FSOperationSet>(nullptr), operationSet);
}

void TestSyncPal::testCopySnapshots() {
    _syncPal->copySnapshots();

    // Check that the copy is the same as the original
    CPPUNIT_ASSERT_EQUAL(_syncPal->snapshot(ReplicaSide::Local)->nbItems(), _syncPal->liveSnapshot(ReplicaSide::Local).nbItems());
    CPPUNIT_ASSERT_EQUAL(_syncPal->snapshot(ReplicaSide::Local)->rootFolderId(),
                         _syncPal->liveSnapshot(ReplicaSide::Local).rootFolderId());
    CPPUNIT_ASSERT_EQUAL(_syncPal->snapshot(ReplicaSide::Local)->side(), _syncPal->liveSnapshot(ReplicaSide::Local).side());
}
void TestSyncPal::testSyncFileItem() {
    _syncPal->_progressInfo = std::make_shared<ProgressInfo>(_syncPal);

    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(0), _syncPal->_progressInfo->completedSize());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(0), _syncPal->_progressInfo->completedFiles());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(0), _syncPal->_progressInfo->totalSize());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(0), _syncPal->_progressInfo->totalFiles());

    const SyncPath nfcPath = SyncPath(Str("/") + testhelpers::makeNfcSyncName() + Str("/test.txt")).native();
    const SyncPath nfdPath = SyncPath(Str("/") + testhelpers::makeNfdSyncName() + Str("/test.txt")).native();
    SyncFileItem initItem;
    initItem.setType(NodeType::File);
    initItem.setPath(nfcPath);
    initItem.setLocalNodeId("l123");
    initItem.setDirection(SyncDirection::Up);
    initItem.setInstruction(SyncFileInstruction::Put);
    initItem.setSize(testhelpers::defaultFileSize);
    initItem.setModTime(testhelpers::defaultTime);
    CPPUNIT_ASSERT(_syncPal->initProgress(initItem));

    SyncFileItem testItem;
    CPPUNIT_ASSERT(_syncPal->getSyncFileItem(nfcPath, testItem));
    CPPUNIT_ASSERT(testItem == initItem);
    CPPUNIT_ASSERT(_syncPal->getSyncFileItem(nfdPath, testItem));
    CPPUNIT_ASSERT(testItem == initItem);

    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(0), _syncPal->_progressInfo->completedSize());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(0), _syncPal->_progressInfo->completedFiles());
    CPPUNIT_ASSERT_EQUAL(testhelpers::defaultFileSize, _syncPal->_progressInfo->totalSize());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(1), _syncPal->_progressInfo->totalFiles());

    constexpr int64_t progress = 15;
    CPPUNIT_ASSERT(_syncPal->setProgress(nfdPath, progress));
    CPPUNIT_ASSERT(_syncPal->getSyncFileItem(nfdPath, testItem));

    CPPUNIT_ASSERT_EQUAL(progress * _syncPal->_progressInfo->totalSize() / 100, _syncPal->_progressInfo->completedSize());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(0), _syncPal->_progressInfo->completedFiles());
    CPPUNIT_ASSERT_EQUAL(testhelpers::defaultFileSize, _syncPal->_progressInfo->totalSize());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(1), _syncPal->_progressInfo->totalFiles());

    CPPUNIT_ASSERT(_syncPal->setProgressComplete(nfdPath, SyncFileStatus::Success));

    CPPUNIT_ASSERT_EQUAL(testhelpers::defaultFileSize, _syncPal->_progressInfo->completedSize());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(1), _syncPal->_progressInfo->completedFiles());
    CPPUNIT_ASSERT_EQUAL(testhelpers::defaultFileSize, _syncPal->_progressInfo->totalSize());
    CPPUNIT_ASSERT_EQUAL(static_cast<int64_t>(1), _syncPal->_progressInfo->totalFiles());
}

void TestSyncPal::testLocalPathIsCanonical() {
    CPPUNIT_ASSERT_EQUAL(std::filesystem::weakly_canonical(_localPath), _syncPal->localPath());
}

void TestSyncPal::testCheckIfExistsOnServer() {
    // bool exists = false;
    //  CPPUNIT_ASSERT(!_syncPal->checkIfExistsOnServer(SyncPath("dummy"), exists));
}

void TestSyncPal::testBlacklist() {
    /// Insert nodes in DB
    const DbNode nodeDirA(0, _syncPal->syncDb()->rootNode().nodeId(), Str("A"), Str("A"), "la", "ra", testhelpers::defaultTime,
                          testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, 0, std::nullopt);
    const DbNode nodeDirB(0, _syncPal->syncDb()->rootNode().nodeId(), Str("B"), Str("B"), "lb", "rb", testhelpers::defaultTime,
                          testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, 0, std::nullopt);
    DbNodeId dbNodeIdDirA;
    DbNodeId dbNodeIdDirB;
    bool constraintError = false;
    _syncPal->syncDb()->insertNode(nodeDirA, dbNodeIdDirA, constraintError);
    _syncPal->syncDb()->insertNode(nodeDirB, dbNodeIdDirB, constraintError);

    const DbNode nodeFileAA(0, dbNodeIdDirA, Str("AA"), Str("AA"), "laa", "raa", testhelpers::defaultTime,
                            testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, 0, "cs_aa");
    DbNodeId dbNodeIdFileAA;
    _syncPal->syncDb()->insertNode(nodeFileAA, dbNodeIdFileAA, constraintError);

    /// Init test liveSnapshot
    //// Insert dir in liveSnapshot
    _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem(
            nodeDirA.nodeIdLocal().value(), _syncPal->syncDb()->rootNode().nodeIdLocal().value(), nodeDirA.nameLocal(),
            nodeDirA.created().value(), nodeDirA.lastModifiedLocal().value(), nodeDirA.type(), 123, false, true, true));
    _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem(
            nodeDirB.nodeIdLocal().value(), _syncPal->syncDb()->rootNode().nodeIdLocal().value(), nodeDirB.nameLocal(),
            nodeDirB.created().value(), nodeDirB.lastModifiedLocal().value(), nodeDirB.type(), 123, false, true, true));

    _syncPal->_remoteFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem(
            nodeDirA.nodeIdRemote().value(), _syncPal->syncDb()->rootNode().nodeIdRemote().value(), nodeDirA.nameRemote(),
            nodeDirA.created().value(), nodeDirA.lastModifiedRemote().value(), nodeDirA.type(), 123, false, true, true));
    _syncPal->_remoteFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem(
            nodeDirB.nodeIdRemote().value(), _syncPal->syncDb()->rootNode().nodeIdRemote().value(), nodeDirB.nameRemote(),
            nodeDirB.created().value(), nodeDirB.lastModifiedRemote().value(), nodeDirB.type(), 123, false, true, true));

    //// Insert files in liveSnapshot
    _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem(
            nodeFileAA.nodeIdLocal().value(), nodeDirA.nodeIdLocal().value(), nodeFileAA.nameLocal(),
            nodeFileAA.created().value(), nodeFileAA.lastModifiedLocal().value(), nodeFileAA.type(), 123, false, true, true));
    _syncPal->_remoteFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem(
            nodeFileAA.nodeIdRemote().value(), nodeDirA.nodeIdRemote().value(), nodeFileAA.nameRemote(),
            nodeFileAA.created().value(), nodeFileAA.lastModifiedRemote().value(), nodeFileAA.type(), 123, false, true, true));

    // Blacklisting the parent should replace the existing child entries on both sides.
    _syncPal->blacklistTemporarily("laa", SyncPath("A/AA"), ReplicaSide::Local);
    _syncPal->blacklistTemporarily("raa", SyncPath("A/AA"), ReplicaSide::Remote);
    CPPUNIT_ASSERT(_syncPal->handleAccessDeniedItem("A", false, ExitCause::FileAccessError));
    CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(SyncPath("A"), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(SyncPath("A"), ReplicaSide::Remote));

    const auto &localSnapshot = _syncPal->liveSnapshot(ReplicaSide::Local);
    const auto &remoteSnapshot = _syncPal->liveSnapshot(ReplicaSide::Remote);
    const auto lastSyncedLocalRevision = localSnapshot.revision();
    const auto lastSyncedRemoteRevision = remoteSnapshot.revision();

    _syncPal->removeItemFromTmpBlacklist("ra", ReplicaSide::Remote);
    CPPUNIT_ASSERT_EQUAL(false, _syncPal->_tmpBlacklistManager->isTmpBlacklisted(SyncPath("A/AA"), ReplicaSide::Local));
    CPPUNIT_ASSERT_EQUAL(false, _syncPal->_tmpBlacklistManager->isTmpBlacklisted(SyncPath("A/AA"), ReplicaSide::Remote));
    CPPUNIT_ASSERT(localSnapshot.lastChangeRevision("laa") > lastSyncedLocalRevision);
    CPPUNIT_ASSERT(remoteSnapshot.lastChangeRevision("raa") > lastSyncedRemoteRevision);
}

namespace {
void insertLocalFile(LiveSnapshot &snapshot, const NodeId &id, const NodeId &parentId, const SyncName &name) {
    (void) snapshot.updateItem(SnapshotItem(id, parentId, name, testhelpers::defaultTime, testhelpers::defaultTime,
                                            NodeType::File, 123, false, true, true));
}
} // namespace

void TestSyncPal::testItemSnapshotRevision() {
    auto &liveSnapshot = _syncPal->_localFSObserverWorker->_liveSnapshot;
    const auto rootId = _syncPal->syncDb()->rootNode().nodeIdLocal().value();
    insertLocalFile(liveSnapshot, "l1", rootId, Str("f1"));

    // Invalid live snapshot => no revision
    liveSnapshot.setValid(false);
    CPPUNIT_ASSERT(!_syncPal->itemSnapshotRevision("l1", ReplicaSide::Local).has_value());

    // Valid live snapshot => revision of the live snapshot
    liveSnapshot.setValid(true);
    const auto liveRevision = _syncPal->itemSnapshotRevision("l1", ReplicaSide::Local);
    CPPUNIT_ASSERT(liveRevision.has_value());
    CPPUNIT_ASSERT_EQUAL(liveSnapshot.lastChangeRevision("l1"), *liveRevision);

    // Unknown item / side => no revision
    CPPUNIT_ASSERT(!_syncPal->itemSnapshotRevision("unknown", ReplicaSide::Local).has_value());
    CPPUNIT_ASSERT(!_syncPal->itemSnapshotRevision("l1", ReplicaSide::Unknown).has_value());

    // Sync in progress => revision of the frozen snapshot, even if the live snapshot changed
    _syncPal->copySnapshots();
    const auto frozenRevision = _syncPal->snapshot(ReplicaSide::Local)->lastChangeRevision("l1");
    CPPUNIT_ASSERT(liveSnapshot.forceUpdateLastChangeRevision("l1"));
    CPPUNIT_ASSERT(liveSnapshot.lastChangeRevision("l1") > frozenRevision);
    CPPUNIT_ASSERT_EQUAL(frozenRevision, _syncPal->itemSnapshotRevision("l1", ReplicaSide::Local).value());

    // Item created after the freeze => no revision
    insertLocalFile(liveSnapshot, "l2", rootId, Str("f2"));
    CPPUNIT_ASSERT(!_syncPal->itemSnapshotRevision("l2", ReplicaSide::Local).has_value());
    _syncPal->freeSnapshotsCopies();
    CPPUNIT_ASSERT(_syncPal->itemSnapshotRevision("l2", ReplicaSide::Local).has_value());
}

void TestSyncPal::testRefreshTmpBlacklist() {
    auto &liveSnapshot = _syncPal->_localFSObserverWorker->_liveSnapshot;
    const auto rootId = _syncPal->syncDb()->rootNode().nodeIdLocal().value();
    const auto manager = _syncPal->_tmpBlacklistManager;
    liveSnapshot.setValid(true);

    insertLocalFile(liveSnapshot, "lUnchanged", rootId, Str("unchanged"));
    insertLocalFile(liveSnapshot, "lChanged", rootId, Str("changed"));
    insertLocalFile(liveSnapshot, "lRemoved", rootId, Str("removed"));
    insertLocalFile(liveSnapshot, "lNoRevision", rootId, Str("noRevision"));
    insertLocalFile(liveSnapshot, "lExpired", rootId, Str("expired"));

    _syncPal->blacklistTemporarily("lUnchanged", "unchanged", ReplicaSide::Local);
    _syncPal->blacklistTemporarily("lChanged", "changed", ReplicaSide::Local);
    _syncPal->blacklistTemporarily("lRemoved", "removed", ReplicaSide::Local);
    _syncPal->blacklistTemporarily("lExpired", "expired", ReplicaSide::Local);
    (void) manager->blacklistItem("lNoRevision", "noRevision", ReplicaSide::Local, std::nullopt);

    // Revisions must have been stored
    CPPUNIT_ASSERT(manager->_localErrors.at("lUnchanged").revision.has_value());
    CPPUNIT_ASSERT(!manager->_localErrors.at("lNoRevision").revision.has_value());

    // Simulate changes
    CPPUNIT_ASSERT(liveSnapshot.forceUpdateLastChangeRevision("lChanged"));
    CPPUNIT_ASSERT(liveSnapshot.removeItem("lRemoved"));
    CPPUNIT_ASSERT(liveSnapshot.removeItem("lNoRevision"));
    manager->_localErrors.at("lExpired").lastErrorTime -= std::chrono::hours(2);

    // Invalid snapshot: only the expired item is removed
    liveSnapshot.setValid(false);
    manager->refreshBlacklist();
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("unchanged", ReplicaSide::Local));
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("changed", ReplicaSide::Local));
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("removed", ReplicaSide::Local));
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("noRevision", ReplicaSide::Local));
    CPPUNIT_ASSERT(!manager->isTmpBlacklisted("expired", ReplicaSide::Local));

    // Valid snapshot: changed and removed items are removed, others kept
    liveSnapshot.setValid(true);
    manager->refreshBlacklist();
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("unchanged", ReplicaSide::Local));
    CPPUNIT_ASSERT(!manager->isTmpBlacklisted("changed", ReplicaSide::Local));
    CPPUNIT_ASSERT(!manager->isTmpBlacklisted("removed", ReplicaSide::Local));
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("noRevision", ReplicaSide::Local));
}

void TestSyncPal::testRetryMissingLocalItem() {
    auto &liveSnapshot = _syncPal->_localFSObserverWorker->_liveSnapshot;
    liveSnapshot.setValid(true);

    const SyncPath relativePath = "retry.txt";
    const auto absolutePath = _syncPal->localPath() / relativePath;
    testhelpers::generateTestFile(absolutePath, testhelpers::defaultFileSize);
    NodeId nodeId;
    CPPUNIT_ASSERT(IoHelper::getNodeId(absolutePath, nodeId));
    CPPUNIT_ASSERT(!liveSnapshot.exists(nodeId));
    bool found = true;
    DbNodeId dbNodeId = 0;
    CPPUNIT_ASSERT(_syncPal->syncDb()->dbId(ReplicaSide::Local, nodeId, dbNodeId, found));
    CPPUNIT_ASSERT(!found);

    const auto manager = _syncPal->_tmpBlacklistManager;
    (void) manager->blacklistItem(nodeId, relativePath, ReplicaSide::Local, std::nullopt);
    manager->_localErrors.at(nodeId).lastErrorTime -= std::chrono::hours(2);
    manager->refreshBlacklist();

    // Nothing was started on the folder watcher; expiry itself must cause the observer to reread the file.
    CPPUNIT_ASSERT(!manager->isTmpBlacklisted(relativePath, ReplicaSide::Local));
    CPPUNIT_ASSERT(liveSnapshot.exists(nodeId));
}

void TestSyncPal::testClearTmpBlacklistPolicy() {
    auto &remoteSnapshot = _syncPal->_remoteFSObserverWorker->_liveSnapshot;
    remoteSnapshot.setValid(true);
    auto &localSnapshot = _syncPal->_localFSObserverWorker->_liveSnapshot;
    insertLocalFile(localSnapshot, "l1", localSnapshot.rootFolderId(), Str("local"));
    localSnapshot.setValid(true);

    const auto manager = _syncPal->_tmpBlacklistManager;
    constexpr auto policy = TmpBlacklistManager::TmpBlacklistPolicy::NoAutoExpire;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, manager->blacklistItem("r1", "remote", ReplicaSide::Remote, 0, policy));
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, manager->blacklistItem("l1", "local", ReplicaSide::Local, 0, policy));
    manager->_remoteErrors.at("r1").lastErrorTime -= std::chrono::hours(2);
    manager->_localErrors.at("l1").lastErrorTime -= std::chrono::hours(2);

    // Neither a normal re-blacklist nor ordinary watcher notifications release the protection.
    _syncPal->blacklistTemporarily("l1", "local", ReplicaSide::Local);
    manager->removeItemFromTmpBlacklist("local");
    manager->removeItemFromTmpBlacklist("r1", ReplicaSide::Remote);
    manager->refreshBlacklist();
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("local", ReplicaSide::Local));
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("remote", ReplicaSide::Remote));

    _syncPal->blacklistTemporarily("r2", "ordinary", ReplicaSide::Remote);
    _syncPal->clearTmpBlacklist();
    CPPUNIT_ASSERT(!manager->isTmpBlacklisted("ordinary", ReplicaSide::Remote));
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("local", ReplicaSide::Local));
    CPPUNIT_ASSERT(manager->isTmpBlacklisted("remote", ReplicaSide::Remote));

    _syncPal->_remoteFSObserverWorker->invalidateSnapshot();
    _syncPal->clearTmpBlacklist(TmpBlacklistManager::TmpBlacklistClearPolicy::IncludeNoAutoExpire);

    NodeSet localBlacklist;
    NodeSet remoteBlacklist;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), SyncNodeType::TmpLocalBlacklist,
                                                                            localBlacklist));
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(),
                                                                            SyncNodeType::TmpRemoteBlacklist, remoteBlacklist));
    CPPUNIT_ASSERT(!localBlacklist.contains("l1"));
    CPPUNIT_ASSERT(!remoteBlacklist.contains("r1"));
    CPPUNIT_ASSERT(!remoteBlacklist.contains("r2"));
}

void TestSyncPal::testConcurrentTmpBlacklist() {
    const auto manager = _syncPal->_tmpBlacklistManager;
    std::future<bool> local;
    std::future<bool> remote;
    std::future<void> refresh;
    // If launching a task fails, destroy the promise before waiting for any launched tasks.
    std::promise<void> startSignal;
    const auto start = startSignal.get_future().share();

    const auto updateBlacklist = [start, manager](const ReplicaSide side, const std::string_view prefix) {
        constexpr uint32_t itemCount = 100;
        start.get();
        bool allBlacklisted = true;
        std::vector<NodeId> nodeIds;
        nodeIds.reserve(itemCount);
        for (uint32_t i = 0; i < itemCount; ++i) {
            std::ostringstream nodeIdStream;
            nodeIdStream << prefix << i;
            const auto &nodeId = nodeIds.emplace_back(nodeIdStream.str());
            const SyncPath path(nodeId);
            manager->increaseErrorCount(nodeId, NodeType::File, path, side, std::nullopt);
            (void) manager->blacklistItem(nodeId, path, side, std::nullopt);
            allBlacklisted &= manager->isTmpBlacklisted(path, side);
        }
        for (const auto &nodeId: nodeIds) {
            manager->removeItemFromTmpBlacklist(nodeId, side);
        }
        return allBlacklisted;
    };

    local = std::async(std::launch::async, updateBlacklist, ReplicaSide::Local, "local");
    remote = std::async(std::launch::async, updateBlacklist, ReplicaSide::Remote, "remote");
    refresh = std::async(std::launch::async, [start, manager] {
        start.get();
        for (uint32_t i = 0; i < 100; ++i) {
            manager->refreshBlacklist();
        }
    });
    startSignal.set_value();

    const bool localBlacklisted = local.get();
    const bool remoteBlacklisted = remote.get();
    refresh.get();
    CPPUNIT_ASSERT(localBlacklisted);
    CPPUNIT_ASSERT(remoteBlacklisted);
    CPPUNIT_ASSERT(manager->_localErrors.empty());
    CPPUNIT_ASSERT(manager->_remoteErrors.empty());
    for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote}) {
        NodeSet blacklisted;
        const auto exitCode =
                SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), TmpBlacklistManager::blackListType(side), blacklisted);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);
        CPPUNIT_ASSERT(blacklisted.empty());
    }
}

void TestSyncPal::testAll() {
    // Start sync
    _syncPal->start();
    Utility::msleep(1000);
    CPPUNIT_ASSERT(_syncPal->isRunning());

    // Wait for end of 1st sync
    while (!_syncPal->syncHasFullyCompleted()) {
        Utility::msleep(1000);
    }
    Utility::msleep(60000);

    // Pause sync
    _syncPal->pause();
    Utility::msleep(5000);
    CPPUNIT_ASSERT(_syncPal->isRunning());

    // Apply tests cases
    // CPPUNIT_ASSERT(exec_case_6_4());


    // Unpause sync
    _syncPal->unpause();
    Utility::msleep(10000);
    CPPUNIT_ASSERT(_syncPal->isRunning());

    // Wait for end of sync
    while (!_syncPal->isIdle()) {
        Utility::msleep(1000);
    }

    // Check sync results
    // CPPUNIT_ASSERT(check_case_6_4());


    // Stop sync
    _syncPal->stop(SyncPal::PauseCaller::Sync, SyncPal::DbBehaviorAfterStop::Remove);
    CPPUNIT_ASSERT(!_syncPal->isRunning());
}

void TestSyncPal::testConflictQueue() {
    const auto localrootNode = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str(""), NodeType::Directory,
                                                      OperationType::None, "lRoot", 1234567890, 1234567890, 12345);
    const auto remoterootNode = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str(""), NodeType::Directory,
                                                       OperationType::None, "rRoot", 1234567890, 1234567890, 12345);

    // Move_Move_Source & Move_ParentDelete
    const auto localDirA = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("A"), NodeType::Directory,
                                                  OperationType::None, "lDirA", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(localDirA->moveTo(localrootNode));
    const auto localDirB = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("B"), NodeType::Directory,
                                                  OperationType::None, "lDirB", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(localDirB->moveTo(localrootNode));
    const auto localFileC1 =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("c1"), NodeType::File, OperationType::Move, "lFileC1",
                                   1234567890, 1234567890, 12345, Node::MoveOriginInfos("A/c1", localrootNode->id().value()));
    CPPUNIT_ASSERT(localFileC1->moveTo(localDirB));
    const auto localFileC2 =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("c2"), NodeType::File, OperationType::Move, "lFileC2",
                                   1234567890, 1234567890, 12345, Node::MoveOriginInfos("A/c2", localDirA->id().value()));
    CPPUNIT_ASSERT(localFileC2->moveTo(localDirB));
    const auto remoteDirA = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("A"), NodeType::Directory,
                                                   OperationType::None, "rDirA", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(remoteDirA->moveTo(remoterootNode));
    const auto remoteDirB = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("B"), NodeType::Directory,
                                                   OperationType::Delete, "rDirB", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(remoteDirB->moveTo(remoterootNode));
    const auto remoteFileC1 =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("c1"), NodeType::File, OperationType::Move, "rFileC1",
                                   1234567890, 1234567890, 12345, Node::MoveOriginInfos("A/c1", remoteDirA->id().value()));
    CPPUNIT_ASSERT(remoteFileC1->moveTo(remoterootNode));
    const auto remoteFileC2 =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("c2"), NodeType::File, OperationType::Move, "rlFileC2",
                                   1234567890, 1234567890, 12345, Node::MoveOriginInfos("A/c2", remoteDirA->id().value()));
    CPPUNIT_ASSERT(remoteFileC2->moveTo(remoterootNode));

    // Move_Create & Move_Delete
    const auto localFileC4 =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("c4"), NodeType::File, OperationType::Move, "lFileC4",
                                   1234567890, 1234567890, 12345, Node::MoveOriginInfos("c3", localrootNode->id().value()));
    CPPUNIT_ASSERT(localFileC4->moveTo(localrootNode));
    const auto remoteFileC3 = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("c4"), NodeType::File,
                                                     OperationType::Create, "rFileC3", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(remoteFileC3->moveTo(localrootNode));
    const auto remoteFileC4 = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("c3"), NodeType::File,
                                                     OperationType::Delete, "rFileC4", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(remoteFileC4->moveTo(localrootNode));

    // Move_Move_Cycle
    const auto localDirC1 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("c2"), NodeType::Directory,
                                                   OperationType::None, "lDirC1", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(localDirC1->moveTo(localrootNode));
    const auto localDirC2 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("c2"), NodeType::Directory,
                                                   OperationType::None, "lDirC2", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(localDirC2->moveTo(localrootNode));
    const auto localDirD1 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("D1"), NodeType::Directory,
                                                   OperationType::Move, "lDirD1", 1234567890, 1234567890, 12345,
                                                   Node::MoveOriginInfos("D1", localrootNode->id().value()));
    CPPUNIT_ASSERT(localDirD1->moveTo(localDirC1));
    const auto localDirD2 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("D2"), NodeType::Directory,
                                                   OperationType::Move, "lDirD2", 1234567890, 1234567890, 12345,
                                                   Node::MoveOriginInfos("D2", localrootNode->id().value()));
    CPPUNIT_ASSERT(localDirD2->moveTo(localDirC2));

    const auto remoteDirD1 = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("D1"), NodeType::Directory,
                                                    OperationType::None, "rDirD1", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(remoteDirD1->moveTo(remoterootNode));
    const auto remoteDirD2 = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("D2"), NodeType::Directory,
                                                    OperationType::None, "rDirD2", 1234567890, 1234567890, 12345);
    CPPUNIT_ASSERT(remoteDirD2->moveTo(remoterootNode));
    const auto remoteDirC1 = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("c2"), NodeType::Directory,
                                                    OperationType::Move, "rDirC1", 1234567890, 1234567890, 12345,
                                                    Node::MoveOriginInfos("C1", localrootNode->id().value()));
    CPPUNIT_ASSERT(remoteDirC1->moveTo(remoteDirD1));
    const auto remoteDirC2 = std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("c2"), NodeType::Directory,
                                                    OperationType::Move, "rDirC2", 1234567890, 1234567890, 12345,
                                                    Node::MoveOriginInfos("C2", localrootNode->id().value()));
    CPPUNIT_ASSERT(remoteDirC2->moveTo(remoteDirD2));

    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localrootNode);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDirA);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDirB);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localFileC1);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localFileC2);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localFileC4);

    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoterootNode);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteDirA);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteDirB);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteFileC1);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteFileC2);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteFileC3);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteFileC4);

    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDirC1);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDirC2);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDirD1);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(localDirD2);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteDirC1);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteDirC2);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteDirD1);
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(remoteDirD2);

    Conflict conflict1(localFileC1, remoteFileC1, ConflictType::MoveMoveSource);
    Conflict conflict2(localFileC2, remoteFileC2, ConflictType::MoveMoveSource);
    Conflict conflict3(localFileC1, remoteDirB, ConflictType::MoveParentDelete);
    Conflict conflict4(localFileC2, remoteDirB, ConflictType::MoveParentDelete);
    Conflict conflict5(localFileC4, remoteFileC3, ConflictType::MoveCreate);
    Conflict conflict6(localFileC4, remoteFileC4, ConflictType::MoveDelete);
    Conflict conflict7(localDirD1, remoteDirC1, ConflictType::MoveMoveCycle);
    Conflict conflict8(localDirD2, remoteDirC2, ConflictType::MoveMoveCycle);

    // Insert conflicts in queue
    _syncPal->_conflictQueue->push(conflict7);
    _syncPal->_conflictQueue->push(conflict2);
    _syncPal->_conflictQueue->push(conflict5);
    _syncPal->_conflictQueue->push(conflict1);
    _syncPal->_conflictQueue->push(conflict4);
    _syncPal->_conflictQueue->push(conflict8);
    _syncPal->_conflictQueue->push(conflict3);
    _syncPal->_conflictQueue->push(conflict6);

    // Check order
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().type() == ConflictType::MoveParentDelete);
    _syncPal->_conflictQueue->pop();
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().type() == ConflictType::MoveParentDelete);
    _syncPal->_conflictQueue->pop();
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().type() == ConflictType::MoveDelete);
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().node() == localFileC4);
    _syncPal->_conflictQueue->pop();
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().type() == ConflictType::MoveMoveSource);
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().node() == localFileC1);
    _syncPal->_conflictQueue->pop();
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().type() == ConflictType::MoveMoveSource);
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().node() == localFileC2);
    _syncPal->_conflictQueue->pop();
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().type() == ConflictType::MoveCreate);
    _syncPal->_conflictQueue->pop();
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().type() == ConflictType::MoveMoveCycle);
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().node() == localDirD1);
    _syncPal->_conflictQueue->pop();
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().type() == ConflictType::MoveMoveCycle);
    CPPUNIT_ASSERT(_syncPal->_conflictQueue->top().node() == localDirD2);
}

bool TestSyncPal::exec_case_6_4() {
    std::string caseName("case_6.4");

    // Local operations
    SyncPath localCasePath = _localPath / caseName;

    try {
        std::filesystem::rename(localCasePath / "n", localCasePath / "t/q/e/g");
        std::filesystem::rename(localCasePath / "t/q/e", localCasePath / "n");
    } catch (...) {
        return false;
    }

    // Remote operations
    SyncPath remoteCasePath = _remotePath / caseName;
    bool found;

    std::optional<NodeId> driveIdN;
    _syncPal->syncDb()->id(ReplicaSide::Remote, remoteCasePath / "n", driveIdN, found);
    if (!found || !driveIdN.has_value()) {
        return false;
    }

    std::optional<NodeId> driveIdT;
    _syncPal->syncDb()->id(ReplicaSide::Remote, remoteCasePath / "t", driveIdT, found);
    if (!found || !driveIdT.has_value()) {
        return false;
    }

    MoveJob job(_driveDbId, localCasePath, driveIdT.value(), driveIdN.value(), Str("w"));
    job.runSynchronously();

    return true;
}

bool TestSyncPal::check_case_6_4() {
    std::string caseName("case_6.4");

    // Check local result
    SyncPath localCasePath = _localPath / caseName;

    if (!std::filesystem::exists(localCasePath / "n/g/w/q")) {
        return false;
    }

    // Check remote result
    SyncPath remoteCasePath = _remotePath / caseName;
    bool found;

    std::optional<NodeId> driveIdQ;
    _syncPal->syncDb()->id(ReplicaSide::Remote, remoteCasePath / "n/g/w/q", driveIdQ, found);
    if (!found || !driveIdQ.has_value()) {
        return false;
    }

    return true;
}

void TestSyncPal::testWipeVirtualFiles() {
    auto vfsMock = std::dynamic_pointer_cast<MockVfs<VfsOff>>(_syncPal->vfs());

    const SyncPath localFilePath = _localTempDir.path() / "file.txt";
    { std::ofstream localFile{localFilePath}; }

    // Vfs is OFF: the file should be kept.
    CPPUNIT_ASSERT(_syncPal->wipeVirtualFiles());
    std::error_code ec;
    CPPUNIT_ASSERT(std::filesystem::exists(localFilePath, ec));
    CPPUNIT_ASSERT(!ec);

    // Simulate an activated Vfs and the file is a hydrated placeholder: the file should be kept.
    vfsMock->setMockStatus([](const SyncPath &, VfsStatus &vfsStatus) {
        vfsStatus.isPlaceholder = true;
        vfsStatus.isHydrated = true;

        return ExitCode::Ok;
    });
    CPPUNIT_ASSERT(_syncPal->wipeVirtualFiles());
    CPPUNIT_ASSERT(std::filesystem::exists(localFilePath, ec));
    CPPUNIT_ASSERT(!ec);

    // Simulate an activated Vfs and the file is not a placeholder: the file should be kept.
    vfsMock->setMockStatus([](const SyncPath &, VfsStatus &vfsStatus) {
        vfsStatus.isPlaceholder = false;
        vfsStatus.isHydrated = false;

        return ExitCode::Ok;
    });
    CPPUNIT_ASSERT(_syncPal->wipeVirtualFiles());
    CPPUNIT_ASSERT(std::filesystem::exists(localFilePath, ec));
    CPPUNIT_ASSERT(!ec);

    // Simulate an activated Vfs and the item is a folder: the item should be kept.
    const SyncPath localFolderPath = _localTempDir.path() / "folder";
    CPPUNIT_ASSERT(std::filesystem::create_directory(localFolderPath, ec));
    CPPUNIT_ASSERT(!ec);
    vfsMock->setMockStatus([](const SyncPath &, VfsStatus &vfsStatus) {
        vfsStatus.isPlaceholder = true;
        vfsStatus.isHydrated = false;

        return ExitCode::Ok;
    });
    CPPUNIT_ASSERT(_syncPal->wipeVirtualFiles());
    CPPUNIT_ASSERT(std::filesystem::exists(localFolderPath, ec));
    CPPUNIT_ASSERT(!ec);

    // Simulate an activated Vfs and the file is a dehydrated placeholder: the file should be wiped.
    { std::ofstream localFile{localFilePath}; }
    vfsMock->setMockStatus([](const SyncPath &, VfsStatus &vfsStatus) {
        vfsStatus.isPlaceholder = true;
        vfsStatus.isHydrated = false;

        return ExitCode::Ok;
    });
    CPPUNIT_ASSERT(_syncPal->wipeVirtualFiles());
    CPPUNIT_ASSERT(!std::filesystem::exists(localFilePath, ec));
    CPPUNIT_ASSERT(!ec);
}

void TestSyncPal::testHandleAccessUnknownErrorItem() {
    // A regular file.
    {
        const SyncPath path = _syncPal->localPath() / "regular_file.txt";
        {
            std::ofstream ofs(path);
            ofs << "Some content.\n";
        }

        NodeId nodeId;
        CPPUNIT_ASSERT(IoHelper::getNodeId(path, nodeId));

        SyncPath relativePath = CommonUtility::relativePath(_syncPal->localPath(), path);

        CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(
                DbNode(_syncPal->syncDb()->rootNode().nodeId(), path.filename(), path.filename(), nodeId, nodeId,
                       testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, 0)));

        _syncPal->clearTmpBlacklist();

        CPPUNIT_ASSERT(_syncPal->handleAccessUnknownErrorItem(relativePath, true));

        // The file should still exist
        std::error_code ec;
        CPPUNIT_ASSERT(std::filesystem::exists(path, ec));
        CPPUNIT_ASSERT(!ec);

        // The file should be blacklisted
        CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(relativePath, ReplicaSide::Local));

        // The file node should still exist in the DB
        std::optional<NodeId> tmpNodeId;
        auto found = false;
        CPPUNIT_ASSERT(_syncPal->syncDb()->id(ReplicaSide::Local, relativePath, tmpNodeId, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(nodeId, *tmpNodeId);
    }

    // An item whose node ID cannot be read from the disk: it is resolved from the DB.
    {
        const SyncPath relativePath = "unreadable_file.txt";
        const NodeId localNodeId = "unreadable_local_id";
        CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(DbNode(_syncPal->syncDb()->rootNode().nodeId(), relativePath.filename(),
                                                             relativePath.filename(), localNodeId, "unreadable_remote_id",
                                                             testhelpers::defaultTime, testhelpers::defaultTime,
                                                             testhelpers::defaultTime, NodeType::File, 0)));

        _syncPal->clearTmpBlacklist();

        std::vector<Error> errors;
        _syncPal->setAddErrorCallback([&errors](const Error &error) { errors.push_back(error); });
        const auto exitInfo = _syncPal->handleAccessUnknownErrorItem(relativePath, true, ExitCause::FileOrDirectoryCorrupted);
        _syncPal->setAddErrorCallback(nullptr);

        CPPUNIT_ASSERT(exitInfo);
        CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(relativePath, ReplicaSide::Local));
        CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(relativePath, ReplicaSide::Remote));
        CPPUNIT_ASSERT_EQUAL(size_t{1}, errors.size());
        CPPUNIT_ASSERT_EQUAL(ExitCause::FileOrDirectoryCorrupted, errors.front().exitCause());
        CPPUNIT_ASSERT_EQUAL(NodeId("unreadable_remote_id"), errors.front().remoteNodeId());
    }

#if defined(KD_MACOS)
    // A MacOSX Finder alias.
    {
        const SyncPath path = _syncPal->localPath() / "regular_alias.txt";
        const SyncPath targetPath = _syncPal->localPath() / "dummy.txt";
        {
            std::ofstream ofs(targetPath);
            ofs << "Some content.\n";
        }

        IoError createAliasError = IoError::Unknown;
        CPPUNIT_ASSERT_MESSAGE(toString(createAliasError), IoHelper::createAliasFromPath(targetPath, path, createAliasError));
        CPPUNIT_ASSERT_EQUAL(IoError::Success, createAliasError);

        NodeId nodeId;
        CPPUNIT_ASSERT(IoHelper::getNodeId(path, nodeId));

        SyncPath relativePath = CommonUtility::relativePath(_syncPal->localPath(), path);

        CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(
                DbNode(_syncPal->syncDb()->rootNode().nodeId(), path.filename(), path.filename(), nodeId, nodeId,
                       testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, 0)));

        _syncPal->clearTmpBlacklist();

        CPPUNIT_ASSERT(_syncPal->handleAccessUnknownErrorItem(relativePath, true));

        // The alias should still exist
        std::error_code ec;
        CPPUNIT_ASSERT(std::filesystem::exists(path, ec));
        CPPUNIT_ASSERT(!ec);

        // The alias should be blacklisted
        CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(relativePath, ReplicaSide::Local));

        // The alias node should still exist in the DB
        std::optional<NodeId> tmpNodeId;
        auto found = false;
        CPPUNIT_ASSERT(_syncPal->syncDb()->id(ReplicaSide::Local, relativePath, tmpNodeId, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(nodeId, *tmpNodeId);
    }

    // A corrupted MacOSX Finder alias.
    {
        const SyncPath path = _syncPal->localPath() / "corrupted_alias.txt";
        const SyncPath targetPath = _syncPal->localPath() / "dummy.txt";
        {
            std::ofstream ofs(targetPath);
            ofs << "Some content.\n";
        }

        IoError createAliasError = IoError::Unknown;
        CPPUNIT_ASSERT_MESSAGE(toString(createAliasError), IoHelper::createAliasFromPath(targetPath, path, createAliasError));
        CPPUNIT_ASSERT_EQUAL(IoError::Success, createAliasError);

        // Corrupt the alias
        {
            std::ofstream ofs(path);
            ofs << "qwertz";
        }

        NodeId nodeId;
        CPPUNIT_ASSERT(IoHelper::getNodeId(path, nodeId));

        SyncPath relativePath = CommonUtility::relativePath(_syncPal->localPath(), path);

        _syncPal->clearTmpBlacklist();

        CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(
                DbNode(_syncPal->syncDb()->rootNode().nodeId(), path.filename(), path.filename(), nodeId, nodeId,
                       testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, 0)));

        CPPUNIT_ASSERT(_syncPal->handleAccessUnknownErrorItem(relativePath, true));

        // The alias should have been deleted
        std::error_code ec;
        CPPUNIT_ASSERT(!std::filesystem::exists(path, ec));
        CPPUNIT_ASSERT(!ec);

        // The alias should NOT be blacklisted
        CPPUNIT_ASSERT(!_syncPal->isTmpBlacklisted(relativePath, ReplicaSide::Local));

        // The alias node should have been deleted from the DB
        std::optional<NodeId> tmpNodeId;
        auto found = false;
        CPPUNIT_ASSERT(_syncPal->syncDb()->id(ReplicaSide::Local, relativePath, tmpNodeId, found));
        CPPUNIT_ASSERT(!found);
    }
#endif
}

} // namespace KDC
