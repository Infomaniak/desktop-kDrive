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

#include "testupdatetreeworker.h"
#include "requests/parameterscache.h"
#include "mocks/libcommonserver/db/mockdb.h"
#include "requests/syncnodecache.h"

#include "test_utility/testhelpers.h"

#include "libsyncengine/update_detection/update_detector/updatetreeworker.h"
#include "update_detection/file_system_observer/filesystemobserverworker.h"
#include "update_detection/file_system_observer/snapshot/livesnapshot.h"

#include <memory>

using namespace CppUnit;

namespace KDC {

void TestUpdateTreeWorker::setUp() {
    TestBase::start();
    // Create parmsDb
    (void) ParmsDb::instance(_localTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);
    ParametersCache::instance()->parameters().setExtendedLog(true);

    // Create DB
    bool alreadyExists = false;
    const SyncPath syncDbPath = MockDb::makeDbName(1, 1, 1, testSyncDbId, alreadyExists);
    _syncDb = std::make_shared<SyncDb>(syncDbPath.string());
    _syncDb->init(KDRIVE_VERSION_STRING);
    _syncDb->setAutoDelete(true);
    _operationSet = std::make_shared<FSOperationSet>(ReplicaSide::Unknown);

    _localUpdateTree = std::make_shared<UpdateTree>(ReplicaSide::Local, SyncDb::driveRootNode());
    _remoteUpdateTree = std::make_shared<UpdateTree>(ReplicaSide::Remote, SyncDb::driveRootNode());

    _localUpdateTreeWorker = std::make_shared<MockUpdateTreeWorker>(_syncDb->cache(), _operationSet, _localUpdateTree,
                                                                    "Test Tree Updater", "LTRU", ReplicaSide::Local);
    _remoteUpdateTreeWorker = std::make_shared<MockUpdateTreeWorker>(_syncDb->cache(), _operationSet, _remoteUpdateTree,
                                                                     "Test Tree Updater", "RTRU", ReplicaSide::Remote);

    setUpDbTree();

    _localUpdateTree->init();
    _remoteUpdateTree->init();

    (void) SyncNodeCache::instance()->initCache(testSyncDbId, _syncDb);
}

void TestUpdateTreeWorker::tearDown() {
    // Detach the worker under test and break the SyncPal ownership cycles (SyncPal <-> workers, SyncPal <->
    // ProgressInfo), otherwise the SyncPal, its workers and its snapshots are leaked once the fixture is destroyed.
    _localUpdateTreeWorker->setSyncPal(nullptr);
    if (_syncPal) {
        _syncPal->freeWorkers();
        _syncPal->freeSharedObjects();
        if (_syncPal->syncDb()) {
            _syncPal->syncDb()->close();
        }
        _syncPal.reset();
    }
    ParmsDb::instance()->close();
    // The singleton ParmsDb calls KDC::Log()->instance() in its destructor.
    // As the two singletons are instantiated in different translation units, the order of their destruction is unknown.
    ParmsDb::reset();
    ParametersCache::reset();
    (void) SyncNodeCache::instance()->clear(testSyncDbId);
    TestBase::stop();
}

void TestUpdateTreeWorker::setUpDbTree() {
    // Init DB tree
    /**
        Root
        ├── 1
        │   └── 1.1
        │       └── 1.1.1
        │           └── 1.1.1.1
        ├── 2
        ├── 3
        │   └── 3.1
        |   └── 3.2
        ├── 4
        │   └── 4.1
        │       └── 4.1.1
        │           ├── 4.1.1.1
        │           └── 4.1.1.2
        ├── 5
        │   └── 5.1
        ├── 6
        ├── 6a
        ├── 7
        └── 8
            └── 8.1

     */

    DbNodeId dbNodeIdDir1 = 0;
    DbNodeId dbNodeIdDir11 = 0;
    DbNodeId dbNodeIdDir111 = 0;
    DbNodeId dbNodeId112 = 0;
    DbNodeId dbNodeIdFile1111 = 0;
    DbNodeId dbNodeIdDir2 = 0;
    DbNodeId dbNodeIdDir3 = 0;
    DbNodeId dbNodeIdDir31 = 0;
    DbNodeId dbNodeIdDir32 = 0;
    DbNodeId dbnodeIdDir4 = 0;
    DbNodeId dbnodeIdfile4111 = 0;
    DbNodeId dbnodeIdfile4112 = 0;
    DbNodeId dbnodeIdDir5 = 0;
    DbNodeId dbnodeIdfile51 = 0;
    DbNodeId dbnodeIdfile6 = 0;
    DbNodeId dbnodeIdfile6a = 0;
    DbNodeId dbnodeIdFile81 = 0;

    bool constraintError = false;
    const DbNode nodeDir1(0, _syncDb->rootNode().nodeId(), Str("Dir 1"), Str("Dir 1"), "id1", "id drive 1",
                          testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                          testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir1, dbNodeIdDir1, constraintError));
    const DbNode nodeDir11(0, dbNodeIdDir1, Str("Dir 1.1"), Str("Dir 1.1"), "id11", "id drive 11", testhelpers::defaultTime,
                           testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultFileSize,
                           std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir11, dbNodeIdDir11, constraintError));
    const DbNode nodeDir111(0, dbNodeIdDir11, Str("Dir 1.1.1"), Str("Dir 1.1.1"), "id111", "id drive 111",
                            testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                            testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir111, dbNodeIdDir111, constraintError));
    const DbNode nodeFile112(0, dbNodeIdDir11, Str("File 1.1.2"), Str("File 1.1.2"), "id112", "id drive 112",
                             testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                             testhelpers::defaultFileSize, "cs 1.1");
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile112, dbNodeId112, constraintError));
    const DbNode nodeFile1111(0, dbNodeIdDir111, Str("File 1.1.1.1"), Str("File 1.1.1.1"), "id1111", "id drive 1111",
                              testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                              testhelpers::defaultFileSize, "cs 1.1");
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile1111, dbNodeIdFile1111, constraintError));
    const DbNode nodeDir2(0, _syncDb->rootNode().nodeId(), Str("Dir 2"), Str("Dir 2"), "id2", "id drive 2",
                          testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                          testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir2, dbNodeIdDir2, constraintError));
    const DbNode nodeDir3(0, _syncDb->rootNode().nodeId(), Str("Dir 3"), Str("Dir 3"), "id3", "id drive 3",
                          testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                          testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir3, dbNodeIdDir3, constraintError));
    const DbNode nodeDir31(0, dbNodeIdDir3, Str("Dir 3.1"), Str("Dir 3.1"), "id31", "id drive 31", testhelpers::defaultTime,
                           testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultFileSize,
                           std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir31, dbNodeIdDir31, constraintError));
    const DbNode nodeDir32(0, dbNodeIdDir3, Str("Dir 3.2"), Str("Dir 3.2"), "id32", "id drive 32", testhelpers::defaultTime,
                           testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultFileSize,
                           std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir32, dbNodeIdDir32, constraintError));
    const DbNode nodeDir4(0, _syncDb->rootNode().nodeId(), Str("Dir 4"), Str("Dir 4"), "id4", "id drive 4",
                          testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                          testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir4, dbnodeIdDir4, constraintError));
    const DbNode nodedir41(0, dbnodeIdDir4, Str("Dir 4.1"), Str("Dir 4.1"), "id41", "id drive 41", testhelpers::defaultTime,
                           testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultFileSize,
                           std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodedir41, _dbnodeIdDir41, constraintError));
    const DbNode nodeDir411(0, _dbnodeIdDir41, Str("Dir 4.1.1"), Str("Dir 4.1.1"), "id411", "id drive 411",
                            testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                            testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir411, _dbnodeIdDir411, constraintError));
    const DbNode nodeFile4111(0, _dbnodeIdDir411, Str("File 4.1.1.1"), Str("File 4.1.1.1"), "id4111", "id drive 4111",
                              testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                              testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile4111, dbnodeIdfile4111, constraintError));
    const DbNode nodeFile4112(0, _dbnodeIdDir411, Str("File 4.1.1.2"), Str("File 4.1.1.2"), "id4112", "id drive 4112",
                              testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                              testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile4112, dbnodeIdfile4112, constraintError));
    const DbNode nodeDir5(0, _syncDb->rootNode().nodeId(), Str("Dir 5"), Str("Dir 5"), "id5", "id drive 5",
                          testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                          testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir5, dbnodeIdDir5, constraintError));
    const DbNode nodeFile51(0, dbnodeIdDir5, Str("File 5.1"), Str("File 5.1"), "id51", "id drive 51", testhelpers::defaultTime,
                            testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize,
                            std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile51, dbnodeIdfile51, constraintError));
    const DbNode nodeFile6(0, _syncDb->rootNode().nodeId(), Str("File 6"), Str("File 6"), "id6", "id drive 6",
                           testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                           testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile6, dbnodeIdfile6, constraintError));
    const DbNode nodeFile6a(0, _syncDb->rootNode().nodeId(), Str("File 6a"), Str("File 6a"), "id6a", "id drive 6a",
                            testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File,
                            testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile6a, dbnodeIdfile6a, constraintError));

    // Node with name encoded differently on remote (NFC) and on local (NFD) side
    DbNodeId dbnodeIdfile7;
    const DbNode nodeFile7(0, _syncDb->rootNode().nodeId(), testhelpers::makeNfcSyncName(), testhelpers::makeNfdSyncName(),
                           "id7l", "id7r", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime,
                           NodeType::File, testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile7, dbnodeIdfile7, constraintError));

    SyncName nodeDir8Name = Str("Dir 8") + testhelpers::makeNfcSyncName();
    const DbNode nodeDir8(0, _syncDb->rootNode().nodeId(), nodeDir8Name, nodeDir8Name, "id8", "id drive 8",
                          testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory,
                          testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeDir8, _dbnodeIdDir8, constraintError));
    const DbNode nodeFile81(0, _dbnodeIdDir8, Str("File 8.1"), Str("File 8.1"), "id81", "id drive 81", testhelpers::defaultTime,
                            testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize,
                            std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(nodeFile81, dbnodeIdFile81, constraintError));

    _syncDb->cache().reloadIfNeeded();
}

