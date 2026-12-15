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

#include "testconflictresolverworker.h"
#include "reconciliation/platform_inconsistency_checker/platforminconsistencycheckerutility.h"
#include "update_detection/file_system_observer/filesystemobserverworker.h"
#include "mocks/libcommonserver/db/mockdb.h"
#include "mocks/libsyncengine/vfs/mockvfs.h"

#include "test_utility/testhelpers.h"

#include <algorithm>
#include <memory>
#include <vector>

namespace KDC {

void TestConflictResolverWorker::setUp() {
    TestBase::start();

    // Insert user, account, drive & sync into the parameters DB, so that the workers operate on a real sync whose root
    // folder (the temporary directory) exists and can be validated.
    const std::string localPathStr = _localTempDir.path().string();

    bool alreadyExists = false;
    (void) ParmsDb::instance(MockDb::makeDbName(alreadyExists), KDRIVE_VERSION_STRING, true, true);

    const UserId userId = 12321;
    User user(1, userId, "keychainKey");
    (void) ParmsDb::instance()->insertUser(user);

    Account account(1, 54321, user.dbId(), "account1");
    (void) ParmsDb::instance()->insertAccount(account);

    Drive drive(1, 98765, account.dbId(), std::string(), 0, std::string());
    (void) ParmsDb::instance()->insertDrive(drive);

    Sync sync(1, drive.dbId(), localPathStr, "", std::string());
    const SyncPath syncDbPath = MockDb::makeDbName(userId, 54321, 98765, sync.dbId());
    (void) IoHelper::deleteItem(syncDbPath);
    sync.setDbPath(syncDbPath);
    (void) ParmsDb::instance()->insertSync(sync);

    // Create SyncPal
    _mockVfs = std::make_shared<MockVfs<VfsOff>>(VfsSetupParams(Log::instance()->getLogger()));
    _syncPal = std::make_shared<SyncPal>(_mockVfs, sync.dbId(), KDRIVE_VERSION_STRING);
    _syncPal->syncDb()->setAutoDelete(true);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers();

    _syncPal->_conflictResolverWorker = std::make_shared<ConflictResolverWorker>(_syncPal, "Conflict Resolver", "CORE");

    // Initial state:
    // .
    // └── A
    //     ├── AA
    //     │   └── AAA
    //     └── AB
    _testSituationGenerator.setSyncpal(_syncPal);
    _testSituationGenerator.generateInitialSituation(R"({"a":{"aa":{"aaa":1},"ab":{}}})");
}

void TestConflictResolverWorker::tearDown() {
    ParmsDb::instance()->close();
    ParmsDb::reset();
    if (_syncPal && _syncPal->syncDb()) {
        _syncPal->syncDb()->close();
    }
    TestBase::stop();
}

void TestConflictResolverWorker::testCreateCreate() {
    // Simulate file creation on both replica
    const auto lNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aab", "aa");
    const auto rNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::File, "aab", "aa");

    const Conflict conflict(lNodeAAB, rNodeAAB, ConflictType::CreateCreate);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT(!op->newName().empty());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
}

void TestConflictResolverWorker::testEditEdit() {
    // Simulate edit conflict of file A/AA/AAA on both replica
    const auto lNodeAAA = _testSituationGenerator.editNode(ReplicaSide::Local, "aaa");
    const auto rNodeAAA = _testSituationGenerator.editNode(ReplicaSide::Remote, "aaa");

    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::EditEdit);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT(!op->newName().empty());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT(op->affectedNode()->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().parentNodeId() != defaultInvalidNodeId);
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().path() != defaultInvalidPath);
}


void TestConflictResolverWorker::testOmitEditEdit() {
    // Simulate edit conflict of file A/AA/AAA on both replica
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    const auto rNodeAAA = _testSituationGenerator.editNode(ReplicaSide::Remote, "aaa");
    lNodeAAA->setCreatedAt(testhelpers::defaultTime + 1); // Editing only the creation time is considered an omit edit.
    lNodeAAA->setChangeEvents(OperationType::Edit);
    rNodeAAA->setChangeEvents(OperationType::Edit);

    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::EditEdit);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Edit, op->type());
    CPPUNIT_ASSERT(op->omit());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->affectedNode());
    CPPUNIT_ASSERT_EQUAL(rNodeAAA, op->correspondingNode());
}

void TestConflictResolverWorker::testMoveCreate1() {
    // Simulate create file A/AB/ABA on local replica
    const auto lNodeABA = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aba", "ab");

    // Simulate move of file A/AA/AAA to A/AB/ABA on remote replica
    const auto rNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Remote, "aaa", "ab", Str("ABA"));

    const Conflict conflict(lNodeABA, rNodeAAA, ConflictType::MoveCreate);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT(op->relativeDestinationPath().filename().string().find("conflict") != 0);
}

void TestConflictResolverWorker::testMoveCreate2() {
    // Simulate create file A/AB/ABA on remote replica
    const auto lNodeABA = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::File, "aba", "ab");

    // Simulate move of file A/AA/AAA to A/AB/ABA on local replica
    const auto rNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab", Str("ABA"));

    const Conflict conflict(rNodeAAA, lNodeABA, ConflictType::MoveCreate);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT_EQUAL(NodeId("l_aa"), op->newParentNode()->id().value());
}

void TestConflictResolverWorker::testMoveCreateDehydratedPlaceholder() {
    // Simulate move of A/AA/AAA to AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "");

    // Simulate create of AAA on remote replica
    const auto rNodeAAA2 = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::File, "aaa2", "");
    rNodeAAA2->setName(Str("AAA"));

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::off
    _syncPal->setVfsMode(VirtualFileMode::Mac);
    // Simulate a local dehydrate placeholder
    auto mockStatus = []([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        vfsStatus.isPlaceholder = true;
        vfsStatus.isHydrated = false;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    };
    _mockVfs->setMockStatus(mockStatus);

    const Conflict conflict(lNodeAAA, rNodeAAA2, ConflictType::MoveCreate);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    CPPUNIT_ASSERT_EQUAL(false, op->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->correspondingNode());
}

