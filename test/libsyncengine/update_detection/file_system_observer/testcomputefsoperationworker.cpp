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

#include "testcomputefsoperationworker.h"
#include "syncpal/tmpblacklistmanager.h"
#include "requests/exclusiontemplatecache.h"
#include "requests/syncnodecache.h"
#include "requests/parameterscache.h"

#include "libcommonserver/keychainmanager/keychainmanager.h"
#include "mocks/mockkeychainstorage.h"
#include "libcommonserver/io/iohelper.h"

#include "libcommon/utility/utility.h"

#include "mocks/libcommonserver/db/mockdb.h"
#include "update_detection/file_system_observer/filesystemobserverworker.h"

#include "test_utility/testhelpers.h"

namespace KDC {

/**
 * init tree:
 *
 *      Root
 *      |-- A
 *      |   |-- AA
 *      |   |-- AB
 *      |   `-- AC
 *      `-- B
 *          |-- BA
 *          `-- BB
 */

void TestComputeFSOperationWorker::setUp() {
    TestBase::start();
    const testhelpers::TestVariables testVariables;
    const std::string localPathStr = _localTempDir.path().string();

    /// Insert api token into keystore
    ApiToken apiToken;
    apiToken.setAccessToken(testVariables.apiToken);

    std::string keychainKey("123");
    (void) KeyChainManager::instance(std::make_shared<MockKeyChainStorage>());
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    /// Create parmsDb
    ParmsDb::instance(_localParmsTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);

    /// Insert user, account, drive & sync
    UserId userId = atoi(testVariables.userId.c_str());
    User user(1, userId, keychainKey);
    (void) ParmsDb::instance()->insertUser(user);

    AccountId accountId(atoi(testVariables.accountId.c_str()));
    Account account(1, accountId, user.dbId(), "account1");
    (void) ParmsDb::instance()->insertAccount(account);

    DriveDbId driveDbId = 1;
    DriveId driveId = atoi(testVariables.driveId.c_str());
    Drive drive(driveDbId, driveId, account.dbId(), std::string(), 0, std::string());
    (void) ParmsDb::instance()->insertDrive(drive);

    Sync sync(1, drive.dbId(), localPathStr, "", testVariables.remotePath);
    const auto syncDbPath = MockDb::makeDbName(user.userId(), account.accountId(), drive.driveId(), sync.dbId());
    sync.setDbPath(syncDbPath);
    (void) ParmsDb::instance()->insertSync(sync);

    _syncPal = std::make_shared<SyncPal>(std::make_shared<VfsOff>(VfsSetupParams(Log::instance()->getLogger())), sync.dbId(),
                                         KDRIVE_VERSION_STRING);
    _syncPal->syncDb()->setAutoDelete(true);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers();
    // Generate initial situation
    _situationGenerator.setSyncpal(_syncPal);
    _situationGenerator.generateInitialSituation(R"({"a":{"aa":1,"ab":1,"ac":1},"b":{"ba":1, "bb":1}})");

    /// Insert node "AC" in blacklist
    SyncNodeCache::instance()->update(_syncPal->syncDbId(), SyncNodeType::BlackList, {"r_ac"});

    // Insert items to excluded templates in DB
    std::vector<ExclusionTemplate> templateVec = {ExclusionTemplate("*.lnk", true)};
    ExclusionTemplateCache::instance()->update(true, templateVec);

    _syncPal->setComputeFSOperationsWorker(
            std::make_shared<ComputeFSOperationWorker>(_syncPal, "Test Compute FS Operations", "TCOP"));
    _syncPal->_tmpBlacklistManager = std::make_shared<TmpBlacklistManager>(_syncPal);
}

void TestComputeFSOperationWorker::tearDown() {
    ParmsDb::instance()->close();
    if (_syncPal && _syncPal->syncDb()) {
        _syncPal->syncDb()->close();
    }
    ParmsDb::reset();
    ParametersCache::reset();
    ExclusionTemplateCache::reset();
    TestBase::stop();
}

void TestComputeFSOperationWorker::testNoOps() {
    _syncPal->copySnapshots();
    _syncPal->computeFSOperationsWorker()->execute();
    CPPUNIT_ASSERT_EQUAL(static_cast<uint64_t>(0), _syncPal->operationSet(ReplicaSide::Local)->nbOps());
}

void TestComputeFSOperationWorker::testDeletionOfNestedFolders() {
    // Delete operations
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_aa"); // Folder "AA" is contained in folder "A".
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_ab"); // Folder "AB" is contained in folder "A".
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem(
            "l_ac"); // Folder "AC" is contained in folder "A" but is blacklisted.
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_a");

    _syncPal->copySnapshots();
    _syncPal->computeFSOperationsWorker()->execute();

    FSOpPtr tmpOp = nullptr;
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_a", OperationType::Delete, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_aa", OperationType::Delete, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_ab", OperationType::Delete, tmpOp));

    CPPUNIT_ASSERT(!_syncPal->operationSet(ReplicaSide::Local)->findOp("l_ac", OperationType::Delete, tmpOp));

    CPPUNIT_ASSERT_EQUAL(static_cast<uint64_t>(3), _syncPal->operationSet(ReplicaSide::Local)->nbOps());
}

void TestComputeFSOperationWorker::testAccessDenied() {
    {
        // BB (child of B) is deleted
        // B access is denied
        // Causes an Access Denied error in checkIfPathExists
        (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_bb");

        SyncPath bNodePath = "B";
        std::error_code ec;
        std::filesystem::create_directory(_syncPal->localPath() / bNodePath, ec);

        IoError ioError = IoError::Success;
        SyncPath bbNodePath = bNodePath / "BB";
#if defined(KD_WINDOWS)
        // NB: In Windows, it is possible to access a file that is located in a directory that is denied access.
        {
            std::ofstream ofs(_syncPal->localPath() / bbNodePath);
            ofs << "Some content.\n";
        }
        CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                               IoHelper::setRights(_syncPal->localPath() / bbNodePath, false, false, false, ioError) &&
                                       ioError == IoError::Success);
#endif

        CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                               IoHelper::setRights(_syncPal->localPath() / bNodePath, false, false, false, ioError) &&
                                       ioError == IoError::Success);

        _syncPal->copySnapshots();
        _syncPal->computeFSOperationsWorker()->execute();

        ExitCode exitCode = _syncPal->computeFSOperationsWorker()->exitCode();
        IoHelper::setRights(_syncPal->localPath() / bNodePath, true, true, true, ioError);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);

        CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(bNodePath, ReplicaSide::Local));
        CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(bNodePath, ReplicaSide::Remote));
        CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(bbNodePath, ReplicaSide::Local));
        CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(bbNodePath, ReplicaSide::Remote));
    }

    {
        // AA (child of A) is deleted and recreated with the same node ID after the snapshots are copied
        // A access is denied
        // Causes an Access Denied in checkIfOkToDelete
        (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_aa");

        SyncPath aNodePath = "A";
        std::error_code ec;
        std::filesystem::create_directory(_syncPal->localPath() / aNodePath, ec);

        IoError ioError = IoError::Success;
        SyncPath aaNodePath = aNodePath / "AA";

#if defined(KD_WINDOWS)
        // NB: In Windows, it is possible to access a file that is located in a directory that is denied access.
        {
            std::ofstream ofs(_syncPal->localPath() / aaNodePath);
            ofs << "Some content.\n";
        }
        CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                               IoHelper::setRights(_syncPal->localPath() / aaNodePath, false, false, false, ioError) &&
                                       ioError == IoError::Success);
#endif

        CPPUNIT_ASSERT_MESSAGE(toString(ioError),
                               IoHelper::setRights(_syncPal->localPath() / aNodePath, false, false, false, ioError) &&
                                       ioError == IoError::Success);

        // Mock checkIfOkToDelete to simulate the Access Denied
        _syncPal->setComputeFSOperationsWorker(
                std::make_shared<MockComputeFSOperationWorker>(_syncPal, "Test Compute FS Operations", "TCOP"));

        _syncPal->copySnapshots();
        _syncPal->computeFSOperationsWorker()->execute();

        ExitCode exitCode = _syncPal->computeFSOperationsWorker()->exitCode();
        IoHelper::setRights(_syncPal->localPath() / aNodePath, true, true, true, ioError);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, exitCode);

        CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(aNodePath, ReplicaSide::Local));
        CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(aNodePath, ReplicaSide::Remote));
        CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(aaNodePath, ReplicaSide::Local));
        CPPUNIT_ASSERT(_syncPal->_tmpBlacklistManager->isTmpBlacklisted(aaNodePath, ReplicaSide::Remote));
    }
}

void TestComputeFSOperationWorker::testAccessDeniedBlacklistsDatabaseIdentity() {
    // The temporary blacklist must reference the database identity: the operation set computation walks database
    // nodes, and its id based skip of blacklisted items only matches database IDs. Simulate a local replacement of
    // the file AA: the file system observer now reports a new identity for the same path, whereas the database
    // still holds the replaced one.
    auto &liveSnapshot = _syncPal->_localFSObserverWorker->_liveSnapshot;

    const SyncPath itemPath = "A/AA";
    const SnapshotItem replacedItem("replaced_aa", liveSnapshot.parentId("l_aa"), itemPath.filename(),
                                    liveSnapshot.createdAt("l_aa"), liveSnapshot.lastModified("l_aa"), NodeType::File,
                                    liveSnapshot.size("l_aa"), false, true, true);
    CPPUNIT_ASSERT(liveSnapshot.updateItem(replacedItem));

    CPPUNIT_ASSERT(_syncPal->handleAccessDeniedItem(itemPath, false));

    NodeSet blacklistedIds;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, SyncNodeCache::instance()->syncNodes(_syncPal->syncDbId(), SyncNodeType::TmpLocalBlacklist,
                                                                            blacklistedIds));
    CPPUNIT_ASSERT(blacklistedIds.contains("l_aa"));
    CPPUNIT_ASSERT(!blacklistedIds.contains("replaced_aa"));
}

