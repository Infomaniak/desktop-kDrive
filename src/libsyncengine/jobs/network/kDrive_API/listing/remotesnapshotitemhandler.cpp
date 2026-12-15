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

#include "remotesnapshotitemhandler.h"
#include "libcommon/utility/utility.h"

#include <algorithm>

namespace KDC {

static const std::string endOfFileDelimiter("#EOF");

RemoteSnapshotItemHandler::RemoteSnapshotItemHandler(const UserDbId userDbId, const DriveId driveId,
                                                     const log4cplus::Logger &logger) :
    _userDbId(userDbId),
    _driveId(driveId),
    _logger(logger) {}

void RemoteSnapshotItemHandler::logError(const std::wstring &methodName, const std::wstring &stdErrorType, const std::string &str,
                                         const std::exception &exc) {
    const std::wstring header = L"Error in SnapshotItem::" + methodName;
    const std::wstring strStr = L"str='" + CommonUtility::s2ws(str) + L"', ";
    const std::wstring excStr = L"exc='" + stdErrorType + L"', " + L"err=" + CommonUtility::s2ws(exc.what()) + L"'.";

    const std::wstring msg = header + strStr + excStr;

    LOGW_WARN(_logger, msg);
}

bool RemoteSnapshotItemHandler::updateRemoteSnapshotItem(const std::string &str, const CsvIndex index, RemoteSnapshotItem &item) {
    switch (index) {
        case CsvIndexId: {
            if (const auto exitInfo = item.setV2Id(_userDbId, _driveId, str); !exitInfo) {
                LOG_WARN(_logger, "Error in SnapshotItem::setV2Id");
                return false;
            }
            break;
        }
        case CsvIndexParentId: {
            if (const auto exitInfo = item.setV2ParentId(_userDbId, _driveId, str); !exitInfo) {
                LOG_WARN(_logger, "Error in SnapshotItem::setV2ParentId");
                return false;
            };
            break;
        }
        case CsvIndexName: {
            SyncName name = Str2SyncName(str);
            CommonUtility::fixUnsafeName(name);
            item.setName(name);
            break;
        }
        case CsvIndexType: {
            if (str == "dir") {
                item.setType(NodeType::Directory);
            } else {
                item.setType(NodeType::File);
            }
            break;
        }
        case CsvIndexSize: {
            try {
                item.setSize(str.empty() ? 0 : std::stoll(str));
            } catch (std::invalid_argument const &exc) {
                logError(L"setSize", L"invalid_argument", str, exc);
                return false;
            } catch (std::out_of_range const &exc) {
                logError(L"setSize", L"out_of_range", str, exc);
                return false;
            }

            if (item.size() < 0) {
                LOGW_WARN(_logger, L"Error in setSize, got a negative value - str='" << CommonUtility::s2ws(str) << L"'");
                return false;
            }

            break;
        }
        case CsvIndexCreatedAt: {
            try {
                item.setCreatedAt(str.empty() ? 0 : std::stoll(str));
            } catch (std::invalid_argument const &exc) {
                logError(L"setCreatedAt", L"invalid_argument", str, exc);
                return false;
            } catch (std::out_of_range const &exc) {
                logError(L"setCreatedAt", L"out_of_range", str, exc);
                return false;
            }
            break;
        }
        case CsvIndexModtime: {
            try {
                item.setLastModified(str.empty() ? 0 : std::stoll(str));
            } catch (std::invalid_argument const &exc) {
                logError(L"setLastModified", L"invalid_argument", str, exc);
                return false;
            } catch (std::out_of_range const &exc) {
                logError(L"setLastModified", L"out_of_range", str, exc);
                return false;
            }
            break;
        }
        case CsvIndexCanWrite: {
            item.setCanWrite(str == "1");
            break;
        }
        case CsvIndexIsLink: {
            item.setIsLink(str == "1");
            break;
        }
        default: {
            // Ignore additional columns
            break;
        }
    }
    return true;
}

void RemoteSnapshotItemHandler::readRemoteSnapshotItemFields(RemoteSnapshotItem &item, const std::string &line, bool &error,
                                                             ParsingState &state) {
    for (const char c: line) {
        if (state.readingDoubleQuotedValue && state.prevCharDoubleQuotes) {
            if (c != ',' && c != '"') {
                // After a closing double quote, we must have a comma or another double quote. Otherwise, ignore the line.
                // Keep the name read so far so that an error can be reported for this item.
                if (state.index == CsvIndexName && item.name().empty()) {
                    item.setName(Str2SyncName(state.tmp));
                }
                state.index = CsvIndexId; // Make sure that `state` is not equal to `CsvIndexEnd`.
                state.readingDoubleQuotedValue = false; // Exit the `readingDoubleQuotedValue` mode.
                LOG_WARN(_logger, "Item '" << line.c_str()
                                           << "' ignored because a closing double quote character must be followed by a comma or "
                                              "another double quote");

                return;
            }
        }

        if (c == ',' && (!state.readingDoubleQuotedValue || state.prevCharDoubleQuotes)) {
            state.readingDoubleQuotedValue = false;
            state.prevCharDoubleQuotes = false;
            if (!updateRemoteSnapshotItem(state.tmp, state.index, item)) {
                LOGW_WARN(_logger, L"Error in readSnapshotItemFields - line='" << CommonUtility::s2ws(line) << L"'.");
                error = true;
                return;
            }
            state.tmp.clear();
            incrementCsvIndex(state.index);
        } else if (c == '"') {
            if (state.index != CsvIndexName) {
                // Double quotes are only allowed within file and directory names.
                LOG_WARN(_logger, "Item '" << line << "' ignored because the '\"' character is only allowed in the name field");
                return;
            }

            ++state.doubleQuoteCount;
            if (!state.readingDoubleQuotedValue) {
                state.readingDoubleQuotedValue = true;
            } else {
                if (state.prevCharDoubleQuotes) {
                    // Replace 2 successive double quotes by one (https://www.ietf.org/rfc/rfc4180.txt)
                    state.prevCharDoubleQuotes = false;
                    state.tmp.push_back('"');
                } else {
                    state.prevCharDoubleQuotes = true;
                }
            }
        } else {
            state.tmp.push_back(c);
        }
    }
}

bool RemoteSnapshotItemHandler::getItem(RemoteSnapshotItem &item, std::stringstream &ss, bool &error, bool &ignore, bool &eof) {
    error = false;
    ignore = false;
    item = RemoteSnapshotItem();

    std::string line;
    (void) std::getline(ss, line);
    if (line.empty()) return false;

    if (_ignoreFirstLine) {
        // The first line of the CSV full listing consists of the column names:
        // "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link"
        _ignoreFirstLine = false;
        line.clear();
        (void) std::getline(ss, line);
        if (line.empty()) return false;
    }

    if (line == endOfFileDelimiter) {
        LOG_INFO(_logger, "End of file reached");
        eof = true;
        return false;
    }

    ParsingState state;
    while (state.readNextLine) {
        state.readNextLine = false;

        readRemoteSnapshotItemFields(item, line, error, state);

        if (error) return true;

        // A file name surrounded by double quotes can have a line return in it. If so, read next line and continue parsing
        if (state.readingDoubleQuotedValue) {
            if (ss.eof()) {
                // The reply ends inside an unterminated quoted name: it is truncated, most likely by a network error.
                // Ignore the item like any record that cannot be parsed: the missing end-of-file delimiter is detected
                // at the reply level, where the incomplete reply is diagnosed as a network error.
                LOG_WARN(_logger, "EOF file reached prematurely");
                ignore = true;
                return true;
            }

            // A closing double quote at the end of the line is not part of the name, so the line return is not either.
            if (!state.prevCharDoubleQuotes) state.tmp.push_back('\n');
            state.readNextLine = true;
            (void) std::getline(ss, line);
        }
    }

    LOG_IF_FAIL(_logger, state.doubleQuoteCount % 2 == 0);

    if (state.index < CsvIndexEnd - 1) {
        LOG_WARN(_logger, "Invalid item");
        ignore = true;
        return true;
    }

    // Update last value
    if (!updateRemoteSnapshotItem(state.tmp, state.index, item)) {
        LOGW_WARN(_logger, L"Error in updateRemoteSnapshotItem - line=" << CommonUtility::s2ws(line));
        error = true;
        return true;
    }

    return true;
}

bool RemoteSnapshotItemHandler::replyIsComplete(std::stringstream &ss) {
    // A complete reply is fully parsed: the parser reaches the end-of-file delimiter, outside of any quoted value. A
    // reply truncated by a network error does not: the parser stops earlier, e.g. inside an unfinished quoted name,
    // which may contain line breaks and end with the delimiter characters, e.g. `"report\n#EOF`. Records with invalid
    // field values, e.g. a negative size, do not prevent the delimiter from being reached: the worker diagnoses them
    // as logic errors. Reusing the CSV parser guarantees that the completeness decision cannot diverge from the
    // parsing of the reply. The reply is fully buffered and is parsed afterwards anyway, so the extra work is cheap.
    ss.clear();
    // The stream is owned by the caller and its exception mask is normally empty. Clear it nonetheless, so that the
    // stream operations below, e.g. `seekg`, cannot throw whatever the caller's configuration.
    ss.exceptions(std::ios_base::goodbit);
    if (!ss.seekg(0, std::ios_base::end)) return false;
    const std::streamoff length = ss.tellg();
    if (length < static_cast<std::streamoff>(endOfFileDelimiter.size())) return false;

    // Fast path (reject): a complete reply ends with the end-of-file delimiter, as its last line. Read the last bytes
    // of the reply and reject truncated replies, e.g. replies cut in the middle of the last record, without parsing
    // them. This is only a necessary condition: a delimiter line at the end of the reply is still scrutinized by the
    // parsing passes below, which alone can decide whether it is outside of any quoted value.
    {
        constexpr std::streamoff maxTailLength = 64;
        const std::streamoff tailLength = std::min(length, maxTailLength);
        if (!ss.seekg(length - tailLength, std::ios_base::beg)) return false;
        std::string tail(static_cast<size_t>(tailLength), '\0');
        ss.read(tail.data(), tailLength);
        if (ss.gcount() != static_cast<std::streamsize>(tailLength)) return false;

        // Drop the trailing line breaks, then keep only the last line of the reply. A tail made of line breaks only
        // is left to the parsing pass: its last non-empty line lies beyond the extracted bytes.
        while (!tail.empty() && (tail.back() == '\n' || tail.back() == '\r')) tail.pop_back();
        if (const auto lastLineStart = tail.rfind('\n'); lastLineStart != std::string::npos) {
            tail = tail.substr(lastLineStart + 1);
        }
        if (!tail.empty() && tail != endOfFileDelimiter) return false;
    }

    // The check must be transparent for the upcoming parsing of the same reply: restore the first-line state that the
    // parsing consumes, and leave the stream to the caller, which rewinds it before parsing.
    const bool ignoreFirstLine = _ignoreFirstLine;

    // Fast path (accept): parse the last bytes of the reply with the CSV parser itself. The window is much larger than
    // any record, so the last record, which may spread on several lines and whose quoted name could swallow the
    // delimiter, is entirely inside it. If the parsing reaches the delimiter within the window, the reply is complete:
    // the worker parses the same reply afterwards anyway, so a truncation shape that the window cannot detect, e.g. a
    // record longer than the window whose unterminated quoted name swallowed the delimiter, is diagnosed there.
    // Otherwise, fall through to the parsing of the whole reply, which alone can decide.
    {
        constexpr std::streamoff maxWindowLength = 8192;
        const std::streamoff windowLength = std::min(length, maxWindowLength);
        if (!ss.seekg(length - windowLength, std::ios_base::beg)) return false;
        std::string window(static_cast<size_t>(windowLength), '\0');
        ss.read(window.data(), windowLength);
        if (ss.gcount() != static_cast<std::streamsize>(windowLength)) return false;

        std::stringstream windowStream(window);
        _ignoreFirstLine = true; // The first line of the window may be cut in the middle of a record: skip it.
        RemoteSnapshotItem item;
        bool error = false;
        bool ignore = false;
        bool eof = false;
        while (getItem(item, windowStream, error, ignore, eof)) {
            // Continue past records with invalid field values or corrupted records: only reaching the end-of-file
            // delimiter makes the reply complete.
        }
        _ignoreFirstLine = ignoreFirstLine;
        if (eof) return true;
    }

    if (!ss.seekg(0, std::ios_base::beg)) return false;

    RemoteSnapshotItem item;
    bool error = false;
    bool ignore = false;
    bool eof = false;
    while (getItem(item, ss, error, ignore, eof)) {
        // Continue past records with invalid field values: only reaching the end-of-file delimiter makes the reply
        // complete.
    }

    _ignoreFirstLine = ignoreFirstLine;
    return eof;
}

} // namespace KDC
