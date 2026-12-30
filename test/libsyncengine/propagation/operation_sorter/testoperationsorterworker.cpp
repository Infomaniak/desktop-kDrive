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

#include "testoperationsorterworker.h"
#include "propagation/operation_sorter/cyclefinder.h"
#include "mocks/libcommonserver/db/mockdb.h"

#include "test_classes/testsituationgenerator.h"
#include "test_utility/testhelpers.h"
#include "utility/timerutility.h"

using namespace CppUnit;

namespace KDC {

void TestOperationSorterWorker::setUp() {
    TestBase::start();
    // Create SyncPal
    bool alreadyExists = false;
    const auto parmsDbPath = MockDb::makeDbName(alreadyExists);
    (void) ParmsDb::instance(parmsDbPath, KDRIVE_VERSION_STRING, true, true);

    SyncPath syncDbPath = Db::makeDbName(1, 1, 1, 1, alreadyExists);
    (void) IoHelper::deleteItem(syncDbPath);
    _syncPal = std::make_shared<SyncPal>(std::make_shared<VfsOff>(VfsSetupParams(Log::instance()->getLogger())), syncDbPath,
                                         KDRIVE_VERSION_STRING, true);
    _syncPal->syncDb()->setAutoDelete(true);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers();
    _syncPal->_operationsSorterWorker = std::make_shared<OperationSorterWorker>(_syncPal, "Operation Sorter", "OPSO");

    // Initial situation
    // .
    // ├── A
    // │   └── AA
    // │       ├── AAA
    // │       └── AAB
    // ├── B
    // ├── C
    // └── D
    _testSituationGenerator.setSyncpal(_syncPal);
    _testSituationGenerator.generateInitialSituation(R"({"a":{"aa":{"aaa":1,"aab":{}}},"b":{},"c":{},"d":{}})");
}

void TestOperationSorterWorker::tearDown() {
    ParmsDb::instance()->close();
    ParmsDb::reset();
    _syncPal->syncDb()->close();
    TestBase::stop();
}

void TestOperationSorterWorker::testMoveFirstAfterSecond() {
    const auto nodeA = _testSituationGenerator.getNode(ReplicaSide::Local, "a");
    const auto nodeB = _testSituationGenerator.getNode(ReplicaSide::Local, "b");
    const auto nodeC = _testSituationGenerator.getNode(ReplicaSide::Local, "c");
    const auto opA = std::make_shared<SyncOperation>();
    const auto opB = std::make_shared<SyncOperation>();
    const auto opC = std::make_shared<SyncOperation>();
    opA->setAffectedNode(nodeA);
    opB->setAffectedNode(nodeB);
    opC->setAffectedNode(nodeC);
    (void) _syncPal->syncOps()->pushOp(opA);
    (void) _syncPal->syncOps()->pushOp(opB);
    (void) _syncPal->syncOps()->pushOp(opC);

    // Move opB after opA -> nothing happens, opB is already after opA.
    _syncPal->_operationsSorterWorker->moveFirstAfterSecond(opB, opA);
    CPPUNIT_ASSERT_EQUAL(opA->id(), _syncPal->syncOps()->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(false, _syncPal->_operationsSorterWorker->hasOrderChanged());

    // Move opA after opB.
    _syncPal->_operationsSorterWorker->moveFirstAfterSecond(opA, opB);
    CPPUNIT_ASSERT_EQUAL(opB->id(), _syncPal->syncOps()->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    CPPUNIT_ASSERT_EQUAL(opC->id(), _syncPal->syncOps()->opSortedList().back());
}

// delete before move, e.g. user deletes an object at path "x" and moves another object "a" to "x".
void TestOperationSorterWorker::testFixDeleteBeforeMove() {
    {
        generateLotsOfDummySyncOperations(OperationType::Delete, OperationType::Move);

        // Delete node A
        const auto nodeA = _testSituationGenerator.deleteNode(ReplicaSide::Local, "a");
        const auto deleteOp = generateSyncOperation(OperationType::Delete, nodeA);

        // Rename B into A
        const auto nodeB = _testSituationGenerator.renameNode(ReplicaSide::Local, "b", Str("A"));
        const auto moveOp = generateSyncOperation(OperationType::Move, nodeB);

        // Edit A (this operation is added to make sure it does not influence or break the test)
        (void) _testSituationGenerator.editNode(ReplicaSide::Local, nodeB->id().value());
        const auto editOp = generateSyncOperation(OperationType::Edit, nodeB);

        (void) _syncPal->syncOps()->pushOp(editOp);
        (void) _syncPal->syncOps()->pushOp(moveOp);
        (void) _syncPal->syncOps()->pushOp(deleteOp);
        _syncPal->_operationsSorterWorker->_filter.filterOperations();
        _syncPal->_operationsSorterWorker->fixDeleteBeforeMove();

        CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
        std::unordered_map<UniqueId, uint32_t> mapIndex = {{moveOp->id(), 0}, {deleteOp->id(), 0}};
        findIndexesInOpList(mapIndex);
        CPPUNIT_ASSERT_LESS(mapIndex[moveOp->id()], mapIndex[deleteOp->id()]);
    }

    _syncPal->_syncOps->clear();
    {
        // Test scenario with node positioned at a lower tree depth

        // Delete node AAA
        const auto nodeAAA = _testSituationGenerator.deleteNode(ReplicaSide::Local, "aaa");
        const auto deleteOp = generateSyncOperation(OperationType::Delete, nodeAAA);

        // Rename AAB into AAA
        const auto nodeAAB = _testSituationGenerator.renameNode(ReplicaSide::Local, "aab", Str("AAA"));
        const auto moveOp = generateSyncOperation(OperationType::Move, nodeAAB);

        (void) _syncPal->_syncOps->pushOp(moveOp);
        (void) _syncPal->_syncOps->pushOp(deleteOp);

        _syncPal->_operationsSorterWorker->_filter.filterOperations();
        _syncPal->_operationsSorterWorker->fixDeleteBeforeMove();

        CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
        CPPUNIT_ASSERT_EQUAL(deleteOp->id(), _syncPal->_syncOps->opSortedList().front());
        CPPUNIT_ASSERT_EQUAL(moveOp->id(), _syncPal->_syncOps->opSortedList().back());
    }
}

// move before create, e.g. user moves an object "a" to "b" and creates another object at "a".
void TestOperationSorterWorker::testFixMoveBeforeCreate() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Create);

    // Move A to B/A
    const auto nodeA = _testSituationGenerator.moveNode(ReplicaSide::Local, "a", "b");
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeA);

