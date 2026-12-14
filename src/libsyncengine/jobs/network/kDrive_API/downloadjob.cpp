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

#include "downloadjob.h"

#include "libcommonserver/io/filestat.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/utility/utility.h"

#include "libcommon/utility/utility.h"

#if defined(KD_MACOS) || defined(KD_LINUX)
#include <unistd.h>
#endif

#include "utility/timerutility.h"

#include <fstream>
#include <thread>

#include <Poco/File.h>
#include <Poco/Net/HTTPRequest.h>

namespace KDC {

#define BUF_SIZE 4096 * 1000 // 4MB
#define NOTIFICATION_DELAY 1000 // 1'000ms => 1 sec
#define TRIALS 5
#define READ_PAUSE_SLEEP_PERIOD 100 // 0.1 s
#define READ_RETRIES 10
#define READ_RETRIES_NETWORK_LOST 100

#if defined(KD_WINDOWS)
// The hydration fetch of the placeholder (Windows): the download waits for cfapi to register the fetch before
// starting the transfer, since updateFetchStatus reports a cancellation until then. The registration is a local
// operation of the cloud filter, and the check period only bounds the extra latency of the normal case.
static constexpr int64_t hydrationFetchRegistrationTimeoutMs = 10000; // 10 s
static constexpr int64_t hydrationFetchRegistrationCheckPeriodMs = 50; // 50 ms
#endif

std::function<int64_t(const SyncPath &)> DownloadJob::_getFreeDiskSpaceFn = [](const SyncPath &path) {
    return Utility::getFreeDiskSpace(path);
};


DownloadJob::DownloadJob(const std::shared_ptr<Vfs> vfs, std::shared_ptr<CacheDirectory> cacheDirectory,
                         const FileDownloadInfo &fileDownloadInfo, DateTimePolicy dateTimePolicy,
                         const SyncPath &containmentRootPath) :
    AbstractTokenNetworkJob(ApiType::Drive, 0, fileDownloadInfo.driveDbId, 0, false),
    _vfs(vfs),
    _cacheDirectory(cacheDirectory),
    _fileDownloadInfo(fileDownloadInfo),
    _dateTimePolicy(dateTimePolicy),
    _containmentRootPath(containmentRootPath) {
    _httpMethod = Poco::Net::HTTPRequest::HTTP_GET;
    _apiVersion = 2;

    _customTimeout = 60;
    _trials = TRIALS;


    if (!_cacheDirectory) {
        // If no cache directory have been provided, fallback to creating a temporary cache directory into parent folder.
        _cacheDirectory = std::make_shared<CacheDirectory>(_fileDownloadInfo.localPath.parent_path());
    }
}

DownloadJob::~DownloadJob() {
    // Remove tmp file
    // For a remote CREATE operation, the tmp file should no longer exist, but if an error occurred in handleResponse, it must
    // be deleted.
    if (!removeTmpFile() && !_fileDownloadInfo.isCreate) {
        LOGW_WARN(_logger, L"Failed to remove tmp file: " << Utility::formatSyncPath(_tmpPath));
    }
}

std::string DownloadJob::getSpecificUrl() {
    std::string str = AbstractTokenNetworkJob::getSpecificUrl();
    str += "/files/";
    str += _fileDownloadInfo.remoteFileId;
    str += "/download";

    return str;
}

ExitInfo DownloadJob::canRun() {
    if (_fileDownloadInfo.remoteFileId.empty() || _fileDownloadInfo.localPath.empty()) {
        LOG_WARN(_logger, "Missing mandatory inputs! ");
        return ExitCode::LogicError;
    }

    if (bypassCheck()) {
        return ExitCode::Ok;
    }

    // Check that we can create the item here
    bool exists = false;
    IoError ioError = IoError::Success;
    if (!IoHelper::checkIfPathExists(_fileDownloadInfo.localPath, exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(_logger,
                  L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(_fileDownloadInfo.localPath, ioError));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    if (_fileDownloadInfo.isCreate && exists) {
        LOGW_DEBUG(_logger, L"Item with " << Utility::formatSyncPath(_fileDownloadInfo.localPath)
                                          << L" already exists. Aborting current sync and restarting.");
        return {ExitCode::DataError, ExitCause::FileExists};
    }

    return ExitCode::Ok;
}

void DownloadJob::computeHydrationStatus() {
    VfsStatus vfsStatus;
    ExitInfo exitInfo = ExitCode::Ok;
    if (_vfs) exitInfo = _vfs->status(_fileDownloadInfo.localPath, vfsStatus);
    _isHydrated = !_vfs || (exitInfo && vfsStatus.isHydrated);
}

ExitInfo DownloadJob::resolveDownloadNeed() {
    _shouldDownload = true;

    CheckHashMatchJob hashJob(_fileDownloadInfo.driveDbId, _fileDownloadInfo.localPath, _fileDownloadInfo.remoteFileId,
                              _fileDownloadInfo.expectedSize);
    if (const ExitInfo exitInfo = hashJob.runSynchronously(); !exitInfo) {
        LOGW_DEBUG(_logger, L"CheckHashMatchJob failed: " << exitInfo << L" Proceeding DownloadJob normally.");
        return exitInfo;
    }
    _shouldDownload = !hashJob.hashMatch();

    if (!_shouldDownload) {
        LOGW_DEBUG(_logger, L"Changing last modified date without downloading : hash match");
        if (const ExitInfo exitInfo = applyFileDatesIfRequired(FileType::Regular); !exitInfo) {
            LOGW_DEBUG(_logger, L"applyFileDatesIfRequired failed: " << exitInfo << L" Proceeding DownloadJob normally.");
            _shouldDownload = true;
            return exitInfo;
        }
        if (const ExitInfo exitInfo = setOutputParameters(); !exitInfo) {
            LOGW_DEBUG(_logger, L"setOutputParameters failed: " << exitInfo << L" Proceeding DownloadJob normally.");
            _shouldDownload = true;
            return exitInfo;
        }
    }
    return ExitCode::Ok;
}

ExitInfo DownloadJob::runJob() noexcept {
    // Refuse to process an item that is not located under its containment root (the sync directory, or the
    // destination folder for the downloads that target no sync directory) or whose path traverses a symbolic link:
    // dates or virtual file metadata updates, as well as content replacement, could otherwise be applied to an item
    // located outside of that directory.
    if (const auto checkIfPathTraversesLinkError =
                IoHelper::checkIfPathTraversesLink(_fileDownloadInfo.localPath, effectiveContainmentRoot());
        checkIfPathTraversesLinkError != IoError::Success && checkIfPathTraversesLinkError != IoError::NoSuchFileOrDirectory) {
        LOGW_WARN(_logger, L"Error in IoHelper::checkIfPathTraversesLink: "
                                   << Utility::formatIoError(_fileDownloadInfo.localPath, checkIfPathTraversesLinkError));
        return IoHelper::toExitInfo(checkIfPathTraversesLinkError, {ExitCode::SystemError, ExitCause::PathContainsSymlink});
    }

    if (_fileDownloadInfo.isCreate) return AbstractTokenNetworkJob::runJob();

    computeHydrationStatus();
    if (_isHydrated) {
        const ExitInfo exitInfo = resolveDownloadNeed();
        if (!_shouldDownload && exitInfo) return ExitCode::Ok;
        LOGW_DEBUG(_logger, L"resolveDownloadNeed: proceeding with download - " << exitInfo);
    }

    if (_vfs && !_isHydrated) {
        // Update placeholder size on file system before hydration
        FileStat filestat;
        IoError ioError = IoError::Success;
        if (!IoHelper::getFileStat(_fileDownloadInfo.localPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive)) {
            LOGW_WARN(_logger,
                      L"Error in IoHelper::getFileStat: " << Utility::formatIoError(_fileDownloadInfo.localPath, ioError));
            return ExitCode::SystemError;
        }
        if (ioError == IoError::NoSuchFileOrDirectory) {
            LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::SystemError, ExitCause::NotFound};
        } else if (ioError == IoError::AccessDenied) {
            LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }

        if (const ExitInfo exitInfo =
                    _vfs->updateMetadata(_fileDownloadInfo.localPath, filestat.creationTime, filestat.modificationTime,
                                         _fileDownloadInfo.expectedSize, std::to_string(filestat.inode));
            !exitInfo) {
            LOGW_WARN(_logger,
                      L"Update metadata failed " << exitInfo << L" " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return exitInfo;
        }

        if (const ExitInfo exitInfo = _vfs->forceStatus(_fileDownloadInfo.localPath, VfsStatus({.isSyncing = true})); !exitInfo) {
            LOGW_WARN(_logger,
                      L"Error in vfsForceStatus: " << Utility::formatSyncPath(_fileDownloadInfo.localPath) << L": " << exitInfo);
            return exitInfo;
        }

#if defined(KD_WINDOWS)
        // Prime the cfapi hydration fetch of the placeholder and wait for its registration before starting the
        // transfer (see primeHydrationFetchAndWaitForRegistration).
        if (const ExitInfo exitInfo = primeHydrationFetchAndWaitForRegistration(); !exitInfo) return exitInfo;
#endif
    }
    return AbstractTokenNetworkJob::runJob();
}

#if defined(KD_WINDOWS)
ExitInfo DownloadJob::primeHydrationFetchAndWaitForRegistration() {
    // The transfers of this download are acknowledged with the connection key of an active cfapi hydration fetch
    // (CloudProvider::updateTransfer), and cfapi registers a fetch only when an application opens the placeholder.
    // A download that starts while no reader has opened the item (the file opening flow) must therefore prime the
    // fetch the way the shell would (CfHydratePlaceholder): cfapi registers it and this download feeds it. The
    // syncing status set by the caller makes the MAKE_AVAILABLE_LOCALLY_DIRECT command fired by the fetch be
    // skipped: the item is already being hydrated by this very download. Priming must happen after the metadata
    // update done by the caller (CfUpdatePlaceholder verifies that the placeholder is in sync, and an active
    // hydration fetch takes it out of sync). The call blocks until the hydration completes, hence the detached
    // thread.
    if (_primeHydrationFetch) {
        std::jthread([vfs = _vfs, path = _fileDownloadInfo.localPath] { vfs->hydrate(path); }).detach();

        // The download feeds the hydration fetch of the placeholder with updateFetchStatus, which reports a
        // cancellation as long as cfapi has not registered the fetch: wait for the registration before starting
        // the transfer, so that the first update cannot beat it. The hydrate call blocks until the hydration
        // completes, hence the detached thread; only the registration is awaited here, at most for
        // hydrationFetchRegistrationTimeoutMs, after which the download fails like any failed hydration.
        const auto registrationDeadline =
                std::chrono::steady_clock::now() + std::chrono::milliseconds(hydrationFetchRegistrationTimeoutMs);
        bool registered = false;
        while (!(registered = _vfs->isHydrationFetchRegistered(_fileDownloadInfo.localPath)) && !isAborted() &&
               std::chrono::steady_clock::now() < registrationDeadline) {
            Utility::msleep(hydrationFetchRegistrationCheckPeriodMs);
        }
        if (isAborted()) {
            // The request has been canceled while the hydration fetch was being primed. The caller canceled the
            // hydration before the fetch was registered, which was a no-op: cancel the hydration again now, so that
            // the late registration of the fetch cannot fire MAKE_AVAILABLE_LOCALLY_DIRECT and start a download for
            // a canceled request.
            _vfs->cancelHydrate(_fileDownloadInfo.localPath, ExitInfo(ExitCode::OperationCanceled, ExitCause::OperationCanceled));
            LOGW_INFO(_logger, L"Download canceled while priming the hydration fetch of the item - "
                                       << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::OperationCanceled, ExitCause::OperationCanceled};
        }
        if (!registered) {
            LOGW_WARN(_logger, L"The hydration fetch of the item was not registered before the timeout: "
                                       << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::SystemError, ExitCause::Unknown};
        }
    }
    return ExitCode::Ok;
}
#endif

ExitInfo DownloadJob::handleResponse(std::istream &is) {
    // Get Mime type
    std::string contentType;
    contentType = httpResponse().get("Content-Type", "");

    std::string mimeType;
    if (!contentType.empty()) {
        std::vector<std::string> contentTypeElts = Utility::splitStr(contentType, ';');
        mimeType = contentTypeElts[0];
    }

    FileType fileType = FileType::Regular;
    std::string linkData;
    if (mimeType == mimeTypeSymlink || mimeType == mimeTypeSymlinkFolder || mimeType == mimeTypeHardlink ||
        (mimeType == mimeTypeFinderAlias && CommonUtility::isMac()) ||
        (mimeType == mimeTypeJunction && CommonUtility::isWindows())) {
        // Read link data
        getStringFromStream(is, linkData);
        if (linkData.empty()) {
            LOGW_WARN(_logger, L"Link target data is empty: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::SystemError, ExitCause::OperationCanceled};
        }
        fileType = FileType::IsLink;
    }

    // Process download
    if (fileType == FileType::IsLink) {
        // Create link
        LOG_DEBUG(_logger, "Create link: mimeType=" << mimeType);
        if (const ExitInfo exitInfo = createLink(mimeType, linkData); !exitInfo) {
            if (exitInfo.code() == ExitCode::LogicError && exitInfo.cause() == ExitCause::InvalidArgument) {
                // Cannot happen - linkData is necessarily non-empty here
                return {ExitCode::SystemError, ExitCause::OperationCanceled};
            }
            return exitInfo;
        }
    } else {
        // Create file
        bool readError = false;
        bool writeError = false;
        bool fetchCanceled = false;
        bool fetchFinished = false;
        bool fetchError = false;
        ExitInfo moveExitInfo{ExitCode::Ok};
        if (const auto exitInfo = createTmpFile(is, readError, writeError, fetchCanceled, fetchFinished, fetchError); !exitInfo) {
            LOGW_WARN(_logger, L"Error in createTmpFile");
            return exitInfo;
        }

        _responseHandlingCanceled = isAborted() || readError || writeError || fetchCanceled || fetchError;

        if (!_responseHandlingCanceled) {
            if (_vfs && !_isHydrated && !fetchFinished) { // updateFetchStatus is used only for hydration.
                // Update fetch status
                if (ExitInfo exitInfo = _vfs->updateFetchStatus(_tmpPath, _fileDownloadInfo.localPath, getProgress(),
                                                                fetchCanceled, fetchFinished);
                    !exitInfo) {
                    LOGW_WARN(_logger, L"Error in vfsUpdateFetchStatus: " << Utility::formatSyncPath(_fileDownloadInfo.localPath)
                                                                          << L" : " << exitInfo);
                    fetchError = true;
                } else if (fetchCanceled) {
                    LOGW_WARN(_logger, L"Update fetch status canceled: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                } else if (!fetchFinished) {
                    LOGW_WARN(_logger,
                              L"Update fetch status not terminated: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                }
                _responseHandlingCanceled = fetchCanceled || fetchError || (!fetchFinished);
            } else if (_isHydrated) {
                // Replace file by tmp one
                moveExitInfo = moveTmpFile();
                if (!moveExitInfo) {
                    LOGW_WARN(_logger, L"Failed to replace file by tmp one: " << Utility::formatExitInfo(_tmpPath, moveExitInfo));
                    writeError = true;
                }

                _responseHandlingCanceled = writeError;
            }
        }

        if (_responseHandlingCanceled) {
            if (isAborted() || fetchCanceled) {
                // Download aborted or canceled by the user
                return {ExitCode::Ok, ExitCause::OperationCanceled};
            } else if (readError) {
                // Download issue
                return {ExitCode::BackError, ExitCause::InvalidSize};
            } else if (const std::streamsize neededPlace =
                               httpResponse().getContentLength() == Poco::Net::HTTPMessage::UNKNOWN_CONTENT_LENGTH
                                       ? BUF_SIZE
                                       : (httpResponse().getContentLength() - getProgress());
                       !hasEnoughPlace(_tmpPath, _fileDownloadInfo.localPath, neededPlace, _logger)) {
                return {ExitCode::SystemError, ExitCause::NotEnoughDiskSpace};
            } else if (!moveExitInfo) {
                return moveExitInfo;
            } else {
                return {ExitCode::SystemError, ExitCause::FileAccessError};
            }
        }
    }

    if (const auto exitInfo = applyFileDatesIfRequired(fileType); !exitInfo) return exitInfo;

    return setOutputParameters();
}

ExitInfo DownloadJob::applyFileDatesIfRequired(const FileType fileType) {
    if (_dateTimePolicy != DateTimePolicy::ApplyDateTime) return ExitCode::Ok;

    if (const IoError ioError = IoHelper::setFileDates(_fileDownloadInfo.localPath, _fileDownloadInfo.creationTime,
                                                       _fileDownloadInfo.modificationTime, fileType == FileType::IsLink);
        ioError == IoError::Unknown) {
        LOGW_WARN(_logger, L"Error in IoHelper::setFileDates: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
        // Do nothing (remote file will be updated during the next sync)
        sentry::Handler::captureMessage(sentry::Level::Warning, "DownloadJob::handleResponse", "Unable to set file dates");
    } else if (ioError == IoError::NoSuchFileOrDirectory) {
        LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
        return {ExitCode::SystemError, ExitCause::NotFound};
    } else if (ioError == IoError::AccessDenied) {
        LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }
    return ExitCode::Ok;
}

ExitInfo DownloadJob::setOutputParameters() {
    FileStat filestat;
    IoError ioError = IoError::Success;
    if (!IoHelper::getFileStat(_fileDownloadInfo.localPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(_logger, L"Error in IoHelper::getFileStat: " << Utility::formatIoError(_fileDownloadInfo.localPath, ioError));
        return ExitCode::SystemError;
    }

    if (ioError == IoError::NoSuchFileOrDirectory) {
        LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
        return {ExitCode::SystemError, ExitCause::NotFound};
    } else if (ioError == IoError::AccessDenied) {
        LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    _localNodeId = std::to_string(filestat.inode);
    _creationTimeOut = filestat.creationTime;
    _modificationTimeOut = filestat.modificationTime;
    _sizeOut = filestat.size;
#if defined(KD_MACOS) || defined(KD_WINDOWS)
    if (_fileDownloadInfo.creationTime != _creationTimeOut || _fileDownloadInfo.modificationTime != _modificationTimeOut) {
        // In the following cases, it is not an issue:
        // - Windows: if creation/modification date = 0, it is set to current date
        // - macOS: if creation date > modification date, creation date is set to modification date
        LOGW_INFO(_logger, L"Impossible to set creation and/or modification time(s) on local file."
                                   << L" Desired values: " << _fileDownloadInfo.creationTime << L"/"
                                   << _fileDownloadInfo.modificationTime << L" Set values: " << _creationTimeOut << L"/"
                                   << _modificationTimeOut << L" for " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
    }
#else
    // On Linux, the creation date cannot be set
    if (_fileDownloadInfo.modificationTime != _modificationTimeOut) {
        LOGW_INFO(_logger, L"Impossible to set modification time on local file."
                                   << L" Desired value: " << _fileDownloadInfo.modificationTime << L" Set value: "
                                   << _modificationTimeOut << L" for " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
    }
#endif

    return ExitCode::Ok;
}

ExitInfo DownloadJob::createLink(const std::string &mimeType, const std::string &data) {
    if (data.empty()) {
        LOG_WARN(_logger, "Invalid parameters");
        return {ExitCode::LogicError, ExitCause::InvalidArgument};
    }

    // The operations below apply to the destination file and validate their paths against its containment root: the
    // sync directory for the downloads of a sync, or the destination folder for the downloads that target no sync
    // directory (the file opening fallback downloads), whose temporary files live in the cache directory instead.
    const auto containmentRoot = effectiveContainmentRoot();

    // Delete in case it already exists (EDIT operation)
    (void) IoHelper::deleteItem(_fileDownloadInfo.localPath, containmentRoot);

    if (mimeType == mimeTypeSymlink || mimeType == mimeTypeSymlinkFolder) {
        // Create symlink
        const auto targetPath = Str2Path(data);
        if (targetPath == _fileDownloadInfo.localPath) {
            LOGW_DEBUG(_logger, L"Cannot create symlink on itself: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }

        LOGW_DEBUG(_logger, L"Create symlink with target " << Utility::formatSyncPath(targetPath) << L", "
                                                           << Utility::formatSyncPath(_fileDownloadInfo.localPath));

        bool isFolder = mimeType == mimeTypeSymlinkFolder;
        IoError ioError = IoError::Success;
        if (!IoHelper::createSymlink(targetPath, _fileDownloadInfo.localPath, isFolder, ioError, containmentRoot)) {
            LOGW_WARN(_logger, L"Failed to create symlink: " << Utility::formatIoError(targetPath, ioError));
            if (ioError == IoError::NoSuchFileOrDirectory) {
                LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                return {ExitCode::SystemError, ExitCause::NotFound};
            } else if (ioError == IoError::AccessDenied) {
                LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                return {ExitCode::SystemError, ExitCause::FileAccessError};
            } else if (ioError == IoError::InvalidArgument) {
                LOGW_WARN(_logger, L"Invalid target for symlink: " << Utility::formatSyncPath(_fileDownloadInfo.localPath)
                                                                   << L" -> " << Utility::formatSyncPath(targetPath));
                return {ExitCode::SystemError, ExitCause::OperationCanceled};
            } else {
                return {ExitCode::SystemError, ExitCause::OperationCanceled};
            }
        }
    } else if (mimeType == mimeTypeHardlink) {
        // For safety, cannot happen (Mime Type forbidden on the drive)
        LOGW_WARN(_logger, L"Unable to sync hardlink: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
        return {ExitCode::SystemError, ExitCause::OperationCanceled};
    } else if (mimeType == mimeTypeJunction) {
#if defined(KD_WINDOWS)
        LOGW_DEBUG(_logger, L"Create junction: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));

        if (!CommonUtility::isNTFS(_fileDownloadInfo.localPath)) {
            // Junctions are supported only on NTFS systems
            LOGW_WARN(_logger, L"Filesystem is not NTFS, junctions are not supported: "
                                       << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::SystemError, ExitCause::FileSystemNotSupported};
        }

        IoError ioError = IoError::Success;
        if (!IoHelper::createJunction(data, _fileDownloadInfo.localPath, ioError, containmentRoot)) {
            LOGW_WARN(_logger, L"Failed to create junction: " << Utility::formatIoError(_fileDownloadInfo.localPath, ioError));
            if (ioError == IoError::NoSuchFileOrDirectory) {
                LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                return {ExitCode::SystemError, ExitCause::NotFound};
            } else if (ioError == IoError::AccessDenied) {
                LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                return {ExitCode::SystemError, ExitCause::FileAccessError};
            } else {
                return {ExitCode::SystemError, ExitCause::OperationCanceled};
            }
        }
#endif
    } else if (mimeType == mimeTypeFinderAlias) {
#if defined(KD_MACOS)
        LOGW_DEBUG(_logger, L"Create alias: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));

        IoError ioError = IoError::Success;
        if (!IoHelper::createAlias(data, _fileDownloadInfo.localPath, ioError, containmentRoot)) {
            LOGW_DEBUG(_logger,
                       L"Error in IoHelper::createAlias: " << Utility::formatIoError(_fileDownloadInfo.localPath, ioError));
            if (ioError == IoError::Unknown) {
                // Could be an alias imported into the drive by drag&drop in the webapp
                bool writeError = false;
                if (const auto exitInfo = createTmpFile(data, writeError); !exitInfo) {
                    LOGW_WARN(_logger, L"Error in createTmpFile");
                    return exitInfo;
                }

                _responseHandlingCanceled = isAborted() || writeError;

                if (!_responseHandlingCanceled) {
                    auto handleIoError = [this](IoError ioError, const SyncPath &path) -> std::optional<ExitInfo> {
                        if (ioError == IoError::NoSuchFileOrDirectory) {
                            LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(path));
                            return ExitInfo{ExitCode::SystemError, ExitCause::NotFound};
                        }

                        if (ioError == IoError::AccessDenied) {
                            LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(path));
                            return ExitInfo{ExitCode::SystemError, ExitCause::FileAccessError};
                        }

                        return std::nullopt;
                    };

                    std::string data2;
                    SyncPath targetPath;
                    if (!IoHelper::readAlias(_tmpPath, data2, targetPath, ioError)) {
                        LOGW_WARN(_logger, L"Error in IoHelper::readAlias: " << Utility::formatIoError(_tmpPath, ioError));
                        return {ExitCode::SystemError, ExitCause::OperationCanceled};
                    }

                    if (auto exitInfo = handleIoError(ioError, _tmpPath)) {
                        return *exitInfo;
                    }

                    assert(ioError == IoError::Success); // For every other error type, an error should have been returned.
                    assert(!data2.empty());

                    if (!IoHelper::createAlias(data2, _fileDownloadInfo.localPath, ioError, containmentRoot)) {
                        LOGW_WARN(_logger, L"Error in IoHelper::createAlias: "
                                                   << Utility::formatIoError(_fileDownloadInfo.localPath, ioError));
                        return {ExitCode::SystemError, ExitCause::OperationCanceled};
                    }

                    if (auto exitInfo = handleIoError(ioError, _fileDownloadInfo.localPath)) {
                        return *exitInfo;
                    }

                    assert(ioError == IoError::Success); // For every other error type, an error should have been returned.

                    return ExitCode::Ok;
                }

                if (_responseHandlingCanceled) {
                    if (isAborted()) {
                        // Download aborted or canceled by the user
                        return ExitCode::Ok;
                    } else {
                        return {ExitCode::SystemError, ExitCause::FileAccessError};
                    }
                }
            }

            return {ExitCode::SystemError, ExitCause::OperationCanceled};
        }

        if (ioError == IoError::NoSuchFileOrDirectory) {
            LOGW_WARN(_logger, L"Item does not exist anymore: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::SystemError, ExitCause::NotFound};
        } else if (ioError == IoError::AccessDenied) {
            LOGW_WARN(_logger, L"Item misses search permission: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }

        assert(ioError == IoError::Success); // For every other error type, an error should have been returned.
#endif
    } else {
        LOG_WARN(_logger, "Link type not managed: MIME type=" << mimeType);
        return {ExitCode::SystemError, ExitCause::OperationCanceled};
    }

    return ExitCode::Ok;
}

bool DownloadJob::removeTmpFile() {
    if (_tmpPath.empty()) return true;

    if (auto ioError = IoError::Unknown; !IoHelper::deleteItem(_tmpPath, ioError, _cacheDirectory->syncDirectoryPath())) {
        LOGW_WARN(_logger, L"Failed to remove a downloaded temporary file: " << Utility::formatIoError(_tmpPath, ioError));
        return false;
    }
    return true;
}

#if defined(KD_WINDOWS)
namespace {
class HiddenStatusHolder {
    public:
        HiddenStatusHolder(const HiddenStatusHolder &) = delete;
        explicit HiddenStatusHolder(const SyncPath &path) :
            _path(path) {
            bool isHidden = false;
            if (auto ioError = IoError::Unknown;
                !IoHelper::checkIfIsHiddenFile(_path, false, isHidden, ioError) || ioError != IoError::Success) {
                return; // This is best effort
            }
            if (isHidden) {
                IoHelper::setFileHidden(_path, false);
                _isActive = true;
            }
        }
        ~HiddenStatusHolder() {
            if (_isActive) {
                IoHelper::setFileHidden(_path, true);
            }
        }

        HiddenStatusHolder &operator=(const HiddenStatusHolder &other) = delete;

    private:
        SyncPath _path;
        bool _isActive{false};
};
} // namespace
#endif

SyncPath DownloadJob::effectiveContainmentRoot() const {
    return _containmentRootPath.empty() ? _cacheDirectory->syncDirectoryPath() : _containmentRootPath;
}

ExitInfo DownloadJob::moveTmpFile() {
    // Move downloaded file from tmp directory to sync directory
    // The destination was validated against its containment root before the download started, but that validation can
    // be minutes old once the transfer completes: revalidate both paths immediately before the move and the copy, so
    // that an ancestor of either path replaced by a link during the transfer cannot redirect the write outside of its
    // containment root. The temporary file is validated against the root of the cache directory that holds it (the
    // sync directory for the downloads of a sync, the temporary directory for the file opening downloads), and the
    // destination against its containment root (the sync directory, or the destination folder for the downloads that
    // target no sync directory). The move helper cannot receive these roots: it validates both of its paths against
    // the same root, which cannot hold for a download that targets no sync directory, hence the manual checks and the
    // rootless move. The copy helper only validates its destination and receives the containment root directly.
    const auto checkTraversal = [this](const SyncPath &path, const SyncPath &rootPath) -> ExitInfo {
        if (const auto ioError = IoHelper::checkIfPathTraversesLink(path, rootPath);
            ioError != IoError::Success && ioError != IoError::NoSuchFileOrDirectory) {
            LOGW_WARN(_logger, L"Error in IoHelper::checkIfPathTraversesLink: " << Utility::formatIoError(path, ioError));
            return {ExitCode::SystemError, ExitCause::PathContainsSymlink};
        }
        return ExitCode::Ok;
    };
    if (const auto sourceTraversalExitInfo = checkTraversal(_tmpPath, _cacheDirectory->syncDirectoryPath());
        !sourceTraversalExitInfo) {
        return sourceTraversalExitInfo;
    }
    if (const auto destinationTraversalExitInfo = checkTraversal(_fileDownloadInfo.localPath, effectiveContainmentRoot());
        !destinationTraversalExitInfo) {
        return destinationTraversalExitInfo;
    }
#if defined(KD_WINDOWS)
    HiddenStatusHolder hiddenStatusHolder(_fileDownloadInfo.localPath);
    bool retry = true;
    int counter = 50;
    while (retry) {
        retry = false;
#endif

        auto ioError = IoError::Unknown;
        bool accessDeniedError = false;
        bool crossDeviceLinkError = false;
        static const bool forceCopy = CommonUtility::envVarValue("KDRIVE_PRESERVE_PERMISSIONS_ON_CREATE") == "1";
        if (_fileDownloadInfo.isCreate && !forceCopy) {
            // Move file
            (void) IoHelper::moveItem(_tmpPath, _fileDownloadInfo.localPath, ioError);
            crossDeviceLinkError = ioError == IoError::CrossDeviceLink; // Unable to move between 2 distinct file systems
            if (ioError != IoError::Success && !crossDeviceLinkError) {
                LOGW_WARN(_logger, L"Failed to move downloaded file " << Utility::formatSyncPath(_tmpPath) << L" to "
                                                                      << Utility::formatSyncPath(_fileDownloadInfo.localPath)
                                                                      << L", err='" << Utility::formatIoError(ioError) << L"'");
                accessDeniedError = ioError == IoError::AccessDenied;
            }
        }

        if (!_fileDownloadInfo.isCreate || crossDeviceLinkError || forceCopy) {
            // Copy file content (i.e. when the target exists, do not change its node id). The copy helper validates
            // its destination against the containment root it receives: pass it, so that the check is done at the
            // latest possible moment.
            if (!IoHelper::copyFileOrDirectory(_tmpPath, _fileDownloadInfo.localPath, ioError, effectiveContainmentRoot())) {
                LOGW_WARN(_logger, L"Failed to copy downloaded file " << Path2WStr(_tmpPath) << L" to "
                                                                      << Path2WStr(_fileDownloadInfo.localPath) << L", error="
                                                                      << Utility::formatIoError(ioError));
                accessDeniedError = ioError == IoError::AccessDenied;
            }
        }

        if (ioError != IoError::Success) {
            if (accessDeniedError) {
#if defined(KD_WINDOWS)
                // NB: On Windows, ec.value() == ERROR_SHARING_VIOLATION is translated into IoError::AccessDenied
                if (counter) {
                    // Retry
                    retry = true;
                    Utility::msleep(10);
                    LOGW_DEBUG(_logger,
                               L"Retrying to copy downloaded file: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                    counter--;
                    continue;
                } else {
                    return {ExitCode::SystemError, ExitCause::FileAccessError};
                }
#else
            return {ExitCode::SystemError, ExitCause::FileAccessError};
#endif
            } else if (ioError == IoError::PathContainsSymlink) {
                return {ExitCode::SystemError, ExitCause::PathContainsSymlink};
            } else {
                auto scopeIoError = IoError::Unknown;
                bool exists = false;
                if (!IoHelper::checkIfPathExists(_fileDownloadInfo.localPath.parent_path(), exists, scopeIoError,
                                                 IoHelper::PathCheckOption::Insensitive)) {
                    LOGW_WARN(_logger, L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(
                                               _fileDownloadInfo.localPath.parent_path(), scopeIoError));
                    return ExitCode::SystemError;
                }
                if (scopeIoError == IoError::AccessDenied) {
                    LOGW_WARN(_logger,
                              L"Access denied to item " << Utility::formatSyncPath(_fileDownloadInfo.localPath.parent_path()));
                    return {ExitCode::SystemError, ExitCause::FileAccessError};
                }
                if (!exists) {
                    LOGW_INFO(_logger,
                              L"Parent of item does not exist anymore " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                    disableRetry();
                    return {ExitCode::SystemError, ExitCause::NotFound};
                }

                return IoHelper::toExitInfo(ioError);
            }
        }
#if defined(KD_WINDOWS)
    }
#endif

    return ExitCode::Ok;
}

bool DownloadJob::hasEnoughPlace(const SyncPath &tmpDirPath, const SyncPath &destDirPath, int64_t neededPlace,
                                 log4cplus::Logger logger) {
    auto tmpDirSize = _getFreeDiskSpaceFn(tmpDirPath);
    auto destDirSize = _getFreeDiskSpaceFn(destDirPath);

    if (const auto &freeBytes = std::min(tmpDirSize, destDirSize); freeBytes >= 0) {
        const auto totalNeededSpace = neededPlace + Utility::freeDiskSpaceLimit();
        if (freeBytes < totalNeededSpace) {
            const auto lowDiskSpacePath = tmpDirSize < destDirSize ? tmpDirPath : destDirPath;
            LOGW_WARN(logger, L"Not enough place at " << Utility::formatSyncPath(lowDiskSpacePath) << L". Required free space: "
                                                      << totalNeededSpace << L" bytes. Available free space: " << freeBytes
                                                      << L" bytes. Download cancelled.")
            return false;
        }
    } else {
        const SyncPath &smallerDir = tmpDirSize < destDirSize ? tmpDirPath : destDirPath;
        LOGW_WARN(logger, L"Could not determine free space available at " << Utility::formatSyncPath(smallerDir));
    }
    return true;
}

ExitInfo DownloadJob::createTmpFile(std::optional<std::reference_wrapper<std::istream>> istr,
                                    std::optional<std::reference_wrapper<const std::string>> data, bool &readError,
                                    bool &writeError, bool &fetchCanceled, bool &fetchFinished, bool &fetchError) {
    assert(istr || data);

    readError = false;
    writeError = false;
    fetchCanceled = false;
    fetchFinished = false;
    fetchError = false;

    SyncPath cacheDirectoryPath;
    if (const auto exitInfo = _cacheDirectory->path(cacheDirectoryPath); !exitInfo) {
        return exitInfo;
    }

    std::ofstream output;
    do {
        const std::string tmpFileName = CacheDirectory::createTmpFileName();
        _tmpPath = cacheDirectoryPath / tmpFileName;

        output.open(_tmpPath.native().c_str(), std::ofstream::out | std::ofstream::binary);
        if (!output.is_open()) {
            const bool enoughSpace = Utility::enoughSpace(_tmpPath);
            LOGW_WARN(_logger, L"Failed to open tmp file: " << Utility::formatSyncPath(_tmpPath) << L". Reason: "
                                                            << (enoughSpace ? L"file access error." : L"not enough space."));
            return {ExitCode::SystemError, enoughSpace ? ExitCause::TmpDirAccessError : ExitCause::NotEnoughDiskSpace};
        }

        output.seekp(0, std::ios_base::end);
    } while (output.tellp() > 0); // If the file is not empty, generate a new file name

    std::streamsize expectedSize = 0;
    if (istr) {
        expectedSize = httpResponse().getContentLength();
        // The response may be sent with a chunked transfer encoding and no content length: fall back to the size of
        // the item known by the sync database for the progress reporting only. The validation of the transfer (disk
        // space, end of stream, final size) stays driven by the response's own length: the database estimate can be
        // stale when the item changed size after listing, and a complete download must not fail against it. A
        // non-positive known size is not a usable estimate either.
        std::streamsize progressExpectedSize = expectedSize;
        if (progressExpectedSize == Poco::Net::HTTPMessage::UNKNOWN_CONTENT_LENGTH && _fileDownloadInfo.expectedSize > 0) {
            progressExpectedSize = _fileDownloadInfo.expectedSize;
        }
        setProgressExpectedFinalValue(progressExpectedSize);
        setProgress(0);

        if (expectedSize != Poco::Net::HTTPMessage::UNKNOWN_CONTENT_LENGTH) {
            if (!hasEnoughPlace(_tmpPath, _fileDownloadInfo.localPath, expectedSize, _logger)) {
                writeError = true;
            }
            if (expectedSize < 0) {
                LOG_WARN(_logger, "Request " << jobId() << ": invalid content length: " << expectedSize);
                readError = true;
            }
        }

        if (!writeError && !readError) {
            TimerUtility timer;
            std::unique_ptr<char[]> buffer(new char[BUF_SIZE]);
            bool done = false;
            int retryCount = 0;
            while (!done) {
                if (isAborted()) {
                    LOG_DEBUG(_logger, "Request " << jobId() << ": aborted");
                    break;
                }

                istr->get().read(buffer.get(), BUF_SIZE);
                if (istr->get().bad() && !istr->get().fail()) {
                    // Read/writing error and not logical error
                    LOG_WARN(_logger,
                             "Request " << jobId() << ": error after reading " << getProgress() << " bytes from input stream");
                    readError = true;
                    break;
                } else {
                    std::streamsize readSize = istr->get().gcount();

                    addProgress(readSize);

                    if (readSize > 0) {
                        output.write(buffer.get(), readSize);
                        if (output.bad()) {
                            // Read/writing error or logical error
                            LOG_WARN(_logger,
                                     "Request " << jobId() << ": error after writing " << getProgress() << " bytes to tmp file");
                            writeError = true;
                            break;
                        }
                        output.flush();
                        if (output.bad()) {
                            // Read/writing error or logical error
                            LOG_WARN(_logger,
                                     "Request " << jobId() << ": error after flushing " << getProgress() << " bytes to tmp file");
                            writeError = true;
                            break;
                        }
                        retryCount = 0;
                    }

                    if (readSize == 0 && !istr->get().eof()) {
                        if (retryCount < READ_RETRIES_NETWORK_LOST) {
                            // Try to read again later
                            LOG_WARN(_logger, "Request " << jobId() << ": empty buffer read after reading " << getProgress()
                                                         << " bytes from input stream, retrying");
                            retryCount++;
                            Utility::msleep(READ_PAUSE_SLEEP_PERIOD);
                            continue;
                        }

                        LOG_WARN(_logger, "Request " << jobId() << ": empty buffer read after reading " << getProgress()
                                                     << " bytes from input stream");
                        readError = true;
                        break;
                    }

                    if (istr->get().eof()) {
                        // End of stream
                        if (expectedSize == Poco::Net::HTTPMessage::UNKNOWN_CONTENT_LENGTH || getProgress() == expectedSize) {
                            done = true;
                        } else {
                            // Expected size hasn't been read
                            if (retryCount < READ_RETRIES) {
                                // Try to read again later
                                LOG_WARN(_logger, "Request " << jobId() << ": eof after reading " << getProgress()
                                                             << " bytes from input stream, retrying");
                                retryCount++;
                                Utility::msleep(READ_PAUSE_SLEEP_PERIOD);
                                continue;
                            } else {
                                LOG_WARN(_logger, "Request " << jobId() << ": eof after reading " << getProgress()
                                                             << " bytes from input stream");
                                readError = true;
                                break;
                            }
                        }
                    }
                }

                if (_vfs && !_isHydrated) { // updateFetchStatus is used only for hydration.
                    if (timer.elapsed<std::chrono::milliseconds>().count() > NOTIFICATION_DELAY || done) {
                        // Update fetch status
                        if (!_vfs->updateFetchStatus(_tmpPath, _fileDownloadInfo.localPath, getProgress(), fetchCanceled,
                                                     fetchFinished)) {
                            LOGW_WARN(_logger,
                                      L"Error in vfsUpdateFetchStatus: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                            fetchError = true;
                            break;
                        } else if (fetchCanceled) {
                            LOGW_WARN(_logger,
                                      L"Update fetch status canceled: " << Utility::formatSyncPath(_fileDownloadInfo.localPath));
                            break;
                        }
                        timer.restart();
                    }
                }
            }
        }
    } else if (data) {
        expectedSize = static_cast<std::streamsize>(data->get().length());
        output.write(data->get().c_str(), expectedSize);
    }

    // Checks that the file has not been corrupted by another process
    // Unfortunately, the file hash is not available, so we check only its size
    output.flush();
    output.seekp(0, std::ios_base::end);
    if (expectedSize != Poco::Net::HTTPMessage::UNKNOWN_CONTENT_LENGTH && output.tellp() != expectedSize && !readError &&
        !writeError && !fetchError && !isAborted()) {
        LOG_WARN(_logger, "Request " << jobId() << ": tmp file has been corrupted by another process");
        sentry::Handler::captureMessage(sentry::Level::Error, "DownloadJob::handleResponse", "Tmp file is corrupted");
        writeError = true;
    }

    output.close();
    if (output.bad()) {
        // Read/writing error or logical error
        LOG_WARN(_logger, "Request " << jobId() << ": error after closing tmp file");
        writeError = true;
    }

    return ExitCode::Ok;
}

ExitInfo DownloadJob::createTmpFile(std::istream &is, bool &readError, bool &writeError, bool &fetchCanceled, bool &fetchFinished,
                                    bool &fetchError) {
    return createTmpFile(std::make_optional<std::reference_wrapper<std::istream>>(is), std::nullopt, readError, writeError,
                         fetchCanceled, fetchFinished, fetchError);
}

ExitInfo DownloadJob::createTmpFile(const std::string &data, bool &writeError) {
    bool readError = false;
    bool fetchCanceled = false;
    bool fetchFinished = false;
    bool fetchError = false;
    return createTmpFile(std::nullopt, std::make_optional<std::reference_wrapper<const std::string>>(data), readError, writeError,
                         fetchCanceled, fetchFinished, fetchError);
}

} // namespace KDC