void TestConflictResolverWorker::testDehydratedPlaceholderStatusAccessError() {
    // Simulate edit of file A/AA/AAA on both replicas
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    lNodeAAA->setChangeEvents(OperationType::Edit);
    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    rNodeAAA->setChangeEvents(OperationType::Edit);

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::Off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    // Simulate an access error when retrieving the placeholder status of A/AA/AAA
    const auto aaaFileName = lNodeAAA->getPath().filename();
    _mockVfs->setMockStatus([&aaaFileName](const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        if (absolutePath.filename() == aaaFileName) {
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
        vfsStatus.isPlaceholder = false;
        vfsStatus.isHydrated = true;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    });

    uint32_t nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors]([[maybe_unused]] const Error &error) { ++nbErrors; });

    // The resolution of the other conflicts must not be impacted, here an EditEdit conflict on A/AA/AAB. Both conflicts
    // have the same type and A/AA/AAA sorts before A/AA/AAB, so the conflict on the inaccessible item is solved first and
    // the worker must keep solving the remaining conflicts afterwards.
    const auto lNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aab", "aa");
    const auto rNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::File, "aab", "aa");
    lNodeAAB->setChangeEvents(OperationType::Edit);
    rNodeAAB->setChangeEvents(OperationType::Edit);

    _syncPal->_conflictQueue->push(Conflict(lNodeAAA, rNodeAAA, ConflictType::EditEdit));
    _syncPal->_conflictQueue->push(Conflict(lNodeAAB, rNodeAAB, ConflictType::EditEdit));

    // The path must be captured before executing the worker, as the item is flagged to be removed from the update trees at
    // the end of the pass.
    const auto aaaPath = lNodeAAA->getPath();

    // The conflict on the inaccessible item must be the queue head, otherwise this test would not protect the continuation
    // of the conflict resolution after the failure.
    CPPUNIT_ASSERT_EQUAL(ConflictType::EditEdit, _syncPal->_conflictQueue->top().type());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, _syncPal->_conflictQueue->top().localNode());

    _syncPal->_conflictResolverWorker->execute();

    // The conflict on the inaccessible placeholder is reported as a per-item error, the item is temporarily blacklisted on
    // both replicas, and no operation is generated for it. The worker exits without error.
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, nbErrors);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->_conflictResolverWorker->exitCode());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(aaaPath, ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(aaaPath, ReplicaSide::Remote));
    // The item is flagged "to delete" but keeps its place in the update trees, so that the conflicts referencing its
    // ancestors keep seeing a consistent tree and can for example rescue its unsynced content.
    CPPUNIT_ASSERT(_syncPal->updateTree(ReplicaSide::Local)->exists(*lNodeAAA->id()));
    CPPUNIT_ASSERT(_syncPal->updateTree(ReplicaSide::Remote)->exists(*rNodeAAA->id()));

    // The other conflict has been resolved as usual.
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT(!op->newName().empty());
    CPPUNIT_ASSERT_EQUAL(lNodeAAB, op->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(rNodeAAB, op->affectedNode());
}

void TestConflictResolverWorker::testDehydratedPlaceholderAccessErrorOverlappingConflicts() {
    // The remote node AAA is referenced by two conflicts: a MoveCreate conflict on the inaccessible local node AAA and an
    // EditEdit conflict on the accessible local node AAB. Solving the first conflict blacklists the item: the second
    // conflict must be discarded instead of being solved on nodes that are being removed from the update trees.
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    const auto lNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aab", "aa");

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::Off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    // Simulate an access error when retrieving the placeholder status of A/AA/AAA
    const auto aaaFileName = lNodeAAA->getPath().filename();
    _mockVfs->setMockStatus([&aaaFileName](const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        if (absolutePath.filename() == aaaFileName) {
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
        vfsStatus.isPlaceholder = false;
        vfsStatus.isHydrated = true;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    });

    uint32_t nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors]([[maybe_unused]] const Error &error) { ++nbErrors; });

    _syncPal->_conflictQueue->push(Conflict(lNodeAAA, rNodeAAA, ConflictType::MoveCreate));
    _syncPal->_conflictQueue->push(Conflict(lNodeAAB, rNodeAAA, ConflictType::EditEdit));

    // The MoveCreate conflict references the inaccessible item and must be the queue head.
    CPPUNIT_ASSERT_EQUAL(ConflictType::MoveCreate, _syncPal->_conflictQueue->top().type());

    _syncPal->_conflictResolverWorker->execute();

    // The item is reported and blacklisted, the overlapping EditEdit conflict is discarded, and the worker exits without
    // error.
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, nbErrors);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->_conflictResolverWorker->exitCode());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(lNodeAAA->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(lNodeAAA->getPath(), ReplicaSide::Remote));
    CPPUNIT_ASSERT(_syncPal->conflictQueue()->empty());
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(0), _syncPal->_syncOps->size());
}

void TestConflictResolverWorker::testDehydratedPlaceholderAccessErrorAccessibleSibling() {
    // The remote node AA is the deleted ancestor of a CreateParentDelete conflict on the inaccessible local node AAA.
    // Blacklisting AAA must not discard the conflicts of the accessible sibling AAB, even though AAB is a descendant of
    // the deleted ancestor on the remote replica.
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    const auto rNodeAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aa");
    rNodeAA->setChangeEvents(OperationType::Delete);
    const auto lNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aab", "aa");
    const auto rNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::File, "aab", "aa");
    // AAB has no unsynced local modification: the rescue walk of the parent-deletion skip path must not apply to it,
    // and its own conflict must simply not be discarded by the blacklist filtering.
    lNodeAAB->clearChangeEvents();

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::Off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    // Simulate an access error when retrieving the placeholder status of A/AA/AAA
    const auto aaaFileName = lNodeAAA->getPath().filename();
    _mockVfs->setMockStatus([&aaaFileName](const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        if (absolutePath.filename() == aaaFileName) {
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
        vfsStatus.isPlaceholder = false;
        vfsStatus.isHydrated = true;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    });

    uint32_t nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors]([[maybe_unused]] const Error &error) { ++nbErrors; });

    _syncPal->_conflictQueue->push(Conflict(lNodeAAA, rNodeAA, ConflictType::CreateParentDelete));
    _syncPal->_conflictQueue->push(Conflict(lNodeAAB, rNodeAAB, ConflictType::CreateCreate));

    // The CreateParentDelete conflict on the inaccessible item must be the queue head.
    CPPUNIT_ASSERT_EQUAL(ConflictType::CreateParentDelete, _syncPal->_conflictQueue->top().type());

    _syncPal->_conflictResolverWorker->execute();

    // The inaccessible item is reported and blacklisted, and the conflict of the accessible sibling is resolved as
    // usual.
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, nbErrors);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->_conflictResolverWorker->exitCode());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(lNodeAAA->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(lNodeAAA->getPath(), ReplicaSide::Remote));
    CPPUNIT_ASSERT(_syncPal->conflictQueue()->empty());

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT(!op->newName().empty());
    CPPUNIT_ASSERT_EQUAL(lNodeAAB, op->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(rNodeAAB, op->affectedNode());
}