    // Create A
    const auto nodeA2 = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "a2", "");
    nodeA2->setName(Str("A"));
    const auto createOp = generateSyncOperation(OperationType::Create, nodeA2);

    (void) _syncPal->syncOps()->pushOp(createOp);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeCreate();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{moveOp->id(), 0}, {createOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[createOp->id()], mapIndex[moveOp->id()]);
}

// move before delete, e.g. user moves object "X/y" outside of directory "X" (e.g. to "z") and then deletes "X".
void TestOperationSorterWorker::testFixMoveBeforeDelete() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Delete, NodeType::Directory);

    // Move A/AA/AAA to AAA
    const auto nodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "");
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeAAA);

    // Delete A
    const auto nodeA = _testSituationGenerator.deleteNode(ReplicaSide::Local, "a");
    const auto deleteOp = generateSyncOperation(OperationType::Delete, nodeA);

    (void) _syncPal->syncOps()->pushOp(deleteOp);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeDelete();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{deleteOp->id(), 0}, {moveOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[deleteOp->id()], mapIndex[moveOp->id()]);
}

// create before move, e.g. user creates directory "X" and moves object "y" into "X".
void TestOperationSorterWorker::testFixCreateBeforeMove() {
    generateLotsOfDummySyncOperations(OperationType::Create, OperationType::Move, NodeType::Directory);

    // Create E
    const auto nodeE = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "e", "");
    const auto createOp = generateSyncOperation(OperationType::Create, nodeE);

    // Move A to E/A
    const auto nodeA = _testSituationGenerator.moveNode(ReplicaSide::Local, "a", *nodeE->id());
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeA);

    (void) _syncPal->syncOps()->pushOp(moveOp);
    (void) _syncPal->syncOps()->pushOp(createOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixCreateBeforeMove();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{createOp->id(), 0}, {moveOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[moveOp->id()], mapIndex[createOp->id()]);
}

// delete before create, e.g. user deletes object "x" and then creates a new object at "x".
void TestOperationSorterWorker::testFixDeleteBeforeCreate() {
    generateLotsOfDummySyncOperations(OperationType::Delete, OperationType::Create);

    // Delete AAA
    const auto nodeAAA = _testSituationGenerator.deleteNode(ReplicaSide::Local, "aaa");
    const auto deleteOp = generateSyncOperation(OperationType::Delete, nodeAAA);

    // Create AAA
    const auto nodeAAA2 = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aaa2", "aa");
    nodeAAA2->setName(Str("AAA"));
    const auto createOp = generateSyncOperation(OperationType::Create, nodeAAA2);

    (void) _syncPal->syncOps()->pushOp(createOp);
    (void) _syncPal->syncOps()->pushOp(deleteOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixDeleteBeforeCreate();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{createOp->id(), 0}, {deleteOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[createOp->id()], mapIndex[deleteOp->id()]);
}

// move before move (occupation), e.g. user moves file "a" to "temp" and then moves file "b" to "a".
void TestOperationSorterWorker::testFixMoveBeforeMoveOccupied() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Move);

    // Move A/AA/AAA to AAA
    const auto nodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", {});
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeAAA);

    // Move C to A/AA/AAA
    const auto nodeC = _testSituationGenerator.moveNode(ReplicaSide::Local, "c", "aa", Str("AAA"));
    const auto moveOp2 = generateSyncOperation(OperationType::Move, nodeC);

    (void) _syncPal->syncOps()->pushOp(moveOp2);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeMoveOccupied();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{moveOp2->id(), 0}, {moveOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[moveOp2->id()], mapIndex[moveOp->id()]);
}

bool isFirstBeforeSecond(const std::shared_ptr<SyncOperationList> list, const SyncOpPtr &first, const SyncOpPtr &second) {
    for (const auto &opId: list->opSortedList()) {
        if (opId == first->id()) {
            return true;
        }
        if (opId == second->id()) {
            return false;
        }
    }
    return false;
}

