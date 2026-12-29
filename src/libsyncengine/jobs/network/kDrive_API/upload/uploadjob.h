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

#include "jobs/network/abstracttokennetworkjob.h"

#include "libcommon/utility/types.h"

namespace KDC {

// Shared single-request upload for UploadJobCreate and UploadJobEdit. Use an upload session for files larger than 1 GB.
class UploadJob : public AbstractTokenNetworkJob {
    public:
        const NodeId &nodeId() const { return _nodeIdOut; }
        SyncTime creationTime() const { return _creationTimeOut; }
        SyncTime modificationTime() const { return _modificationTimeOut; }
        int64_t size() const { return _sizeOut; }

    protected:
        UploadJob(DriveDbId driveDbId, const SyncPath &syncRootPath, const SyncPath &relativeFilePath, SyncTime creationTime,
                  SyncTime modificationTime);

        ExitInfo handleResponse(std::istream &is) override;
        [[nodiscard]] const SyncPath &absoluteFilePath() const { return _absoluteFilePath; }
        [[nodiscard]] ExitInfo checkSourcePath() const;
        void setResult(const NodeId &nodeId, SyncTime creationTime, SyncTime modificationTime, int64_t size);

        [[nodiscard]] SyncTime creationTimeIn() const { return _creationTimeIn; }
        [[nodiscard]] SyncTime modificationTimeIn() const { return _modificationTimeIn; }

    private:
        ExitInfo canRun() override;
        [[nodiscard]] ExitInfo handleUnprocessableEntity(std::istream &inputStream, const Poco::URI &uri) override;
        std::string getSpecificUrl() override;
        std::string contentType() override;

        SyncTime _creationTimeIn = 0;
        const SyncTime _modificationTimeIn = 0;

        void setQueryParameters(Poco::URI &) override;
        virtual void setTargetQueryParameters(Poco::URI &uri) const = 0;
        ExitInfo setData() override;

        ExitInfo readFile();
        ExitInfo readLink();

        const SyncPath _syncRootPath;
        const SyncPath _absoluteFilePath;
        std::string _contentHash;
        NodeId _expectedNodeId; // Identity of the file to upload, captured when the upload is planned

        NodeId _nodeIdOut;
        SyncTime _creationTimeOut = 0;
        SyncTime _modificationTimeOut = 0;
        int64_t _sizeOut = 0;

        LinkType _linkType = LinkType::None;
        SyncPath _linkTarget;
        NodeType _targetType = NodeType::File;
};

class UploadJobCreate : public UploadJob {
    public:
        UploadJobCreate(DriveDbId driveDbId, const SyncPath &syncRootPath, const SyncPath &relativeFilePath,
                        const SyncName &remoteFileName, const RemoteNodeId &remoteParentDirId, SyncTime creationTime,
                        SyncTime modificationTime);

    private:
        void setTargetQueryParameters(Poco::URI &uri) const override;

        const SyncName _remoteFileName;
        RemoteNodeId _remoteParentDirId;
};

class UploadJobEdit : public UploadJob {
    public:
        UploadJobEdit(DriveDbId driveDbId, const SyncPath &syncRootPath, const SyncPath &relativeFilePath,
                      const RemoteNodeId &fileId, SyncTime creationTime, SyncTime modificationTime, int64_t remoteSize = -1);

    protected:
        ExitInfo runJob() noexcept override;

    private:
        void setTargetQueryParameters(Poco::URI &uri) const override;

        const RemoteNodeId _fileId;
        const int64_t _remoteSize;
};

} // namespace KDC