void TestConflictResolverWorker::testDehydratedPlaceholderAccessErrorRescuedSibling() {
    // The remote node AA is the deleted ancestor of a CreateParentDelete conflict on the inaccessible local node AAA,
    // newly created. The rescue walk of the parent-deletion skip path also rescues the accessible sibling AAB, edited
    // on both replicas. The EditEdit conflict of AAB must then be skipped: an operation has already been generated for
    // its local file (the rescue), and a rename against the pre-rescue path would fail with NotFound once the rescue
    // move is executed.
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    lNodeAAA->setChangeEvents(OperationType::Create);
    const auto rNodeAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aa");
    rNodeAA->setChangeEvents(OperationType::Delete);
    const auto lNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aab", "aa");
    lNodeAAB->setChangeEvents(OperationType::Edit);
    const auto rNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::File, "aab", "aa");
    rNodeAAB->setChangeEvents(OperationType::Edit);

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::Off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    // Simulate an access error when retrieving the placeholder status of A/AA/AAA
    const auto aaaFileName = lNodeAAA->getPath().filename();
    _mockVfs->setMockStatus([&aaaFileName](const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        if (absolutePath.filename() == aaaFileName) {
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
        vfsStatus.isPlaceholder = false;
        vfsStatus.isHydrated = true;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    });

    uint32_t nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors]([[maybe_unused]] const Error &error) { ++nbErrors; });

    _syncPal->_conflictQueue->push(Conflict(lNodeAAA, rNodeAA, ConflictType::CreateParentDelete));
    _syncPal->_conflictQueue->push(Conflict(lNodeAAB, rNodeAAB, ConflictType::EditEdit));

    // The CreateParentDelete conflict on the inaccessible item must be the queue head.
    CPPUNIT_ASSERT_EQUAL(ConflictType::CreateParentDelete, _syncPal->_conflictQueue->top().type());

    _syncPal->_conflictResolverWorker->execute();

    // The inaccessible item is reported and blacklisted, both modified local files are rescued, and the EditEdit
    // conflict of the rescued sibling is skipped instead of scheduling a rename against its pre-rescue path.
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, nbErrors);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->_conflictResolverWorker->exitCode());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(lNodeAAA->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(lNodeAAA->getPath(), ReplicaSide::Remote));
    CPPUNIT_ASSERT(!_syncPal->isTmpBlacklisted(lNodeAAB->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->conflictQueue()->empty());

    // Two rescue moves, one for the inaccessible file and one for the edited sibling, and no rename of the sibling.
    std::vector<std::shared_ptr<Node>> affectedNodes;
    for (const auto opId: _syncPal->_syncOps->opSortedList()) {
        const auto op = _syncPal->_syncOps->getOp(opId);
        CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
        CPPUNIT_ASSERT(op->isRescueOperation());
        CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
        affectedNodes.push_back(op->affectedNode());
    }
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(2), affectedNodes.size());
    CPPUNIT_ASSERT(std::find(affectedNodes.begin(), affectedNodes.end(), lNodeAAA) != affectedNodes.end());
    CPPUNIT_ASSERT(std::find(affectedNodes.begin(), affectedNodes.end(), lNodeAAB) != affectedNodes.end());
}

void TestConflictResolverWorker::testDehydratedPlaceholderAccessErrorParentDeleteRescue() {
    // A newly created local file AAA is inaccessible while its parent directory AA is deleted remotely. Skipping the
    // CreateParentDelete conflict of AAA must preserve the parent-deletion rescue path: the unsynced content of AAA is
    // moved to the rescue folder, and the deletion of AA is propagated on a next pass.
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    lNodeAAA->setChangeEvents(OperationType::Create);
    const auto rNodeAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aa");
    rNodeAA->setChangeEvents(OperationType::Delete);

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::Off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    // Simulate an access error when retrieving the placeholder status of A/AA/AAA
    const auto aaaFileName = lNodeAAA->getPath().filename();
    const auto aaaPath = lNodeAAA->getPath();
    _mockVfs->setMockStatus([&aaaFileName](const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        if (absolutePath.filename() == aaaFileName) {
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
        vfsStatus.isPlaceholder = false;
        vfsStatus.isHydrated = true;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    });

    uint32_t nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors]([[maybe_unused]] const Error &error) { ++nbErrors; });

    _syncPal->_conflictQueue->push(Conflict(lNodeAAA, rNodeAA, ConflictType::CreateParentDelete));

    // The CreateParentDelete conflict on the inaccessible item must be the queue head.
    CPPUNIT_ASSERT_EQUAL(ConflictType::CreateParentDelete, _syncPal->_conflictQueue->top().type());

    _syncPal->_conflictResolverWorker->execute();

    // The item is reported and blacklisted, and the rescue operation of its unsynced content has been generated.
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, nbErrors);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->_conflictResolverWorker->exitCode());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(aaaPath, ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(aaaPath, ReplicaSide::Remote));
    CPPUNIT_ASSERT(_syncPal->conflictQueue()->empty());

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT_EQUAL(true, op->isRescueOperation());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->affectedNode());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(aaaPath, op->relativeOriginPath());
}