void TestComputeFSOperationWorker::testBlacklistedItemGeneratesNoOperation() {
    // A temporarily blacklisted item (e.g. blacklisted after an access error) must not generate any operation,
    // whichever branch of ComputeFSOperationWorker::inferChangeFromDbNode processes it: an operation propagated
    // with a stale identity would for example delete an item whose file is still on disk, then recreate it from
    // the other replica.
    auto &liveSnapshot = _syncPal->_localFSObserverWorker->_liveSnapshot;

    // Simulate a local edit of the file AA: the snapshot is now newer than the database.
    CPPUNIT_ASSERT(liveSnapshot.setLastModified("l_aa", liveSnapshot.lastModified("l_aa") + 100));

    // Blacklist the item through the production access error handling.
    CPPUNIT_ASSERT(_syncPal->handleAccessDeniedItem(SyncPath("A/AA"), false));

    const auto computeWorker = _syncPal->computeFSOperationsWorker();
    const SnapshotRevision localRevisionBefore = computeWorker->_lastLocalSnapshotSyncedRevision;
    const SnapshotRevision remoteRevisionBefore = computeWorker->_lastRemoteSnapshotSyncedRevision;

    _syncPal->copySnapshots();
    computeWorker->execute();

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, computeWorker->exitCode());
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->getOpsByNodeId("l_aa").empty());
    CPPUNIT_ASSERT_EQUAL(uint64_t{0}, _syncPal->operationSet(ReplicaSide::Local)->nbOps());

    // The revisions must not be recorded while items are temporarily blacklisted: the suppressed operations must be
    // re-evaluated once the blacklist expires, which requires the items to still be detected as changed since the
    // last recorded revision.
    CPPUNIT_ASSERT_EQUAL(localRevisionBefore, computeWorker->_lastLocalSnapshotSyncedRevision);
    CPPUNIT_ASSERT_EQUAL(remoteRevisionBefore, computeWorker->_lastRemoteSnapshotSyncedRevision);
}

void TestComputeFSOperationWorker::testBlacklistedPathSuppressesSnapshotCreate() {
    // A locally replaced file gets a new identity in the live snapshot: the snapshot exploration must not generate a
    // create operation for it while its path is temporarily blacklisted, else the inaccessible file would be
    // declared to the server on every pass until the blacklist expires.
    auto &liveSnapshot = _syncPal->_localFSObserverWorker->_liveSnapshot;

    const SyncPath itemPath = "A/AA";
    const SnapshotItem replacedItem("replaced_aa", liveSnapshot.parentId("l_aa"), itemPath.filename(),
                                    liveSnapshot.createdAt("l_aa"), liveSnapshot.lastModified("l_aa"), NodeType::File,
                                    liveSnapshot.size("l_aa"), false, true, true);
    CPPUNIT_ASSERT(liveSnapshot.updateItem(replacedItem));

    // Blacklist the item through the production access error handling: the database identity is blacklisted.
    CPPUNIT_ASSERT(_syncPal->handleAccessDeniedItem(itemPath, false));

    _syncPal->copySnapshots();
    _syncPal->computeFSOperationsWorker()->execute();

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->computeFSOperationsWorker()->exitCode());
    // Neither replica emits an operation for the item.
    CPPUNIT_ASSERT_EQUAL(uint64_t{0}, _syncPal->operationSet(ReplicaSide::Local)->nbOps());
    CPPUNIT_ASSERT_EQUAL(uint64_t{0}, _syncPal->operationSet(ReplicaSide::Remote)->nbOps());
}