// create before create, e.g. user creates directory "X" and then creates an object inside it.
void TestOperationSorterWorker::testFixCreateBeforeCreate() {
    // Insert the branch
    // .
    // └── E
    //     ├── EA
    //     │   ├── EAA
    //     │   └── EAB
    //     └── EB
    const auto nodeE = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "e", "");
    const auto opE = generateSyncOperation(OperationType::Create, nodeE);
    const auto nodeEA = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "ea", nodeE);
    const auto opEA = generateSyncOperation(OperationType::Create, nodeEA);
    const auto nodeEB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "eb", nodeE);
    const auto opEB = generateSyncOperation(OperationType::Create, nodeEB);
    const auto nodeEAA = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "eaa", nodeEA);
    const auto opEAA = generateSyncOperation(OperationType::Create, nodeEAA);
    const auto nodeEAB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "eab", nodeEA);
    const auto opEAB = generateSyncOperation(OperationType::Create, nodeEAB);

    _syncPal->syncOps()->clear();
    {
        // Case : EAA EAB EA EB E
        (void) _syncPal->syncOps()->pushOp(opEAA);
        (void) _syncPal->syncOps()->pushOp(opEAB);
        (void) _syncPal->syncOps()->pushOp(opEA);
        (void) _syncPal->syncOps()->pushOp(opEB);
        (void) _syncPal->syncOps()->pushOp(opE);

        // Test hasAncestorWithHigherIndex
        std::unordered_map<UniqueId, int32_t> opIdToIndexMap;
        _syncPal->syncOps()->getOpIdToIndexMap(opIdToIndexMap, OperationType::Create);
        int32_t depth = 0;
        auto ancestorOpWithHighestIndex =
                _syncPal->_operationsSorterWorker->getAncestorOpWithHighestIndex(opIdToIndexMap, opEAA, depth);
        CPPUNIT_ASSERT(ancestorOpWithHighestIndex);
        CPPUNIT_ASSERT_EQUAL(opE->id(), ancestorOpWithHighestIndex->id());
        CPPUNIT_ASSERT_EQUAL(3, depth);

        ancestorOpWithHighestIndex =
                _syncPal->_operationsSorterWorker->getAncestorOpWithHighestIndex(opIdToIndexMap, opEA, depth);
        CPPUNIT_ASSERT(ancestorOpWithHighestIndex);
        CPPUNIT_ASSERT_EQUAL(opE->id(), ancestorOpWithHighestIndex->id());
        CPPUNIT_ASSERT_EQUAL(2, depth);

        ancestorOpWithHighestIndex = _syncPal->_operationsSorterWorker->getAncestorOpWithHighestIndex(opIdToIndexMap, opE, depth);
        CPPUNIT_ASSERT(!ancestorOpWithHighestIndex);
        CPPUNIT_ASSERT_EQUAL(1, depth);

        _syncPal->_operationsSorterWorker->fixCreateBeforeCreate();

        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opEA));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opEB));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opEA, opEAA));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opEA, opEAB));
    }

    _syncPal->syncOps()->clear();
    {
        // Case : EAA EAB E EA EB
        (void) _syncPal->syncOps()->pushOp(opEAA);
        (void) _syncPal->syncOps()->pushOp(opEAB);
        (void) _syncPal->syncOps()->pushOp(opE);
        (void) _syncPal->syncOps()->pushOp(opEA);
        (void) _syncPal->syncOps()->pushOp(opEB);

        _syncPal->_operationsSorterWorker->fixCreateBeforeCreate();

        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opEA));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opEB));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opEA, opEAA));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opEA, opEAB));
    }

    _syncPal->syncOps()->clear();
    {
        // Case : EA EAA EAB E EB
        (void) _syncPal->syncOps()->pushOp(opEA);
        (void) _syncPal->syncOps()->pushOp(opEAA);
        (void) _syncPal->syncOps()->pushOp(opEAB);
        (void) _syncPal->syncOps()->pushOp(opE);
        (void) _syncPal->syncOps()->pushOp(opEB);

        _syncPal->_operationsSorterWorker->fixCreateBeforeCreate();

        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opEA));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opEB));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opEA, opEAA));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opEA, opEAB));
    }

    _syncPal->syncOps()->clear();
    {
        // Case : E EA EB EAA EAB
        (void) _syncPal->syncOps()->pushOp(opE);
        (void) _syncPal->syncOps()->pushOp(opEA);
        (void) _syncPal->syncOps()->pushOp(opEB);
        (void) _syncPal->syncOps()->pushOp(opEAA);
        (void) _syncPal->syncOps()->pushOp(opEAB);

        _syncPal->_operationsSorterWorker->fixCreateBeforeCreate();

        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opEA));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opEB));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opEA, opEAA));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opEA, opEAB));
    }
}

// create before create, e.g. user creates directory "X" and then creates an object inside it.
void TestOperationSorterWorker::testFixCreateBeforeCreateComplexOrdering() {
    /* Insert branch
        .
        ├── A
             └── B
             └── C
                 └── D
                     ├── E
                     └── F
    */
    const auto nodeA = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "A", "");
    const auto opA = generateSyncOperation(OperationType::Create, nodeA);
    const auto nodeB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "B", nodeA);
    const auto opB = generateSyncOperation(OperationType::Create, nodeB);
    const auto nodeC = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "C", nodeB);
    const auto opC = generateSyncOperation(OperationType::Create, nodeC);
    const auto nodeD = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "D", nodeC);
    const auto opD = generateSyncOperation(OperationType::Create, nodeD);
    const auto nodeE = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "E", nodeD);
    const auto opE = generateSyncOperation(OperationType::Create, nodeE);
    const auto nodeF = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "F", nodeD);
    const auto opF = generateSyncOperation(OperationType::Create, nodeF);

    _syncPal->syncOps()->clear();
    {
        // Initial ordering: A/B, A/B/C/D, A/B/C/D/E, A/B/C/D/F, A, A/B/C
        (void) _syncPal->syncOps()->pushOp(opB);
        (void) _syncPal->syncOps()->pushOp(opD);
        (void) _syncPal->syncOps()->pushOp(opE);
        (void) _syncPal->syncOps()->pushOp(opA);
        (void) _syncPal->syncOps()->pushOp(opC);

        _syncPal->_operationsSorterWorker->fixCreateBeforeCreate();

        // Expected fixed re-ordering: A, A/B, A/B/C, A/B/C/D, A/B/C/D/E, A/B/C/D/F
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opA, opB));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opB, opC));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opC, opD));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opD, opE));
        CPPUNIT_ASSERT(isFirstBeforeSecond(_syncPal->syncOps(), opE, opF));
    }
}