void TestConflictResolverWorker::testDehydratedPlaceholderAccessErrorEditDeleteRescue() {
    // A locally edited file AAA is inaccessible while its parent directory AA is deleted remotely. Skipping its
    // EditDelete conflict must preserve the local-edit/remote-parent-delete rescue path: the unsynced content of AAA
    // is moved to the rescue folder, and the deletion of AA is propagated on a next pass.
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    lNodeAAA->setChangeEvents(OperationType::Edit);
    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    rNodeAAA->setChangeEvents(OperationType::Delete);
    const auto rNodeAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aa");
    rNodeAA->setChangeEvents(OperationType::Delete);

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::Off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    // Simulate an access error when retrieving the placeholder status of A/AA/AAA
    const auto aaaFileName = lNodeAAA->getPath().filename();
    const auto aaaPath = lNodeAAA->getPath();
    _mockVfs->setMockStatus([&aaaFileName](const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        if (absolutePath.filename() == aaaFileName) {
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
        vfsStatus.isPlaceholder = false;
        vfsStatus.isHydrated = true;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    });

    uint32_t nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors]([[maybe_unused]] const Error &error) { ++nbErrors; });

    _syncPal->_conflictQueue->push(Conflict(lNodeAAA, rNodeAAA, ConflictType::EditDelete));

    // The EditDelete conflict on the inaccessible item must be the queue head.
    CPPUNIT_ASSERT_EQUAL(ConflictType::EditDelete, _syncPal->_conflictQueue->top().type());

    _syncPal->_conflictResolverWorker->execute();

    // The item is reported and blacklisted, and the rescue operation of its unsynced content has been generated.
    CPPUNIT_ASSERT_EQUAL(uint32_t{1}, nbErrors);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->_conflictResolverWorker->exitCode());
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(aaaPath, ReplicaSide::Local));
    CPPUNIT_ASSERT(_syncPal->isTmpBlacklisted(aaaPath, ReplicaSide::Remote));
    CPPUNIT_ASSERT(_syncPal->conflictQueue()->empty());

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT_EQUAL(true, op->isRescueOperation());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->affectedNode());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(aaaPath, op->relativeOriginPath());
}

void TestConflictResolverWorker::testOmitEditDelete() {
    // Simulate edit of file A/AA/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    lNodeAAA->setCreatedAt(testhelpers::defaultTime + 1); // Editing only the creation time is considered an omit edit.
    lNodeAAA->setChangeEvents(OperationType::Edit);

    // and delete of file A/AA/AAA on remote replica
    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    rNodeAAA->setChangeEvents(OperationType::Delete);

    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::EditDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Edit, op->type());
    CPPUNIT_ASSERT(op->omit());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->affectedNode());
    CPPUNIT_ASSERT_EQUAL(rNodeAAA, op->correspondingNode());
}

void TestConflictResolverWorker::testOmitEditDeleteDehydratedPlaceholder() {
    // Simulate edit of file A/AA/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    lNodeAAA->setCreatedAt(testhelpers::defaultTime + 1); // Editing only the creation time is considered an omit edit.
    lNodeAAA->setChangeEvents(OperationType::Edit);

    // and delete of file A/AA/AAA on remote replica
    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    rNodeAAA->setChangeEvents(OperationType::Delete);

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::off
    _syncPal->setVfsMode(VirtualFileMode::Mac);
    // Simulate a local dehydrate placeholder
    auto mockStatus = []([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        vfsStatus.isPlaceholder = true;
        vfsStatus.isHydrated = false;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    };
    _mockVfs->setMockStatus(mockStatus);

    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::EditDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT(!op->omit());
    CPPUNIT_ASSERT_EQUAL(rNodeAAA, op->affectedNode());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->correspondingNode());
}

void TestConflictResolverWorker::testEditDelete1() {
    std::function<SyncOpPtr(ReplicaSide editSide)> generateAndResolveConflict = [&](ReplicaSide editSide) {
        _syncPal->_syncOps->clear();

        // Simulate edit of file A/AA/AAA on local replica
        const auto editNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
        editNodeAAA->setChangeEvents(OperationType::Edit);

        // and delete of file A/AA/AAA on remote replica
        const auto deleteNodeAAA = _testSituationGenerator.getNode(otherSide(editSide), "aaa");
        deleteNodeAAA->setChangeEvents(OperationType::Delete);

        const Conflict conflict(editNodeAAA, deleteNodeAAA, ConflictType::EditDelete);
        _syncPal->_conflictQueue->push(conflict);
        _syncPal->_conflictResolverWorker->execute();
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
        const auto opId = _syncPal->_syncOps->opSortedList().front();
        return _syncPal->_syncOps->getOp(opId);
    };

    for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote}) {
        auto resolveOperation = generateAndResolveConflict(side);
        CPPUNIT_ASSERT(resolveOperation);
        CPPUNIT_ASSERT(resolveOperation->newName().empty());
        CPPUNIT_ASSERT(resolveOperation->omit());
        CPPUNIT_ASSERT_EQUAL(OperationType::Delete, resolveOperation->type());
    }
}

void TestConflictResolverWorker::testEditDelete2() {
    std::function<SyncOpPtr(ReplicaSide editSide)> generateAndResolveConflict = [&](ReplicaSide editSide) {
        _syncPal->_syncOps->clear();

        // The two resolutions reuse the same update trees, whereas in production the working properties of the nodes
        // are reset at the beginning of each sync cycle (UpdateTreeWorker::resetNodes): reset the state left by the
        // previous resolution, in particular the status of the local node rescued by it.
        for (const auto side: {ReplicaSide::Local, ReplicaSide::Remote}) {
            for (const auto name: {"aa", "aaa"}) {
                const auto node = _testSituationGenerator.getNode(side, name);
                node->clearChangeEvents();
                node->clearMoveOriginInfos();
                node->setStatus(NodeStatus::Unprocessed);
            }
        }

        // Simulate edit of file A/AA/AAA on editSide replica
        const auto editNodeAAA = _testSituationGenerator.getNode(editSide, "aaa");
        editNodeAAA->setChangeEvents(OperationType::Edit);

        // and delete of dir A/AA (and all children) on otherSide(editSide) replica
        const auto deleteNodeAA = _testSituationGenerator.deleteNode(otherSide(editSide), "aa");
        const auto deleteNodeAAA = _testSituationGenerator.getNode(otherSide(editSide), "aaa");

        const Conflict conflict(deleteNodeAAA, editNodeAAA, ConflictType::EditDelete);
        _syncPal->_conflictQueue->push(conflict);
        _syncPal->_conflictResolverWorker->execute();

        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
        const auto opId = _syncPal->_syncOps->opSortedList().front();
        return _syncPal->_syncOps->getOp(opId);
    };

    const auto resolveOperationLocal = generateAndResolveConflict(ReplicaSide::Local);
    CPPUNIT_ASSERT(!resolveOperationLocal->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, resolveOperationLocal->type());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, resolveOperationLocal->targetSide());
    CPPUNIT_ASSERT_EQUAL(true, resolveOperationLocal->isRescueOperation());

    const auto resolveOperationRemote = generateAndResolveConflict(ReplicaSide::Remote);
    CPPUNIT_ASSERT(!resolveOperationLocal->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, resolveOperationRemote->type());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Remote, resolveOperationRemote->targetSide());
    CPPUNIT_ASSERT_EQUAL(true, resolveOperationLocal->isRescueOperation());
}