void TestUpdateTreeWorker::setUpUpdateTree(ReplicaSide side) {
    // Init Update Tree
    /**
        Root
        ├── 1
        │   └── 1.1
        │       └── 1.1.1
        │           └── 1.1.1.1
        ├── 2
        ├── 3
        │   └── 3.1
        ├── 4
        │   └── 4.1
        │       └── 4.1.1
        │           └── 4.1.1.1
        ├── 6
        ├── 6a
        ├── 7
        └── 8
     */

    std::shared_ptr<UpdateTree> updateTree = side == ReplicaSide::Local ? _localUpdateTree : _remoteUpdateTree;
    updateTree->clear();

    bool found = false;
    DbNodeId dbNodeIdDir;
    _syncDb->dbId(ReplicaSide::Local, NodeId("id1"), dbNodeIdDir, found);
    const auto node1 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("Dir 1"), NodeType::Directory, OperationType::None, "id1",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node1->moveTo(updateTree->rootNode()));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id2"), dbNodeIdDir, found);
    const auto node2 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("Dir 2"), NodeType::Directory, OperationType::None, "id2",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node2->moveTo(updateTree->rootNode()));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id3"), dbNodeIdDir, found);
    const auto node3 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("Dir 3"), NodeType::Directory, OperationType::None, "id3",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node3->moveTo(updateTree->rootNode()));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id4"), dbNodeIdDir, found);
    auto node4 = std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("Dir 4"), NodeType::Directory, OperationType::None,
                                        "id4", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node4->moveTo(updateTree->rootNode()));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id11"), dbNodeIdDir, found);
    auto node11 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("Dir 1.1"), NodeType::Directory, OperationType::None,
                                   "id11", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node11->moveTo(node1));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id111"), dbNodeIdDir, found);
    auto node111 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("Dir 1.1.1"), NodeType::Directory, OperationType::None,
                                   "id111", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node111->moveTo(node11));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id1111"), dbNodeIdDir, found);
    const auto node1111 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("File 1.1.1.1"), NodeType::File, OperationType::None,
                                   "id1111", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node1111->moveTo(node111));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id31"), dbNodeIdDir, found);
    const auto node31 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("Dir 3.1"), NodeType::Directory, OperationType::None,
                                   "id31", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node31->moveTo(node3));
    const auto node41 =
            std::make_shared<Node>(_dbnodeIdDir41, updateTree->side(), Str("Dir 4.1"), NodeType::Directory, OperationType::None,
                                   "id41", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node41->moveTo(node4));
    const auto node411 = std::make_shared<Node>(_dbnodeIdDir411, updateTree->side(), Str("Dir 4.1.1"), NodeType::Directory,
                                                OperationType::None, "id411", testhelpers::defaultTime, testhelpers::defaultTime,
                                                testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node411->moveTo(node41));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id4111"), dbNodeIdDir, found);
    const auto node4111 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("File 4.1.1.1"), NodeType::File, OperationType::None,
                                   "id4111", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node4111->moveTo(node411));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id6"), dbNodeIdDir, found);
    const auto node6 =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("File 6"), NodeType::File, OperationType::None, "id6",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node6->moveTo(updateTree->rootNode()));
    _syncDb->dbId(ReplicaSide::Local, NodeId("id6a"), dbNodeIdDir, found);
    const auto node6a =
            std::make_shared<Node>(dbNodeIdDir, updateTree->side(), Str("File 6a"), NodeType::File, OperationType::None, "id6a",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node6a->moveTo(updateTree->rootNode()));

    std::shared_ptr<Node> node7 = nullptr;
    if (side == ReplicaSide::Local) {
        // Name encoded NFD on local side
        _syncDb->dbId(ReplicaSide::Local, NodeId("id7l"), dbNodeIdDir, found);
        node7 = std::make_shared<Node>(dbNodeIdDir, updateTree->side(), testhelpers::makeNfdSyncName(), NodeType::File,
                                       OperationType::None, "id7l", testhelpers::defaultTime, testhelpers::defaultTime,
                                       testhelpers::defaultFileSize);
    } else {
        // Name encoded NFC on remote side
        _syncDb->dbId(ReplicaSide::Local, NodeId("id7r"), dbNodeIdDir, found);
        node7 = std::make_shared<Node>(dbNodeIdDir, updateTree->side(), testhelpers::makeNfcSyncName(), NodeType::File,
                                       OperationType::None, "id7r", testhelpers::defaultTime, testhelpers::defaultTime,
                                       testhelpers::defaultFileSize);
    }
    CPPUNIT_ASSERT(node7->moveTo(updateTree->rootNode()));

    const auto node8 = std::make_shared<Node>(_dbnodeIdDir8, updateTree->side(), Str("Dir 8") + testhelpers::makeNfcSyncName(),
                                              NodeType::Directory, OperationType::None, "id8", testhelpers::defaultTime,
                                              testhelpers::defaultTime, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(node8->moveTo(updateTree->rootNode()));

    updateTree->init();

    updateTree->insertNode(node1111);
    updateTree->insertNode(node111);
    updateTree->insertNode(node11);
    updateTree->insertNode(node1);
    updateTree->insertNode(node2);
    updateTree->insertNode(node3);
    updateTree->insertNode(node4);
    updateTree->insertNode(node31);
    updateTree->insertNode(node41);
    updateTree->insertNode(node411);
    updateTree->insertNode(node4111);
    updateTree->insertNode(node6);
    updateTree->insertNode(node6a);
    updateTree->insertNode(node7);
    updateTree->insertNode(node8);
}

void TestUpdateTreeWorker::testUtilsFunctions() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // test _localUpdateTree->getNodeByPath
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("")->id() == _syncDb->rootNode().nodeIdLocal());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.1/Dir 1.1.1")->id() == "id111");

    // test getNewPathAfterMove
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id3", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 3", "Dir 3bis"));
    _localUpdateTree->getNodeByPath("Dir 3")->setName(Str("Dir 3bis"));

    SyncPath newPath;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->getNewPathAfterMove("Dir 3/Dir 3.1", newPath));
    CPPUNIT_ASSERT(newPath == "Dir 3bis/Dir 3.1");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath(newPath)->id() == "id31");

    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id41", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 4/Dir 4.1", "Dir 4/Dir 4.2"));
    _localUpdateTree->getNodeByPath("Dir 4/Dir 4.1")->setName(Str("Dir 4.2"));
    CPPUNIT_ASSERT(_localUpdateTreeWorker->getNewPathAfterMove("Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1", newPath) == ExitCode::Ok);
    CPPUNIT_ASSERT(newPath == "Dir 4/Dir 4.2/Dir 4.1.1/File 4.1.1.1");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath(newPath)->id() == "id4111");

    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPathNormalized(newPath) == _localUpdateTree->getNodeByPath(newPath));
    _localUpdateTree->getNodeByPath("Dir 4/Dir 4.2")->setName(testhelpers::makeNfdSyncName());

    CPPUNIT_ASSERT(nullptr == _localUpdateTree->getNodeByPath(SyncPath("Dir 4") / testhelpers::makeNfcSyncName()));
    CPPUNIT_ASSERT(nullptr != _localUpdateTree->getNodeByPathNormalized(SyncPath("Dir 4") / testhelpers::makeNfcSyncName()));
}

void TestUpdateTreeWorker::testUpdateTmpFileNode() {
    const auto createOp = std::make_shared<FSOperation>(OperationType::Create, "id51", NodeType::File, testhelpers::defaultTime,
                                                        testhelpers::defaultTime, testhelpers::defaultFileSize, "Dir 5/File 5.1");
    const auto deleteOp =
            std::make_shared<FSOperation>(OperationType::Delete, "id51bis", NodeType::File, testhelpers::defaultTime,
                                          testhelpers::defaultTime, testhelpers::defaultFileSize, "Dir 5/File 5.1");
    {
        std::shared_ptr<Node> newNode;
        CPPUNIT_ASSERT(_localUpdateTreeWorker->getOrCreateNodeFromPath("Dir 5/File 5.1", newNode) == ExitCode::Ok);
        CPPUNIT_ASSERT(newNode->id()->substr(0, 4) == "tmp_");
        CPPUNIT_ASSERT(newNode->isTmp());

        CPPUNIT_ASSERT(_localUpdateTreeWorker->updateTmpFileNode(newNode, createOp, deleteOp, OperationType::Edit));
        CPPUNIT_ASSERT_EQUAL(NodeId("id51"), *newNode->id());
        CPPUNIT_ASSERT_EQUAL(*newNode->createdAt(), createOp->createdAt());
        CPPUNIT_ASSERT_EQUAL(*newNode->modificationTime(), createOp->lastModified());
        CPPUNIT_ASSERT_EQUAL(newNode->size(), createOp->size());
        CPPUNIT_ASSERT(newNode->hasChangeEvent(OperationType::Edit));
        CPPUNIT_ASSERT_EQUAL(deleteOp->nodeId(), *newNode->previousId());
        CPPUNIT_ASSERT(!newNode->isTmp());
        CPPUNIT_ASSERT(_localUpdateTree->nodes()[createOp->nodeId()] == newNode);
    }

    CPPUNIT_ASSERT(_localUpdateTree->deleteNode(NodeId("id51")));

    {
        std::shared_ptr<Node> newNode;
        CPPUNIT_ASSERT(_localUpdateTreeWorker->getOrCreateNodeFromPath("Dir 5/File 5.1", newNode) == ExitCode::Ok);
        CPPUNIT_ASSERT(newNode->id()->substr(0, 4) == "tmp_");
        CPPUNIT_ASSERT(newNode->isTmp());

        CPPUNIT_ASSERT(_localUpdateTreeWorker->updateTmpFileNode(newNode, deleteOp, deleteOp, OperationType::Delete));
        CPPUNIT_ASSERT_EQUAL(NodeId("id51bis"), *newNode->id());
        CPPUNIT_ASSERT_EQUAL(*newNode->createdAt(), deleteOp->createdAt());
        CPPUNIT_ASSERT_EQUAL(*newNode->modificationTime(), deleteOp->lastModified());
        CPPUNIT_ASSERT_EQUAL(newNode->size(), createOp->size());
        CPPUNIT_ASSERT(newNode->hasChangeEvent(OperationType::Delete));
        CPPUNIT_ASSERT(!newNode->isTmp());
        CPPUNIT_ASSERT(_localUpdateTree->nodes()[deleteOp->nodeId()] == newNode);
    }
}

