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


#include "testnode.h"
#include "update_detection/update_detector/node.h"

using namespace CppUnit;

namespace KDC {

void TestNode::testIsParentValid() {
    const auto node1 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("Dir 1"), NodeType::Directory,
                                              OperationType::None, "l1", 0, 0, 12345);
    const auto node11 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("Dir 1.1"), NodeType::Directory,
                                               OperationType::None, "l11", 0, 0, 12345);
    CPPUNIT_ASSERT(node11->moveTo(node1));

    CPPUNIT_ASSERT(node11->isParentValid(node1));
    CPPUNIT_ASSERT(!node1->isParentValid(node11));
}

void TestNode::testIsParentOf() {
    const auto node1 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("Dir 1"), NodeType::Directory,
                                              OperationType::None, "l1", 0, 0, 12345);
    const auto node11 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("Dir 1.1"), NodeType::Directory,
                                               OperationType::None, "l11", 0, 0, 12345);
    CPPUNIT_ASSERT(node11->moveTo(node1));
    const auto node111 = std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("Dir 1.1.1"), NodeType::Directory,
                                                OperationType::None, "l111", 0, 0, 12345);
    CPPUNIT_ASSERT(node111->moveTo(node11));

    CPPUNIT_ASSERT(node1->isParentOf(node11));
    CPPUNIT_ASSERT(!node11->isParentOf(node1));
    CPPUNIT_ASSERT(!node11->isParentOf(node11));
    CPPUNIT_ASSERT(node1->isParentOf(node111));
    CPPUNIT_ASSERT(node11->isParentOf(node111));
}

namespace {
std::shared_ptr<Node> makeNode(const SyncName &name, const NodeType type, const std::optional<NodeId> &id,
                               const OperationType op = OperationType::None) {
    return std::make_shared<Node>(std::nullopt, ReplicaSide::Local, name, type, op, id, 0, 0, 12345);
}
} // namespace

// Cases that trigger assert(false) in Node::moveTo are only exercised in release builds (NDEBUG).
void TestNode::testMoveTo() {
    // Nominal move to a new parent.
    {
        const auto oldParentNode = makeNode(Str("Old"), NodeType::Directory, "old");
        const auto newParentNode = makeNode(Str("New"), NodeType::Directory, "new");
        const auto node = makeNode(Str("Node"), NodeType::Directory, "node");
        CPPUNIT_ASSERT(node->moveTo(oldParentNode));
        CPPUNIT_ASSERT(node->parentNode() == oldParentNode);
        CPPUNIT_ASSERT(oldParentNode->children().size() == 1);

        CPPUNIT_ASSERT(node->moveTo(newParentNode));
        CPPUNIT_ASSERT(node->parentNode() == newParentNode);
        CPPUNIT_ASSERT(oldParentNode->children().empty());
        CPPUNIT_ASSERT(newParentNode->children().size() == 1);
        CPPUNIT_ASSERT(newParentNode->children().at("node") == node);
    }

    // Null parent detaches the node.
    {
        const auto parentNode = makeNode(Str("Parent"), NodeType::Directory, "parent");
        const auto node = makeNode(Str("Node"), NodeType::Directory, "node");
        CPPUNIT_ASSERT(node->moveTo(parentNode));
        CPPUNIT_ASSERT(node->moveTo(nullptr));
        CPPUNIT_ASSERT(!node->parentNode());
        CPPUNIT_ASSERT(parentNode->children().empty());
    }

    // Move to the current parent is a no-op.
    {
        const auto parentNode = makeNode(Str("Parent"), NodeType::Directory, "parent");
        const auto node = makeNode(Str("Node"), NodeType::Directory, "node");
        CPPUNIT_ASSERT(node->moveTo(parentNode));
        CPPUNIT_ASSERT(node->moveTo(parentNode));
        CPPUNIT_ASSERT(node->parentNode() == parentNode);
        CPPUNIT_ASSERT(parentNode->children().size() == 1);
        CPPUNIT_ASSERT(parentNode->children().at("node") == node);
    }

#ifdef NDEBUG
    // Node without ID.
    {
        const auto parentNode = makeNode(Str("Parent"), NodeType::Directory, "parent");
        const auto node = makeNode(Str("Node"), NodeType::Directory, std::nullopt);
        CPPUNIT_ASSERT(!node->moveTo(parentNode));
        CPPUNIT_ASSERT(!node->parentNode());
        CPPUNIT_ASSERT(parentNode->children().empty());
    }

    // Parent is the node itself.
    {
        const auto node = makeNode(Str("Node"), NodeType::Directory, "node");
        CPPUNIT_ASSERT(!node->moveTo(node));
        CPPUNIT_ASSERT(!node->parentNode());
    }

    // Parent is a descendant of the node.
    {
        const auto node = makeNode(Str("Node"), NodeType::Directory, "node");
        const auto childNode = makeNode(Str("Child"), NodeType::Directory, "child");
        const auto grandChildNode = makeNode(Str("GrandChild"), NodeType::Directory, "grandchild");
        CPPUNIT_ASSERT(childNode->moveTo(node));
        CPPUNIT_ASSERT(grandChildNode->moveTo(childNode));

        CPPUNIT_ASSERT(!node->moveTo(grandChildNode));
        CPPUNIT_ASSERT(!node->parentNode());
        CPPUNIT_ASSERT(grandChildNode->children().empty());
    }
#endif
}

void TestNode::testMoveToSameChildId() {
    // Compatible events (Move + Edit): the nodes are merged and the existing one is detached.
    {
        const auto parentNode = makeNode(Str("Parent"), NodeType::Directory, "parent");
        const auto existingNode =
                std::make_shared<Node>(std::nullopt, ReplicaSide::Local, Str("Existing"), NodeType::File, OperationType::Move,
                                       "same", 0, 0, 12345, Node::MoveOriginInfos(SyncPath("Origin/Existing"), "origin"));
        CPPUNIT_ASSERT(existingNode->moveTo(parentNode));
        const auto node = makeNode(Str("Node"), NodeType::File, "same", OperationType::Edit);

        std::shared_ptr<Node> prevNode = nullptr;
        CPPUNIT_ASSERT(node->moveTo(parentNode, prevNode));
        CPPUNIT_ASSERT(prevNode == existingNode);
        CPPUNIT_ASSERT(node->parentNode() == parentNode);
        CPPUNIT_ASSERT(!existingNode->parentNode());
        CPPUNIT_ASSERT(parentNode->children().size() == 1);
        CPPUNIT_ASSERT(parentNode->children().at("same") == node);
        CPPUNIT_ASSERT(node->hasChangeEvent(OperationType::Move));
        CPPUNIT_ASSERT(node->hasChangeEvent(OperationType::Edit));
    }

#ifdef NDEBUG
    // Incompatible events: the move is refused and nothing changes.
    {
        const auto parentNode = makeNode(Str("Parent"), NodeType::Directory, "parent");
        const auto existingNode = makeNode(Str("Existing"), NodeType::File, "same", OperationType::Create);
        CPPUNIT_ASSERT(existingNode->moveTo(parentNode));
        const auto node = makeNode(Str("Node"), NodeType::File, "same", OperationType::Create);

        std::shared_ptr<Node> prevNode = nullptr;
        CPPUNIT_ASSERT(!node->moveTo(parentNode, prevNode));
        CPPUNIT_ASSERT(!prevNode);
        CPPUNIT_ASSERT(!node->parentNode());
        CPPUNIT_ASSERT(existingNode->parentNode() == parentNode);
        CPPUNIT_ASSERT(parentNode->children().at("same") == existingNode);
    }
#endif
}

} // namespace KDC