void TestOperationSorterWorker::testFixCreateBeforeCreateSameIdOnBothSide() {
    // Initial remote situation:
    // .
    // ├── A (a)
    // │   └── AA (aa)
    // │       └── AAA (aaa)
    const auto nodeA =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("A"), NodeType::Directory, OperationType::Create, "a",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultDirSize);
    CPPUNIT_ASSERT(nodeA->moveTo(_syncPal->updateTree(ReplicaSide::Remote)->rootNode()));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(nodeA);
    const auto opA = generateSyncOperation(OperationType::Create, nodeA);

    const auto nodeAA =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("AA"), NodeType::Directory, OperationType::Create, "aa",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultDirSize);
    CPPUNIT_ASSERT(nodeAA->moveTo(nodeA));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(nodeAA);
    const auto opAA = generateSyncOperation(OperationType::Create, nodeAA);

    const auto nodeAAA =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Remote, Str("AAA"), NodeType::File, OperationType::Create, "aaa",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultDirSize);
    CPPUNIT_ASSERT(nodeAAA->moveTo(nodeAA));
    _syncPal->updateTree(ReplicaSide::Remote)->insertNode(nodeAAA);
    const auto opAAA = generateSyncOperation(OperationType::Create, nodeAAA);

    // Initial local situation :
    // .
    // └── B (b)
    //     └── BA (aa)
    const auto nodeB =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("B"), NodeType::Directory, OperationType::Create, "b",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultDirSize);
    CPPUNIT_ASSERT(nodeB->moveTo(_syncPal->updateTree(ReplicaSide::Local)->rootNode()));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(nodeB);
    const auto opB = generateSyncOperation(OperationType::Create, nodeB);

    const auto nodeBA =
            std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("BA"), NodeType::File, OperationType::Create, "aa",
                                   testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultDirSize);
    CPPUNIT_ASSERT(nodeBA->moveTo(nodeB));
    _syncPal->updateTree(ReplicaSide::Local)->insertNode(nodeBA);
    const auto opBA = generateSyncOperation(OperationType::Create, nodeBA);

    _syncPal->syncOps()->clear();

    (void) _syncPal->syncOps()->pushOp(opA);
    (void) _syncPal->syncOps()->pushOp(opAA);
    (void) _syncPal->syncOps()->pushOp(opAAA);
    (void) _syncPal->syncOps()->pushOp(opB);
    (void) _syncPal->syncOps()->pushOp(opBA);

    _syncPal->_operationsSorterWorker->fixCreateBeforeCreate();

    CPPUNIT_ASSERT(!_syncPal->_operationsSorterWorker->hasOrderChanged());
}

// move before change (edit), e.g. user moves an object "a" to "b" and then edit it.
void TestOperationSorterWorker::testFixMoveBeforeChange() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Edit);

    // Move A/AA/AAA to AAA
    const auto nodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", {});
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeAAA);

    // Edit AAA
    (void) _testSituationGenerator.editNode(ReplicaSide::Local, *nodeAAA->id());
    const auto editOp = generateSyncOperation(OperationType::Edit, nodeAAA);

    (void) _syncPal->syncOps()->pushOp(editOp);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeChange();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{editOp->id(), 0}, {moveOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[editOp->id()], mapIndex[moveOp->id()]);
}

// move before change (edit), e.g. user moves an object "x" to "y" and edit "x/a" on the other side
void TestOperationSorterWorker::testFixMoveBeforeChange2() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Edit);

    // Move A/AA to AA
    const auto nodeAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aa", {});
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeAA);

    // Edit A/AA/AAA
    const auto nodeAAA = _testSituationGenerator.editNode(ReplicaSide::Remote, "aaa");
    const auto editOp = generateSyncOperation(OperationType::Edit, nodeAAA);

    (void) _syncPal->syncOps()->pushOp(editOp);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeChange();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{editOp->id(), 0}, {moveOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[editOp->id()], mapIndex[moveOp->id()]);
}

// move before change (edit), e.g. user moves an object "x" to "y" and edit "x/a" on the same side
void TestOperationSorterWorker::testFixMoveBeforeChange3() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Edit);

    // Move A/AA to AA
    const auto nodeAA = _testSituationGenerator.moveNode(ReplicaSide::Remote, "aa", {});
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeAA);

    // Edit A/AA/AAA
    const auto nodeAAA = _testSituationGenerator.editNode(ReplicaSide::Remote, "aaa");
    const auto editOp = generateSyncOperation(OperationType::Edit, nodeAAA);

    (void) _syncPal->syncOps()->pushOp(editOp);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    (void) _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeChange();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{editOp->id(), 0}, {moveOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[editOp->id()], mapIndex[moveOp->id()]);
}

// move before change (create), e.g. user moves an object "x" to "y" and creates a new file inside "x" on the same side
void TestOperationSorterWorker::testFixMoveBeforeChangeInsideMovedFolder() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Create);

    // Move A/AA to AA
    const auto nodeAA = _testSituationGenerator.moveNode(ReplicaSide::Remote, "aa", {});
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeAA);

    // Create A/AA/AA2 inside the moved folder
    const auto nodeAA2 = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::File, "aa2", "aa");
    const auto createOp = generateSyncOperation(OperationType::Create, nodeAA2);

    (void) _syncPal->syncOps()->pushOp(createOp);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeChange();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{createOp->id(), 0}, {moveOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[createOp->id()], mapIndex[moveOp->id()]);
}

// move before change (edit) with nested moves, e.g. user renames "A" and "A/AA", and edits "A/AA/AAA": the edit must be ordered
// after both moves, not only after the move of its closest moved ancestor.
void TestOperationSorterWorker::testFixMoveBeforeChangeNestedMoves() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Edit);

    // Rename A/AA to A/AA2
    const auto nodeAA = _testSituationGenerator.renameNode(ReplicaSide::Remote, "aa", Str("AA2"));
    const auto moveAAOp = generateSyncOperation(OperationType::Move, nodeAA);

    // Rename A to A2
    const auto nodeA = _testSituationGenerator.renameNode(ReplicaSide::Remote, "a", Str("A2"));
    const auto moveAOp = generateSyncOperation(OperationType::Move, nodeA);

    // Edit A/AA/AAA
    const auto nodeAAA = _testSituationGenerator.editNode(ReplicaSide::Remote, "aaa");
    const auto editOp = generateSyncOperation(OperationType::Edit, nodeAAA);

    // The edit is already after the move of its closest moved ancestor, but before the move of "A".
    (void) _syncPal->syncOps()->pushOp(moveAAOp);
    (void) _syncPal->syncOps()->pushOp(editOp);
    (void) _syncPal->syncOps()->pushOp(moveAOp);

    (void) _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeChange();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{editOp->id(), 0}, {moveAOp->id(), 0}, {moveAAOp->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[editOp->id()], mapIndex[moveAOp->id()]);
    CPPUNIT_ASSERT_LESS(mapIndex[editOp->id()], mapIndex[moveAAOp->id()]);
}