void TestUpdateTreeWorker::testHandleCreateOperationsWithSamePath() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    { // Regular case: success
        _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id51", NodeType::File,
                                                              testhelpers::defaultTime, testhelpers::defaultTime,
                                                              testhelpers::defaultFileSize, "Dir 5/File 5.1"));
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->handleCreateOperationsWithSamePath());


        // Duplicate paths imply failure
        _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id51bis", NodeType::File,
                                                              testhelpers::defaultTime, testhelpers::defaultTime,
                                                              testhelpers::defaultFileSize, "Dir 5/File 5.1"));
        CPPUNIT_ASSERT_EQUAL(ExitCode::DataError, _localUpdateTreeWorker->handleCreateOperationsWithSamePath());
    }

    {
        _operationSet->clear();

        // Regular case: success
        _operationSet->insertOp(std::make_shared<FSOperation>(
                OperationType::Create, "id6nfc", NodeType::File, testhelpers::defaultTime, testhelpers::defaultTime,
                testhelpers::defaultFileSize, SyncPath("Dir 6") / testhelpers::makeNfcSyncName()));
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->handleCreateOperationsWithSamePath());


        // Duplicate paths but distinct name encodings are not supported and should never reach the updateTree.
        _operationSet->insertOp(std::make_shared<FSOperation>(
                OperationType::Create, "id6nfd", NodeType::File, testhelpers::defaultTime, testhelpers::defaultTime,
                testhelpers::defaultFileSize, SyncPath("Dir 6") / testhelpers::makeNfdSyncName()));
        CPPUNIT_ASSERT_EQUAL(ExitCode::DataError, _localUpdateTreeWorker->handleCreateOperationsWithSamePath());
    }
}


void TestUpdateTreeWorker::testSearchForAncestorNode() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    std::shared_ptr<Node> ancestorNode;

    // The parent is found.
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->searchForAncestorNode("Dir 4/Dir 4.1/Dir 4.1.1", ancestorNode));
    CPPUNIT_ASSERT(ancestorNode);
    CPPUNIT_ASSERT_EQUAL(NodeId("id41"), *ancestorNode->id());

    // At least one parent doesn't exist.
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->searchForAncestorNode("Dir 4/Dir 5.1/Dir 4.1.1", ancestorNode));
    CPPUNIT_ASSERT(ancestorNode);
    CPPUNIT_ASSERT_EQUAL(NodeId("id4"), *ancestorNode->id());

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok,
                         _localUpdateTreeWorker->searchForAncestorNode("Dir 4/Dir 4.1/Dir 4.1.2/Dir 4.1.2.1", ancestorNode));
    CPPUNIT_ASSERT(ancestorNode);
    CPPUNIT_ASSERT_EQUAL(NodeId("id41"), *ancestorNode->id());

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->searchForAncestorNode("Dir 8/Dir 8.1/Dir 8.1.1", ancestorNode));
    CPPUNIT_ASSERT(ancestorNode);
    CPPUNIT_ASSERT_EQUAL(NodeId("1"), *ancestorNode->id());
}

void TestUpdateTreeWorker::testGetNewPathAfterMove() {
    // Simulate a rename of "Dir 1.1" to "Dir 1.1*"
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id11", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1", "Dir 1/Dir 1.1*"));

    const SyncPath initPath = "Dir 1/Dir 1.1/Dir 1.1.1";
    SyncPath finalPath;
    _localUpdateTreeWorker->getNewPathAfterMove(initPath, finalPath);
    CPPUNIT_ASSERT_EQUAL(SyncPath("Dir 1/Dir 1.1*/Dir 1.1.1"), finalPath);
}

void TestUpdateTreeWorker::testCreateMissingNodesFromPath() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    auto ancestorNode = _localUpdateTree->getNodeByPath("Dir 4/Dir 4.1");
    CPPUNIT_ASSERT(ancestorNode);

    // Create missing nodes for the path "Dir 4/Dir 4.1/Dir 4.1.2/Dir 4.1.2.1"
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.2/Dir 4.1.2.1") == nullptr);

    std::shared_ptr<Node> parentNode;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->createMissingNodesFromPath("Dir 4/Dir 4.1/Dir 4.1.2/Dir 4.1.2.1",
                                                                                          ancestorNode, parentNode));
    CPPUNIT_ASSERT(parentNode);
    auto node4_1_2_1 = _localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.2/Dir 4.1.2.1");
    CPPUNIT_ASSERT(node4_1_2_1 == parentNode);

    // No missing nodes
    parentNode = nullptr;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->createMissingNodesFromPath("Dir 4/Dir 4.1/Dir 4.1.2/Dir 4.1.2.1",
                                                                                          node4_1_2_1, parentNode));
    CPPUNIT_ASSERT(parentNode);
    CPPUNIT_ASSERT(node4_1_2_1 == parentNode);

    // Create missing nodes for the path "Dir 8/Dir 8.1/Dir 8.1.1"
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 8/Dir 8.1/Dir 8.1.1") == nullptr);

    parentNode = nullptr;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->createMissingNodesFromPath(
                                               "Dir 8/Dir 8.1/Dir 8.1.1", _localUpdateTree->rootNode(), parentNode));
    CPPUNIT_ASSERT(parentNode);
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 8/Dir 8.1/Dir 8.1.1") == parentNode);
}

void TestUpdateTreeWorker::testCreateMissingNodesForDeletedItem() {
    const auto isChildOfItsParent = [](const std::shared_ptr<Node> &node) {
        const auto parent = node->parentNode();
        return parent && parent->children().contains(*node->id());
    };

    // The parent already exists in the update tree: no node is created.
    {
        setUpUpdateTree(ReplicaSide::Local);
        _operationSet->clear();

        const auto expectedParent = _localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.1");
        CPPUNIT_ASSERT(expectedParent);
        const auto nbNodes = expectedParent->children().size();

        std::shared_ptr<Node> parentNode;
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->createMissingNodesForDeletedItem(
                                                   "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2", parentNode));
        CPPUNIT_ASSERT(parentNode == expectedParent);
        CPPUNIT_ASSERT_EQUAL(nbNodes, expectedParent->children().size());
    }

    // The item is located at the root of the synchronization.
    {
        setUpUpdateTree(ReplicaSide::Local);
        _operationSet->clear();

        std::shared_ptr<Node> parentNode;
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->createMissingNodesForDeletedItem("File 6", parentNode));
        CPPUNIT_ASSERT(parentNode == _localUpdateTree->rootNode());
    }

    // The parent is missing: a temporary node is created.
    {
        setUpUpdateTree(ReplicaSide::Local);
        _operationSet->clear();

        CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5") == nullptr);

        std::shared_ptr<Node> parentNode;
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok,
                             _localUpdateTreeWorker->createMissingNodesForDeletedItem("Dir 5/File 5.1", parentNode));
        CPPUNIT_ASSERT(parentNode);
        CPPUNIT_ASSERT(parentNode->isTmp());
        CPPUNIT_ASSERT(SyncName(Str("Dir 5")) == parentNode->name());
        CPPUNIT_ASSERT(parentNode->parentNode() == _localUpdateTree->rootNode());
        CPPUNIT_ASSERT(isChildOfItsParent(parentNode));
    }

    // Several parents are missing because an ancestor was moved to a non-existing location.
    {
        setUpUpdateTree(ReplicaSide::Local);
        _operationSet->clear();

        _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id5", NodeType::Directory,
                                                              testhelpers::defaultTime, testhelpers::defaultTime,
                                                              testhelpers::defaultFileSize, "Dir 5", "Dir 9/Dir 9.1/Dir 5"));

        std::shared_ptr<Node> parentNode;
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok,
                             _localUpdateTreeWorker->createMissingNodesForDeletedItem("Dir 5/File 5.1", parentNode));
        CPPUNIT_ASSERT(parentNode);

        const std::list<SyncName> expectedNames{Str("Dir 5"), Str("Dir 9.1"), Str("Dir 9")};
        auto node = parentNode;
        for (const auto &name: expectedNames) {
            CPPUNIT_ASSERT(node);
            CPPUNIT_ASSERT(node->isTmp());
            CPPUNIT_ASSERT(name == node->name());
            CPPUNIT_ASSERT(isChildOfItsParent(node));
            node = node->parentNode();
        }
        CPPUNIT_ASSERT(node == _localUpdateTree->rootNode());
    }

    // An item (or one of its ancestors) unknown to the DB cannot be resolved.
    {
        setUpUpdateTree(ReplicaSide::Local);
        _operationSet->clear();

        std::shared_ptr<Node> parentNode;
        CPPUNIT_ASSERT_EQUAL(ExitCode::DataError,
                             _localUpdateTreeWorker->createMissingNodesForDeletedItem("Dir 8/Dir 8.1/File 8.1.1", parentNode));
    }

    // Chained moves B -> C and A -> B
    {
        setUpUpdateTree(ReplicaSide::Local);
        _operationSet->clear();

        _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id2", NodeType::Directory,
                                                              testhelpers::defaultTime, testhelpers::defaultTime,
                                                              testhelpers::defaultFileSize, "Dir 2", "Dir 9"));
        _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id5", NodeType::Directory,
                                                              testhelpers::defaultTime, testhelpers::defaultTime,
                                                              testhelpers::defaultFileSize, "Dir 5", "Dir 2"));
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step1MoveDirectory());

        const auto nodeB = _localUpdateTree->getNodeByPath("Dir 9");
        const auto nodeA = _localUpdateTree->getNodeByPath("Dir 2");
        CPPUNIT_ASSERT(nodeB && nodeA);
        CPPUNIT_ASSERT_EQUAL(NodeId("id2"), *nodeB->id());
        CPPUNIT_ASSERT_EQUAL(NodeId("id5"), *nodeA->id());

        // "Dir 5/File 5.1" is deleted and absent from the update tree: its parent is now at "Dir 2" (former A).
        std::shared_ptr<Node> parentNode;
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok,
                             _localUpdateTreeWorker->createMissingNodesForDeletedItem("Dir 5/File 5.1", parentNode));
        CPPUNIT_ASSERT(parentNode);
        CPPUNIT_ASSERT(parentNode == nodeA);
        CPPUNIT_ASSERT(parentNode != nodeB);
    }
}