void TestComputeFSOperationWorker::testCreateDuplicateNamesWithDistinctEncodings() {
    // TODO: Use the default tmp directory
    _syncPal->setLocalPath(testhelpers::localTestDirPath());

    _syncPal->computeFSOperationsWorker()->_lastLocalSnapshotSyncedRevision =
            _syncPal->_localFSObserverWorker->_liveSnapshot.revision();
    _syncPal->computeFSOperationsWorker()->_lastRemoteSnapshotSyncedRevision =
            _syncPal->_remoteFSObserverWorker->_liveSnapshot.revision();
    // Duplicated items with distinct encodings are not supported, and only one of them will be synced. We do not guarantee
    // that it will always be the same one.
    _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem("l_a_nfc", "l_a", testhelpers::makeNfcSyncName(),
                                                                            testhelpers::defaultTime, testhelpers::defaultTime,
                                                                            NodeType::File, 123, false, true, true));
    _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem("l_a_nfd", "l_a", testhelpers::makeNfdSyncName(),
                                                                            testhelpers::defaultTime, testhelpers::defaultTime,
                                                                            NodeType::File, 123, false, true, true));

    _syncPal->copySnapshots();
    _syncPal->computeFSOperationsWorker()->execute();

    FSOpPtr tmpOp = nullptr;
    CPPUNIT_ASSERT(!_syncPal->operationSet(ReplicaSide::Local)->findOp("l_a_nfc", OperationType::Create, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_a_nfd", OperationType::Create, tmpOp));

    CPPUNIT_ASSERT_EQUAL(static_cast<uint64_t>(1), _syncPal->operationSet(ReplicaSide::Local)->nbOps());
}

void TestComputeFSOperationWorker::testMultipleOps() {
    // TODO: Use the default tmp directory
    _syncPal->setLocalPath(testhelpers::localTestDirPath());

    _syncPal->computeFSOperationsWorker()->_lastLocalSnapshotSyncedRevision =
            _syncPal->_localFSObserverWorker->_liveSnapshot.revision();
    _syncPal->computeFSOperationsWorker()->_lastRemoteSnapshotSyncedRevision =
            _syncPal->_remoteFSObserverWorker->_liveSnapshot.revision();

    // On local replica
    // Create operation
    _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem("l_ad", "l_a", Str("AD"), testhelpers::defaultTime,
                                                                            testhelpers::defaultTime, NodeType::File, 123, false,
                                                                            true, true));
    // Edit operation
    _syncPal->_localFSObserverWorker->_liveSnapshot.setLastModified("l_aa", testhelpers::defaultTime + 60);
    // Move operation
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_ab");
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(SnapshotItem(
            "l_ab", "l_b", Str("AB"), testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, 0, false, true, true));

    // Rename operation
    _syncPal->_localFSObserverWorker->_liveSnapshot.setName("l_ba", Str("BA-renamed"));
    // Delete operation
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_bb");

    // Create operation on a too big directory
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("r_af", "r_a", Str("AF_too_big"), testhelpers::defaultTime, testhelpers::defaultTime,
                         NodeType::Directory, 0, false, true, true));
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("r_afa", "r_af", Str("AFA"), testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                         550 * 1024 * 1024, false, true,
                         true)); // File size: 550MB
    // Rename operation on a blacklisted directory
    _syncPal->_localFSObserverWorker->_liveSnapshot.setName("r_ac", Str("AC-renamed"));

    _syncPal->copySnapshots();
    _syncPal->computeFSOperationsWorker()->execute();

    FSOpPtr tmpOp = nullptr;
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_ad", OperationType::Create, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_aa", OperationType::Edit, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_ab", OperationType::Move, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_ba", OperationType::Move, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_bb", OperationType::Delete, tmpOp));
    CPPUNIT_ASSERT(!_syncPal->operationSet(ReplicaSide::Local)->findOp("l_ae", OperationType::Create, tmpOp));

    // On remote replica
    // Create operation but folder too big (should be ignored on local replica)
    CPPUNIT_ASSERT(!_syncPal->operationSet(ReplicaSide::Local)->findOp("r_af", OperationType::Create, tmpOp));
    CPPUNIT_ASSERT(!_syncPal->operationSet(ReplicaSide::Local)->findOp("r_afa", OperationType::Create, tmpOp));
    CPPUNIT_ASSERT(!_syncPal->operationSet(ReplicaSide::Local)->findOp("r_ac", OperationType::Move, tmpOp));
}

void TestComputeFSOperationWorker::testLnkFileAlreadySynchronized() {
    // TODO: Use the default tmp directory
    _syncPal->setLocalPath(testhelpers::localTestDirPath());

    // Add file in DB
    DbNode nodeTest(0, _syncPal->syncDb()->rootNode().nodeId(), Str("test.lnk"), Str("test.lnk"), "l_test", "r_test",
                    testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, 0,
                    std::nullopt);
    DbNodeId dbNodeIdTest;
    bool constraintError = false;
    _syncPal->syncDb()->insertNode(nodeTest, dbNodeIdTest, constraintError);

    // File is excluded by template, it does not appear in liveSnapshot
    _syncPal->copySnapshots();
    _syncPal->computeFSOperationsWorker()->execute();
    CPPUNIT_ASSERT_EQUAL(static_cast<uint64_t>(0), _syncPal->operationSet(ReplicaSide::Local)->nbOps());
}

void TestComputeFSOperationWorker::testDifferentEncoding_NFC_NFD() {
    // NFC in DB, NFD on FS
    DbNode nodeTest(0, _syncPal->syncDb()->rootNode().nodeId(), Str("testé.txt"), Str("testé.txt"), "l_test", "r_test",
                    testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                    testhelpers::defaultFileSize, std::nullopt);
    DbNodeId dbNodeIdTest;
    bool constraintError = false;
    _syncPal->syncDb()->insertNode(nodeTest, dbNodeIdTest, constraintError);

    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("l_test", *_syncPal->syncDb()->rootNode().nodeIdLocal(), Str("testé.txt"), testhelpers::defaultTime,
                         testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize, false, true, true));

    _syncPal->copySnapshots();
    _syncPal->syncDb()->cache().reloadIfNeeded();
    _syncPal->computeFSOperationsWorker()->execute();
    FSOpPtr tmpOp = nullptr;
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_test", OperationType::Move, tmpOp));
}

void TestComputeFSOperationWorker::testDifferentEncoding_NFD_NFC() {
    // NFD in DB, NFC on FS
    DbNode nodeTest(0, _syncPal->syncDb()->rootNode().nodeId(), Str("testé.txt"), Str("testé.txt"), "l_test", "r_test",
                    testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                    testhelpers::defaultFileSize, std::nullopt);
    DbNodeId dbNodeIdTest;
    bool constraintError = false;
    _syncPal->syncDb()->insertNode(nodeTest, dbNodeIdTest, constraintError);

    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("l_test", *_syncPal->syncDb()->rootNode().nodeIdLocal(), Str("testé.txt"), testhelpers::defaultTime,
                         testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize, false, true, true));

    _syncPal->copySnapshots();
    _syncPal->syncDb()->cache().reloadIfNeeded();
    _syncPal->computeFSOperationsWorker()->execute();
    FSOpPtr tmpOp = nullptr;
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_test", OperationType::Move, tmpOp));
}