// move before move (parent-child flip), e.g. user moves directory "A/B" to "D", then moves directory "A" to "D/A" (parent-child
// relationships are now flipped).
void TestOperationSorterWorker::testFixMoveBeforeMoveParentChildFlip() {
    generateLotsOfDummySyncOperations(OperationType::Move, OperationType::Move, NodeType::Directory);

    // Move A/AA to E
    const auto nodeAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aa", {}, Str("E"));
    const auto moveOp1 = generateSyncOperation(OperationType::Move, nodeAA);

    // Move A to E
    const auto nodeA = _testSituationGenerator.moveNode(ReplicaSide::Local, "a", *nodeAA->id());
    const auto moveOp2 = generateSyncOperation(OperationType::Move, nodeA);

    (void) _syncPal->syncOps()->pushOp(moveOp2);
    (void) _syncPal->syncOps()->pushOp(moveOp1);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeMoveHierarchyFlip();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    std::unordered_map<UniqueId, uint32_t> mapIndex = {{moveOp2->id(), 0}, {moveOp1->id(), 0}};
    findIndexesInOpList(mapIndex);
    CPPUNIT_ASSERT_LESS(mapIndex[moveOp2->id()], mapIndex[moveOp1->id()]);
}

// move before move (parent-child flip), but it is not the direct parent that is moved
void TestOperationSorterWorker::testFixMoveBeforeMoveParentChildFlip2() {
    // Move A/AA/AAB to AAB
    const auto nodeAAB = _testSituationGenerator.moveNode(ReplicaSide::Local, "aab", {});
    const auto moveOp1 = generateSyncOperation(OperationType::Move, nodeAAB);

    // Move A to AAB/A
    const auto nodeA = _testSituationGenerator.moveNode(ReplicaSide::Local, "a", *nodeAAB->id());
    const auto moveOp2 = generateSyncOperation(OperationType::Move, nodeA);

    (void) _syncPal->syncOps()->pushOp(moveOp2);
    (void) _syncPal->syncOps()->pushOp(moveOp1);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeMoveHierarchyFlip();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    CPPUNIT_ASSERT_EQUAL(moveOp1->id(), _syncPal->syncOps()->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(moveOp2->id(), _syncPal->syncOps()->opSortedList().back());
}

void TestOperationSorterWorker::testFixMoveBeforeMoveParentChildFlip3() {
    // Move A/AA/AAB to AAB
    const auto nodeAAB = _testSituationGenerator.moveNode(ReplicaSide::Local, "aab", {});
    const auto moveOp1 = generateSyncOperation(OperationType::Move, nodeAAB);

    // Move A/AA to AAB/AA
    const auto nodeAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aa", *nodeAAB->id());
    const auto moveOp2 = generateSyncOperation(OperationType::Move, nodeAA);

    // Move A to AA/A
    const auto nodeA = _testSituationGenerator.moveNode(ReplicaSide::Local, "a", *nodeAA->id());
    const auto moveOp3 = generateSyncOperation(OperationType::Move, nodeA);

    (void) _syncPal->syncOps()->pushOp(moveOp3);
    (void) _syncPal->syncOps()->pushOp(moveOp2);
    (void) _syncPal->syncOps()->pushOp(moveOp1);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeMoveHierarchyFlip();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    CPPUNIT_ASSERT_EQUAL(moveOp1->id(), _syncPal->syncOps()->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(moveOp3->id(), _syncPal->syncOps()->opSortedList().back());
}

void TestOperationSorterWorker::testCheckAllMethods() {
    // Generate a MoveBeforeCreate situation ...
    // Move A to B/A
    const auto nodeA = _testSituationGenerator.moveNode(ReplicaSide::Local, "a", "b");
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeA);

    // Create A
    const auto nodeA2 = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "a2", "");
    nodeA2->setName(Str("A"));
    const auto createOp = generateSyncOperation(OperationType::Create, nodeA2);

    (void) _syncPal->syncOps()->pushOp(createOp);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    // ... but apply all sorter methods
    (void) _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixDeleteBeforeMove();
    _syncPal->_operationsSorterWorker->fixMoveBeforeCreate();
    _syncPal->_operationsSorterWorker->fixMoveBeforeDelete();
    _syncPal->_operationsSorterWorker->fixCreateBeforeMove();
    _syncPal->_operationsSorterWorker->fixDeleteBeforeCreate();
    _syncPal->_operationsSorterWorker->fixMoveBeforeMoveOccupied();
    _syncPal->_operationsSorterWorker->fixCreateBeforeCreate();
    _syncPal->_operationsSorterWorker->fixMoveBeforeChange();
    _syncPal->_operationsSorterWorker->fixMoveBeforeMoveHierarchyFlip();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    CPPUNIT_ASSERT_EQUAL(moveOp->id(), _syncPal->syncOps()->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(createOp->id(), _syncPal->syncOps()->opSortedList().back());
}

void TestOperationSorterWorker::testDifferentEncodings() {
    // Generate a MoveBeforeCreate situation but with different encodings
    _testSituationGenerator.addItem(NodeType::File, "nfc", "");
    const auto nodeNfc = _testSituationGenerator.getNode(ReplicaSide::Local, "nfc");
    nodeNfc->setName(testhelpers::makeNfcSyncName()); // Rename node to "ééé" (NFC encoded)

    // Move "ééé" to B/"ééé"
    (void) _testSituationGenerator.moveNode(ReplicaSide::Local, nodeNfc->id().value(), "b");
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeNfc);

    // Create "ééé" but NFD encoded
    const auto nodeNfd = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "nfd", "");
    nodeNfd->setName(testhelpers::makeNfdSyncName());
    const auto createOp = generateSyncOperation(OperationType::Create, nodeNfd);

    (void) _syncPal->syncOps()->pushOp(createOp);
    (void) _syncPal->syncOps()->pushOp(moveOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->fixMoveBeforeCreate();

    CPPUNIT_ASSERT_EQUAL(true, _syncPal->_operationsSorterWorker->hasOrderChanged());
    CPPUNIT_ASSERT_EQUAL(moveOp->id(), _syncPal->syncOps()->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(createOp->id(), _syncPal->syncOps()->opSortedList().back());
}

void TestOperationSorterWorker::testFixImpossibleFirstMoveOp() {
    // Initial situation
    // .
    // ├── A(a)
    // │   └── AA(aa)
    // │       ├── AAA(aaa)
    // │       └── AAB(aab)
    // ├── B(b)
    // └── C(c)

    // Final situation local
    // .
    // ├── A(a)
    // │   └── AA(aa)
    // │       └── AAA(aaa)
    // ├── B(aab)
    // │   └── B*(b)
    // └── C(c)

    // Move B to A/AA/AAB/B*
    const auto lNodeB = _testSituationGenerator.moveNode(ReplicaSide::Local, "b", "aab", Str("B*"));
    const auto lMoveOpB = generateSyncOperation(OperationType::Move, lNodeB);

    // Move A/AA/AAB to B
    const auto lNodeAAB = _testSituationGenerator.moveNode(ReplicaSide::Local, "aab", {}, Str("B"));
    const auto lMoveOpAAB = generateSyncOperation(OperationType::Move, lNodeAAB);

    // Final situation remote
    // .
    // ├── B(b)
    // │   └── A*(a)
    // │       └── AA(aa)
    // │           ├── AAA*(aaa)
    // │           └── AAB(aab)
    // └── C*(c)

    // Move A to B/A*
    const auto rNodeA = _testSituationGenerator.moveNode(ReplicaSide::Remote, "a", "b", Str("A*"));
    const auto rMoveOpA = generateSyncOperation(OperationType::Move, rNodeA);

    // Rename C to C*
    const auto rNodeC = _testSituationGenerator.renameNode(ReplicaSide::Remote, "c", Str("C*"));
    const auto rMoveOpC = generateSyncOperation(OperationType::Move, rNodeC);

    // Rename A/AA/AAA to A/AA/AAA*
    const auto rNodeAAA = _testSituationGenerator.renameNode(ReplicaSide::Remote, "aaa", Str("AAA*"));
    const auto rMoveOpAAA = generateSyncOperation(OperationType::Move, rNodeAAA);

    _syncPal->syncOps()->setOpList({lMoveOpB, lMoveOpAAB, rMoveOpC, rMoveOpA, rMoveOpAAA});
    SyncOperationList reshuffledOps;
    CPPUNIT_ASSERT(_syncPal->_operationsSorterWorker->fixImpossibleFirstMoveOp(reshuffledOps));
    CPPUNIT_ASSERT(reshuffledOps._opSortedList.size() == 2);
    CPPUNIT_ASSERT(reshuffledOps._opSortedList.back() == rMoveOpA->id());
}

void TestOperationSorterWorker::testFindCompleteCycles() {
    const auto nodeA = _testSituationGenerator.renameNode(ReplicaSide::Local, "a", Str("A*"));
    const auto opA = generateSyncOperation(OperationType::Move, nodeA);

    const auto nodeB = _testSituationGenerator.renameNode(ReplicaSide::Local, "b", Str("B*"));
    const auto opB = generateSyncOperation(OperationType::Move, nodeB);

    const auto nodeC = _testSituationGenerator.renameNode(ReplicaSide::Local, "c", Str("C*"));
    const auto opC = generateSyncOperation(OperationType::Move, nodeC);

    const auto nodeD = _testSituationGenerator.renameNode(ReplicaSide::Local, "d", Str("D*"));
    const auto opD = generateSyncOperation(OperationType::Move, nodeD);

    const auto nodeAA = _testSituationGenerator.renameNode(ReplicaSide::Local, "aa", Str("AA*"));
    const auto opAA = generateSyncOperation(OperationType::Move, nodeAA);

    const auto nodeAAA = _testSituationGenerator.renameNode(ReplicaSide::Local, "aaa", Str("AAA*"));
    const auto opAAA = generateSyncOperation(OperationType::Move, nodeAAA);

    {
        // No cycle
        _syncPal->_operationsSorterWorker->_reorderings = {{opA, opB}, {opB, opC}, {opC, opD}};
        CycleFinder cycleFinder(_syncPal->_operationsSorterWorker->_reorderings);
        cycleFinder.findCompleteCycle();

        CPPUNIT_ASSERT_EQUAL(false, cycleFinder.hasCompleteCycle());
        CPPUNIT_ASSERT_EQUAL(0, static_cast<int>(cycleFinder.completeCycle().opSortedList().size()));
    }

    {
        // A cycle, the order in which reorderings are found follow the order of the operations in the cycle
        _syncPal->_operationsSorterWorker->_reorderings = {{opA, opB}, {opB, opC}, {opC, opD}, {opD, opA}};
        CycleFinder cycleFinder(_syncPal->_operationsSorterWorker->_reorderings);
        cycleFinder.findCompleteCycle();

        CPPUNIT_ASSERT_EQUAL(true, cycleFinder.hasCompleteCycle());
        CPPUNIT_ASSERT_EQUAL(4, static_cast<int>(cycleFinder.completeCycle().opSortedList().size()));
        const std::vector expectedOpIdsInCycle = {opA->id(), opB->id(), opC->id(), opD->id()};
        for (size_t i = 0; const auto &id: cycleFinder.completeCycle().opSortedList()) {
            CPPUNIT_ASSERT_EQUAL(expectedOpIdsInCycle[i++], id);
        }
    }

    {
        // A cycle, the order in which reorderings are found follow the order of the operations in the cycle but with other
        // operations that are not in the cycle chain.
        _syncPal->_operationsSorterWorker->_reorderings = {{opA, opB},   {opB, opAA},  {opB, opAAA}, {opB, opC},
                                                           {opC, opAA},  {opC, opAAA}, {opC, opD},   {opD, opAA},
                                                           {opA, opAAA}, {opD, opA},   {opA, opAA},  {opA, opAAA}};
        CycleFinder cycleFinder(_syncPal->_operationsSorterWorker->_reorderings);
        cycleFinder.findCompleteCycle();

        CPPUNIT_ASSERT_EQUAL(true, cycleFinder.hasCompleteCycle());
        CPPUNIT_ASSERT_EQUAL(4, static_cast<int>(cycleFinder.completeCycle().opSortedList().size()));
        const std::vector expectedOpIdsInCycle = {opA->id(), opB->id(), opC->id(), opD->id()};
        for (size_t i = 0; const auto &id: cycleFinder.completeCycle().opSortedList()) {
            CPPUNIT_ASSERT_EQUAL(expectedOpIdsInCycle[i++], id);
        }
    }

    {
        // Cycle, the order in which reorderings are found DO NOT follow the order of the operations in the cycle.
        _syncPal->_operationsSorterWorker->_reorderings = {{opB, opC}, {opD, opA}, {opA, opB}, {opC, opD}};
        CycleFinder cycleFinder(_syncPal->_operationsSorterWorker->_reorderings);
        cycleFinder.findCompleteCycle();

        CPPUNIT_ASSERT_EQUAL(true, cycleFinder.hasCompleteCycle());
        CPPUNIT_ASSERT_EQUAL(4, static_cast<int>(cycleFinder.completeCycle().opSortedList().size()));
        const std::vector expectedOpIdsInCycle = {opB->id(), opC->id(), opD->id(), opA->id()};
        for (size_t i = 0; const auto &id: cycleFinder.completeCycle().opSortedList()) {
            CPPUNIT_ASSERT_EQUAL(expectedOpIdsInCycle[i++], id);
        }
    }

    {
        // Cycle, the order in which reorderings are found DO NOT follow the order of the operations in the cycle and with
        // other operations that are not in the cycle chain.
        _syncPal->_operationsSorterWorker->_reorderings = {{opB, opC},   {opD, opA}, {opA, opAA},
                                                           {opA, opAAA}, {opA, opB}, {opC, opD}};
        CycleFinder cycleFinder(_syncPal->_operationsSorterWorker->_reorderings);
        cycleFinder.findCompleteCycle();

        CPPUNIT_ASSERT_EQUAL(true, cycleFinder.hasCompleteCycle());
        CPPUNIT_ASSERT_EQUAL(4, static_cast<int>(cycleFinder.completeCycle().opSortedList().size()));
        const std::vector expectedOpIdsInCycle = {opB->id(), opC->id(), opD->id(), opA->id()};
        for (size_t i = 0; const auto &id: cycleFinder.completeCycle().opSortedList()) {
            CPPUNIT_ASSERT_EQUAL(expectedOpIdsInCycle[i++], id);
        }
    }

    {
        // A cycle hidden within a chain
        _syncPal->_operationsSorterWorker->_reorderings = {{opB, opA}, {opA, opC}, {opC, opA}};
        CycleFinder cycleFinder(_syncPal->_operationsSorterWorker->_reorderings);
        cycleFinder.findCompleteCycle();

        CPPUNIT_ASSERT_EQUAL(true, cycleFinder.hasCompleteCycle());
        CPPUNIT_ASSERT_EQUAL(2, static_cast<int>(cycleFinder.completeCycle().opSortedList().size()));
        const std::vector expectedOpIdsInCycle = {opA->id(), opC->id()};
        for (size_t i = 0; const auto &id: cycleFinder.completeCycle().opSortedList()) {
            CPPUNIT_ASSERT_EQUAL(expectedOpIdsInCycle[i++], id);
        }
    }

    {
        // 2 cycles
        _syncPal->_operationsSorterWorker->_reorderings = {{opA, opB}, {opB, opA}, {opB, opC}, {opC, opD}, {opD, opA}};
        CycleFinder cycleFinder(_syncPal->_operationsSorterWorker->_reorderings);
        cycleFinder.findCompleteCycle();

        CPPUNIT_ASSERT_EQUAL(true, cycleFinder.hasCompleteCycle());
        CPPUNIT_ASSERT_EQUAL(2, static_cast<int>(cycleFinder.completeCycle().opSortedList().size()));
        const std::vector expectedOpIdsInCycle = {opA->id(), opB->id()};
        for (size_t i = 0; const auto &id: cycleFinder.completeCycle().opSortedList()) {
            CPPUNIT_ASSERT_EQUAL(expectedOpIdsInCycle[i++], id);
        }
    }
}

void TestOperationSorterWorker::testBreakCycle() {
    // Initial situation
    // .
    // └── A(a)

    // Final situation
    // .
    // └── A(a2)
    //     └── A*(a)

    // Create a new node A(a2)
    const auto nodeA2 = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "a_new", "");
    nodeA2->setName(Str("A"));
    const auto createOp = generateSyncOperation(OperationType::Create, nodeA2);

    // Move A(a) to A(a2)/A*(a)
    const auto nodeA = _testSituationGenerator.moveNode(ReplicaSide::Local, "a", *nodeA2->id(), Str("A*"));
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeA);

    SyncOperationList cycle;
    (void) cycle.pushOp(createOp);
    (void) cycle.pushOp(moveOp);

    const auto breakCycleOp = std::make_shared<SyncOperation>();
    (void) _syncPal->_operationsSorterWorker->breakCycle(cycle, breakCycleOp);

    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, breakCycleOp->targetSide());
    CPPUNIT_ASSERT_EQUAL(nodeA, breakCycleOp->affectedNode());
    const auto correspondingNodeA = _testSituationGenerator.getNode(ReplicaSide::Remote, "a");
    CPPUNIT_ASSERT_EQUAL(correspondingNodeA, breakCycleOp->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(true, breakCycleOp->isBreakingCycleOp());
    CPPUNIT_ASSERT(!breakCycleOp->newName().empty());
    CPPUNIT_ASSERT(breakCycleOp->newParentNode());
}