void TestUpdateTreeWorker::testStep1() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Step 1 : move into non-existing & existing folder
    _operationSet->insertOp(std::make_shared<FSOperation>(
            OperationType::Move, "id111", NodeType::Directory, testhelpers::defaultTime, testhelpers::defaultTime,
            testhelpers::defaultFileSize, "Dir 1/Dir 1.1/Dir 1.1.1", "Dir 1/Dir 1.2/Dir 1.2.1/Dir 1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id3", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 3", "Dir 1/Dir 1.2/Dir 3"));
    // rename dir
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id11", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1", "Dir 1/Dir 1.2"));

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step1MoveDirectory());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 1.2.1/Dir 1.1.1")->id() == "id111");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3")->id() == "id3");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2")->id() == "id11");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.1") == nullptr);
}

void TestUpdateTreeWorker::testStep2() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Step 2 :Move files
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id1111", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 1/Dir 1.1/Dir 1.1.1/File 1.1.1.1", "Dir 1/File 1.1"));

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step2MoveFile());
    const auto node = _localUpdateTree->getNodeByPath("Dir 1/File 1.1");
    CPPUNIT_ASSERT(node);
    CPPUNIT_ASSERT(node->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(node->id() == "id1111");
    CPPUNIT_ASSERT(node->parentNode()->id() == "id1");
    CPPUNIT_ASSERT(node->moveOriginInfos().path() == "Dir 1/Dir 1.1/Dir 1.1.1/File 1.1.1.1");
}

void TestUpdateTreeWorker::testStep3() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Step 3 : special delete case with move parent & delete child
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id3", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 3", "Dir 1/Dir 1.2/Dir 3"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id11", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1", "Dir 1/Dir 1.2"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id31", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.2/Dir 3/Dir 3.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id2", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 2")); // existing node
    // make move dir to test special case
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step1MoveDirectory());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step3DeleteDirectory());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3")->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3/Dir 3.1")->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3")->id() == "id3");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3")->parentNode()->id() == "id11");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 2")->id() == "id2");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 2")->parentNode()->id() == _syncDb->rootNode().nodeIdLocal());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 2")->hasChangeEvent(OperationType::Delete));
}

void TestUpdateTreeWorker::testStep3b() {
    _localUpdateTree->clear();
    _operationSet->clear();

    // Step 3 : delete then recreate folder when sync is stopped (update tree is empty)
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id1111", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1/Dir 1.1.1/File 1.1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id111", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1/Dir 1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id11", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id11b", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id111b", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1/Dir 1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id1111b", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1/Dir 1.1.1/File 1.1.1.1"));

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step3DeleteDirectory());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step4DeleteFile());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step5CreateDirectory());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step6CreateFile());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeById("id11")->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeById("id111")->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeById("id11b")->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeById("id111b")->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeById("id1111b")->hasChangeEvent(OperationType::Edit)); // Delete + Create file => Edit
}

void TestUpdateTreeWorker::testStep4() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Step 4 :
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id4111", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id41", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 4/Dir 4.1", "Dir 4/Dir 4.1*"));
    // Special delete create file
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id51", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 5/File 5.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id511", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 5/File 5.1"));

    // Delete/Create directory with NFC/NFD encoded name which contains a file not present in the update tree.
    CPPUNIT_ASSERT(_localUpdateTree->exists("id8"));
    CPPUNIT_ASSERT(!_localUpdateTree->exists("id81"));

    SyncPath node8Path;
    SyncPath node8RemotePath;
    bool found = false;
    CPPUNIT_ASSERT(_syncDb->path(_dbnodeIdDir8, node8Path, node8RemotePath, found) && found);
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id8", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, node8Path));
    SyncPath node8NfdPath;
    CPPUNIT_ASSERT(Utility::normalizedSyncPath(node8Path, node8NfdPath, UnicodeNormalization::NFD));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id8b", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, node8NfdPath));
    SyncPath node81Path = node8Path / Str("File 8.1");
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id81", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize, node81Path));
    SyncPath node81NfdPath = node8NfdPath / Str("File 8.1");
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id81b", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, node81NfdPath));

    CPPUNIT_ASSERT_EQUAL(
            ExitCode::Ok,
            _localUpdateTreeWorker->step1MoveDirectory()); // Since we test with a renamed parent, step 1 has to be run.
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step3DeleteDirectory());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step4DeleteFile());

    CPPUNIT_ASSERT(
            _localUpdateTree->getNodeByPath("Dir 4/Dir 4.1*/Dir 4.1.1/File 4.1.1.1")->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1*/Dir 4.1.1/File 4.1.1.1")->id() == "id4111");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1*/Dir 4.1.1/File 4.1.1.1")->parentNode()->id() == "id411");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1*/Dir 4.1.1/File 4.1.1.1")->modificationTime() ==
                   testhelpers::defaultTime);

    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.1")->hasChangeEvent(OperationType::Edit));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.1")->id() == "id511");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.1")->parentNode()->isTmp());

    auto node81 = _localUpdateTree->getNodeById("id81b");
    CPPUNIT_ASSERT(node81 != nullptr);
    CPPUNIT_ASSERT(node81->hasChangeEvent(OperationType::Edit));
    CPPUNIT_ASSERT(node81->parentNode()->isTmp());
}

void TestUpdateTreeWorker::createSyncPalWithItemSnapshots(bool deletedItemIsLink, bool createdItemIsLink) {
    const SyncPath syncDbPath = _localTempDir.path() / MockDb::makeDbMockFileName();
    _syncPal = std::make_shared<SyncPal>(std::make_shared<VfsOff>(VfsSetupParams(Log::instance()->getLogger())), syncDbPath,
                                         KDRIVE_VERSION_STRING, true);
    _syncPal->syncDb()->setAutoDelete(true);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers();

    // Simulate the state of the snapshots after the deletion of the item "Dir 5/File 5.1" (local ID "id51", remote ID
    // "id drive 51") and the creation of a new item (local ID "id51bis") reusing the same path. The deleted item is not
    // present in the local snapshot anymore, but its remote counterpart is still present on the remote replica.
    const SnapshotItem deletedRemoteItem("id drive 51", "id drive 5", Str("File 5.1"), testhelpers::defaultTime,
                                         testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize,
                                         deletedItemIsLink, true, true);
    CPPUNIT_ASSERT(_syncPal->_remoteFSObserverWorker->_liveSnapshot.updateItem(deletedRemoteItem));
    const SnapshotItem createdLocalItem("id51bis", "id5", Str("File 5.1"), testhelpers::defaultTime + 1,
                                        testhelpers::defaultTime + 1, NodeType::File, testhelpers::defaultFileSize,
                                        createdItemIsLink, true, true);
    CPPUNIT_ASSERT(_syncPal->_localFSObserverWorker->_liveSnapshot.updateItem(createdLocalItem));

    _syncPal->copySnapshots();
    _localUpdateTreeWorker->setSyncPal(_syncPal);
}

DbNodeId TestUpdateTreeWorker::insertDirNode(const DbNodeId parentDbId, const SyncName &name, const NodeId &id) {
    DbNodeId dbId = 0;
    bool constraintError = false;
    const DbNode dbNode(0, parentDbId, name, name, id, "drive " + id, testhelpers::defaultTime, testhelpers::defaultTime,
                        testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultFileSize, std::nullopt);
    CPPUNIT_ASSERT(_syncDb->insertNode(dbNode, dbId, constraintError));
    return dbId;
}

void TestUpdateTreeWorker::insertOp(const OperationType type, const NodeId &id, const SyncPath &path, const SyncPath &destPath) {
    _operationSet->insertOp(std::make_shared<FSOperation>(type, id, NodeType::Directory, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize, path,
                                                          destPath));
}

void TestUpdateTreeWorker::testStep4ItemTypeChanged() {
    // A synchronized symbolic link is replaced by a regular file reusing the same path.
    createSyncPalWithItemSnapshots(/*deletedItemIsLink=*/true, /*createdItemIsLink=*/false);

    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id51", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 5/File 5.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id511", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 5/File 5.1"));

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step4DeleteFile());
    // The Create operation was not merged with the Delete operation, it is processed by step 6.
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step6CreateFile());

    // The deleted item is propagated as a Delete operation, and not as an Edit operation.
    const auto deletedItemNode = _localUpdateTree->getNodeById("id51");
    CPPUNIT_ASSERT(deletedItemNode);
    CPPUNIT_ASSERT(deletedItemNode->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(!deletedItemNode->hasChangeEvent(OperationType::Edit));
    // The newly created item is propagated as a Create operation, without any previous ID.
    const auto createdItemNode = _localUpdateTree->getNodeById("id511");
    CPPUNIT_ASSERT(createdItemNode);
    CPPUNIT_ASSERT(createdItemNode->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(!createdItemNode->isEditFromDeleteCreate());
}

void TestUpdateTreeWorker::testStep4ItemTypeUnchanged() {
    // Both the deleted item "Dir 5/File 5.1" and the newly created item are regular files.
    createSyncPalWithItemSnapshots(/*deletedItemIsLink=*/false, /*createdItemIsLink=*/false);

    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id51", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 5/File 5.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id511", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 5/File 5.1"));

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step4DeleteFile());

    // The Delete and Create operations are merged into an Edit operation.
    const auto node = _localUpdateTree->getNodeByPath("Dir 5/File 5.1");
    CPPUNIT_ASSERT(node);
    CPPUNIT_ASSERT(node->id() == "id511");
    CPPUNIT_ASSERT(node->hasChangeEvent(OperationType::Edit));
    CPPUNIT_ASSERT(node->isEditFromDeleteCreate());
    CPPUNIT_ASSERT(node->previousId() == "id51");
}