void TestConflictResolverWorker::testMoveDelete1() {
    // Simulate rename of node A to B on local replica
    const auto lNodeA = _testSituationGenerator.renameNode(ReplicaSide::Local, "a", Str("B"));

    // Simulate a delete of node A/AB on local replica
    const auto lNodeAB = _testSituationGenerator.deleteNode(ReplicaSide::Local, "ab");

    // Simulate a delete of node A on remote replica
    const auto rNodeA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "a");

    const Conflict conflict(lNodeA, rNodeA, ConflictType::MoveDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    // Delete operation wins
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    CPPUNIT_ASSERT_EQUAL(false, op->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT_EQUAL(lNodeA, op->correspondingNode());
}

void TestConflictResolverWorker::testMoveDelete2() {
    // Simulate rename of node A to B on local replica
    const auto lNodeA = _testSituationGenerator.renameNode(ReplicaSide::Local, "a", Str("B"));

    // Simulate edit of node A/AA/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.editNode(ReplicaSide::Local, "aaa");

    // Simulate create of node A/AA/ABA on local replica
    const auto lNodeABA = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aba", "ab");

    // Simulate a delete of node A on remote replica
    const auto rNodeA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "a");

    const Conflict conflict(lNodeA, rNodeA, ConflictType::MoveDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    // Delete operation wins but edited and created files should be rescued
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(3), _syncPal->_syncOps->size());

    std::array<SyncOpPtr, 3> ops;
    for (size_t i = 0; const auto opId: _syncPal->_syncOps->opSortedList()) {
        ops[i++] = _syncPal->_syncOps->getOp(opId);
    }

    const auto op1 = ops[0];
    CPPUNIT_ASSERT_EQUAL(false, op1->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op1->type());
    CPPUNIT_ASSERT_EQUAL(true, op1->isRescueOperation());

    const auto op2 = ops[1];
    CPPUNIT_ASSERT_EQUAL(false, op2->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op2->type());
    CPPUNIT_ASSERT_EQUAL(true, op2->isRescueOperation());

    const auto op3 = ops[2];
    CPPUNIT_ASSERT_EQUAL(false, op3->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op3->type());
    CPPUNIT_ASSERT_EQUAL(false, op3->isRescueOperation());
    CPPUNIT_ASSERT_EQUAL(lNodeA, op3->correspondingNode());
}

void TestConflictResolverWorker::testMoveDelete3() {
    // Simulate rename of node A to B on local replica
    const auto lNodeA = _testSituationGenerator.renameNode(ReplicaSide::Local, "a", Str("B"));

    // Simulate move of node A/AB to AB on local replica
    const auto lNodeAB = _testSituationGenerator.moveNode(ReplicaSide::Local, "ab", "");

    // Simulate a delete of node A on remote replica
    const auto rNodeA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "a");

    const Conflict conflict(lNodeA, rNodeA, ConflictType::MoveDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    // Delete operation wins
    const auto op = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    CPPUNIT_ASSERT_EQUAL(false, op->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT_EQUAL(lNodeA, op->correspondingNode());
}

void TestConflictResolverWorker::testMoveDelete4() {
    // Simulate rename of node A to B on local replica
    const auto lNodeA = _testSituationGenerator.renameNode(ReplicaSide::Local, "a", Str("B"));

    // Simulate move of node A/AB to AB on remote replica
    const auto rNodeAB = _testSituationGenerator.moveNode(ReplicaSide::Remote, "ab", "");

    // Simulate a delete of node A on remote replica
    const auto rNodeA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "a");

    const Conflict conflict(lNodeA, rNodeA, ConflictType::MoveDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    // Delete operation wins
    const auto op = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    CPPUNIT_ASSERT_EQUAL(false, op->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT_EQUAL(lNodeA, op->correspondingNode());
}

void TestConflictResolverWorker::testMoveDelete5() {
    // Simulate rename of node AA to AA* on local replica
    const auto lNodeAA = _testSituationGenerator.renameNode(ReplicaSide::Local, "aa", Str("AA*"));

    // Simulate a delete of node A on remote replica
    const auto rNodeA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "a");
    const auto rNodeAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "a");

    const Conflict conflict1(lNodeAA, rNodeAA, ConflictType::MoveDelete);
    _syncPal->_conflictQueue->push(conflict1);
    const Conflict conflict2(lNodeAA, rNodeA, ConflictType::MoveParentDelete);
    _syncPal->_conflictQueue->push(conflict2);

    // This should be treated as a Move-ParentDelete conflict, the Move-Delete conflict must be ignored.
    // For this test, we only make sure that the Move-Delete conflict is ignored and a Move-ParentDelete conflict resolution
    // operation is generated.
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->opSortedList().size());
    const auto syncOp = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(ConflictType::MoveParentDelete, syncOp->conflict().type());
}

