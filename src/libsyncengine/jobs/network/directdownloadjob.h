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

#include "utility/types.h"
#include "abstractnetworkjob.h"

#include <ios>
#include <string>

namespace KDC {

class DirectDownloadJob final : public AbstractNetworkJob {
    public:
        /**
         * @brief Constructor used to retrieve only the headers.
         * @param url The URL of the file to be downloaded.
         */
        explicit DirectDownloadJob(std::string url);
        /**
         * @brief Constructor used to actually download the target file.
         * @param destinationFilePath The local destination where the file will be downloaded.
         * @param url The URL of the file to be downloaded.
         */
        DirectDownloadJob(SyncPath destinationFilePath, std::string url);
        /**
         * @brief Constructor used to keep a small file in memory, without writing it to disk.
         * @param url The URL of the file to be downloaded.
         * @param maxContentSize The largest accepted file size: a larger file fails the job.
         */
        DirectDownloadJob(std::string url, std::streamsize maxContentSize);

        [[nodiscard]] const SyncPath &getDestinationFilePath() const { return _destinationFilePath; }
        /** Content of the file downloaded in memory. */
        [[nodiscard]] const std::string &content() const { return _content; }

    protected:
        std::string getUrl() override { return _url; }
        std::string getSpecificUrl() override { return ""; }

    private:
        ExitInfo handleResponse(std::istream &inputStream) override;
        ExitInfo handleError(const std::string &replyBody, const Poco::URI &uri) override;
        ExitInfo handleResponseInMemory(std::istream &is);
        ExitInfo readFromStream(std::istream &is, std::ostream &output);
        ExitInfo writeChunk(std::ostream &output, const std::string &buffer, std::streamsize size);

        const SyncPath _destinationFilePath;
        const std::string _url;
        const std::streamsize _maxContentSize{-1}; // Positive in memory mode only.
        std::string _content;

        friend class TestDirectDownloadJob;
};

} // namespace KDC