void TestUpdateTreeWorker::testStep5() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Step 5 :create for Dir
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id121", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.2/Dir 1.2.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "idX", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir x"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id7", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 7"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id5", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 5"));
    // test step5CreateDirectory
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step5CreateDirectory());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 1.2.1")->id() == "id121");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 1.2.1")->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir x")->id() == "idX");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 1.2.1")->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir x")->parentNode()->children().size() >= 2);
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7")->id() == "id7");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7")->parentNode()->id() == _syncDb->rootNode().nodeIdLocal());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7")->children().empty());
}

void TestUpdateTreeWorker::testStep6() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Step 4 : delete files
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id4111", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id52", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 5/File 5.2"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id15", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 7/File 1.5"));
    // special delete create file
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id51", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 5/File 5.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id51bis", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 5/File 5.1"));
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step4DeleteFile());
    // Step 6 : create files
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step6CreateFile());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.2")->id() == "id52");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.2")->parentNode()->isTmp());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.2")->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7/File 1.5")->id() == "id15");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7/File 1.5")->parentNode()->isTmp());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7/File 1.5")->hasChangeEvent(OperationType::Create));
}

void TestUpdateTreeWorker::testStep6ReusesRenamedNode() {
    _operationSet->clear();
    _localUpdateTree->clear();

    const auto createOp =
            std::make_shared<FSOperation>(OperationType::Create, "new-file-id", NodeType::File, testhelpers::defaultTime,
                                          testhelpers::defaultTime, testhelpers::defaultFileSize, "new-file.txt");
    _operationSet->insertOp(createOp);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->handleCreateOperationsWithSamePath());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step6CreateFile());
    const auto originalNode = _localUpdateTree->getNodeById("new-file-id");
    CPPUNIT_ASSERT(originalNode);

    _operationSet->clear();
    const auto renamedCreateOp =
            std::make_shared<FSOperation>(OperationType::Create, "new-file-id", NodeType::File, testhelpers::defaultTime,
                                          testhelpers::defaultTime, testhelpers::defaultFileSize, "renamed-file.txt");
    _operationSet->insertOp(renamedCreateOp);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->handleCreateOperationsWithSamePath());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step6CreateFile());

    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("renamed-file.txt") == originalNode);
    CPPUNIT_ASSERT(!_localUpdateTree->getNodeByPath("new-file.txt"));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeById("new-file-id") == originalNode);
    CPPUNIT_ASSERT_EQUAL(size_t{1}, _localUpdateTree->rootNode()->children().size());
    CPPUNIT_ASSERT(originalNode->hasChangeEvent(OperationType::Create));
}

void TestUpdateTreeWorker::testStep7() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Step 7 : Edit
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Edit, "id4112", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2"));
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step7EditFile());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2")->id() == "id4112");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2")->parentNode()->id() == "id411");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2")->hasChangeEvent(OperationType::Edit));
}

void TestUpdateTreeWorker::testStep8() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step8CompleteUpdateTree());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5")->id() == "id5");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.1")->id() == "id51");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.1/File 1.1.2")->id() == "id112");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2")->id() == "id4112");

    // Make sure we retrieve the NFD encoded version of the name
    CPPUNIT_ASSERT_EQUAL(std::string("id7l"), *_localUpdateTree->getNodeByPath(testhelpers::makeNfdSyncName())->id());
}

void TestUpdateTreeWorker::testStep8b() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Moving a directory to a Dir1 will create tmpNode for Dir1
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id41", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 4/Dir 4.1", "Dir 1/Dir 4.1"));

    // Renaming Dir1 to Dir1b will create real node for Dir1
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id1", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1", "Dir 1b"));

    // Ensure we have a duplicated Dir1 node in the tree (normal case), one is tmp, the other is not
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step1MoveDirectory());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeById("id41")->parentNode()->isTmp());
    CPPUNIT_ASSERT_EQUAL(std::string("Dir 1"), SyncName2Str(_localUpdateTree->getNodeById("id41")->parentNode()->name()));
    CPPUNIT_ASSERT(_localUpdateTree->nodes().contains("id1"));

    // Ensure the real Node has the origin node informations and the excpected name
    CPPUNIT_ASSERT(_localUpdateTree->getNodeById("id1")->moveOriginInfos().isValid());
    CPPUNIT_ASSERT_EQUAL(SyncPath("Dir 1"), _localUpdateTree->getNodeById("id1")->moveOriginInfos().path());
    CPPUNIT_ASSERT_EQUAL(std::string("Dir 1b"), SyncName2Str(_localUpdateTree->getNodeById("id1")->name()));

    // Ensure origin node info and name are not lost after step8
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step8CompleteUpdateTree());

    CPPUNIT_ASSERT(!_localUpdateTree->getNodeById("id41")->parentNode()->isTmp());
    CPPUNIT_ASSERT_EQUAL(_localUpdateTree->getNodeById("id41")->parentNode(), _localUpdateTree->nodes().at("id1"));

    CPPUNIT_ASSERT_EQUAL(SyncPath("Dir 1"), _localUpdateTree->getNodeById("id1")->moveOriginInfos().path());
    CPPUNIT_ASSERT_EQUAL(std::string("Dir 1b"), SyncName2Str(_localUpdateTree->getNodeById("id1")->name()));
}

void TestUpdateTreeWorker::testClearTreeStep1() {
    // Step 1 : move into non-existing & existing folder
    _operationSet->insertOp(std::make_shared<FSOperation>(
            OperationType::Move, "id111", NodeType::Directory, testhelpers::defaultTime, testhelpers::defaultTime,
            testhelpers::defaultFileSize, "Dir 1/Dir 1.1/Dir 1.1.1", "Dir 1/Dir 1.2/Dir 1.2.1/Dir 1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id3", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 3", "Dir 1/Dir 1.2/Dir 3"));
    // rename dir
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id11", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1", "Dir 1/Dir 1.2"));

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step1MoveDirectory());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 1.2.1/Dir 1.1.1")->id() == "id111");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3")->id() == "id3");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2")->id() == "id11");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.1") == nullptr);
}

void TestUpdateTreeWorker::testClearTreeStep2() {
    // Step 2 :Move files
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id1111", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 1/Dir 1.1/Dir 1.1.1/File 1.1.1.1", "Dir 1/File 1.1"));

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step2MoveFile());
    const auto node = _localUpdateTree->getNodeByPath("Dir 1/File 1.1");
    CPPUNIT_ASSERT(node);
    CPPUNIT_ASSERT(node->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(node->id() == "id1111");
    // tree has been cleared so parent node has temp data
    CPPUNIT_ASSERT(node->parentNode()->name() == Str("Dir 1"));
    CPPUNIT_ASSERT(node->parentNode()->isTmp());
    CPPUNIT_ASSERT(node->moveOriginInfos().path() == "Dir 1/Dir 1.1/Dir 1.1.1/File 1.1.1.1");
}

void TestUpdateTreeWorker::testClearTreeStep3() {
    // Step 3 : special delete case with move parent & delete child
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id3", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 3", "Dir 1/Dir 1.2/Dir 3"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id11", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1", "Dir 1/Dir 1.2"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id3", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.2/Dir 3"));

    // make move dir to test special case
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step1MoveDirectory());
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step3DeleteDirectory());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3")->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3")->id() == "id3");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 3")->parentNode()->id() == "id11");
}

void TestUpdateTreeWorker::testClearTreeStep4() {
    // Step 4 :
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id4111", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id41", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 4/Dir 4.1", "Dir 4/Dir 4.1*"));
    // special delete create file
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id51", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 5/File 5.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id51bis", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 5/File 5.1"));
    CPPUNIT_ASSERT_EQUAL(
            ExitCode::Ok,
            _localUpdateTreeWorker->step1MoveDirectory()); // Since we test with a renamed parent, step 1 has to be run.
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step4DeleteFile());
    CPPUNIT_ASSERT(
            _localUpdateTree->getNodeByPath("Dir 4/Dir 4.1*/Dir 4.1.1/File 4.1.1.1")->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1*/Dir 4.1.1/File 4.1.1.1")->id() == "id4111");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1*/Dir 4.1.1/File 4.1.1.1")->parentNode()->isTmp());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1*/Dir 4.1.1/File 4.1.1.1")->modificationTime() ==
                   testhelpers::defaultTime);
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.1")->hasChangeEvent(OperationType::Edit));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.1")->id() == "id51bis");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.1")->parentNode()->isTmp());
}

void TestUpdateTreeWorker::testClearTreeStep5() {
    // Step 5 :create for Dir
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id121", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.2/Dir 1.2.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "idX", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir x"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id7", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 7"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id5", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 5"));
    // test step5CreateDirectory
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step5CreateDirectory());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 1.2.1")->id() == "id121");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 1.2.1")->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir x")->id() == "idX");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir 1.2/Dir 1.2.1")->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 1/Dir x")->parentNode()->children().size() >= 2);
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7")->id() == "id7");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7")->children().size() == 0);
}

