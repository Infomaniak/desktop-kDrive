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

#include "directdownloadjob.h"
#include "io/iohelper.h"
#include "utility/utility.h"

#include "libcommonserver/log/log.h"

#include <Poco/Net/HTTPRequest.h>
#include <algorithm>
#include <cassert>
#include <fstream>
#include <sstream>

namespace KDC {

constexpr uint64_t bufferSize = 4096 * 1000; // 4MB     // TODO : this should be defined in a common parent class

DirectDownloadJob::DirectDownloadJob(std::string url) :
    _url(std::move(url)) {
    _httpMethod = Poco::Net::HTTPRequest::HTTP_HEAD;
    _apiVersion = 2;
}

DirectDownloadJob::DirectDownloadJob(SyncPath destinationFilePath, std::string url) :
    _destinationFilePath(std::move(destinationFilePath)),
    _url(std::move(url)) {
    assert(!_destinationFilePath.empty());
    _httpMethod = Poco::Net::HTTPRequest::HTTP_GET;
    _apiVersion = 2;
}

DirectDownloadJob::DirectDownloadJob(std::string url, const std::streamsize maxContentSize) :
    _url(std::move(url)),
    _maxContentSize(maxContentSize) {
    assert(maxContentSize > 0);
    _httpMethod = Poco::Net::HTTPRequest::HTTP_GET;
    _apiVersion = 2;
}


ExitInfo DirectDownloadJob::handleResponse(std::istream &is) {
    if (_httpMethod == Poco::Net::HTTPRequest::HTTP_HEAD) return ExitCode::Ok;
    if (_destinationFilePath.empty()) return handleResponseInMemory(is);

    std::ofstream output(_destinationFilePath.native().c_str(), std::ios::binary);
    if (!output) {
        LOGW_WARN(_logger, L"Failed to create file: " << Utility::formatSyncPath(_destinationFilePath));
        return {ExitCode::SystemError,
                Utility::enoughSpace(_destinationFilePath) ? ExitCause::FileAccessError : ExitCause::NotEnoughDiskSpace};
    }

    const ExitInfo exitInfo = readFromStream(is, output);

    output.close();
    if (output.bad()) {
        // Read/writing error or logical error
        LOG_WARN(_logger, "Request " << jobId() << ": error after closing tmp file.");
    }

    return exitInfo;
}

ExitInfo DirectDownloadJob::handleError(const std::string &replyBody, const Poco::URI &uri) {
    (void) replyBody;
    const auto errorCode = std::to_string(httpResponse().getStatus());
    LOG_WARN(_logger,
             "Download " << uri.toString() << " failed with error: " << errorCode << " - " << httpResponse().getReason());

    return {};
}

// Keeps the file in `_content`. The size is checked against `_maxContentSize` while reading, so that an unexpected large
// reply is never fully loaded in memory.
ExitInfo DirectDownloadJob::handleResponseInMemory(std::istream &is) {
    std::ostringstream output;
    const ExitInfo exitInfo = readFromStream(is, output);
    if (!exitInfo || isAborted()) return exitInfo;

    _content = std::move(output).str();
    return ExitCode::Ok;
}

ExitInfo DirectDownloadJob::readFromStream(std::istream &is, std::ostream &output) {
    const auto expectedSize = httpResponse().getContentLength();
    if (expectedSize != Poco::Net::HTTPMessage::UNKNOWN_CONTENT_LENGTH && expectedSize == 0) {
        LOG_WARN(_logger, "Reply " << jobId() << " is empty");
        return ExitCode::Ok;
    }
    const bool sizeLimited = _maxContentSize > 0;
    if (sizeLimited && expectedSize > _maxContentSize) {
        LOG_WARN(_logger, "Reply " << jobId() << " is larger than " << _maxContentSize << " bytes: " << expectedSize);
        return {ExitCode::BackError, ExitCause::InvalidSize};
    }

    setProgressExpectedFinalValue(expectedSize);
    setProgress(0);

    // In memory mode, one byte more than the limit is enough to detect a larger reply.
    const auto chunkSize = sizeLimited ? std::min(static_cast<std::streamsize>(bufferSize), _maxContentSize + 1)
                                       : static_cast<std::streamsize>(bufferSize);
    std::string buffer(static_cast<std::size_t>(chunkSize), '\0');
    while (true) {
        if (isAborted()) {
            LOG_DEBUG(_logger, "Request " << jobId() << ": aborted");
            return ExitCode::Ok;
        }

        const auto readLimit =
                sizeLimited ? std::min<std::streamsize>(chunkSize, _maxContentSize + 1 - getProgress()) : chunkSize;
        (void) is.read(buffer.data(), readLimit);
        if (is.bad() && !is.fail()) {
            // Read/writing error and not logical error
            LOG_WARN(_logger, "Request " << jobId() << ": error after reading " << getProgress() << " bytes from input stream");
            return ExitCode::SystemError;
        }

        const auto readSize = is.gcount();
        addProgress(readSize);
        if (sizeLimited && getProgress() > _maxContentSize) {
            LOG_WARN(_logger, "Reply " << jobId() << " is larger than " << _maxContentSize << " bytes");
            return {ExitCode::BackError, ExitCause::InvalidSize};
        }
        LOG_DEBUG(_logger, "Request " << jobId() << ": " << getProgress() << " bytes read");
        if (readSize > 0) {
            if (const auto exitInfo = writeChunk(output, buffer, readSize); !exitInfo) return exitInfo;
        }

        if (is.eof()) {
            // End of stream
            if (expectedSize == Poco::Net::HTTPMessage::UNKNOWN_CONTENT_LENGTH || getProgress() == expectedSize) {
                return ExitCode::Ok;
            }

            // Expected size hasn't been read
            LOG_WARN(_logger, "Request " << jobId() << ": eof after reading " << getProgress() << " bytes from input stream");

            return ExitCode::SystemError;
        }
    }

    return ExitCode::Ok;
}

ExitInfo DirectDownloadJob::writeChunk(std::ostream &output, const std::string &buffer, const std::streamsize size) {
    (void) output.write(buffer.data(), size);
    if (output.bad()) {
        // Read/writing error or logical error
        LOG_WARN(_logger, "Request " << jobId() << ": error after writing " << getProgress() << " bytes to tmp file");
        return ExitCode::SystemError;
    }
    (void) output.flush();
    if (output.bad()) {
        // Read/writing error or logical error
        LOG_WARN(_logger, "Request " << jobId() << ": error after flushing " << getProgress() << " bytes to tmp file");
        return ExitCode::SystemError;
    }
    return ExitCode::Ok;
}

} // namespace KDC
