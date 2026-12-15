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

#include "abstractlistingjob.h"
#include "remotesnapshotitemhandler.h"

namespace KDC {

class CsvFullFileListWithCursorJob final : public AbstractListingJob {
    public:
        enum class Zip {
            On,
            Off
        };
        enum class FolderType {
            Regular, // The provided remoteDirId is not the root of the sync folder.
            SyncRoot // The provided remoteDirId is the root of the sync folder.
        };
        CsvFullFileListWithCursorJob(DriveDbId driveDbId, RemoteNodeId remoteDirId, FolderType folderType,
                                     const RemoteNodeIdSet &blacklist = {}, Zip zip = Zip::On);

        /**
         * @brief getItem
         * @param item : item extracted from line of the CSV file
         * @param error : blocking error, stop the process
         * @param ignore : parsing issue, non-blocking, just ignore the item. Also set when the reply ends inside an
         * unterminated quoted name: the missing end-of-file delimiter is then diagnosed at the reply level
         * @param eof : whether the end of file has been reached or not
         * @return if return == true, continue parsing
         */
        bool getItem(RemoteSnapshotItem &item, bool &error, bool &ignore, bool &eof);
        std::string getCursor();
        RemoteNodeId remoteDirId() const { return _remoteDirId; }

        void setFileSharedWatcher() { _fileSharedWatcherIsSet = true; }

    private:
        std::string getSpecificUrl() override;
        std::string contentType() override;
        std::string acceptHeader() override;
        void setQueryParameters(Poco::URI &uri) override;
        void setIsSyncRootListing(const bool isSyncRootListing) { _isSyncRootListing = isSyncRootListing; }

        ExitInfo handleResponse(std::istream &inputStream) override;
        ExitInfo handleError(const std::string &replyBody, const Poco::URI &uri) override;

        RemoteNodeId _remoteDirId;
        Zip _zip = Zip::On;

        std::stringstream _csvStream;
        RemoteSnapshotItemHandler _snapshotItemHandler;
        bool _fileSharedWatcherIsSet{false};
        bool _isSyncRootListing = true;

        friend class TestRemoteFileSystemObserverWorker;
};

} // namespace KDC
