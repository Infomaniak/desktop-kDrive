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

#include "utility/types.h"
#include "libcommonserver/utility/utility.h"
#include "libcommon/utility/logiffail.h"

#include <algorithm>
#include <vector>
#include <optional>
#include <unordered_map>

namespace KDC {

static const SyncPath defaultInvalidPath = ":\0/:\0"; // Invalid path for increased safety
static const NodeId defaultInvalidNodeId = "-1"; // Invalid node id for increased safety

class Node;
using NodeByIdMap = std::unordered_map<NodeId, std::shared_ptr<Node>, StringHashFunction, std::equal_to<>>;

class Node : public std::enable_shared_from_this<Node> {
    public:
        class MoveOriginInfos {
            public:
                MoveOriginInfos() = default;
                MoveOriginInfos(const MoveOriginInfos &) = default;
                MoveOriginInfos(const SyncPath &path, const NodeId &parentNodeId);

                MoveOriginInfos &operator=(const MoveOriginInfos &newMoveOriginInfos);
                const SyncPath &path() const;
                const SyncPath &normalizedPath() const;
                const NodeId &parentNodeId() const;

                void clear();

            private:
                bool isValid() const;
                bool _isValid = false;
                SyncPath _path = defaultInvalidPath;
                SyncPath _normalizedPath = defaultInvalidPath;
                NodeId _parentNodeId = defaultInvalidNodeId;
                friend class Node;
                friend class TestUpdateTreeWorker;
        };

    public:
        const static Node _nullNode;

        Node(const std::optional<DbNodeId> &idb, const ReplicaSide &side, const SyncName &name, NodeType type,
             OperationType changeEvents, const std::optional<NodeId> &id, std::optional<SyncTime> createdAt,
             std::optional<SyncTime> lastmodified, int64_t size);

        Node(const std::optional<DbNodeId> &idb, const ReplicaSide &side, const SyncName &name, NodeType type,
             OperationType changeEvents, const std::optional<NodeId> &id, std::optional<SyncTime> createdAt,
             const std::optional<SyncTime> lastmodified, const int64_t size, const MoveOriginInfos &moveOriginInfos);

        Node(const ReplicaSide &side, const SyncName &name, NodeType type, OperationType changeEvents,
             const std::optional<NodeId> &id, const std::optional<SyncTime> createdAt, const std::optional<SyncTime> lastmodified,
             const int64_t size);

        /**
         * @brief Node
         *
         * Node constructor for temporary nodes only
         * A temporary ID is generated and flag _isTmp is set to true
         *
         * @param side
         * @param name
         * @param type
         * @param parentNode
         */
        Node(const ReplicaSide &side, const SyncName &name, const NodeType type);

        bool operator==(const Node &n) const;

        inline std::optional<DbNodeId> idb() const { return _idb; }
        inline ReplicaSide side() const { return _side; }
        inline const SyncName &name() const { return _name; }
        const SyncName &normalizedName();
        inline NodeType type() const { return _type; }
        inline InconsistencyType inconsistencyType() const { return _inconsistencyType; }
        inline OperationType changeEvents() const { return _changeEvents; }
        inline std::optional<SyncTime> createdAt() const { return _createdAt; }
        inline std::optional<SyncTime> modificationTime() const { return _lastModified; }
        inline int64_t size() const { return _size; }

        // The return value should never be `std::nullopt`. It starts with the "tmp_" prefix if and only if the node is a
        // temporary node of the update tree, i.e., if `isTmp()` returns `true`.
        inline std::optional<NodeId> id() const { return _id; }
        inline std::optional<NodeId> previousId() const { return _previousId; }

        inline NodeStatus status() const { return _status; }
        inline std::shared_ptr<Node> parentNode() const { return _parentNode; }
        inline const MoveOriginInfos &moveOriginInfos() const { return _moveOriginInfos; }
        inline bool hasConflictAlreadyConsidered(const ConflictType conf) const {
            return std::count(_conflictsAlreadyConsidered.cbegin(), _conflictsAlreadyConsidered.cend(), conf) > 0;
        }

        inline void setIdb(const std::optional<DbNodeId> &idb) { _idb = idb; }
        void setName(const SyncName &name);
        inline void setInconsistencyType(InconsistencyType newInconsistencyType) { _inconsistencyType = newInconsistencyType; }
        inline void setCreatedAt(const std::optional<SyncTime> &createdAt) { _createdAt = createdAt; }
        inline void setModificationTime(const std::optional<SyncTime> &lastmodified) { _lastModified = lastmodified; }
        inline void setSize(int64_t size) { _size = size; }
        inline void setPreviousId(const std::optional<NodeId> &previousNodeId) { _previousId = previousNodeId; }