void TestComputeFSOperationWorker::testDifferentEncoding_NFD_NFD() {
    // NFD in DB, NFD on FS
    DbNode nodeTest(0, _syncPal->syncDb()->rootNode().nodeId(), Str("testé.txt"), Str("testé.txt"), "l_test", "r_test",
                    testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                    testhelpers::defaultFileSize, std::nullopt);
    DbNodeId dbNodeIdTest;
    bool constraintError = false;
    _syncPal->syncDb()->insertNode(nodeTest, dbNodeIdTest, constraintError);

    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("l_test", *_syncPal->syncDb()->rootNode().nodeIdLocal(), Str("testé.txt"), testhelpers::defaultTime,
                         testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize, false, true, true));

    _syncPal->copySnapshots();
    _syncPal->syncDb()->cache().reloadIfNeeded();
    _syncPal->computeFSOperationsWorker()->execute();
    FSOpPtr tmpOp = nullptr;
    CPPUNIT_ASSERT(!_syncPal->operationSet(ReplicaSide::Local)->findOp("l_test", OperationType::Move, tmpOp));
    CPPUNIT_ASSERT_EQUAL(static_cast<uint64_t>(0), _syncPal->operationSet(ReplicaSide::Local)->nbOps());
}

void TestComputeFSOperationWorker::testDifferentEncoding_NFC_NFC() {
    // NFC in DB, NFC on FS
    DbNode nodeTest(0, _syncPal->syncDb()->rootNode().nodeId(), Str("testé.txt"), Str("testé.txt"), "l_test", "r_test",
                    testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                    testhelpers::defaultFileSize, std::nullopt);
    DbNodeId dbNodeIdTest;
    bool constraintError = false;
    _syncPal->syncDb()->insertNode(nodeTest, dbNodeIdTest, constraintError);

    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("l_test", *_syncPal->syncDb()->rootNode().nodeIdLocal(), Str("testé.txt"), testhelpers::defaultTime,
                         testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize, false, true, true));

    _syncPal->copySnapshots();
    _syncPal->syncDb()->cache().reloadIfNeeded();
    _syncPal->computeFSOperationsWorker()->execute();
    FSOpPtr tmpOp = nullptr;
    CPPUNIT_ASSERT(!_syncPal->operationSet(ReplicaSide::Local)->findOp("l_test", OperationType::Move, tmpOp));
    CPPUNIT_ASSERT_EQUAL(static_cast<uint64_t>(0), _syncPal->operationSet(ReplicaSide::Local)->nbOps());
}

MockComputeFSOperationWorker::MockComputeFSOperationWorker(std::shared_ptr<SyncPal> syncPal, const std::string &name,
                                                           const std::string &shortName) :
    ComputeFSOperationWorker(syncPal, name, shortName) {}

ExitInfo MockComputeFSOperationWorker::checkIfOkToDelete(ReplicaSide, const SyncPath &, const NodeId &, bool &) {
    return ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError);
}

void TestComputeFSOperationWorker::testExclusion() {
    // Simulate an Edit operation on BA
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.setLastModified("l_ba", testhelpers::defaultTime + 1);
    // Simulate a Create operation inside B
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("l_bc", "l_b", Str("BC"), testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                         testhelpers::defaultDirSize, false, true, true));
    _syncPal->copySnapshots();

    /// Blacklist local node B temporarily
    (void) SyncNodeCache::instance()->update(_syncPal->syncDbId(), SyncNodeType::TmpLocalBlacklist, {"l_b"});
    _syncPal->computeFSOperationsWorker()->execute();
    CPPUNIT_ASSERT_EQUAL(static_cast<uint64_t>(0), _syncPal->operationSet(ReplicaSide::Local)->nbOps());

    /// Blacklist remote node B temporarily
    (void) SyncNodeCache::instance()->update(_syncPal->syncDbId(), SyncNodeType::TmpRemoteBlacklist, {"r_b"});
    _syncPal->computeFSOperationsWorker()->execute();
    CPPUNIT_ASSERT_EQUAL(static_cast<uint64_t>(0), _syncPal->operationSet(ReplicaSide::Local)->nbOps());
}

