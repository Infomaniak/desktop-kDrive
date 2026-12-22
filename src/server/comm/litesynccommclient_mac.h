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

#include "libcommonserver/vfs/vfs.h"

#include <sys/stat.h>

#include <functional>

namespace KDC {

class LiteSyncCommClientPrivate;

struct LiteSyncStatus {
        enum class State : uint8_t {
            ActivationUnavailable,
            Disabled,
            PermissionDenied,
            ProbeUnavailable,
            SubscriptionNotReady,
            Ready
        };

        State state;
        std::string error;
};

class LiteSyncCommClient {
    public:
        LiteSyncCommClient(LiteSyncCommClient &other) = delete;
        void operator=(const LiteSyncCommClient &) = delete;
        static LiteSyncCommClient *_Nonnull instance(log4cplus::Logger logger, ExecuteCommand executeCommand);
        static bool vfsGetStatus(const SyncPath &absoluteFilePath, VfsStatus &vfsStatus, log4cplus::Logger &logger) noexcept;
        using StatusCallback = std::function<void(LiteSyncStatus)>;
        // The system extension listing is synchronous; call this from a worker thread.
        static void checkStatus(const StatusCallback &callback);
        static LiteSyncStatus waitForStatus();

        ~LiteSyncCommClient();

        bool install(bool &activationDone);
        bool connect();

        bool vfsStart(SyncDbId syncDbId, const SyncPath &folderPath, bool &isPlaceholder, bool &isSyncing);
        bool vfsStop(SyncDbId syncDbId);
        bool vfsDehydratePlaceHolder(const SyncPath &absoluteFilepath, const SyncPath &localSyncPath);
        bool vfsHydratePlaceHolder(const SyncPath &filePath);
        bool vfsSetPinState(const SyncPath &path, const SyncPath &localSyncPath, const std::string_view &pinState);
        bool vfsGetPinState(const SyncPath &path, std::string &pinState);
        bool vfsConvertToPlaceHolder(const SyncPath &filePath, bool isHydrated);
        bool vfsCreatePlaceHolder(const SyncPath &relativePath, const SyncPath &localSyncPath,
                                  const struct stat *_Nonnull fileStat);
        bool vfsUpdateFetchStatus(const SyncPath &tmpFilePath, const SyncPath &filePath, const SyncPath &localSyncPath,
                                  unsigned long long completed, bool &canceled, bool &finished);
        bool vfsUpdateFetchStatus(const SyncPath &absolutePath, const std::string &status);
        bool vfsCancelHydrate(const SyncPath &filePath);
        bool vfsSetThumbnail(const SyncPath &absoluteFilePath, const QPixmap &pixmap);
        bool vfsSetStatus(const SyncPath &path, const SyncPath &localSyncPath, const VfsStatus &vfsStatus);
        bool vfsCleanUpStatuses(const SyncPath &localSyncPath);
        bool vfsGetStatus(const SyncPath &absoluteFilePath, VfsStatus &vfsStatus) noexcept {
            return vfsGetStatus(absoluteFilePath, vfsStatus, _logger);
        }
        bool vfsSetAppExcludeList(const std::string &appList);
        bool vfsGetFetchingAppList(AppTable &appTable);
        bool vfsUpdateMetadata(const SyncPath &absoluteFilePath, const struct stat *_Nonnull fileStat);
        bool vfsIsExcluded(const SyncPath &path);
        bool vfsProcessDirStatus(const SyncPath &path, const SyncPath &localSyncPath);
        void vfsClearFileAttributes(const SyncPath &path);
        bool checkFilesAttributes(const SyncPath &path, const SyncPath &localSyncPath, std::list<SyncPath> &filesToFix);

        void resetConnector(log4cplus::Logger logger, ExecuteCommand executeCommand);

    protected:
        LiteSyncCommClient(log4cplus::Logger logger, ExecuteCommand executeCommand);

        static LiteSyncCommClient *_Nullable _liteSyncCommClient;

    private:
        log4cplus::Logger _logger;
        LiteSyncCommClientPrivate *_Nullable _private{nullptr};
        std::unordered_map<SyncDbId, SyncPath> _folders;

        /**
         * Keeps track of folder with `syncing` status.
         * Key: parent folder path.
         * Value: List of syncing items path.
         */
        std::unordered_map<SyncPath, std::unordered_set<SyncPath>> _syncingFolders;
        std::recursive_mutex _mutex;

        bool sendStatusToFinder(const SyncPath &SyncPath, const VfsStatus &vfsStatus);
};

} // namespace KDC