void TestConflictResolverWorker::testMoveDeletePlaceholder() {
    // Simulate move of A/AA/AAA to A on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "");

    // Simulate a delete of node AAA on remote replica
    const auto rNodeAAA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "aaa");

    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::MoveDelete);

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    {
        _syncPal->_conflictQueue->push(conflict);

        // Simulate a local dehydrate placeholder
        auto mockStatus = []([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
            vfsStatus.isPlaceholder = true;
            vfsStatus.isHydrated = false;
            vfsStatus.isSyncing = false;
            vfsStatus.progress = 0;
            return ExitCode::Ok;
        };
        _mockVfs->setMockStatus(mockStatus);

        _syncPal->_conflictResolverWorker->execute();

        const auto op = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().front());
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
        CPPUNIT_ASSERT_EQUAL(false, op->omit());
        CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
        CPPUNIT_ASSERT_EQUAL(true, op->isDehydratedPlaceholder());
    }

    _syncPal->_syncOps->clear();
    {
        _syncPal->_conflictQueue->push(conflict);

        // Simulate a local hydrated placeholder
        auto mockStatus = [&]([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
            vfsStatus.isPlaceholder = true;
            vfsStatus.isHydrated = true;
            vfsStatus.isSyncing = false;
            vfsStatus.progress = 100;
            return ExitCode::Ok;
        };
        _mockVfs->setMockStatus(mockStatus);

        _syncPal->_conflictResolverWorker->execute();

        const auto op = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().front());
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
        CPPUNIT_ASSERT_EQUAL(false, op->omit());
        CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
        CPPUNIT_ASSERT_EQUAL(false, op->isDehydratedPlaceholder());
    }
}

void TestConflictResolverWorker::testMoveParentDelete() {
    // Simulate a move of node A/AA/AAA to A/AB/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab");

    // Simulate a delete of node A on remote replica
    const auto rNodeA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "a");

    const Conflict conflict(lNodeAAA, rNodeA, ConflictType::MoveParentDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    // Delete operation wins
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto op = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(false, op->omit());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT_EQUAL(_testSituationGenerator.getNode(ReplicaSide::Local, "a"), op->correspondingNode());
}

void TestConflictResolverWorker::testMoveParentDelete2() {
    // Simulate a move of node A/AA to A/AB/AA on local replica
    const auto lNodeAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aa", "ab");

    // Simulate a rename (move) of node A to A2 on remote replica
    (void) _testSituationGenerator.renameNode(ReplicaSide::Remote, "a", Str("A2"));

    // Simulate a delete of node A/AB on remote replica
    const auto rNodeAB = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "ab");

    const Conflict conflict(lNodeAA, rNodeAB, ConflictType::MoveParentDelete);
    _syncPal->_conflictQueue->push(conflict);

    _syncPal->_conflictResolverWorker->execute();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), ExitInfo(_syncPal->_conflictResolverWorker->exitCode()));
    // Delete operation wins
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const UniqueId opId = _syncPal->_syncOps->opSortedList().front();
    const SyncOpPtr op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT(!op->omit());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
}

void TestConflictResolverWorker::testMoveParentDelete3() {
    // Set up a more complex tree
    // .
    // └── A
    //     ├── AA
    //     │   └── AAA
    //     └── AB
    //         ├── ABA
    //         └── ABB
    const auto lNodeABA = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::Directory, "aba", "ab", false);
    const auto lNodeABB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "abb", "ab", false);
    const auto rNodeABA = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::Directory, "aba", "ab", false);
    const auto rNodeABB = _testSituationGenerator.createNode(ReplicaSide::Remote, NodeType::File, "abb", "ab", false);

    // Simulate an edit of node A/AB/ABB on local replica
    (void) _testSituationGenerator.editNode(ReplicaSide::Local, "abb");

    // Simulate an edit of node A/AA/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.editNode(ReplicaSide::Local, "aaa");

    // Simulate a move of node A/AA/AAA to A/AB/AAA on local replica
    (void) _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab");

    // Simulate a delete of node A/AB on remote replica
    const auto rNodeAB = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "ab");

    const Conflict conflict1(lNodeAAA, rNodeAB, ConflictType::MoveParentDelete);
    _syncPal->_conflictQueue->push(conflict1);
    const Conflict conflict2(rNodeABB, lNodeABB, ConflictType::EditDelete);
    _syncPal->_conflictQueue->push(conflict2);
    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    const Conflict conflict3(rNodeAAA, lNodeAAA, ConflictType::MoveDelete);
    _syncPal->_conflictQueue->push(conflict3);
    _syncPal->_conflictResolverWorker->execute();

    // Delete operation wins but conflicts EditDelete and MoveDelete should be handled first and edited files should be rescued
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(3), _syncPal->_syncOps->size());

    std::array<SyncOpPtr, 3> ops;
    for (size_t i = 0; const auto opId: _syncPal->_syncOps->opSortedList()) {
        ops[i++] = _syncPal->_syncOps->getOp(opId);
    }

    const auto op1 = ops[0];
    CPPUNIT_ASSERT_EQUAL(false, op1->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op1->type());
    CPPUNIT_ASSERT_EQUAL(true, op1->isRescueOperation());
    CPPUNIT_ASSERT_EQUAL(lNodeABB, op1->correspondingNode());

    const auto op2 = ops[1];
    CPPUNIT_ASSERT_EQUAL(false, op2->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op2->type());
    CPPUNIT_ASSERT_EQUAL(true, op2->isRescueOperation());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op2->correspondingNode());

    const auto op3 = ops[2];
    CPPUNIT_ASSERT_EQUAL(false, op3->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op3->type());
    CPPUNIT_ASSERT_EQUAL(false, op3->isRescueOperation());
    const auto lNodeAB = _testSituationGenerator.getNode(ReplicaSide::Local, "ab");
    CPPUNIT_ASSERT_EQUAL(lNodeAB, op3->correspondingNode());
}