void TestComputeFSOperationWorker::testIsInUnsyncedList() {
    _syncPal->computeFSOperationsWorker()->updateUnsyncedList();

    testIsInUnsyncedList(false, "dummy", ReplicaSide::Local);

    testIsInUnsyncedList(false, "l_aa", ReplicaSide::Local);
    testIsInUnsyncedList(false, "r_aa", ReplicaSide::Remote);
    testIsInUnsyncedList(true, "l_ac", ReplicaSide::Local);
    testIsInUnsyncedList(true, "r_ac", ReplicaSide::Remote);
    testIsInUnsyncedList(false, "l_b", ReplicaSide::Local);
    testIsInUnsyncedList(false, "r_b", ReplicaSide::Remote);
    testIsInUnsyncedList(false, "l_bb", ReplicaSide::Local);
    testIsInUnsyncedList(false, "r_bb", ReplicaSide::Remote);

    /// Blacklist local node B temporarily
    (void) SyncNodeCache::instance()->update(_syncPal->syncDbId(), SyncNodeType::TmpLocalBlacklist, {"l_b"});
    _syncPal->computeFSOperationsWorker()->updateUnsyncedList();
    testIsInUnsyncedList(false, "dummy", ReplicaSide::Local);
    testIsInUnsyncedList(false, "l_aa", ReplicaSide::Local);
    testIsInUnsyncedList(false, "r_aa", ReplicaSide::Remote);
    testIsInUnsyncedList(true, "l_ac", ReplicaSide::Local);
    testIsInUnsyncedList(true, "r_ac", ReplicaSide::Remote);
    testIsInUnsyncedList(true, "l_b", ReplicaSide::Local);
    testIsInUnsyncedList(true, "r_b", ReplicaSide::Remote);
    testIsInUnsyncedList(true, "l_bb", ReplicaSide::Local);
    testIsInUnsyncedList(true, "r_bb", ReplicaSide::Remote);

    /// Blacklist remote node A temporarily
    (void) SyncNodeCache::instance()->update(_syncPal->syncDbId(), SyncNodeType::TmpRemoteBlacklist, {"r_a"});
    _syncPal->computeFSOperationsWorker()->updateUnsyncedList();
    testIsInUnsyncedList(false, "dummy", ReplicaSide::Local);
    testIsInUnsyncedList(true, "l_aa", ReplicaSide::Local);
    testIsInUnsyncedList(true, "r_aa", ReplicaSide::Remote);
    testIsInUnsyncedList(true, "l_ac", ReplicaSide::Local);
    testIsInUnsyncedList(true, "r_ac", ReplicaSide::Remote);
    testIsInUnsyncedList(true, "l_b", ReplicaSide::Local);
    testIsInUnsyncedList(true, "r_b", ReplicaSide::Remote);
    testIsInUnsyncedList(true, "l_bb", ReplicaSide::Local);
    testIsInUnsyncedList(true, "r_bb", ReplicaSide::Remote);
}

void TestComputeFSOperationWorker::testHasChangedSinceLastSeen() {
    _syncPal->computeFSOperationsWorker()->_lastLocalSnapshotSyncedRevision = 0;
    _syncPal->computeFSOperationsWorker()->_lastLocalSnapshotSyncedRevision = 0;


    NodeIds nodeIds;
    nodeIds.localNodeId = "l_test";
    nodeIds.remoteNodeId = "r_test";

    SnapshotItem localItem(nodeIds.localNodeId, *_syncPal->syncDb()->rootNode().nodeIdLocal(), Str("test.txt"),
                           testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize,
                           false, true, true);
    SnapshotItem remoteItem(nodeIds.remoteNodeId, *_syncPal->syncDb()->rootNode().nodeIdRemote(), Str("test.txt"),
                            testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize,
                            false, true, true);
    CPPUNIT_ASSERT(_syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(localItem));
    CPPUNIT_ASSERT(_syncPal->_remoteFSObserverWorker->_liveSnapshot.updateItem(remoteItem));
    _syncPal->copySnapshots();
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->hasChangedSinceLastSeen(nodeIds));

    _syncPal->computeFSOperationsWorker()->_lastLocalSnapshotSyncedRevision =
            _syncPal->liveSnapshot(ReplicaSide::Local).lastChangeRevision(nodeIds.localNodeId);
    _syncPal->computeFSOperationsWorker()->_lastRemoteSnapshotSyncedRevision =
            _syncPal->liveSnapshot(ReplicaSide::Remote).lastChangeRevision(nodeIds.remoteNodeId);

    CPPUNIT_ASSERT(!_syncPal->computeFSOperationsWorker()->hasChangedSinceLastSeen(nodeIds));

    CPPUNIT_ASSERT(_syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(localItem));
    CPPUNIT_ASSERT(_syncPal->_remoteFSObserverWorker->_liveSnapshot.updateItem(remoteItem));
    _syncPal->copySnapshots();

    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->hasChangedSinceLastSeen(nodeIds));

    const SnapshotRevision localRevisionBeforeUnblacklist =
            _syncPal->liveSnapshot(ReplicaSide::Local).lastChangeRevision(nodeIds.localNodeId);
    const SnapshotRevision remoteRevisionBeforeUnblacklist =
            _syncPal->liveSnapshot(ReplicaSide::Remote).lastChangeRevision(nodeIds.remoteNodeId);

    _syncPal->blacklistTemporarily(nodeIds.localNodeId, "test.txt", ReplicaSide::Local);
    _syncPal->blacklistTemporarily(nodeIds.remoteNodeId, "test.txt", ReplicaSide::Remote);
    _syncPal->removeItemFromTmpBlacklist(nodeIds.localNodeId, ReplicaSide::Local);
    _syncPal->copySnapshots();

    CPPUNIT_ASSERT_GREATER(localRevisionBeforeUnblacklist,
                           _syncPal->liveSnapshot(ReplicaSide::Local).lastChangeRevision(nodeIds.localNodeId));
    CPPUNIT_ASSERT_GREATER(remoteRevisionBeforeUnblacklist,
                           _syncPal->liveSnapshot(ReplicaSide::Remote).lastChangeRevision(nodeIds.remoteNodeId));
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->hasChangedSinceLastSeen(nodeIds));

    _syncPal->computeFSOperationsWorker()->_lastLocalSnapshotSyncedRevision =
            _syncPal->liveSnapshot(ReplicaSide::Local).lastChangeRevision(nodeIds.localNodeId);
    _syncPal->computeFSOperationsWorker()->_lastRemoteSnapshotSyncedRevision =
            _syncPal->liveSnapshot(ReplicaSide::Remote).lastChangeRevision(nodeIds.remoteNodeId);
    CPPUNIT_ASSERT(!_syncPal->computeFSOperationsWorker()->hasChangedSinceLastSeen(nodeIds));

    const SnapshotRevision localRevisionBeforeClear =
            _syncPal->liveSnapshot(ReplicaSide::Local).lastChangeRevision(nodeIds.localNodeId);
    const SnapshotRevision remoteRevisionBeforeClear =
            _syncPal->liveSnapshot(ReplicaSide::Remote).lastChangeRevision(nodeIds.remoteNodeId);

    _syncPal->blacklistTemporarily(nodeIds.localNodeId, "test.txt", ReplicaSide::Local);
    _syncPal->blacklistTemporarily(nodeIds.remoteNodeId, "test.txt", ReplicaSide::Remote);
    _syncPal->clearTmpBlacklist();
    _syncPal->copySnapshots();

    CPPUNIT_ASSERT_GREATER(localRevisionBeforeClear,
                           _syncPal->liveSnapshot(ReplicaSide::Local).lastChangeRevision(nodeIds.localNodeId));
    CPPUNIT_ASSERT_GREATER(remoteRevisionBeforeClear,
                           _syncPal->liveSnapshot(ReplicaSide::Remote).lastChangeRevision(nodeIds.remoteNodeId));
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->hasChangedSinceLastSeen(nodeIds));
}