        /**
         * @brief Link a node to a parent.
         * @param parentNode is the new parent.
         * @param prevNode is the detached child resulting of an eventual merge.
         * @return True if the parent has been set; otherwise, false.
         */
        bool moveTo(std::shared_ptr<Node> parentNode, std::shared_ptr<Node> &prevNode);

        /**
         * @brief Link a node to a parent.
         * @param parentNode is the new parent.
         * @return True if the parent has been set; otherwise, false.
         */
        bool moveTo(std::shared_ptr<Node> parentNode);

        /**
         * @brief Detach the node from its parent
         */
        void detach();

        /**
         * @brief Set a new ID.
         * @param nodeId is the new node ID.
         * @return True if the node ID has been set; otherwise, false.
         */
        bool setId(const std::optional<NodeId> &nodeId);

        /**
         * @brief Unlink the parent and children.
         */
        void clear();

        inline void setMoveOriginInfos(const MoveOriginInfos &moveOriginInfos) { _moveOriginInfos = moveOriginInfos; }
        inline void clearMoveOriginInfos() { _moveOriginInfos.clear(); }
        inline void setStatus(const NodeStatus &status) { _status = status; }

        inline const auto &children() const { return _childrenById; }

        /**
         * @brief Retrieve a child node based on its name and optionally its id.
         * @param name The name of the child to find.
         * @param nodeId Optionally the id of the child to find.
         * @return A pointer to the node if found, `nullptr` otherwise.
         */
        std::shared_ptr<Node> findChild(const SyncName &name, const NodeId &nodeId = "");

        std::shared_ptr<Node> findChildById(const NodeId &nodeId);

        /**
         * @brief Retrieve the child node based on its name, which is assumed to be normalized. Filter out the nodes with change
         * events of type `except`.
         * @param normalizedName Make sure to provide a normalized name.
         * @param except The event type to filter out.
         * @return A pointer to the node if found, `nullptr` otherwise.
         */
        std::shared_ptr<Node> getChildExcept(const SyncName &normalizedName, OperationType except);

        void setChangeEvents(OperationType ops);
        void insertChangeEvent(OperationType op);
        void clearChangeEvents() { _changeEvents = OperationType::None; }
        bool hasChangeEvent() const { return _changeEvents != OperationType::None; }
        bool hasChangeEvent(const OperationType op) const { return (_changeEvents & op) == op; }
        bool hasInvalidEvents() const;

        void insertConflictAlreadyConsidered(const ConflictType &conf) { _conflictsAlreadyConsidered.push_back(conf); }
        void clearConflictAlreadyConsidered() { _conflictsAlreadyConsidered.clear(); }

        bool isEditFromDeleteCreate() const;

        [[nodiscard]] bool isRoot() const;
        [[nodiscard]] bool isCommonDocumentsFolder() const;
        [[nodiscard]] bool isSharedFolder() const;
        [[nodiscard]] bool isSpecialFolder() const;
        [[nodiscard]] bool isParentOf(const std::shared_ptr<const Node> &potentialChild) const;

        [[nodiscard]] SyncPath getPath() const;

        [[nodiscard]] bool isTmp() const;
        inline void setIsTmp(bool newIsTmp) { _isTmp = newIsTmp; }
        [[nodiscard]] bool isValid() const;

        static std::wstring formatNode(const std::shared_ptr<const Node> &node);
        static std::wstring formatNodeWithParent(const std::shared_ptr<const Node> &node,
                                                 const std::shared_ptr<const Node> &parentNode);

    private:
        [[nodiscard]] bool isParentValid(const std::shared_ptr<const Node> &parentNode) const;

        std::optional<DbNodeId> _idb = std::nullopt;
        ReplicaSide _side = ReplicaSide::Unknown;
        SyncName _name;
        SyncName _normalizedName;
        InconsistencyType _inconsistencyType = InconsistencyType::None;
        NodeType _type = NodeType::Unknown;
        OperationType _changeEvents = OperationType::None;
        std::optional<NodeId> _id = std::nullopt;
        std::optional<NodeId> _previousId = std::nullopt;
        std::optional<SyncTime> _createdAt = std::nullopt;
        std::optional<SyncTime> _lastModified = std::nullopt;
        int64_t _size = 0;
        NodeStatus _status = NodeStatus::Unprocessed; // node was already processed during reconciliation
        NodeByIdMap _childrenById;
        std::shared_ptr<Node> _parentNode;
        // For moved items
        MoveOriginInfos _moveOriginInfos;
        // For conflicts resolutions
        std::vector<ConflictType> _conflictsAlreadyConsidered;

        bool _isTmp = false;

        friend class TestNode;
        friend class TestUpdateTreeWorker;
        friend class TestPlatformInconsistencyChecker;
};

} // namespace KDC