void TestConflictResolverWorker::testMoveParentDeleteDehydratedPlaceholder() {
    // Simulate move of A/AA/AAA to A/AB/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab");

    // Simulate delete of AA on remote replica
    const auto rNodeAA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "aa");

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::off
    _syncPal->setVfsMode(VirtualFileMode::Mac);
    // Simulate a local dehydrate placeholder
    auto mockStatus = []([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        vfsStatus.isPlaceholder = true;
        vfsStatus.isHydrated = false;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    };
    _mockVfs->setMockStatus(mockStatus);

    const Conflict conflict(lNodeAAA, rNodeAA, ConflictType::MoveParentDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    const auto op = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    CPPUNIT_ASSERT_EQUAL(false, op->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(true, op->isDehydratedPlaceholder());
}

void TestConflictResolverWorker::testCreateParentDelete() {
    // Simulate file creation A/AA/AAB on local replica
    const auto lNodeAAB = _testSituationGenerator.createNode(ReplicaSide::Local, NodeType::File, "aab", "aa");

    // Simulate a delete of node AA on remote replica
    const auto rNodeAA = _testSituationGenerator.deleteNode(ReplicaSide::Remote, "aa");

    const Conflict conflict(lNodeAAB, rNodeAA, ConflictType::CreateParentDelete);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(2), _syncPal->_syncOps->size());

    const auto op1 = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().front());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op1->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op1->type());
    CPPUNIT_ASSERT_EQUAL(true, op1->isRescueOperation());
    CPPUNIT_ASSERT_EQUAL(lNodeAAB, op1->correspondingNode());

    const auto op2 = _syncPal->_syncOps->getOp(_syncPal->_syncOps->opSortedList().back());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op2->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op2->type());
    const auto lNodeAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aa");
    CPPUNIT_ASSERT_EQUAL(lNodeAA, op2->correspondingNode());
}

void TestConflictResolverWorker::testMoveMoveSource() {
    // Simulate move of node A/AA/AAA to A/AB/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab");

    // Simulate move of node A/AA/AAA to A/AAA on remote replica
    const auto rNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Remote, "aaa", "a");

    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::MoveMoveSource);
    _syncPal->_conflictQueue->push(conflict);

    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT(!op->newName().empty());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT(op->affectedNode()->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().parentNodeId() != defaultInvalidNodeId);
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().path() != defaultInvalidPath);
}

void TestConflictResolverWorker::testMoveMoveSourceDehydratedPlaceholder() {
    // Simulate move of A/AA/AAA to A/AB/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab");

    // Simulate move of A/AA/AAA to A/AAA on remote replica
    const auto rNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Remote, "aaa", "a");

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::off
    _syncPal->setVfsMode(VirtualFileMode::Mac);
    // Simulate a local dehydrate placeholder
    auto mockStatus = []([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        vfsStatus.isPlaceholder = true;
        vfsStatus.isHydrated = false;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    };
    _mockVfs->setMockStatus(mockStatus);

    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::MoveMoveSource);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    CPPUNIT_ASSERT_EQUAL(false, op->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(true, op->isDehydratedPlaceholder());
}

void TestConflictResolverWorker::testMoveMoveDest() {
    // Simulate move of A/AA/AAA to A/AB/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab");

    // Simulate move of A/AA to A/AB/AAA on remote replica
    const auto rNodeAA = _testSituationGenerator.moveNode(ReplicaSide::Remote, "aa", "ab");
    (void) _testSituationGenerator.renameNode(ReplicaSide::Remote, "aa", Str("AAA"));

    const Conflict conflict(lNodeAAA, rNodeAA, ConflictType::MoveMoveDest);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT(!op->newName().empty());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT(op->affectedNode()->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().parentNodeId() != defaultInvalidNodeId);
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().path() != defaultInvalidPath);
    const auto lNodeAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aa");
    CPPUNIT_ASSERT_EQUAL(lNodeAA, op->newParentNode());
}

void TestConflictResolverWorker::testMoveMoveDestDehydratedPlaceholder() {
    // Simulate move of A/AA/AAA to A/AB/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab");

    // Simulate move of A/AA to A/AB/AAA on remote replica
    const auto rNodeAA = _testSituationGenerator.moveNode(ReplicaSide::Remote, "aa", "ab");
    (void) _testSituationGenerator.renameNode(ReplicaSide::Local, "aa", Str("AAA"));

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::off
    _syncPal->setVfsMode(VirtualFileMode::Mac);
    // Simulate a local dehydrate placeholder
    auto mockStatus = []([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &vfsStatus) -> ExitInfo {
        vfsStatus.isPlaceholder = true;
        vfsStatus.isHydrated = false;
        vfsStatus.isSyncing = false;
        vfsStatus.progress = 0;
        return ExitCode::Ok;
    };
    _mockVfs->setMockStatus(mockStatus);

    const Conflict conflict(lNodeAAA, rNodeAA, ConflictType::MoveMoveDest);
    _syncPal->_conflictQueue->push(conflict);
    _syncPal->_conflictResolverWorker->execute();

    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    CPPUNIT_ASSERT_EQUAL(false, op->omit());
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->correspondingNode());
    CPPUNIT_ASSERT_EQUAL(true, op->isDehydratedPlaceholder());
}

void TestConflictResolverWorker::testMoveMoveCycle() {
    // Simulate move of node A/AA to A/AB/AA on local replica
    const auto lNodeAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aa", "ab");

    // Simulate move of node A/AB to A/AA/AB, on remote replica
    const auto rNodeAB = _testSituationGenerator.moveNode(ReplicaSide::Remote, "ab", "aa");

    const auto rNodeAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aa");
    const Conflict conflict(lNodeAA, rNodeAA, ConflictType::MoveMoveCycle);
    _syncPal->_conflictQueue->push(conflict);

    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    const auto lNodeA = _testSituationGenerator.getNode(ReplicaSide::Local, "a");
    CPPUNIT_ASSERT_EQUAL(lNodeA, op->newParentNode());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT(op->affectedNode()->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().parentNodeId() != defaultInvalidNodeId);
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().path() != defaultInvalidPath);
}

