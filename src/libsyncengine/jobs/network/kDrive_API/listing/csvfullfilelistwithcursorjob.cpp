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

#include "csvfullfilelistwithcursorjob.h"

#include "jobs/network/jobexceptions.h"
#include "libcommon/log/sentry/handler.h"

#if defined(KD_WINDOWS)
#include "reconciliation/platform_inconsistency_checker/platforminconsistencycheckerutility.h"
#endif

namespace KDC {

static const uint32_t apiTimout = 900;


CsvFullFileListWithCursorJob::CsvFullFileListWithCursorJob(const DriveDbId driveDbId, RemoteNodeId remoteDirId,
                                                           const FolderType folderType, const RemoteNodeIdSet &blacklist /*= {}*/,
                                                           const Zip zip /*= Zip:On*/) :
    AbstractListingJob(driveDbId, blacklist),
    _remoteDirId(std::move(remoteDirId)),
    _zip(zip),
    _snapshotItemHandler(userDbId(), driveId(), _logger) {
    _customTimeout = apiTimout + 15;

    if (_zip == Zip::On) addRawHeader("Accept-Encoding", "gzip");
    setIsSyncRootListing(folderType == FolderType::SyncRoot);
}

bool CsvFullFileListWithCursorJob::getItem(RemoteSnapshotItem &item, bool &error, bool &ignore, bool &eof) {
    error = false;
    ignore = false;

    return _snapshotItemHandler.getItem(item, _csvStream, error, ignore, eof);
}

std::string CsvFullFileListWithCursorJob::getCursor() {
    return httpResponse().get("X-kDrive-Cursor", "");
}

std::string CsvFullFileListWithCursorJob::getSpecificUrl() {
    std::string str = AbstractTokenNetworkJob::getSpecificUrl();
    str += "/files/";
    str += _remoteDirId;
    str += "/listing/full";

    return str;
}

std::string CsvFullFileListWithCursorJob::contentType() {
    return mimeTypeJson;
}

std::string CsvFullFileListWithCursorJob::acceptHeader() {
    return mimeTypeTextCsv + "," + mimeTypeJson;
}

void CsvFullFileListWithCursorJob::setQueryParameters(Poco::URI &uri) {
    uri.addQueryParameter("recursive", "true");
    uri.addQueryParameter("format", "safe_csv");
    uri.addQueryParameter("with", "files.is_link");
    uri.addQueryParameter("watchers[]", "file");
    uri.addQueryParameter("watchers[]", "file_access");
    if (_fileSharedWatcherIsSet) uri.addQueryParameter("watchers[]", "file_shared");
}

ExitInfo CsvFullFileListWithCursorJob::handleResponse(std::istream &inputStream) {
    // Drop the content of a previous failed attempt.
    _csvStream.str("");
    _csvStream.clear();

    if (_zip == Zip::On) {
        if (const auto exitInfo = Utility::unzipStream(inputStream, _csvStream); !exitInfo) {
            LOG_WARN(_logger, "Failed to unzip the reply of job " << jobId() << ": " << exitInfo);
            return exitInfo;
        }
    } else {
        _csvStream << inputStream.rdbuf();
    }

    // Check that the stringstream is not empty (network issues)
    _csvStream.seekg(0, std::ios_base::end);
    const auto length = _csvStream.tellg();
    if (length == 0) {
        LOG_ERROR(_logger, "Reply " << jobId() << " received with empty content.");
        return {ExitCode::BackError, ExitCause::FullListParsingError};
    }

    // A truncated reply does not end with the end-of-file delimiter. Parsing it would report the item of the last,
    // incomplete record as having unsupported characters, although its name is most likely valid. Reject the reply and
    // let the sync be restarted with a new listing.
    if (!RemoteSnapshotItemHandler::replyIsComplete(_csvStream)) {
        constexpr auto msg = "Failed to parse CSV reply: missing EOF delimiter";
        LOG_WARN(_logger, "Reply " << jobId() << " received with length=" << length << " is truncated: " << msg);
        sentry::Handler::captureMessage(sentry::Level::Warning, "CsvFullFileListWithCursorJob::handleResponse", msg);

        return {ExitCode::NetworkError, ExitCause::FullListParsingError};
    }

    _csvStream.seekg(0, std::ios_base::beg);
    if (isExtendedLog()) {
        LOGW_DEBUG(_logger, L"Reply " << jobId() << L" received - length=" << length << L" value="
                                      << CommonUtility::s2ws(_csvStream.str()));
    }

    return ExitCode::Ok;
}

ExitInfo CsvFullFileListWithCursorJob::handleError(const std::string &replyBody, const Poco::URI &uri) {
    if (_isSyncRootListing && (httpResponse().getStatus() == Poco::Net::HTTPResponse::HTTP_FORBIDDEN) ||
        (httpResponse().getStatus() == Poco::Net::HTTPResponse::HTTP_NOT_FOUND)) {
        LOG_WARN(_logger,
                 "Sync root listing failed with status code: " << httpResponse().getStatus() << ", reply body: " << replyBody);
        return ExitInfo{ExitCode::InvalidSync, ExitCause::SyncDirAccessError};
    }

    // The backend returns 403 when the directory does not exist or the user does not have access to it,
    // without distinguishing between the two cases. We return NotFound in both cases, as the directory
    // should not be synchronized either way.
    if (httpResponse().getStatus() == Poco::Net::HTTPResponse::HTTP_FORBIDDEN) {
        return ExitInfo{ExitCode::BackError, ExitCause::NotFound};
    }

    return AbstractTokenNetworkJob::handleError(replyBody, uri);
}

} // namespace KDC
