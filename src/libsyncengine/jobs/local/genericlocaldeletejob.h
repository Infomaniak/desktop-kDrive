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

namespace KDC {

class CacheDirectory;

/**
 * @brief Generic delete job used to delete a local file without any checks.
 */
class GenericLocalDeleteJob : public SyncJob {
    public:
        enum class ForceHardDelete {
            Yes,
            No
        };
        //! \param syncRootPath is the path of the sync root containing the altered items. Links located strictly below it are
        //! never followed when altering the file system (see IoHelper::checkIfPathTraversesLink).
        explicit GenericLocalDeleteJob(SyncPath syncRootPath, SyncPath absolutePath,
                                       const std::shared_ptr<CacheDirectory> cacheDirectory,
                                       ForceHardDelete forceHardDelete = ForceHardDelete::No);

        [[nodiscard]] const SyncPath &absoluteLocalPath() const { return _absoluteLocalPath; }

    protected:
        ExitInfo runJob() override;
        ExitInfo moveToTrashOrHardDeleteIfNeeded(const SyncPath &path);
        ExitInfo hardDelete(const SyncPath &path);

    private:
        //! \return the exit info to report for a failed local deletion. An unclassified system error is remapped to
        //! FileAccessError so that the executor temporarily blacklists the item and restarts the sync instead of
        //! aborting it (see ExecutorWorker::handleExecutorError).
        static ExitInfo deleteFailureExitInfo(const ExitInfo &exitInfo);

        SyncPath _syncRootPath;
        SyncPath _absoluteLocalPath;
        std::shared_ptr<CacheDirectory> _cacheDirectory{nullptr};
        bool _forceHardDelete{false};

        friend class TestLocalJobs;
};

} // namespace KDC