void TestConflictResolverWorker::testMoveMoveCycle2() {
    /**
     * Initial FS state:
     *
     *            root
     *             |
     *             A
     *        _____|______
     *       |           |
     *      AA          AB
     *      |
     *     AAA
     */

    // Simulate move of node A/AA/AAA to A/AB/AAA on local replica
    const auto lNodeAAA = _testSituationGenerator.moveNode(ReplicaSide::Local, "aaa", "ab");

    // Simulate move of node A/AB to A/AAA/AB, on remote replica
    const auto rNodeAB = _testSituationGenerator.moveNode(ReplicaSide::Remote, "ab", "aaa");

    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::MoveMoveCycle);
    _syncPal->_conflictQueue->push(conflict);

    _syncPal->_conflictResolverWorker->execute();

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    const auto lNodeAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aa");
    CPPUNIT_ASSERT_EQUAL(lNodeAA, op->newParentNode());
    CPPUNIT_ASSERT_EQUAL(ReplicaSide::Local, op->targetSide());
    CPPUNIT_ASSERT_EQUAL(OperationType::Move, op->type());
    CPPUNIT_ASSERT(op->affectedNode()->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().parentNodeId() != defaultInvalidNodeId);
    CPPUNIT_ASSERT(op->affectedNode()->moveOriginInfos().path() != defaultInvalidPath);
}

void TestConflictResolverWorker::testDehydratedPlaceholderStatusNotFoundLocalDeletion() {
    // The local node AAA has been deleted and edited on the remote replica. The placeholder probe must be skipped for a
    // locally deleted node (VfsWin::status() would report NotFound) and the normal conflict resolution must run, instead
    // of blacklisting the surviving remote item.
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    lNodeAAA->setChangeEvents(OperationType::Delete);
    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    rNodeAAA->setChangeEvents(OperationType::Edit);

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::Off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    // Simulate the NotFound reported by VfsWin::status() for the deleted local item
    _mockVfs->setMockStatus([]([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &) -> ExitInfo {
        return {ExitCode::SystemError, ExitCause::NotFound};
    });

    uint32_t nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors]([[maybe_unused]] const Error &error) { ++nbErrors; });

    _syncPal->_conflictQueue->push(Conflict(lNodeAAA, rNodeAAA, ConflictType::EditDelete));

    _syncPal->_conflictResolverWorker->execute();

    // The conflict has been resolved as usual: the edited remote item is removed from the DB and restored on next
    // sync. No item has been blacklisted.
    CPPUNIT_ASSERT_EQUAL(uint32_t{0}, nbErrors);
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->_conflictResolverWorker->exitCode());
    CPPUNIT_ASSERT(!_syncPal->isTmpBlacklisted(lNodeAAA->getPath(), ReplicaSide::Local));
    CPPUNIT_ASSERT(!_syncPal->isTmpBlacklisted(rNodeAAA->getPath(), ReplicaSide::Remote));
    CPPUNIT_ASSERT(_syncPal->conflictQueue()->empty());

    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), _syncPal->_syncOps->size());
    const auto opId = _syncPal->_syncOps->opSortedList().front();
    const auto op = _syncPal->_syncOps->getOp(opId);
    CPPUNIT_ASSERT_EQUAL(OperationType::Delete, op->type());
    CPPUNIT_ASSERT(op->omit());
    CPPUNIT_ASSERT_EQUAL(rNodeAAA, op->affectedNode());
    CPPUNIT_ASSERT_EQUAL(lNodeAAA, op->correspondingNode());
}

void TestConflictResolverWorker::testDehydratedPlaceholderStatusNotFoundSnapshotInvalidation() {
    // An item that is expected to exist is not found by the VFS: the snapshots are out of sync. The item must not be
    // blacklisted as if the access was denied: the snapshots are invalidated once per pass so that they are recomputed
    // on next sync, and the conflicts are skipped until then.
    const auto lNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Local, "aaa");
    lNodeAAA->setChangeEvents(OperationType::Edit);
    const auto rNodeAAA = _testSituationGenerator.getNode(ReplicaSide::Remote, "aaa");
    rNodeAAA->setChangeEvents(OperationType::Edit);

    // Since the methods needed for tests are mocked, we can put any VirtualFileMode type. It just needs to be different from
    // VirtualFileMode::Off
    _syncPal->setVfsMode(VirtualFileMode::Mac);

    // Simulate the NotFound reported by VfsWin::status() for an item that should exist
    _mockVfs->setMockStatus([]([[maybe_unused]] const SyncPath &absolutePath, VfsStatus &) -> ExitInfo {
        return {ExitCode::SystemError, ExitCause::NotFound};
    });

    uint32_t nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors]([[maybe_unused]] const Error &error) { ++nbErrors; });

    // An invalidation request only invalidates a valid live snapshot, and only after three consecutive requests: make
    // both live snapshots valid so that the requests of the resolver are counted.
    _syncPal->_localFSObserverWorker->_liveSnapshot.setValid(true);
    _syncPal->_remoteFSObserverWorker->_liveSnapshot.setValid(true);

    // Three passes with two conflicts per pass: the resolver requests at most one snapshot invalidation per pass, and
    // the snapshots are only invalidated by the third consecutive request. They therefore stay valid after the first
    // two passes and are invalidated in the third pass.
    const Conflict conflict(lNodeAAA, rNodeAAA, ConflictType::EditEdit);
    for (int32_t pass = 1; pass <= 3; ++pass) {
        _syncPal->_conflictQueue->push(conflict);
        _syncPal->_conflictQueue->push(conflict);

        CPPUNIT_ASSERT_EQUAL(ConflictType::EditEdit, _syncPal->_conflictQueue->top().type());

        _syncPal->_conflictResolverWorker->execute();

        // The conflicts are skipped: no item is blacklisted and no operation is generated.
        CPPUNIT_ASSERT_EQUAL(uint32_t{0}, nbErrors);
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, _syncPal->_conflictResolverWorker->exitCode());
        CPPUNIT_ASSERT(!_syncPal->isTmpBlacklisted(lNodeAAA->getPath(), ReplicaSide::Local));
        CPPUNIT_ASSERT(!_syncPal->isTmpBlacklisted(rNodeAAA->getPath(), ReplicaSide::Remote));
        CPPUNIT_ASSERT(_syncPal->conflictQueue()->empty());
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(0), _syncPal->_syncOps->size());

        const bool snapshotsExpectedValid = (pass < 3);
        CPPUNIT_ASSERT_EQUAL(snapshotsExpectedValid, _syncPal->_localFSObserverWorker->liveSnapshot().isValid());
        CPPUNIT_ASSERT_EQUAL(snapshotsExpectedValid, _syncPal->_remoteFSObserverWorker->liveSnapshot().isValid());
    }
}

} // namespace KDC
