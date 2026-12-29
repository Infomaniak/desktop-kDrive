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

#include "uploadjob.h"

#include "uploadhelpers.h"

#include "jobs/network/jobexceptions.h"
#include "jobs/network/kDrive_API/apitranslator.h"

#include "uploadjobreplyhandler.h"
#include "libcommonserver/io/filestat.h"
#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/utility/jsonparserutility.h"
#include "libcommonserver/utility/utility.h"

#include <fstream>
#include <Poco/Net/HTTPRequest.h>

#define TRIALS 5

namespace KDC {

UploadJob::UploadJob(const DriveDbId driveDbId, const SyncPath &syncRootPath, const SyncPath &relativeFilePath,
                     const SyncTime creationTime, const SyncTime modificationTime) :
    AbstractTokenNetworkJob(ApiType::Drive, 0, driveDbId, 0),
    _creationTimeIn(creationTime),
    _modificationTimeIn(modificationTime),
    _syncRootPath(syncRootPath),
    _absoluteFilePath(syncRootPath / relativeFilePath) {
    _httpMethod = Poco::Net::HTTPRequest::HTTP_POST;
    _customTimeout = 60;
    _trials = TRIALS;
    _expectedNodeId = captureUploadFileIdentity(_logger, _absoluteFilePath);
}

ExitInfo UploadJob::checkSourcePath() const {
    return checkUploadPath(_logger, _absoluteFilePath, _syncRootPath);
}

ExitInfo UploadJob::canRun() {
    if (bypassCheck()) {
        return ExitCode::Ok;
    }

    // Check that the item still exist
    bool exists = false;
    IoError ioError = IoError::Success;
    if (!IoHelper::checkIfPathExists(_absoluteFilePath, exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(_logger, L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(_absoluteFilePath, ioError));
        return ExitCode::SystemError;
    }
    if (ioError == IoError::AccessDenied) {
        LOGW_WARN(_logger, L"Access denied to " << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    if (!exists) {
        LOGW_DEBUG(_logger, L"Item does not exist anymore. Aborting current sync and restart "
                                    << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::DataError, ExitCause::NotFound};
    }

    return ExitCode::Ok;
}

ExitInfo UploadJob::handleUnprocessableEntity(std::istream &inputStream, const Poco::URI &uri) {
    disableRetry();
    std::string replyBody;
    getStringFromStream(inputStream, replyBody);

    return AbstractTokenNetworkJob::handleError(replyBody, uri);
}

ExitInfo UploadJob::handleResponse(std::istream &is) {
    if (const auto exitInfo = AbstractTokenNetworkJob::handleResponse(is); !exitInfo) {
        return exitInfo;
    }

    UploadJobReplyHandler replyHandler(_absoluteFilePath, IoHelper::isLink(_linkType), _creationTimeIn, _modificationTimeIn);
    if (!replyHandler.extractData(jsonRes())) return {ExitCode::BackError, ExitCause::MissingReplyData};

    setResult(replyHandler.nodeId(), replyHandler.creationTime(), replyHandler.modificationTime(), replyHandler.size());
    return ExitCode::Ok;
}

void UploadJob::setResult(const NodeId &nodeId, const SyncTime creationTime, const SyncTime modificationTime,
                          const int64_t size) {
    _nodeIdOut = nodeId;
    _creationTimeOut = creationTime;
    _modificationTimeOut = modificationTime;
    _sizeOut = size;
}

std::string UploadJob::getSpecificUrl() {
    std::string str = AbstractTokenNetworkJob::getSpecificUrl();
    str += "/upload";
    return str;
}

void UploadJob::setQueryParameters(Poco::URI &uri) {
    setTargetQueryParameters(uri);

    uri.addQueryParameter("total_size", std::to_string(_data.size()));

    uri.addQueryParameter("total_chunk_hash", "xxh3:" + _contentHash);
    uri.addQueryParameter(lastModifiedAtKey, std::to_string(_modificationTimeIn));

    if (IoHelper::isLink(_linkType)) {
        auto str2HtmlStr = [](const std::string &str) { return str.empty() ? "%02%03" : str; };
        uri.addQueryParameter(symbolicLinkKey, str2HtmlStr(Path2Str(_linkTarget)));
    }

    setProgressExpectedFinalValue(static_cast<int64_t>(_data.size()));
    setProgress(0);
}

ExitInfo UploadJob::setData() {
    ItemType itemType;
    if (const auto result = IoHelper::getItemTypeAndProcessIoError(_absoluteFilePath, itemType);
        !result || itemType.ioError != IoError::Success) {
        if (!result) {
            return ExitCode::SystemError;
        }

        if (itemType.ioError == IoError::NoSuchFileOrDirectory) {
            return {ExitCode::SystemError, ExitCause::NotFound};
        } else if (itemType.ioError == IoError::AccessDenied) {
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        } else {
            return ExitCode::SystemError;
        }
    }

    _linkType = itemType.linkType;
    _targetType = itemType.targetType;

    if (const auto exitInfo = checkSourcePath(); !exitInfo) return exitInfo;

    if (IoHelper::isLink(_linkType)) {
        LOG_DEBUG(_logger, "Read link data - type=" << _linkType);
        if (ExitInfo exitInfo = readLink(); !exitInfo) return exitInfo;
    } else {
        LOG_DEBUG(_logger, "Read file data");
        if (ExitInfo exitInfo = readFile(); !exitInfo) return exitInfo;
    }

    _contentHash = Utility::computeXxHash(_data);
    return ExitCode::Ok;
}

std::string UploadJob::contentType() {
    switch (_linkType) {
        case LinkType::Symlink:
            return _targetType == NodeType::File ? mimeTypeSymlink : mimeTypeSymlinkFolder;
        case LinkType::Hardlink:
            return mimeTypeHardlink;
        case LinkType::FinderAlias:
            return mimeTypeFinderAlias;
        case LinkType::Junction:
            return mimeTypeJunction;
        default:
            return mimeTypeOctetStream;
    }
}

ExitInfo UploadJob::readFile() {
    // Some applications generate locked temporary files during save operations. To avoid spurious "access denied" errors,
    // we retry for 10 seconds, which is usually sufficient for the application to delete the tmp file. If the file is still
    // locked after 10 seconds, a file access error is displayed to the user. Proper handling is also implemented for
    // "file not found" errors.
    std::ifstream file;
    if (ExitInfo exitInfo = IoHelper::openFile(_absoluteFilePath, file, 10); !exitInfo) {
        LOGW_WARN(_logger, L"Failed to open file " << Utility::formatSyncPath(_absoluteFilePath));
        return exitInfo;
    }

    // The file is now opened: if its identity changed since the upload was planned (e.g. the path has been swapped to a
    // symbolic link), the content about to be read is not the planned one and the upload must not proceed.
    if (const auto exitInfo = checkUploadFileIdentity(_logger, _absoluteFilePath, _expectedNodeId); !exitInfo) {
        return exitInfo;
    }

    std::ostringstream ostrm;
    ostrm << file.rdbuf();
    if (ostrm.bad()) {
        // Read/writing error or logical error
        LOGW_WARN(_logger, L"Failed to insert file content into string stream: " << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    ostrm.flush();
    if (ostrm.bad()) {
        // Read/writing error or logical error
        LOGW_WARN(_logger, L"Failed to flush string stream: " << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    file.close();
    if (file.bad()) {
        // Read/writing error or logical error
        LOGW_WARN(_logger, L"Failed to close file: " << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::SystemError, ExitCause::FileAccessError};
    }

    try {
        _data = ostrm.str();
    } catch (const std::bad_alloc &) {
        LOGW_WARN(_logger, L"Memory allocation error when setting data content: " << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::SystemError, ExitCause::NotEnoughMemory};
    }

    return ExitCode::Ok;
}

ExitInfo UploadJob::readLink() {
    if (_linkType == LinkType::Symlink) {
        std::error_code ec;
        _linkTarget = std::filesystem::read_symlink(_absoluteFilePath, ec);
        if (ec.value() != 0) {
#if defined(KD_WINDOWS)
            bool exists = (ec.value() != ERROR_FILE_NOT_FOUND && ec.value() != ERROR_PATH_NOT_FOUND &&
                           ec.value() != ERROR_INVALID_DRIVE);
#else
            bool exists = (ec.value() != static_cast<int>(std::errc::no_such_file_or_directory));
#endif
            if (!exists) {
                LOGW_DEBUG(_logger, L"File doesn't exist: " << Utility::formatSyncPath(_absoluteFilePath));
                return {ExitCode::SystemError, ExitCause::NotFound};
            }

            LOGW_WARN(_logger, L"Failed to read symlink: " << Utility::formatSyncPath(_absoluteFilePath) << L": "
                                                           << CommonUtility::s2ws(ec.message()) << L" (" << ec.value() << L")");
            return ExitCode::SystemError;
        }

        _data = Path2Str(_linkTarget);
    } else if (_linkType == LinkType::Hardlink) {
        // For safety, cannot happen (IoHelper::getItemType doesn't detect hardlinks)
        LOGW_WARN(_logger, L"Unable to sync hardlink: " << Utility::formatSyncPath(_absoluteFilePath));
        return {ExitCode::SystemError, ExitCause::OperationCanceled};
    } else if (_linkType == LinkType::Junction) {
#if defined(KD_WINDOWS)
        IoError ioError = IoError::Success;
        if (!IoHelper::readJunction(_absoluteFilePath, _data, _linkTarget, ioError)) {
            LOGW_WARN(_logger, L"Failed to read junction - " << Utility::formatIoError(_absoluteFilePath, ioError));
            return ExitCode::SystemError;
        }

        if (ioError == IoError::NoSuchFileOrDirectory) {
            LOGW_DEBUG(_logger, L"File doesn't exist - " << Utility::formatSyncPath(_absoluteFilePath));
            return {ExitCode::SystemError, ExitCause::NotFound};
        }

        if (ioError == IoError::AccessDenied) {
            LOGW_DEBUG(_logger, L"File misses search permissions - " << Utility::formatSyncPath(_absoluteFilePath));
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }
#endif
    } else if (_linkType == LinkType::FinderAlias) {
#if defined(KD_MACOS)
        IoError ioError = IoError::Success;
        if (!IoHelper::readAlias(_absoluteFilePath, _data, _linkTarget, ioError)) {
            LOGW_WARN(_logger, L"Failed to read alias: " << Utility::formatSyncPath(_absoluteFilePath));
            return {ExitCode::SystemError, ExitCause::OperationCanceled};
        }

        if (ioError == IoError::NoSuchFileOrDirectory) {
            LOGW_DEBUG(_logger, L"File doesn't exist: " << Utility::formatSyncPath(_absoluteFilePath));
            return {ExitCode::SystemError, ExitCause::NotFound};
        } else if (ioError == IoError::AccessDenied) {
            LOGW_DEBUG(_logger, L"File with insufficient access rights: " << Utility::formatSyncPath(_absoluteFilePath));
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        }

        assert(ioError == IoError::Success); // For every other error type, an error should have been returned.
#endif
    } else {
        LOG_WARN(_logger, "Link type not managed - type=" << _linkType);
        return ExitCode::SystemError;
    }

    assert(!_data.empty());
    return ExitCode::Ok;
}

UploadJobCreate::UploadJobCreate(const DriveDbId driveDbId, const SyncPath &syncRootPath, const SyncPath &relativeFilePath,
                                 const SyncName &remoteFileName, const RemoteNodeId &remoteParentDirId,
                                 const SyncTime creationTime, const SyncTime modificationTime) :
    UploadJob(driveDbId, syncRootPath, relativeFilePath, creationTime, modificationTime),
    _remoteFileName(remoteFileName),
    _remoteParentDirId(remoteParentDirId) {
    if (const auto exitInfo = ApiTranslator::translateV2ToV3(userDbId(), driveId(), _remoteParentDirId); !exitInfo) {
        LOG_WARN(_logger, "Error in ApiTranslator::translateV2ToV3: " << exitInfo);
        throw JobException("Translation error in UploadJobCreate.");
    }
}

void UploadJobCreate::setTargetQueryParameters(Poco::URI &uri) const {
    uri.addQueryParameter("file_name", SyncName2Str(_remoteFileName));
    uri.addQueryParameter("directory_id", _remoteParentDirId);
    uri.addQueryParameter(createdAtKey, std::to_string(_creationTimeIn));
    // Ask the backend to reject name conflicts. It can still rename the file if the conflict is with a directory.
    uri.addQueryParameter(conflictKey, conflictErrorValue);
}

UploadJobEdit::UploadJobEdit(const DriveDbId driveDbId, const SyncPath &syncRootPath, const SyncPath &relativeFilePath,
                             const RemoteNodeId &fileId, const SyncTime modificationTime, const int64_t remoteSize) :
    UploadJob(driveDbId, syncRootPath, relativeFilePath, 0, modificationTime),
    _fileId(fileId),
    _remoteSize(remoteSize) {
    FileStat fileStat;
    if (auto ioError = IoError::Unknown;
        !IoHelper::getFileStat(absoluteFilePath(), &fileStat, ioError, IoHelper::PathCheckOption::Insensitive) ||
        ioError != IoError::Success) {
        LOGW_WARN(_logger, L"Failed to get FileStat for " << Utility::formatIoError(absoluteFilePath(), ioError));
    }
    _creationTimeIn = fileStat.creationTime;
}

ExitInfo UploadJobEdit::runJob() noexcept {
    if (_fileId.empty()) {
        LOG_WARN(_logger, "Cannot edit a file without a remote ID");
        return ExitCode::DataError;
    }

    if (const auto exitInfo = checkSourcePath(); !exitInfo) return exitInfo;

    const auto result = resolveUploadNeed(_logger, driveDbId(), absoluteFilePath(), _fileId, _remoteSize, _creationTimeIn,
                                          _modificationTimeIn);
    if (const auto &fileDates = result.applyFileDatesResult) {
        setResult(fileDates->nodeId, fileDates->creationTime, fileDates->modificationTime, fileDates->size);
    }
    if (!result.shouldUpload && result.exitInfo) return ExitCode::Ok;
    LOGW_DEBUG(_logger, L"resolveUploadNeed: proceeding with upload - " << result.exitInfo);

    return UploadJob::runJob();
}

void UploadJobEdit::setTargetQueryParameters(Poco::URI &uri) const {
    uri.addQueryParameter("file_id", _fileId);
}

} // namespace KDC
