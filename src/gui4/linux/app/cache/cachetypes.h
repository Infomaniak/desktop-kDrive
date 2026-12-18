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

#include "libcommon/data/account.h"
#include "libcommon/data/drive.h"
#include "libcommon/data/driveavailable.h"
#include "libcommon/data/sync.h"
#include "libcommon/data/user.h"
#include "libcommon/data/error.h"
#include "libcommon/utility/types.h"

#include <Poco/Hash.h>

#include <QString>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace KDC {

struct AvailableDriveKey {
        UserDbId userDbId{0};
        AccountId accountId{0};
        DriveId driveId{0};

        friend bool operator==(const AvailableDriveKey &lhs, const AvailableDriveKey &rhs) = default;
};

class UserDisplayInfo : public User {
    public:
        using User::User;

        [[nodiscard]] const QString &avatarSource() const { return _avatarSource; }
        void setAvatarSource(const QString &avatarSource) { _avatarSource = avatarSource; }

        friend bool operator==(const UserDisplayInfo &lhs, const UserDisplayInfo &rhs) {
            return static_cast<const User &>(lhs) == static_cast<const User &>(rhs) && lhs.avatarSource() == rhs.avatarSource();
        }

    private:
        QString _avatarSource;
};

struct SyncRuntimeInfo {
        SyncStatus status{SyncStatus::Undefined};
        SyncStep step{SyncStep::None};
        int64_t currentFile{0};
        int64_t totalFiles{0};
        int64_t completedSize{0};
        int64_t totalSize{0};
        int64_t estimatedRemainingTime{0};
        // Items listed so far on the slower side, while the synchronization explores its files.
        uint64_t nbManagedItems{0};

        friend bool operator==(const SyncRuntimeInfo &lhs, const SyncRuntimeInfo &rhs) = default;
};

struct SyncContext {
        UserDisplayInfo userDisplayInfo;
        Account accountInfo;
        Drive drive;
        BaseSync syncInfo;
        std::vector<Error> errors;
        std::optional<Error> latestError;

        friend bool operator==(const SyncContext &lhs, const SyncContext &rhs) = default;
};

struct DriveContext {
        UserDisplayInfo userDisplayInfo;
        Account accountInfo;
        Drive drive;
        std::vector<BaseSync> syncInfos;

        friend bool operator==(const DriveContext &lhs, const DriveContext &rhs) = default;
};

struct AvailableDriveContext {
        UserDisplayInfo userDisplayInfo;
        std::optional<Account> accountInfo;
        DriveAvailable availableDrive;
        bool alreadyConfigured{false};
        bool syncCreationPending{false};
        std::optional<Drive> configuredDrive;

        friend bool operator==(const AvailableDriveContext &lhs, const AvailableDriveContext &rhs) = default;
};

struct PendingSyncConfig {
        QString localPath;
        QString defaultLocalPath;
        QString targetPath;
        QString targetNodeId;
        std::vector<NodeId> blackList;
        bool usesDefaultLocalPath{true};
        bool supportVfs{false};
        VirtualFileMode virtualFileMode{VirtualFileMode::Off};
};

} // namespace KDC

template<>
struct std::hash<KDC::AvailableDriveKey> {
        std::size_t operator()(const KDC::AvailableDriveKey &key) const noexcept {
            std::size_t seed = 0;
            Poco::hashCombine(seed, key.userDbId);
            Poco::hashCombine(seed, key.accountId);
            Poco::hashCombine(seed, key.driveId);
            return seed;
        }
};
