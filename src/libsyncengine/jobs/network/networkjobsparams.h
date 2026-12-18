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

#include <string>
#include <cstdint>

namespace KDC {
static constexpr int threadPoolMaxCapacity = 10;
static constexpr int threadPoolMinCapacity = 3;
static constexpr uint64_t chunkMaxSize = 100 * 1024 * 1024; // 100MB
static constexpr uint64_t chunkMinSize = 10 * 1024 * 1024; // 10MB
static constexpr int64_t bigFileThreshold = 100 * 1024 * 1024; // if file size > 100MB -> start upload session
static constexpr uint64_t optimalTotalChunks = 200;
static constexpr uint64_t maxTotalChunks = 10000; // Theoretical max. file size 10'000 * 100MB = 1TB
static constexpr uint64_t maxNumberParallelBigDownloads = 3; // Download max. 3 big files in parallel

/*
 * Static string
 */
// Content types
static const std::string mimeTypeJson = "application/json";
static const std::string mimeTypeOctetStream = "application/octet-stream";
static const std::string mimeTypeImageJpeg = "image/jpeg";
static const std::string mimeTypeTextCsv = "text/csv";

// Link content types
static const std::string mimeTypeSymlink = "inode/symlink";
static const std::string mimeTypeSymlinkFolder = "inode/folder-symlink";
static const std::string mimeTypeHardlink = "inode/hardlink";
static const std::string mimeTypeFinderAlias = "application/x-macos";
static const std::string mimeTypeJunction = "inode/junction";

// OAuth
const std::string grantTypeKey = "grant_type";
const std::string codeVerifierKey = "code_verifier";
const std::string responseTypeKey = "response_type";
const std::string clientIdKey = "client_id";
const std::string grantTypeAuthorization = "authorization_code";
const std::string usernameKey = "username";
const std::string grantTypePassword = "password";
const std::string accessTypeKey = "access_type";
const std::string passwordKey = "password";
const std::string durationKey = "duration";
const std::string infiniteKey = "infinite";

const std::string refreshTokenKey = "refresh_token";

// Reply keys
static const std::string resultKey = "result";

static const std::string dataKey = "data";
static const std::string cursorKey = "cursor";
static const std::string hasMoreKey = "has_more";
static const std::string tokenKey = "token";
static const std::string uploadUrlKey = "upload_url";
static const std::string preferenceKey = "preference";
static const std::string preferencesKey = "preferences";

static const std::string changesKey = "changes";
static const std::string actionsKey = "actions";
static const std::string actionsFilesKey = "actions_files";
static const std::string actionKey = "action";
static const std::string fileIdKey = "file_id";
static const std::string fileTypeKey = "file_type";
static const std::string timestampKey = "timestamp";
static const std::string createdAtKey = "created_at";
static const std::string lastModifiedAtKey = "last_modified_at";
static const std::string lastModifiedByKey = "last_modified_by";
static const std::string executedAtKey = "executed_at";
static const std::string addedAtKey = "added_at";
static const std::string pathKey = "path";
static const std::string destinationKey = "destination";

static const std::string filesKey = "files";
static const std::string idKey = "id";
static const std::string parentIdKey = "parent_id";
static const std::string nameKey = "name";
static const std::string typeKey = "type";
static const std::string sizeKey = "size";
static const std::string visibilityKey = "visibility";
static const std::string accountKey = "account";
static const std::string accountIdKey = "account_id";
static const std::string driveIdKey = "drive_id";
static const std::string driveNameKey = "drive_name";
static const std::string kSuiteKey = "k_suite";
static const std::string accountAdminKey = "account_admin";
static const std::string capabilitiesKey = "capabilities";
static const std::string canWriteKey = "can_write";
static const std::string canShowKey = "can_show";
static const std::string redirectUriKey = "redirect_uri";
static const std::string symbolicLinkKey = "symbolic_link";
static const std::string updatedByKey = "updated_by";
static const std::string displayNameKey = "display_name";
static const std::string firstNameKey = "first_name";
static const std::string emailKey = "email";
static const std::string avatarKey = "avatar";
static const std::string isStaffKey = "is_staff";
static const std::string updatedAtKey = "updated_at";
static const std::string versionsKey = "versions";
static const std::string hashKey = "hash";
static const std::string chunkSizeKey = "chunk_size";

static const std::string totalNbItemKey = "total";
static const std::string pageKey = "page";
static const std::string pagesKey = "pages";
static const std::string itemsPerPageKey = "items_per_page";
static const std::string conflictKey = "conflict";
static const std::string conflictErrorValue = "error";

static const std::string inMaintenanceKey = "in_maintenance";
static const std::string maintenanceAtKey = "maintenance_at";
static const std::string maintenanceReasonKey = "maintenance_reason";
static const std::string maintenanceTypesKey = "maintenance_types";

static const std::string colorKey = "color";
static const std::string logoKey = "logo";

static const std::string errorCodePathKey = "/Error/Code";

static const std::string dirKey = "dir";
static const std::string fileKey = "file";
static const std::string urlKey = "url";

static const std::string asleepKey = "asleep";
static const std::string wakingUpKey = "waking_up";

/// Action type
enum class ActionCode {
    ActionCodeCreate,
    ActionCodeRename,
    ActionCodeEdit,
    ActionCodeAccess,
    ActionCodeTrash, // The file has been put into the trash
    ActionCodeTrashInherited, // The parent of an item has been put into the trash: this action should be filtered out thanks to
                              // the backend API. Meanwhile, it is ignored.
    ActionCodeDelete, // The file has been completely deleted from the trash
    ActionCodeMoveIn,
    ActionCodeMoveOut,
    ActionCodeRestore,
    ActionCodeRestoreFileShareCreate,
    ActionCodeRestoreFileShareDelete,
    ActionCodeRestoreShareLinkCreate,
    ActionCodeRestoreShareLinkDelete,
    ActionCodeAccessRightInsert,
    ActionCodeAccessRightUpdate,
    ActionCodeAccessRightRemove,
    ActionCodeAccessRightUserInsert,
    ActionCodeAccessRightUserUpdate,
    ActionCodeAccessRightUserRemove,
    ActionCodeAccessRightTeamInsert,
    ActionCodeAccessRightTeamUpdate,
    ActionCodeAccessRightTeamRemove,
    ActionCodeAccessRightMainUsersInsert,
    ActionCodeAccessRightMainUsersUpdate,
    ActionCodeAccessRightMainUsersRemove,
    ActionCodeUnknown
};

/// Visibility
static const std::string isRootKey = "is_root";
static const std::string isTeamSpaceKey = "is_team_space";
static const std::string isSharedSpaceKey = "is_shared_space";
/// Items per page
static const std::string nbItemPerPage = "1000"; // Default # of items max returned per page

/// Errors
static const std::string errorKey = "error";
static const std::string errorsKey = "errors";
static const std::string reasonKey = "reason";
static const std::string codeKey = "code";
static const std::string descriptionKey = "description";
static const std::string contextKey = "context";
static const std::string modelKey = "model";

/// Error codes
enum class NetworkErrorCode {
    ForbiddenError,
    NotAuthorized,
    ProductMaintenance,
    DriveIsInMaintenanceError,
    FileShareLinkAlreadyExists,
    ObjectNotFound,
    InvalidGrant,
    ValidationFailed,
    ValidationRuleSymbolicLinkTargetRule,
    UploadNotTerminatedError,
    UploadError,
    DestinationAlreadyExists,
    ConflictError,
    AccessDenied,
    LockError,
    LimitExceededError,
    QuotaExceededError,
    PermissionDenied,
    UnknownError, // None of the handled errors
    EnumEnd
};

enum class NetworkErrorReason {
    RefreshTokenRevoked,
    NotRenew,
    Technical,
    UnknownReason // None of the handled reasons
};

ActionCode getActionCode(const std::string &action) noexcept;

NetworkErrorCode getNetworkErrorCode(const std::string &errorCode) noexcept;

NetworkErrorReason getNetworkErrorReason(const std::string &errorCode) noexcept;


/// Error descriptions
static const std::string storageObjectIsNotOk = "storage_object_is_not_ok";

} // namespace KDC
