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


#include "testupdatetree.h"
#include "test_utility/testhelpers.h"

#include "update_detection/update_detector/updatetreeworker.h"


using namespace CppUnit;

namespace KDC {

void TestUpdateTree::setUp() {
    TestBase::start();
    _myTree = new UpdateTree(ReplicaSide::Local, SyncDb::driveRootNode());
}

void TestUpdateTree::tearDown() {
    delete _myTree;
    TestBase::stop();
}

void TestUpdateTree::testConstructors() {
    const SyncName nfdName = testhelpers::makeNfcSyncName();
    const SyncName nfcName = testhelpers::makeNfdSyncName();

    {
        Node node(std::nullopt, ReplicaSide::Remote, nfcName, NodeType::Directory, OperationType::None, "1", 0, 0, 123);
        CPPUNIT_ASSERT(node.name() == nfcName);
    }

    {
        Node node(std::nullopt, ReplicaSide::Remote, nfdName, NodeType::Directory, OperationType::None, "1", 0, 0, 123);
        CPPUNIT_ASSERT(node.name() == nfdName);
    }

    {
        Node node(ReplicaSide::Remote, nfcName, NodeType::Directory);
        CPPUNIT_ASSERT(node.name() == nfcName);
    }

    {
        Node node(ReplicaSide::Remote, nfdName, NodeType::Directory);
        CPPUNIT_ASSERT(node.name() == nfdName);
    }

    {
        const auto node = std::make_shared<Node>(std::nullopt, _myTree->side(), Str("Dir 1"), NodeType::Directory,
                                                 OperationType::None, "l1", 0, 0, 12345);
        CPPUNIT_ASSERT(node->moveTo(_myTree->rootNode()));
        node->setName(nfdName);
        CPPUNIT_ASSERT(node->name() == nfdName);
    }
}

void TestUpdateTree::testInsertionOfFileNamesWithDifferentEncodings() {
    CPPUNIT_ASSERT(_myTree->_validNodes.empty());
    auto node1 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 1"), NodeType::Directory, OperationType::None, "l1", 0, 0, 12345);
    CPPUNIT_ASSERT(node1->moveTo(_myTree->rootNode()));

    const auto node2 = std::make_shared<Node>(_myTree->side(), testhelpers::makeNfcSyncName(), NodeType::Directory,
                                              OperationType::None, "l2", 0, 0, 12345);
    CPPUNIT_ASSERT(node2->moveTo(node1));
    const auto node3 = std::make_shared<Node>(_myTree->side(), testhelpers::makeNfdSyncName(), NodeType::Directory,
                                              OperationType::None, "l3", 0, 0, 12345);
    CPPUNIT_ASSERT(node3->moveTo(node1));

    CPPUNIT_ASSERT_EQUAL(SyncPath("Dir 1") / testhelpers::makeNfcSyncName(), node2->getPath());
    CPPUNIT_ASSERT_EQUAL(SyncPath("Dir 1") / testhelpers::makeNfdSyncName(), node3->getPath());
}

void TestUpdateTree::testClear() {
    CPPUNIT_ASSERT(_myTree->_validNodes.empty());

    _myTree->init();
    auto node1 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 1"), NodeType::Directory, OperationType::None, "l1", 0, 0, 12345);
    CPPUNIT_ASSERT(node1->moveTo(_myTree->rootNode()));
    _myTree->insertNode(node1);

    auto node11 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 1.1"), NodeType::Directory, OperationType::None, "l11", 0, 0, 12345);
    CPPUNIT_ASSERT(node11->moveTo(node1));
    _myTree->insertNode(node11);

    auto node111 =
            std::make_shared<Node>(_myTree->side(), Str("File 1.1.1"), NodeType::File, OperationType::None, "l111", 0, 0, 12345);
    CPPUNIT_ASSERT(node111->moveTo(node11));
    _myTree->insertNode(node111);

    CPPUNIT_ASSERT(node1.use_count() == 4); // Referenced by node1, root, node11, _myTree->_nodes
    CPPUNIT_ASSERT(node11.use_count() == 4); // Referenced by node11, node1, node111, _myTree->_nodes
    CPPUNIT_ASSERT(node111.use_count() == 3); // Referenced by node111, node11, _myTree->_nodes

    CPPUNIT_ASSERT(_myTree->_validNodes.size() == 4); // root, node1, node11, node111
    _myTree->clear();
    CPPUNIT_ASSERT(_myTree->_validNodes.size() == 1); // root

    CPPUNIT_ASSERT(node1.use_count() == 1); // Referenced by node1
    CPPUNIT_ASSERT(node11.use_count() == 1); // Referenced by node11
    CPPUNIT_ASSERT(node111.use_count() == 1); // Referenced by node111
}

void TestUpdateTree::testDelete() {
    CPPUNIT_ASSERT(_myTree->_validNodes.empty());
    auto node1 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 1"), NodeType::Directory, OperationType::None, "l1", 0, 0, 12345);
    CPPUNIT_ASSERT(node1->moveTo(_myTree->rootNode()));
    _myTree->insertNode(node1);
    CPPUNIT_ASSERT(_myTree->_validNodes.size() == 1);

    // Delete node later
    CPPUNIT_ASSERT(_myTree->deleteNode(*node1->id(), true));
    CPPUNIT_ASSERT(_myTree->_validNodes.size() == 1);
    CPPUNIT_ASSERT(node1->status() == NodeStatus::ToDelete);

    // Delete node now
    CPPUNIT_ASSERT(_myTree->deleteNode(*node1->id()));
    CPPUNIT_ASSERT(_myTree->_validNodes.size() == 0);
}

void TestUpdateTree::testDeleteNodeIdLess() {
    CPPUNIT_ASSERT(_myTree->_validNodes.empty());
    auto node1 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 1"), NodeType::Directory, OperationType::None, "l1", 0, 0, 12345);
    CPPUNIT_ASSERT(node1->moveTo(_myTree->rootNode()));
    _myTree->insertNode(node1);
    CPPUNIT_ASSERT(_myTree->_validNodes.size() == 1);

    // A node without ID cannot be attached to the tree (Node::moveTo refuses it) but must be deletable without
    // dereferencing its disengaged ID.
    const auto idLessNode = std::make_shared<Node>(_myTree->side(), Str("Dir 2"), NodeType::Directory, OperationType::None,
                                                   std::nullopt, 0, 0, 12345);
    CPPUNIT_ASSERT(!idLessNode->id().has_value());

    // Delete node later
    CPPUNIT_ASSERT(_myTree->deleteNode(idLessNode, true));
    CPPUNIT_ASSERT(idLessNode->status() == NodeStatus::ToDelete);

    // Delete node now: the node is detached, and the nodes registered by ID are left untouched
    CPPUNIT_ASSERT(_myTree->deleteNode(idLessNode));
    CPPUNIT_ASSERT(!idLessNode->parentNode());
    CPPUNIT_ASSERT(_myTree->_validNodes.size() == 1);
    CPPUNIT_ASSERT(_myTree->getNodeById("l1") == node1);
}

void TestUpdateTree::testAll() {
    CPPUNIT_ASSERT(_myTree->_validNodes.empty());
    auto node1 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 1"), NodeType::Directory, OperationType::None, "l1", 0, 0, 12345);
    CPPUNIT_ASSERT(node1->moveTo(_myTree->rootNode()));
    _myTree->insertNode(node1);
    CPPUNIT_ASSERT(_myTree->_validNodes.size() == 1);


    auto node2 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 2"), NodeType::Directory, OperationType::None, "l2", 0, 0, 12345);
    CPPUNIT_ASSERT(node2->moveTo(_myTree->rootNode()));
    auto node3 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 3"), NodeType::Directory, OperationType::None, "l3", 0, 0, 12345);
    CPPUNIT_ASSERT(node3->moveTo(_myTree->rootNode()));
    auto node4 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 4"), NodeType::Directory, OperationType::None, "l4", 0, 0, 12345);
    CPPUNIT_ASSERT(node4->moveTo(_myTree->rootNode()));
    auto node11 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 1.1"), NodeType::Directory, OperationType::None, "l11", 0, 0, 12345);
    CPPUNIT_ASSERT(node11->moveTo(node1));
    auto node111 = std::make_shared<Node>(_myTree->side(), Str("Dir 1.1.1"), NodeType::Directory, OperationType::None, "l111", 0,
                                          0, 12345);
    CPPUNIT_ASSERT(node111->moveTo(node11));
    auto node1111 = std::make_shared<Node>(_myTree->side(), Str("File 1.1.1.1"), NodeType::File, OperationType::None, "l1111", 0,
                                           0, 12345);
    CPPUNIT_ASSERT(node1111->moveTo(node111));
    auto node31 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 3.1"), NodeType::Directory, OperationType::None, "l31", 0, 0, 12345);
    CPPUNIT_ASSERT(node31->moveTo(node3));
    auto node41 =
            std::make_shared<Node>(_myTree->side(), Str("Dir 4.1"), NodeType::Directory, OperationType::None, "l41", 0, 0, 12345);
    CPPUNIT_ASSERT(node41->moveTo(node4));
    auto node411 = std::make_shared<Node>(_myTree->side(), Str("Dir 4.1.1"), NodeType::Directory, OperationType::None, "l411", 0,
                                          0, 12345);
    CPPUNIT_ASSERT(node411->moveTo(node41));
    auto node4111 = std::make_shared<Node>(_myTree->side(), Str("File 4.1.1.1"), NodeType::File, OperationType::None, "l4111", 0,
                                           0, 12345);
    CPPUNIT_ASSERT(node4111->moveTo(node411));

    _myTree->insertNode(node1111);
    _myTree->insertNode(node111);
    _myTree->insertNode(node11);
    _myTree->insertNode(node2);
    _myTree->insertNode(node3);
    _myTree->insertNode(node4);
    _myTree->insertNode(node31);
    _myTree->insertNode(node41);
    _myTree->insertNode(node411);
    _myTree->insertNode(node4111);

    CPPUNIT_ASSERT(_myTree->rootNode()->getPath() == "");
    CPPUNIT_ASSERT(node4->getPath() == "Dir 4");
    CPPUNIT_ASSERT(node41->getPath() == "Dir 4/Dir 4.1");
    CPPUNIT_ASSERT(node411->getPath() == "Dir 4/Dir 4.1/Dir 4.1.1");
    CPPUNIT_ASSERT(node4111->getPath() == "Dir 4/Dir 4.1/Dir 4.1.1/File 4.1.1.1");
    CPPUNIT_ASSERT(node31->getPath() == "Dir 3/Dir 3.1");
}

void TestUpdateTree::testChangeEvents() {
    const auto node =
            std::make_shared<Node>(_myTree->side(), Str("Dir 0"), NodeType::Directory, OperationType::None, "0", 0, 0, 12345);
    CPPUNIT_ASSERT(node->moveTo(_myTree->rootNode()));

    const auto nodeCreate =
            std::make_shared<Node>(_myTree->side(), Str("Dir 1"), NodeType::Directory, OperationType::Create, "l1", 0, 0, 12345);
    CPPUNIT_ASSERT(nodeCreate->moveTo(_myTree->rootNode()));

    const auto nodeEdit =
            std::make_shared<Node>(_myTree->side(), Str("Dir 2"), NodeType::Directory, OperationType::Edit, "l2", 0, 0, 12345);
    CPPUNIT_ASSERT(nodeEdit->moveTo(_myTree->rootNode()));

    const auto nodeMove =
            std::make_shared<Node>(_myTree->side(), Str("Dir 3*"), NodeType::Directory, OperationType::None, "l3", 0, 0, 12345);
    CPPUNIT_ASSERT(nodeMove->moveTo(_myTree->rootNode()));
    nodeMove->setMoveOriginInfos({Str("Dir 3"), _myTree->rootNode()->id().value()});
    nodeMove->setChangeEvents(OperationType::Move);

    const auto nodeDelete =
            std::make_shared<Node>(_myTree->side(), Str("Dir 4"), NodeType::Directory, OperationType::Delete, "l4", 0, 0, 12345);
    CPPUNIT_ASSERT(nodeDelete->moveTo(_myTree->rootNode()));

    const auto nodeMoveEdit =
            std::make_shared<Node>(_myTree->side(), Str("Dir 5*"), NodeType::Directory, OperationType::None, "l5", 0, 0, 12345);
    CPPUNIT_ASSERT(nodeMoveEdit->moveTo(_myTree->rootNode()));

    nodeMoveEdit->setMoveOriginInfos({Str("Dir 5"), _myTree->rootNode()->id().value()});
    nodeMoveEdit->setChangeEvents(OperationType::Move | OperationType::Edit);

    CPPUNIT_ASSERT(!node->hasChangeEvent());
    CPPUNIT_ASSERT(!node->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(nodeCreate->hasChangeEvent(OperationType::Create));
    CPPUNIT_ASSERT(!nodeCreate->hasChangeEvent(OperationType::Edit));
    CPPUNIT_ASSERT(nodeEdit->hasChangeEvent(OperationType::Edit));
    CPPUNIT_ASSERT(nodeMove->hasChangeEvent(OperationType::Move));
    CPPUNIT_ASSERT(nodeDelete->hasChangeEvent(OperationType::Delete));
    CPPUNIT_ASSERT(nodeMoveEdit->hasChangeEvent(OperationType::Edit));
    CPPUNIT_ASSERT(nodeMoveEdit->hasChangeEvent(OperationType::Move));
}

} // namespace KDC
