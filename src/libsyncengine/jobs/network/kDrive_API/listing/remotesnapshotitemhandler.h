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

#include "update_detection/file_system_observer/snapshot/snapshotitem.h"

namespace KDC {

class RemoteSnapshotItemHandler {
    public:
        explicit RemoteSnapshotItemHandler(UserDbId userDbId, DriveId driveId, const log4cplus::Logger &logger);
        enum CsvIndex {
            CsvIndexId = 0,
            CsvIndexParentId,
            CsvIndexName,
            CsvIndexType,
            CsvIndexSize,
            CsvIndexCreatedAt,
            CsvIndexModtime,
            CsvIndexCanWrite,
            CsvIndexIsLink,
            CsvIndexEnd
        };

        static void incrementCsvIndex(CsvIndex &index) { index = static_cast<CsvIndex>(static_cast<int32_t>(index) + 1); }

        struct ParsingState {
                CsvIndex index{CsvIndexId}; // The index of the column that is currently read.
                bool readingDoubleQuotedValue{false}; // True if an opening double quote is encountered with no closing
                                                      // counter-part at this stage.
                bool prevCharDoubleQuotes{false};
                bool readNextLine{true}; // If true, read the next line, stop item parsing otherwise.
                std::string tmp;
                Count doubleQuoteCount{0};
        };

        bool updateRemoteSnapshotItem(const std::string &str, CsvIndex index, RemoteSnapshotItem &item);
        /**
         * @brief Extract one snapshot item from the full listing CSV file. An item can spread on several lines.
         * @param item output value
         * @param ss stringstream containing the CSV file
         * @param error `true` if parsing fails
         * @param ignore `true` if the item is ignored due to a non-critical parsing issue, e.g. an incomplete record,
         * or because the reply ends inside an unterminated quoted name
         * @param eof `true` if the end of file (i.e. a line contains the end of file delimiter) has been reached
         * @return `true` if there are more lines to be read
         */
        bool getItem(RemoteSnapshotItem &item, std::stringstream &ss, bool &error, bool &ignore, bool &eof);
        /**
         * @brief Check whether a listing reply is complete, i.e. ends with the end-of-file delimiter, reached outside
         * of any quoted value. A reply truncated by a network error does not. Invalid field values do not make a reply
         * incomplete: the worker diagnoses them as logic errors.
         *
         * Replies that do not end with the delimiter line are rejected without parsing. The remaining replies are
         * parsed on their last bytes, on a window much larger than any record: when the parsing reaches the delimiter
         * within the window, the reply is complete. When it does not, e.g. when a record longer than the window has an
         * unterminated quoted name that swallows the delimiter, the whole reply is parsed. The worker parses the same
         * reply afterwards anyway and diagnoses there the truncation shapes that this check cannot detect.
         * @param ss stringstream containing the CSV reply. Its read position is left at the end of the stream and its
         * exception mask is cleared; the handler's first-line state is left unchanged.
         * @return `true` if the reply ends with the end-of-file delimiter, or if the last bytes of the reply parse up
         * to the delimiter within the window
         */
        bool replyIsComplete(std::stringstream &ss);

    private:
        bool _ignoreFirstLine = true;
        UserDbId _userDbId;
        DriveId _driveId;
        log4cplus::Logger _logger;
        void logError(const std::wstring &methodName, const std::wstring &stdErrorType, const std::string &str,
                      const std::exception &exc);
        void readRemoteSnapshotItemFields(RemoteSnapshotItem &item, const std::string &line, bool &error, ParsingState &state);
};

} // namespace KDC