void TestOperationSorterWorker::testBreakCycle2() {
    // Initial situation
    // .
    // └── A(a)
    //     └── AA(aa)

    // Final situation
    // .
    // └── A(aa)

    // Move A(a)/AA(aa) to A(aa)
    const auto nodeAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aa", {}, Str("A"));
    const auto moveOp = generateSyncOperation(OperationType::Move, nodeAA);

    // Delete A(a)
    const auto nodeA = _testSituationGenerator.deleteNode(ReplicaSide::Local, "a");
    const auto deleteOp = generateSyncOperation(OperationType::Delete, nodeA);

    SyncOperationList cycle;
    (void) cycle.pushOp(deleteOp);
    (void) cycle.pushOp(moveOp);

    const auto breakCycleOp = std::make_shared<SyncOperation>();
    (void) _syncPal->_operationsSorterWorker->breakCycle(cycle, breakCycleOp);

    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, breakCycleOp->targetSide());
    CPPUNIT_ASSERT_EQUAL(nodeA, breakCycleOp->affectedNode());
    const auto correspondingNodeA = _testSituationGenerator.getNode(ReplicaSide::Remote, "a");
    CPPUNIT_ASSERT_EQUAL(correspondingNodeA, breakCycleOp->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(true, breakCycleOp->isBreakingCycleOp());
    CPPUNIT_ASSERT(!breakCycleOp->newName().empty());
    CPPUNIT_ASSERT(breakCycleOp->newParentNode());
}