void TestComputeFSOperationWorker::testIsLocalTimestampValid() {
    const SyncName filename = Str("testFile");
    const LocalTemporaryDirectory tmpDir;
    const auto fullPath = tmpDir.path() / filename;
    testhelpers::generateOrEditTestFile(fullPath);

    FileStat filestat;
    bool found = false;
    IoHelper::getFileStat(fullPath, &filestat, found, IoHelper::PathCheckOption::Insensitive);
    CPPUNIT_ASSERT(found);

    const SyncTime now = CommonUtility::getCurrentSyncTime();
    const SyncTime justWithinOneYear =
            CommonUtility::getCurrentSyncTimeWithOffset(std::chrono::years(1) - std::chrono::seconds(10));
    const SyncTime justBeyondOneYear =
            CommonUtility::getCurrentSyncTimeWithOffset(std::chrono::years(1) + std::chrono::seconds(10));
    const bool isLink = false;

    // Directories are always valid regardless of the timestamp value.
    auto modificationTime = SyncTime{-1};
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->checkAndFixLocalTimestamp(NodeType::Directory, filestat.creationTime,
                                                                                    fullPath, isLink, modificationTime));
    CPPUNIT_ASSERT_EQUAL(SyncTime{-1}, modificationTime);

    modificationTime = justBeyondOneYear;
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->checkAndFixLocalTimestamp(NodeType::Directory, filestat.creationTime,
                                                                                    fullPath, isLink, modificationTime));
    CPPUNIT_ASSERT_EQUAL(justBeyondOneYear, modificationTime);

    // A file with the current timestamp is valid.
    modificationTime = now;
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->checkAndFixLocalTimestamp(NodeType::File, filestat.creationTime,
                                                                                    fullPath, isLink, modificationTime));
    CPPUNIT_ASSERT_EQUAL(now, modificationTime);

    // A file with timestamp 0 (Unix epoch) is valid.
    modificationTime = 0;
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->checkAndFixLocalTimestamp(NodeType::File, filestat.creationTime,
                                                                                    fullPath, isLink, modificationTime));
    CPPUNIT_ASSERT_EQUAL(SyncTime{0}, modificationTime);

    // A file with timestamp < 0 (Unix epoch) is valid.
    modificationTime = SyncTime{-10098172800LL}; // 01/01/1600
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->checkAndFixLocalTimestamp(NodeType::File, filestat.creationTime,
                                                                                    fullPath, isLink, modificationTime));
    CPPUNIT_ASSERT_EQUAL(SyncTime{-10098172800LL}, modificationTime);

    // A file with a timestamp just within one year in the future is valid.
    modificationTime = justWithinOneYear;
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->checkAndFixLocalTimestamp(NodeType::File, filestat.creationTime,
                                                                                    fullPath, isLink, modificationTime));
    CPPUNIT_ASSERT_EQUAL(justWithinOneYear, modificationTime);

    // A file with a timestamp more than one year in the future is adjusted.
    modificationTime = justBeyondOneYear;
    CPPUNIT_ASSERT(_syncPal->computeFSOperationsWorker()->checkAndFixLocalTimestamp(NodeType::File, filestat.creationTime,
                                                                                    fullPath, isLink, modificationTime));
    CPPUNIT_ASSERT(modificationTime >= now);
}

void TestComputeFSOperationWorker::testIsInUnsyncedList(const bool expectedResult, const NodeId &nodeId,
                                                        const ReplicaSide side) const {
    _syncPal->copySnapshots();
    CPPUNIT_ASSERT_EQUAL(expectedResult, _syncPal->computeFSOperationsWorker()->isInUnsyncedListParentSearchInDb(nodeId, side));
    CPPUNIT_ASSERT_EQUAL(expectedResult, _syncPal->computeFSOperationsWorker()->isInUnsyncedListParentSearchInSnapshot(
                                                 _syncPal->snapshot(side), nodeId, side));
}