void TestUpdateTreeWorker::testClearTreeStep6() {
    // Step 4 : delete files
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id4111", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id52", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 5/File 5.2"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id15", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 7/File 1.5"));
    // special delete create file
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id51", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 5/File 5.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id51bis", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 5/File 5.1"));

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step4DeleteFile());
    // Step 6 : create files
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step6CreateFile());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.2")->id() == "id52");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.2")->parentNode()->isTmp());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 5/File 5.2")->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7/File 1.5")->id() == "id15");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7/File 1.5")->parentNode()->isTmp());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 7/File 1.5")->hasChangeEvent(OperationType::Create));
}

void TestUpdateTreeWorker::testClearTreeStep7() {
    // Step 7 :
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Edit, "id4112", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize,
                                                          "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2"));

    // test step7EditFile
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step7EditFile());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2")->id() == "id4112");
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2")->parentNode()->isTmp());
    CPPUNIT_ASSERT(_localUpdateTree->getNodeByPath("Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.2")->hasChangeEvent(OperationType::Edit));
}

void TestUpdateTreeWorker::testClearTreeStep8() {
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->step8CompleteUpdateTree());
    CPPUNIT_ASSERT(_localUpdateTreeWorker->_updateTree->nodes().size() == 22);
}

void TestUpdateTreeWorker::testGetOriginPath() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Test without move operation
    const auto node = _localUpdateTree->getNodeById("id4111");
    SyncPath path;
    CPPUNIT_ASSERT(_localUpdateTreeWorker->getOriginPath(node, path) == ExitCode::Ok);
    CPPUNIT_ASSERT(path == "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1");
    CPPUNIT_ASSERT(node->getPath() == "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1");

    // Test with move operation on the child
    node->setMoveOriginInfos({"Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1", "id411"});
    node->insertChangeEvent(OperationType::Move);
    CPPUNIT_ASSERT(node->moveTo(_localUpdateTree->getNodeById("id4"))); // Move node 4111 under parent 4
    node->setName(Str("File 4.1.1.1 renamed")); // Rename node
    CPPUNIT_ASSERT(_localUpdateTreeWorker->getOriginPath(node, path) == ExitCode::Ok);
    CPPUNIT_ASSERT(path == "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1");
    CPPUNIT_ASSERT(node->getPath() == "Dir 4/File 4.1.1.1 renamed");
}

void TestUpdateTreeWorker::testGetOriginPath2() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Test with move operation on some parents
    auto node = _localUpdateTree->getNodeById("id411");
    node->setMoveOriginInfos({"Dir 4/Dir 4.1/Dir 4.1.1", "id41"});
    node->insertChangeEvent(OperationType::Move);
    CPPUNIT_ASSERT(node->moveTo(_localUpdateTree->getNodeById("id4"))); // Move node 411 under parent 4
    node->setName(Str("Dir 4.1.1 renamed")); // Rename node

    SyncPath path;
    CPPUNIT_ASSERT(_localUpdateTreeWorker->getOriginPath(node, path) == ExitCode::Ok);
    CPPUNIT_ASSERT(path == "Dir 4/Dir 4.1/Dir 4.1.1");
    CPPUNIT_ASSERT(node->getPath() == "Dir 4/Dir 4.1.1 renamed");

    node = _localUpdateTree->getNodeById("id4111");
    CPPUNIT_ASSERT(_localUpdateTreeWorker->getOriginPath(node, path) == ExitCode::Ok);
    CPPUNIT_ASSERT(path == "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1");
    CPPUNIT_ASSERT(node->getPath() == "Dir 4/Dir 4.1.1 renamed/File 4.1.1.1");
}

void TestUpdateTreeWorker::testGetOriginPath3() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Test with move operation on parent AND child (rename children THEN move parent)
    std::shared_ptr<Node> node4111 = _localUpdateTree->getNodeById("id4111");
    std::shared_ptr<Node> node411 = _localUpdateTree->getNodeById("id411");

    node4111->setMoveOriginInfos({"Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1", "id411"});
    node4111->insertChangeEvent(OperationType::Move);
    node4111->setName(Str("File 4.1.1.1 renamed")); // Rename node

    node411->setMoveOriginInfos({"Dir 4/Dir 4.1/Dir 4.1.1", "id41"});
    node411->insertChangeEvent(OperationType::Move);
    CPPUNIT_ASSERT(node411->moveTo(_localUpdateTree->getNodeById("id4"))); // Move node 411 under parent 4

    SyncPath path;
    CPPUNIT_ASSERT(_localUpdateTreeWorker->getOriginPath(node4111, path) == ExitCode::Ok);
    CPPUNIT_ASSERT(path == "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1");
    CPPUNIT_ASSERT(node4111->getPath() == "Dir 4/Dir 4.1.1/File 4.1.1.1 renamed");
}

void TestUpdateTreeWorker::testGetOriginPath4() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    // Test with move operation on parent AND child (move parent THEN rename children)
    std::shared_ptr<Node> node4111 = _localUpdateTree->getNodeById("id4111");
    std::shared_ptr<Node> node411 = _localUpdateTree->getNodeById("id411");

    node411->setMoveOriginInfos({"Dir 4/Dir 4.1/Dir 4.1.1", "id41"});
    node411->insertChangeEvent(OperationType::Move);
    CPPUNIT_ASSERT(node411->moveTo(_localUpdateTree->getNodeById("id4"))); // Move node 411 under parent 4

    node4111->setMoveOriginInfos({"Dir 4/Dir 4.1.1/File 4.1.1.1", "id411"});
    node4111->insertChangeEvent(OperationType::Move);
    node4111->setName(Str("File 4.1.1.1 renamed")); // Rename node

    SyncPath path;
    CPPUNIT_ASSERT(_localUpdateTreeWorker->getOriginPath(node4111, path) == ExitCode::Ok);
    CPPUNIT_ASSERT(path == "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1");
    CPPUNIT_ASSERT(node4111->getPath() == "Dir 4/Dir 4.1.1/File 4.1.1.1 renamed");
}

void TestUpdateTreeWorker::testGetOriginPath5() {
    setUpUpdateTree(ReplicaSide::Local);
    setUpUpdateTree(ReplicaSide::Remote);

    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, _localUpdateTreeWorker->_side);
    std::shared_ptr<Node> nodeFile7l = _localUpdateTree->getNodeById("id7l");
    SyncPath path;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->getOriginPath(nodeFile7l, path));
    CPPUNIT_ASSERT_EQUAL(SyncPath(nodeFile7l->name()), path);

    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, _remoteUpdateTreeWorker->_side);
    std::shared_ptr<Node> nodeFile7r = _remoteUpdateTree->getNodeById("id7r");
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _remoteUpdateTreeWorker->getOriginPath(nodeFile7r, path));
    CPPUNIT_ASSERT_EQUAL(SyncPath(nodeFile7r->name()), path);
}

void TestUpdateTreeWorker::testDeleteMove() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    /**
     *  - Delete 6a
     *  - Rename 6 into 6a
     *  - Create 6
     */
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id6a", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Move, "id6", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize, "File 6",
                                                          "File 6a"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id6b", NodeType::File, testhelpers::defaultTime,
                                                          testhelpers::defaultTime, testhelpers::defaultFileSize, "File 6"));

    _localUpdateTreeWorker->execute();

    auto node6 = _localUpdateTree->getNodeById("id6");
    auto node6a = _localUpdateTree->getNodeById("id6a");
    auto node6b = _localUpdateTree->getNodeById("id6b");
    CPPUNIT_ASSERT(node6->parentNode() == _localUpdateTree->rootNode());
    CPPUNIT_ASSERT(_localUpdateTree->rootNode()->children().find("id6") != _localUpdateTree->rootNode()->children().end());
    CPPUNIT_ASSERT(node6->name() == Str("File 6a"));

    CPPUNIT_ASSERT(node6a->parentNode() == _localUpdateTree->rootNode());
    CPPUNIT_ASSERT(_localUpdateTree->rootNode()->children().find("id6a") != _localUpdateTree->rootNode()->children().end());
    CPPUNIT_ASSERT(node6a->name() == Str("File 6a"));

    CPPUNIT_ASSERT(node6b->parentNode() == _localUpdateTree->rootNode());
    CPPUNIT_ASSERT(_localUpdateTree->rootNode()->children().find("id6b") != _localUpdateTree->rootNode()->children().end());
    CPPUNIT_ASSERT(node6b->name() == Str("File 6"));
}