void TestOperationSorterWorker::testSwapNames() {
    // Initial situation
    // .
    // └── A(a)
    // └── B(b)

    // Final situation
    // .
    // └── A(b)
    //     └── AA(a)
    // └── B(e)

    // Move A(a) to B(b)/AA(a)
    const auto nodeA = _testSituationGenerator.moveNode(ReplicaSide::Local, "a", "b", Str("AA"));
    const auto moveOp1 = generateSyncOperation(OperationType::Move, nodeA);

    // Rename B(b) to A(b)
    const auto nodeB = _testSituationGenerator.moveNode(ReplicaSide::Local, "b", {}, Str("A"));
    const auto moveOp2 = generateSyncOperation(OperationType::Move, nodeB);

    // Create B(e)
    const auto nodeC = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "e", "");
    nodeC->setName(Str("B"));
    const auto createOp = generateSyncOperation(OperationType::Create, nodeC);

    (void) _syncPal->syncOps()->pushOp(moveOp1);
    (void) _syncPal->syncOps()->pushOp(moveOp2);
    (void) _syncPal->syncOps()->pushOp(createOp);

    _syncPal->_operationsSorterWorker->_filter.filterOperations();
    _syncPal->_operationsSorterWorker->sortOperations();

    std::vector<UniqueId> ops = {std::begin(_syncPal->syncOps()->opSortedList()), std::end(_syncPal->syncOps()->opSortedList())};
    CPPUNIT_ASSERT_EQUAL(moveOp1->id(), ops[0]);
    CPPUNIT_ASSERT_EQUAL(moveOp2->id(), ops[1]);
    CPPUNIT_ASSERT_EQUAL(createOp->id(), ops[2]);
}