void TestComputeFSOperationWorker::testPostponeCreateOperationsOnReusedIds() {
    // Simulate a Delete operation of the local folder named "A".
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_a");
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_aa"); // Folder "AA" is contained in folder "A".
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem("l_ab"); // Folder "AB" is contained in folder "A".
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.removeItem(
            "l_ac"); // Folder "AC" is contained in folder "A" but is blacklisted.

    // Simulate Create operations for "C" (folder) and "C/CA" (file).
    const auto &rootLocalId = *_syncPal->syncDb()->rootNode().nodeIdLocal();
    const auto creationDate = testhelpers::defaultTime + 5;
    // The newly created folder "C" reuses the identifier "l_a" of the deleted local folder "A".
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("l_a", rootLocalId, Str("C"), creationDate, creationDate, NodeType::Directory,
                         testhelpers::defaultDirSize, false, true, true));
    (void) _syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(
            SnapshotItem("l_ca", "l_a", Str("CA"), creationDate, creationDate, NodeType::File, testhelpers::defaultFileSize,
                         false, true, true));

    _syncPal->copySnapshots();
    _syncPal->computeFSOperationsWorker()->execute();

    CPPUNIT_ASSERT_EQUAL(uint64_t{3},
                         _syncPal->operationSet(ReplicaSide::Local)
                                 ->nbOps()); // As the folder "A/AC" is blacklisted, it has no associated DELETE operation.
    FSOpPtr tmpOp = nullptr;
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_a", OperationType::Delete, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_aa", OperationType::Delete, tmpOp));
    CPPUNIT_ASSERT(_syncPal->operationSet(ReplicaSide::Local)->findOp("l_ab", OperationType::Delete, tmpOp));
    // Create operations have been removed.
}

void TestComputeFSOperationWorker::testIsReusedNodeId() {
    DbNode rootDbNode;
    rootDbNode.setNodeIdLocal("1");
    rootDbNode.setNodeIdRemote("1");

    const NodeId localNodeId{"123"};
    DbNode dbNode;
    bool isReused = false;

    // Remote node IDs are never reused.
    auto liveSnapshot = std::make_shared<LiveSnapshot>(ReplicaSide::Remote, rootDbNode);
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(!isReused);

    // A local node ID that does not belong to the local snapshot cannot be reused.
    liveSnapshot = std::make_shared<LiveSnapshot>(ReplicaSide::Local, rootDbNode);
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(!isReused);

    // A local node whose node ID is the ID of a snapshot item with a different node type did reuse a node ID.
    const SnapshotItem itemFileType(localNodeId, *rootDbNode.nodeIdLocal(), Str("item"), testhelpers::defaultTime,
                                    testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize, false, true, true);
    (void) liveSnapshot->updateItem(itemFileType);
    dbNode.setType(NodeType::Directory);
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(isReused);

    // A local node whose node ID is the ID of a snapshot item with the same node type and the same creation date did not reuse a
    // node ID.
    dbNode.setType(NodeType::File);
    dbNode.setCreated(testhelpers::defaultTime);
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(!isReused);

    // A local node whose node ID is the ID of a snapshot item with the same node type and the same name did not reuse a
    // node ID.
    dbNode.setNameLocal(Str("item"));
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(!isReused);

    // A local directory whose node ID is the ID of a snapshot item with the same node type, a different name and a different
    // creation date did reuse a node ID.
    const SnapshotItem itemWithDirType(localNodeId, *rootDbNode.nodeIdLocal(), Str("directory_item"), testhelpers::defaultTime,
                                       testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultFileSize, false, true,
                                       true);
    (void) liveSnapshot->updateItem(itemWithDirType);
    dbNode.setCreated(testhelpers::defaultTime + 1);
    dbNode.setNameLocal(Str("another_item_name"));
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(isReused);

    // A local node whose node ID is the ID of a snapshot item with the same node type, a different name, a different
    // creation date but the same last modified date did not reuse a node ID.
    (void) liveSnapshot->updateItem(itemFileType);
    dbNode.setType(NodeType::File);
    dbNode.setCreated(testhelpers::defaultTime + 1);
    dbNode.setNameLocal(Str("another_item_name"));
    dbNode.setLastModifiedLocal(testhelpers::defaultTime);
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(!isReused);

    // A local node whose node ID is the ID of a snapshot item with the same node type, a different name, a different creation
    // date, a different last modified date but the same size, did not reuse a node ID.
    dbNode.setLastModifiedLocal(testhelpers::defaultTime + 1);
    dbNode.setSize(testhelpers::defaultFileSize);
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(!isReused);

    // A local node whose node ID is the ID of a snapshot item with the same node type, a different name, a different
    // creation date, a different last modified date and a different size, did reuse a node ID.
    dbNode.setSize(testhelpers::defaultFileSize + 1);
    _syncPal->computeFSOperationsWorker()->isReusedNodeId(localNodeId, dbNode, liveSnapshot, isReused);
    CPPUNIT_ASSERT(isReused);
}

} // namespace KDC
