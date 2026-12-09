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

#include "conflict.h"
#include "libcommonserver/utility/utility.h"

namespace KDC {

Conflict::Conflict(std::shared_ptr<Node> localNode, std::shared_ptr<Node> remoteNode, ConflictType type) :
    _node(localNode),
    _otherNode(remoteNode),
    _type(type) {}

Conflict::~Conflict() {
    _node.reset();
    _otherNode.reset();
}

ReplicaSide Conflict::sideOfEvent(OperationType opType) const {
    if (node()->hasChangeEvent(opType)) {
        return node()->side();
    } else if (otherNode()->hasChangeEvent(opType)) {
        return otherNode()->side();
    } else {
        return ReplicaSide::Unknown;
    }
}

std::shared_ptr<Node> Conflict::localNode() const {
    if (node()->side() == ReplicaSide::Local) {
        return node();
    } else if (otherNode()->side() == ReplicaSide::Local) {
        return otherNode();
    } else {
        return nullptr;
    }
}

std::shared_ptr<Node> Conflict::remoteNode() const {
    return localNode() == _node ? _otherNode : _node;
}

ConflictCmp::ConflictCmp(std::shared_ptr<UpdateTree> localUpdateTree, std::shared_ptr<UpdateTree> remoteUpdateTree) :
    _localUpdateTree(localUpdateTree),
    _remoteUpdateTree(remoteUpdateTree) {}

ConflictCmp::~ConflictCmp() {
    _localUpdateTree.reset();
    _remoteUpdateTree.reset();
}

bool ConflictCmp::operator()(const Conflict &c1, const Conflict &c2) const {
    bool ret = false;

    // Compare conflicts types
    if (c1.type() != c2.type()) {
        ret = (c1.type() > c2.type());
    } else {
        // Compare nodes paths
        std::shared_ptr<Node> localNode;
        SyncPath path1;
        SyncPath path2;
        switch (c1.type()) {
            case ConflictType::MoveParentDelete:
            case ConflictType::CreateParentDelete:
            case ConflictType::MoveDelete:
            case ConflictType::EditDelete:
                // Path of deleted node
                path1 = pathOfEvent(c1, OperationType::Delete);
                path2 = pathOfEvent(c2, OperationType::Delete);
                break;
            case ConflictType::MoveMoveSource:
                // Move origin path of the local node
                localNode = c1.localNode();
                if (localNode) {
                    path1 = c1.node()->moveOriginInfos().path();
                }
                localNode = c2.localNode();
                if (localNode) {
                    path2 = c2.otherNode()->moveOriginInfos().path();
                }
                break;
            case ConflictType::MoveMoveDest:
            case ConflictType::MoveMoveCycle:
            case ConflictType::CreateCreate:
            case ConflictType::EditEdit:
                // Path of local node
                localNode = c1.localNode();
                if (localNode) {
                    path1 = localNode->getPath();
                }
                localNode = c2.localNode();
                if (localNode) {
                    path2 = localNode->getPath();
                }
                break;
            case ConflictType::MoveCreate:
                // Path of the created node
                path1 = pathOfEvent(c1, OperationType::Create);
                path2 = pathOfEvent(c2, OperationType::Create);
                break;
            default:
                break;
        }

        int pathDepth1 = CommonUtility::pathDepth(path1);
        int pathDepth2 = CommonUtility::pathDepth(path2);
        if (pathDepth1 == pathDepth2) {
            // Compare with lexicographical order
            ret = (path1 > path2);
        } else {
            // Compare with depth level
            ret = (pathDepth1 > pathDepth2);
        }
    }

    return ret;
}

SyncPath ConflictCmp::pathOfEvent(const Conflict &conflict, const OperationType optype) const {
    const auto side = conflict.sideOfEvent(optype);
    SyncPath path = (side == ReplicaSide::Local    ? conflict.node()->getPath()
                     : side == ReplicaSide::Remote ? conflict.otherNode()->getPath()
                                                   : std::filesystem::path());

    return path;
}

ConflictQueue::ConflictQueue(const std::shared_ptr<UpdateTree> localUpdateTree,
                             const std::shared_ptr<UpdateTree> remoteUpdateTree) :
    _conflictCmp(localUpdateTree, remoteUpdateTree) {
    initQueue();
}

ConflictQueue::~ConflictQueue() {
    clear();
    _queue.reset();
}

void ConflictQueue::push(Conflict c) {
    _queue->push(c);
    _existingConflictTypes.insert(c.type());
}

void ConflictQueue::clear() {
    while (!_queue->empty()) {
        _queue->pop();
    }
    _existingConflictTypes.clear();
}

void ConflictQueue::removeConflictsOnNodes(const std::unordered_set<NodeId> &nodeIds) {
    if (nodeIds.empty() || _queue->empty()) return;

    std::vector<Conflict> keptConflicts;
    while (!_queue->empty()) {
        Conflict conflict = _queue->top();
        _queue->pop();
        // Keep the conflict if none of its nodes is referenced. Nodes without id are always kept.
        if (const auto &id = conflict.node()->id(); id.has_value() && nodeIds.contains(*id)) continue;
        if (const auto &otherId = conflict.otherNode()->id(); otherId.has_value() && nodeIds.contains(*otherId)) continue;
        keptConflicts.push_back(std::move(conflict));
    }

    _existingConflictTypes.clear();
    for (auto &keptConflict: keptConflicts) {
        _queue->push(keptConflict);
        _existingConflictTypes.insert(keptConflict.type());
    }
}

void ConflictQueue::initQueue() {
    _queue = std::make_unique<std::priority_queue<Conflict, std::vector<Conflict>, ConflictCmp>>(_conflictCmp);
}

} // namespace KDC