void TestOperationSorterWorker::testExtractOpsByType() {
    const auto dummyNode = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "dummy", "", false);
    {
        const auto op1 = generateSyncOperation(OperationType::Create, dummyNode);
        const auto op2 = generateSyncOperation(OperationType::Delete, dummyNode);
        const auto [createOp, deleteOp] =
                _syncPal->_operationsSorterWorker->extractOpsByType(OperationType::Create, OperationType::Delete, op1, op2);
        CPPUNIT_ASSERT_EQUAL(OperationType::Create, createOp->type());
        CPPUNIT_ASSERT_EQUAL(OperationType::Delete, deleteOp->type());
        CPPUNIT_ASSERT(createOp != deleteOp);
    }
    {
        const auto op1 = generateSyncOperation(OperationType::Move, dummyNode);
        const auto op2 = generateSyncOperation(OperationType::Move, dummyNode);
        const auto [moveOp1, moveOp2] =
                _syncPal->_operationsSorterWorker->extractOpsByType(OperationType::Move, OperationType::Move, op1, op2);
        CPPUNIT_ASSERT_EQUAL(OperationType::Move, moveOp1->type());
        CPPUNIT_ASSERT_EQUAL(OperationType::Move, moveOp2->type());
        CPPUNIT_ASSERT(moveOp1 != moveOp2);
    }
}

SyncOpPtr TestOperationSorterWorker::generateSyncOperation(const OperationType opType,
                                                           const std::shared_ptr<Node> affectedNode) const {
    const auto op = std::make_shared<SyncOperation>();
    op->setType(opType);
    op->setAffectedNode(affectedNode);
    const auto targetSide = otherSide(affectedNode->side());
    if (opType != OperationType::Create) {
        op->setCorrespondingNode(_testSituationGenerator.getNode(targetSide, *affectedNode->id()));
    }
    op->setNewName(affectedNode->name());
    op->setTargetSide(targetSide);
    op->setNewParentNode(affectedNode->parentNode());
    return op;
}

void TestOperationSorterWorker::generateLotsOfDummySyncOperations(const OperationType opType1,
                                                                  const OperationType opType2 /*= OperationType::None*/,
                                                                  const NodeType nodeType /*= NodeType::File*/) const {
    const auto dummyNode = _testSituationGenerator.createNode(ReplicaSide::Local, nodeType, "z", "", false);
    dummyNode->setMoveOriginInfos({"/Y", "1"});
    for (const auto type: {opType1, opType2}) {
        if (type != OperationType::None) {
            // Generate dummy operations
            for (uint32_t i = 0; i < 100; i++) {
                (void) _syncPal->syncOps()->pushOp(generateSyncOperation(type, dummyNode));
            }
        }
    }
}

void TestOperationSorterWorker::findIndexesInOpList(std::unordered_map<UniqueId, uint32_t> &mapIndex) const {
    uint32_t index = 0;
    uint32_t counter = 0;
    for (auto &id: _syncPal->syncOps()->opSortedList()) {
        if (mapIndex.contains(id)) {
            mapIndex[id] = index;
            counter++;
        }
        if (counter >= mapIndex.size()) {
            break;
        }
        ++index;
    }
}

} // namespace KDC