void TestUpdateTreeWorker::testDeleteRecreateBranch() {
    setUpUpdateTree(ReplicaSide::Local);
    _operationSet->clear();

    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id1", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id11", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id111", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Delete, "id1111", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize));

    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id1_new", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id11_new", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id111_new", NodeType::Directory,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1/Dir 1.1.1"));
    _operationSet->insertOp(std::make_shared<FSOperation>(OperationType::Create, "id1111_new", NodeType::File,
                                                          testhelpers::defaultTime, testhelpers::defaultTime,
                                                          testhelpers::defaultFileSize, "Dir 1/Dir 1.1/Dir 1.1.1/File 1.1.1.1"));

    _localUpdateTreeWorker->execute();

    auto node1 = _localUpdateTree->getNodeById("id1");
    CPPUNIT_ASSERT(node1->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(!node1->hasChangeEvent(OperationType::Create));
    auto node11 = _localUpdateTree->getNodeById("id11");
    CPPUNIT_ASSERT(node11->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(!node11->hasChangeEvent(OperationType::Create));
    auto node111 = _localUpdateTree->getNodeById("id111");
    CPPUNIT_ASSERT(node111->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(!node111->hasChangeEvent(OperationType::Create));
    auto node1111 = _localUpdateTree->getNodeById("id1111");
    CPPUNIT_ASSERT(node1111->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(!node1111->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(node1111->parentNode() == node111);

    auto node1new = _localUpdateTree->getNodeById("id1_new");
    CPPUNIT_ASSERT(!node1new->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(node1new->hasChangeEvent(OperationType::Create));
    auto node11new = _localUpdateTree->getNodeById("id11_new");
    CPPUNIT_ASSERT(!node11new->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(node11new->hasChangeEvent(OperationType::Create));
    auto node111new = _localUpdateTree->getNodeById("id111_new");
    CPPUNIT_ASSERT(!node111new->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(node111new->hasChangeEvent(OperationType::Create));
    auto node1111new = _localUpdateTree->getNodeById("id1111_new");
    CPPUNIT_ASSERT(!node1111new->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(node1111new->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(node1111new->parentNode() == node111new);
}

void TestUpdateTreeWorker::testDeleteNestedDirectoriesAndMoveToDeletedLocation() {
    /**
     * DB:
     *   Root
     *   ├── A
     *   │   ├── B
     *   │   │   └── C
     *   │   └── E
     *   │       └── F
     *   └── D
     *
     * Local operations:
     *  - Delete A/B/C, Delete A/B
     *  - Delete A/E/F, Delete A/E
     *  - Move D -> A/B (D takes the place of the deleted B)
     * The parent Delete B is processed before Delete C: C must be attached to B, not to D which now carries the name B.
     */
    const auto dbIdA = insertDirNode(_syncDb->rootNode().nodeId(), Str("A"), "idA");
    const auto dbIdB = insertDirNode(dbIdA, Str("B"), "idB");
    (void) insertDirNode(dbIdB, Str("C"), "idC");
    const auto dbIdE = insertDirNode(dbIdA, Str("E"), "idE");
    (void) insertDirNode(dbIdE, Str("F"), "idF");
    (void) insertDirNode(_syncDb->rootNode().nodeId(), Str("D"), "idD");
    (void) _syncDb->cache().reloadIfNeeded();

    _localUpdateTree->clear();

    insertOp(OperationType::Delete, "idB", "A/B");
    insertOp(OperationType::Delete, "idC", "A/B/C");
    insertOp(OperationType::Delete, "idE", "A/E");
    insertOp(OperationType::Delete, "idF", "A/E/F");
    insertOp(OperationType::Move, "idD", "D", "A/B");

    _localUpdateTreeWorker->execute();

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->exitCode());

    const auto nodeB = _localUpdateTree->getNodeById("idB");
    const auto nodeC = _localUpdateTree->getNodeById("idC");
    const auto nodeD = _localUpdateTree->getNodeById("idD");
    CPPUNIT_ASSERT(nodeB && nodeC && nodeD);
    CPPUNIT_ASSERT(nodeB->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(nodeC->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(nodeC->parentNode() == nodeB);
    CPPUNIT_ASSERT(nodeD->hasChangeEvent(OperationType::Move));

    // No temporary node must remain in the tree.
    std::vector<std::shared_ptr<Node>> nodesToVisit{_localUpdateTree->rootNode()};
    while (!nodesToVisit.empty()) {
        const auto node = nodesToVisit.back();
        nodesToVisit.pop_back();
        CPPUNIT_ASSERT_MESSAGE("Unexpected temporary node: " + node->id().value_or(""), !node->isTmp());
        for (const auto &[_, child]: node->children()) {
            nodesToVisit.push_back(child);
        }
    }
}

void TestUpdateTreeWorker::testMoveParentAndDeleteChild() {
    /*
     * DB:
     *   Root
     *   └── A
     *       └── B
     *           ├── C
     *           └── D
     *
     * Local operations:
     *  - Delete A/B/C
     *  - Move B -> B*
     */
    const auto dbIdA = insertDirNode(_syncDb->rootNode().nodeId(), Str("A"), "idA");
    const auto dbIdB = insertDirNode(dbIdA, Str("B"), "idB");
    (void) insertDirNode(dbIdB, Str("C"), "idC");
    (void) insertDirNode(dbIdB, Str("D"), "idD");
    (void) _syncDb->cache().reloadIfNeeded();

    _localUpdateTree->clear();

    insertOp(OperationType::Delete, "idC", "A/B/C");
    insertOp(OperationType::Move, "idB", "A/B", "A/B*");

    _localUpdateTreeWorker->execute();

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->exitCode());

    const auto nodeB = _localUpdateTree->getNodeById("idB");
    const auto nodeC = _localUpdateTree->getNodeById("idC");
    const auto nodeD = _localUpdateTree->getNodeById("idD");
    CPPUNIT_ASSERT(nodeB && nodeC && nodeD);
    CPPUNIT_ASSERT(nodeB->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(nodeC->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(nodeC->parentNode() == nodeB);
    CPPUNIT_ASSERT(nodeD->parentNode() == nodeB);

    // No temporary node must remain in the tree.
    std::vector<std::shared_ptr<Node>> nodesToVisit{_localUpdateTree->rootNode()};
    while (!nodesToVisit.empty()) {
        const auto node = nodesToVisit.back();
        nodesToVisit.pop_back();
        CPPUNIT_ASSERT_MESSAGE("Unexpected temporary node: " + node->id().value_or(""), !node->isTmp());
        for (const auto &[_, child]: node->children()) {
            nodesToVisit.push_back(child);
        }
    }

    _localUpdateTree->drawUpdateTree(0);
}

void TestUpdateTreeWorker::testGetNodeFromDeletedPath() {
    {
        // Simple case where a branch is deleted and re-created.
        auto updateTree = std::make_shared<UpdateTree>(ReplicaSide::Local, SyncDb::driveRootNode());
        const auto updateTreeWorker = std::make_shared<UpdateTreeWorker>(_syncDb->cache(), _operationSet, updateTree,
                                                                         "Test Update Tree Worker", "TUT", ReplicaSide::Local);

        const auto nodeA = std::make_shared<Node>(ReplicaSide::Local, Str("A"), NodeType::Directory, OperationType::None,
                                                  CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                                  testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeA->moveTo(updateTree->rootNode()));
        updateTree->insertNode(nodeA);

        // Created branch
        const auto nodeAAcreate = std::make_shared<Node>(ReplicaSide::Local, Str("AA"), NodeType::Directory);
        CPPUNIT_ASSERT(nodeAAcreate->moveTo(nodeA));
        updateTree->insertNode(nodeAAcreate);

        const auto nodeAAAcreate =
                std::make_shared<Node>(ReplicaSide::Local, Str("AAA"), NodeType::Directory, OperationType::Create,
                                       CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                       testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeAAAcreate->moveTo(nodeAAcreate));
        updateTree->insertNode(nodeAAAcreate);

        // Deleted branch
        const auto nodeAAdelete =
                std::make_shared<Node>(ReplicaSide::Local, Str("AA"), NodeType::Directory, OperationType::Delete,
                                       CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                       testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeAAdelete->moveTo(nodeA));
        updateTree->insertNode(nodeAAdelete);

        const auto nodeAAAdelete =
                std::make_shared<Node>(ReplicaSide::Local, Str("AAA"), NodeType::Directory, OperationType::Delete,
                                       CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                       testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeAAAdelete->moveTo(nodeAAdelete));
        updateTree->insertNode(nodeAAAdelete);

        updateTree->drawUpdateTree(0);

        auto node = updateTreeWorker->getNodeFromDeletedPath(SyncPath("/A/AA/AAA"));
        CPPUNIT_ASSERT_EQUAL(nodeAAAdelete->id().value(), node->id().value());
        (void) updateTreeWorker->getOrCreateNodeFromPath(SyncPath("/A/AA/AAA"), node);
        CPPUNIT_ASSERT_EQUAL(nodeAAAcreate->id().value(), node->id().value());
    }

    {
        // More complex case where a branch is deleted and re-created, and a file is moved inside the newly created branch.
        auto updateTree = std::make_shared<UpdateTree>(ReplicaSide::Local, SyncDb::driveRootNode());
        const auto updateTreeWorker = std::make_shared<UpdateTreeWorker>(_syncDb->cache(), _operationSet, updateTree,
                                                                         "Test Update Tree Worker", "TUT", ReplicaSide::Local);

        const auto nodeA = std::make_shared<Node>(ReplicaSide::Local, Str("A"), NodeType::Directory, OperationType::None,
                                                  CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                                  testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeA->moveTo(updateTree->rootNode()));
        updateTree->insertNode(nodeA);

        // Created branch
        const auto nodeAAcreate = std::make_shared<Node>(ReplicaSide::Local, Str("AA"), NodeType::Directory);
        CPPUNIT_ASSERT(nodeAAcreate->moveTo(nodeA));
        updateTree->insertNode(nodeAAcreate);

        const auto nodeAAAcreate =
                std::make_shared<Node>(ReplicaSide::Local, Str("AAA"), NodeType::Directory, OperationType::Create,
                                       CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                       testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeAAAcreate->moveTo(nodeAAcreate));
        updateTree->insertNode(nodeAAAcreate);

        // Deleted branch
        const auto nodeAAdelete =
                std::make_shared<Node>(ReplicaSide::Local, Str("AA"), NodeType::Directory, OperationType::Delete,
                                       CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                       testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeAAdelete->moveTo(nodeA));
        updateTree->insertNode(nodeAAdelete);

        const auto nodeAAAdelete =
                std::make_shared<Node>(ReplicaSide::Local, Str("AAA"), NodeType::Directory, OperationType::Delete,
                                       CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                       testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeAAAdelete->moveTo(nodeAAdelete));
        updateTree->insertNode(nodeAAAdelete);

        const auto nodeAAA1delete = std::make_shared<Node>(ReplicaSide::Local, Str("AAA1"), NodeType::Directory);
        CPPUNIT_ASSERT(nodeAAA1delete->moveTo(nodeAAdelete));
        updateTree->insertNode(nodeAAA1delete);

        const auto nodeAAAAdelete =
                std::make_shared<Node>(ReplicaSide::Local, Str("AAAA"), NodeType::File, OperationType::None,
                                       CommonUtility::generateRandomStringAlphaNum(), testhelpers::defaultTime,
                                       testhelpers::defaultTime, testhelpers::defaultDirSize);
        CPPUNIT_ASSERT(nodeAAAAdelete->moveTo(nodeAAA1delete));
        nodeAAAAdelete->setMoveOriginInfos({SyncPath("/A/AA/AAA"), nodeAAA1delete->id().value()});
        nodeAAAAdelete->setChangeEvents(OperationType::Move);
        updateTree->insertNode(nodeAAAAdelete);

        updateTree->drawUpdateTree(0);

        auto node = updateTreeWorker->getNodeFromDeletedPath(SyncPath("/A/AA/AAA"));
        CPPUNIT_ASSERT_EQUAL(nodeAAAdelete->id().value(), node->id().value());
        node = updateTreeWorker->getNodeFromDeletedPath(SyncPath("/A/AA/AAA1"));
        CPPUNIT_ASSERT_EQUAL(nodeAAA1delete->id().value(), node->id().value());
        (void) updateTreeWorker->getOrCreateNodeFromPath(SyncPath("/A/AA/AAA"), node);
        CPPUNIT_ASSERT_EQUAL(nodeAAAcreate->id().value(), node->id().value());
    }
}

void TestUpdateTreeWorker::testIntegrityCheck() {
    std::shared_ptr<Node> newNode;
    CPPUNIT_ASSERT(_localUpdateTreeWorker->getOrCreateNodeFromPath("Dir 5/File 5.1", newNode) == ExitCode::Ok);
    CPPUNIT_ASSERT(newNode->id()->substr(0, 4) == "tmp_");
    CPPUNIT_ASSERT(newNode->isTmp());

    CPPUNIT_ASSERT(_localUpdateTreeWorker->checkTreeIntegrity()); // OK because update tree is still empty at this point.

    const auto createOp = std::make_shared<FSOperation>(OperationType::Create, "id51", NodeType::File, testhelpers::defaultTime,
                                                        testhelpers::defaultTime, testhelpers::defaultFileSize, "Dir 5/File 5.1");
    const auto deleteOp =
            std::make_shared<FSOperation>(OperationType::Delete, "id51bis", NodeType::File, testhelpers::defaultTime,
                                          testhelpers::defaultTime, testhelpers::defaultFileSize, "Dir 5/File 5.1");
    CPPUNIT_ASSERT(_localUpdateTreeWorker->updateTmpFileNode(newNode, createOp, deleteOp, OperationType::Edit));
    CPPUNIT_ASSERT(!_localUpdateTreeWorker->checkTreeIntegrity()); // Not OK because "newNode" has been correctly added but its
                                                                   // parent ("Dir 5") is still a temporary node.

    std::shared_ptr<Node> mergedNode = nullptr;
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _localUpdateTreeWorker->updateTmpNode(newNode->parentNode(), mergedNode));
    CPPUNIT_ASSERT(_localUpdateTreeWorker->checkTreeIntegrity());

#ifdef NDEBUG
    // Debug builds abort on invalid IDs before setId can return false.
    CPPUNIT_ASSERT(!newNode->setId(std::nullopt));
    CPPUNIT_ASSERT(!newNode->setId(NodeId{}));
#endif

    CPPUNIT_ASSERT(newNode->setId(NodeId{"123"}));
    CPPUNIT_ASSERT(_localUpdateTreeWorker->checkTreeIntegrity());

    newNode->setChangeEvents(OperationType::Create);
    CPPUNIT_ASSERT(_localUpdateTreeWorker->checkTreeIntegrity());
    newNode->setChangeEvents(OperationType::Edit);
    CPPUNIT_ASSERT(_localUpdateTreeWorker->checkTreeIntegrity());
    newNode->setMoveOriginInfos(Node::MoveOriginInfos("/dummy", "1"));
    newNode->setChangeEvents(OperationType::Move);
    CPPUNIT_ASSERT(_localUpdateTreeWorker->checkTreeIntegrity());
    newNode->setChangeEvents(OperationType::Delete);
    CPPUNIT_ASSERT(_localUpdateTreeWorker->checkTreeIntegrity());
    newNode->setChangeEvents(OperationType::Edit | OperationType::Move);
    CPPUNIT_ASSERT(_localUpdateTreeWorker->checkTreeIntegrity());

    CPPUNIT_ASSERT(newNode->parentNode()->setId(NodeId{"tmp_123"}));

    CPPUNIT_ASSERT_THROW(_localUpdateTreeWorker->checkTreeIntegrity(), UpdateTreeWorker::IntegrityError);
}

void TestUpdateTreeWorker::testResetNodes() {
    // Normal unmodified node
    const auto nodeA = std::make_shared<Node>(ReplicaSide::Remote, Str("A"), NodeType::Directory);
    CPPUNIT_ASSERT(nodeA->moveTo(_remoteUpdateTree->rootNode()));
    _remoteUpdateTree->insertNode(nodeA);
    // Node created on previous sync
    const auto nodeB = std::make_shared<Node>(ReplicaSide::Remote, Str("B"), NodeType::Directory);
    CPPUNIT_ASSERT(nodeB->moveTo(_remoteUpdateTree->rootNode()));
    nodeB->setChangeEvents(OperationType::Create);
    nodeB->setStatus(NodeStatus::Processed);
    _remoteUpdateTree->insertNode(nodeB);
    // Node moved on previous sync
    const auto nodeC = std::make_shared<Node>(ReplicaSide::Remote, Str("C2"), NodeType::Directory);
    CPPUNIT_ASSERT(nodeC->moveTo(_remoteUpdateTree->rootNode()));
    nodeC->setMoveOriginInfos({"C1", "1"});
    nodeC->setChangeEvents(OperationType::Move);
    _remoteUpdateTree->insertNode(nodeC);
    // Node to be removed from the UpdateTree
    const auto nodeD = std::make_shared<Node>(ReplicaSide::Remote, Str("D"), NodeType::Directory);
    CPPUNIT_ASSERT(nodeD->moveTo(_remoteUpdateTree->rootNode()));
    nodeD->setStatus(NodeStatus::ToDelete);
    _remoteUpdateTree->insertNode(nodeD);
    // Blacklisted node
    const auto nodeE = std::make_shared<Node>(ReplicaSide::Remote, Str("E"), NodeType::Directory);
    CPPUNIT_ASSERT(nodeE->moveTo(_remoteUpdateTree->rootNode()));
    (void) SyncNodeCache::instance()->update(testSyncDbId, SyncNodeType::TmpRemoteBlacklist, {nodeE->id().value()});
    _remoteUpdateTree->insertNode(nodeE);

    _remoteUpdateTreeWorker->resetNodes();

    CPPUNIT_ASSERT(_remoteUpdateTree->exists(nodeA->id().value()));
    CPPUNIT_ASSERT(_remoteUpdateTree->exists(nodeB->id().value()));
    CPPUNIT_ASSERT_EQUAL(OperationType::None, nodeB->changeEvents());
    CPPUNIT_ASSERT_EQUAL(NodeStatus::Unprocessed, nodeB->status());
    CPPUNIT_ASSERT(_remoteUpdateTree->exists(nodeC->id().value()));
    CPPUNIT_ASSERT_EQUAL(OperationType::None, nodeC->changeEvents());
    CPPUNIT_ASSERT(!nodeC->moveOriginInfos().isValid());
    CPPUNIT_ASSERT(!_remoteUpdateTree->exists(nodeD->id().value()));
    CPPUNIT_ASSERT(!_remoteUpdateTree->exists(nodeE->id().value()));
}

void TestUpdateTreeWorker::testResetNodesRecursiveDelete() {
    // Regression test for the iterator-invalidation crash in resetNodes(). The buggy implementation advanced the iterator
    // to the ToDelete node's successor before recursively deleting it (and its children); when the successor was the child
    // being erased, the just-advanced iterator was invalidated. Reproduce this deterministically with only two nodes: mark
    // one as ToDelete and make it the parent of the other, so deleting the parent also erases the child.
    const auto node1 = std::make_shared<Node>(ReplicaSide::Remote, Str("node1"), NodeType::Directory);
    CPPUNIT_ASSERT(node1->moveTo(_remoteUpdateTree->rootNode()));
    _remoteUpdateTree->insertNode(node1);

    const auto node2 = std::make_shared<Node>(ReplicaSide::Remote, Str("node2"), NodeType::Directory);
    CPPUNIT_ASSERT(node2->moveTo(_remoteUpdateTree->rootNode()));
    _remoteUpdateTree->insertNode(node2);


    auto parent = std::ranges::find_if(_remoteUpdateTree->_validNodes.begin(), _remoteUpdateTree->_validNodes.end(),
                                       [](const auto &pair) { return pair.second->name() == Str("node1"); });
    CPPUNIT_ASSERT(parent != _remoteUpdateTree->_validNodes.end());

    auto child = std::ranges::find_if(_remoteUpdateTree->_validNodes.begin(), _remoteUpdateTree->_validNodes.end(),
                                      [](const auto &pair) { return pair.second->name() == Str("node2"); });
    CPPUNIT_ASSERT(child != _remoteUpdateTree->_validNodes.end());

    // Make sure the parent will be listed before its child.
    if (std::distance(child, parent) < 0) std::swap(child, parent);

    CPPUNIT_ASSERT(child->second->moveTo(parent->second));
    parent->second->setStatus(NodeStatus::ToDelete);

    const auto parentId = *parent->second->id();
    const auto childrenId = *child->second->id();

    CPPUNIT_ASSERT(_remoteUpdateTree->exists(parentId));
    CPPUNIT_ASSERT(_remoteUpdateTree->exists(childrenId));

    CPPUNIT_ASSERT(_remoteUpdateTreeWorker->resetNodes());

    CPPUNIT_ASSERT(!_remoteUpdateTree->exists(parentId));
    CPPUNIT_ASSERT(!_remoteUpdateTree->exists(childrenId));
}

} // namespace KDC
