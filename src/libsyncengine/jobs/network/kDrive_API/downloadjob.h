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
#include "jobs/network/kDrive_API/checkhashmatchjob.h"

#include "libcommonserver/vfs/vfs.h"
#include "libcommonserver/io/cachedirectory.h"

#include <functional>

namespace KDC {

class DownloadJob : public AbstractTokenNetworkJob {
    public:
        struct FileDownloadInfo {
                const DriveDbId driveDbId = 0;
                const NodeId remoteFileId;
                const SyncPath localPath;
                const int64_t expectedSize = Poco::Net::HTTPMessage::UNKNOWN_CONTENT_LENGTH;
                const SyncTime creationTime = 0;
                SyncTime modificationTime = 0;
                bool isCreate = false;
        };
        enum class DateTimePolicy {
            IgnoreDateTime,
            ApplyDateTime
        };
        enum class FileType {
            Regular,
            IsLink
        };

        DownloadJob(const std::shared_ptr<Vfs> vfs, std::shared_ptr<CacheDirectory> cacheDirectory,
                    const FileDownloadInfo &fileDownloadInfo, DateTimePolicy dateTimePolicy,
                    const SyncPath &containmentRootPath = {});
        ~DownloadJob() override;

        const RemoteNodeId &remoteNodeId() const { return _fileDownloadInfo.remoteFileId; }
        const SyncPath &localPath() const { return _fileDownloadInfo.localPath; }

        const NodeId &localNodeId() const { return _localNodeId; }
        SyncTime creationTime() const { return _creationTimeOut; }
        SyncTime modificationTime() const { return _modificationTimeOut; }
        [[nodiscard]] int64_t size() const { return _sizeOut; }
        [[nodiscard]] int64_t expectedSize() const { return _fileDownloadInfo.expectedSize; }
        [[nodiscard]] bool shouldDownload() const { return _shouldDownload; }

#if defined(KD_WINDOWS)
        //! Whether the download must prime the cfapi hydration fetch it feeds (Windows only): cfapi registers a
        //! hydration fetch only when an application opens the placeholder, and the transfers of a hydration download
        //! are acknowledged with that fetch's connection key. Set by the file opening flow, whose download starts
        //! while no application has opened the item yet.
        void setPrimeHydrationFetch(const bool newPrimeHydrationFetch) { _primeHydrationFetch = newPrimeHydrationFetch; }
#endif

    private:
        std::string getSpecificUrl() override;
        ExitInfo setData() override { return ExitCode::Ok; }

        ExitInfo canRun() override;
        ExitInfo runJob() noexcept override;
        ExitInfo handleResponse(std::istream &is) override;
        void computeHydrationStatus();
        ExitInfo resolveDownloadNeed();
#if defined(KD_WINDOWS)
        ExitInfo primeHydrationFetchAndWaitForRegistration();
#endif

        ExitInfo createLink(const std::string &mimeType, const std::string &data);
        bool removeTmpFile();
        ExitInfo moveTmpFile();
        //! Returns the root the destination of the download is validated against: the containment root passed by the
        //! caller, or the root of the cache directory when the caller provided none (the sync directory).
        [[nodiscard]] SyncPath effectiveContainmentRoot() const;
        //! Create a tmp file from a std::istream or a std::string
        /*!
          \param istr is a stream used to read the file data.
          \param data is a string containing the file data.
          \param readError will be true if a read error occurred on the input stream.
          \param fetchCanceled will be true if the read on the input stream has been canceled by the user.
          \param fetchFinished will be true if the read on the input stream has succeeded.
          \param fetchError will be true if the read on the input stream has failed.
          \return true if no unexpected error occurred, false otherwise.
        */
        ExitInfo createTmpFile(std::optional<std::reference_wrapper<std::istream>> istr,
                               std::optional<std::reference_wrapper<const std::string>> data, bool &readError, bool &writeError,
                               bool &fetchCanceled, bool &fetchFinished, bool &fetchError);
        //! Create a tmp file from an std::istream
        ExitInfo createTmpFile(std::istream &is, bool &readError, bool &writeError, bool &fetchCanceled, bool &fetchFinished,
                               bool &fetchError);
        //! Create a tmp file from a std::string
        ExitInfo createTmpFile(const std::string &data, bool &writeError);
        static bool hasEnoughPlace(const SyncPath &tmpDirPath, const SyncPath &destDirPath, int64_t neededPlace,
                                   log4cplus::Logger logger);
        ExitInfo applyFileDatesIfRequired(FileType fileType);
        ExitInfo setOutputParameters();

        // Function used to retrieve the free disk space (in bytes) for a given path. Injectable to ease testing.
        static std::function<int64_t(const SyncPath &)> _getFreeDiskSpaceFn;

        const std::shared_ptr<Vfs> _vfs;
        std::shared_ptr<CacheDirectory> _cacheDirectory;
        FileDownloadInfo _fileDownloadInfo;
        DateTimePolicy _dateTimePolicy;

        //! The directory the downloaded item must stay inside: the sync directory for the sync-engine downloads, and
        //! the destination folder for the downloads that target no sync directory (e.g. the file opening flow).
        SyncPath _containmentRootPath;
        bool _shouldDownload = true;
#if defined(KD_WINDOWS)
        bool _primeHydrationFetch = false; // Whether to prime the cfapi hydration fetch (Windows, file opening flow).
#endif

        SyncPath _tmpPath;
        bool _responseHandlingCanceled = false;

        NodeId _localNodeId;
        SyncTime _creationTimeOut = 0; // The effective creation time of the file on the local filesystem, it may differ from
                                       // _creationTimeIn if we fail to set it locally
        SyncTime _modificationTimeOut = 0;
        int64_t _sizeOut = -1; // Do not use 0 here as it is a valid size.

        bool _isHydrated{true};

        friend class TestNetworkJobs;
        friend class TestDownloadJob;
};

} // namespace KDC
