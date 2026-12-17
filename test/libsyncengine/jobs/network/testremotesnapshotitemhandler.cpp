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

#include "testremotesnapshotitemhandler.h"
#include "test_utility/testbase.h"
#include "test_utility/testhelpers.h"

#include "jobs/network/kDrive_API/listing/remotesnapshotitemhandler.h"
#include "update_detection/file_system_observer/snapshot/snapshotitem.h"

#include "log/log.h"

#include "libcommonserver/keychainmanager/keychainmanager.h"


using namespace CppUnit;

namespace KDC {

static const std::string endOfFileDelimiter("#EOF");

namespace snapshotitem_checker {
std::string makeMessage(const CppUnit::Exception &e) {
    std::string msg = "Details: \n    -" + e.message().details();
    msg += "    -- line: " + e.sourceLine().fileName() + ":" + std::to_string(e.sourceLine().lineNumber());

    return msg;
}

Result compare(const SnapshotItem &lhs, const SnapshotItem &rhs) noexcept {
    try {
        CPPUNIT_ASSERT_EQUAL(lhs.id(), rhs.id());
        CPPUNIT_ASSERT_EQUAL(lhs.parentId(), rhs.parentId());
        CPPUNIT_ASSERT_EQUAL(SyncName2Str(lhs.name()), SyncName2Str(rhs.name()));
        CPPUNIT_ASSERT_EQUAL(lhs.type(), rhs.type());
        CPPUNIT_ASSERT_EQUAL(lhs.size(), rhs.size());
        CPPUNIT_ASSERT_EQUAL(lhs.createdAt(), rhs.createdAt());
        CPPUNIT_ASSERT_EQUAL(lhs.lastModified(), rhs.lastModified());
        CPPUNIT_ASSERT_EQUAL(lhs.canWrite(), rhs.canWrite());
        CPPUNIT_ASSERT_EQUAL(lhs.isLink(), rhs.isLink());
    } catch (const CppUnit::Exception &e) {
        return Result{false, makeMessage(e)};
    }

    return {};
}
} // namespace snapshotitem_checker

void TestRemoteSnapshotItemHandler::setUp() {
    TestBase::start();
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ Set Up");

    initParmsDb();
}

void TestRemoteSnapshotItemHandler::testUpdateItem() {
    RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
    // Regular cases.
    {
        RemoteSnapshotItem item;
        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("0", RemoteSnapshotItemHandler::CsvIndexId, item));
        CPPUNIT_ASSERT_EQUAL(NodeId("0"), item.id());

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("1", RemoteSnapshotItemHandler::CsvIndexParentId, item));
        CPPUNIT_ASSERT_EQUAL(NodeId("1"), item.parentId());

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("kDrive2", RemoteSnapshotItemHandler::CsvIndexName, item));
        CPPUNIT_ASSERT_EQUAL(std::string("kDrive2"), SyncName2Str(item.name()));

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("file", RemoteSnapshotItemHandler::CsvIndexType, item));
        CPPUNIT_ASSERT_EQUAL(NodeType::File, item.type());
        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("dir", RemoteSnapshotItemHandler::CsvIndexType, item));
        CPPUNIT_ASSERT_EQUAL(NodeType::Directory, item.type());

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("1000", RemoteSnapshotItemHandler::CsvIndexSize, item));
        CPPUNIT_ASSERT_EQUAL(int64_t{1000}, item.size());

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("123", RemoteSnapshotItemHandler::CsvIndexCreatedAt, item));
        CPPUNIT_ASSERT_EQUAL(SyncTime{123}, item.createdAt());

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("-2082841200", RemoteSnapshotItemHandler::CsvIndexCreatedAt, item));
        CPPUNIT_ASSERT_EQUAL(SyncTime{-2082841200}, item.createdAt());

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("124", RemoteSnapshotItemHandler::CsvIndexModtime, item));
        CPPUNIT_ASSERT_EQUAL(SyncTime{124}, item.lastModified());
        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("-1", RemoteSnapshotItemHandler::CsvIndexModtime,
                                                        item)); // We can have negative values! (for dates before 1970)
        CPPUNIT_ASSERT_EQUAL(int64_t{-1}, item.lastModified());

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("1", RemoteSnapshotItemHandler::CsvIndexCanWrite, item));
        CPPUNIT_ASSERT_EQUAL(true, item.canWrite());
        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("0", RemoteSnapshotItemHandler::CsvIndexCanWrite, item));
        CPPUNIT_ASSERT_EQUAL(false, item.canWrite());
        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("X", RemoteSnapshotItemHandler::CsvIndexCanWrite, item));
        CPPUNIT_ASSERT_EQUAL(false, item.canWrite());

        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("0", RemoteSnapshotItemHandler::CsvIndexIsLink, item));
        CPPUNIT_ASSERT_EQUAL(false, item.isLink());
        CPPUNIT_ASSERT(handler.updateRemoteSnapshotItem("X", RemoteSnapshotItemHandler::CsvIndexIsLink, item));
        CPPUNIT_ASSERT_EQUAL(false, item.isLink());
    }

    // Invalid sizes.
    {
        RemoteSnapshotItem item;
        CPPUNIT_ASSERT(!handler.updateRemoteSnapshotItem("Invalid Size! Integer representation expected",
                                                         RemoteSnapshotItemHandler::CsvIndexSize, item));
        CPPUNIT_ASSERT_EQUAL(int64_t{0}, item.size());
    }
    {
        RemoteSnapshotItem item;
        CPPUNIT_ASSERT(!handler.updateRemoteSnapshotItem("-1", RemoteSnapshotItemHandler::CsvIndexSize, item));
        CPPUNIT_ASSERT_EQUAL(int64_t{-1}, item.size());
    }
    {
        RemoteSnapshotItem item;
        CPPUNIT_ASSERT(!handler.updateRemoteSnapshotItem(std::string(100, '9'), RemoteSnapshotItemHandler::CsvIndexSize, item));
        CPPUNIT_ASSERT_EQUAL(int64_t{0}, item.size());
    }

    // Invalid dates.
    {
        RemoteSnapshotItem item;
        CPPUNIT_ASSERT(!handler.updateRemoteSnapshotItem("Invalid date! Integer representation expected",
                                                         RemoteSnapshotItemHandler::CsvIndexCreatedAt, item));
        CPPUNIT_ASSERT_EQUAL(int64_t{0}, item.createdAt());
    }
    {
        RemoteSnapshotItem item;
        CPPUNIT_ASSERT(
                !handler.updateRemoteSnapshotItem(std::string(100, '9'), RemoteSnapshotItemHandler::CsvIndexCreatedAt, item));
        CPPUNIT_ASSERT_EQUAL(int64_t{0}, item.createdAt());
    }
    {
        RemoteSnapshotItem item;
        CPPUNIT_ASSERT(!handler.updateRemoteSnapshotItem("Invalid date! Integer representation expected",
                                                         RemoteSnapshotItemHandler::CsvIndexModtime, item));
        CPPUNIT_ASSERT_EQUAL(int64_t{0}, item.lastModified());
    }
    {
        RemoteSnapshotItem item;
        CPPUNIT_ASSERT(
                !handler.updateRemoteSnapshotItem(std::string(100, '9'), RemoteSnapshotItemHandler::CsvIndexModtime, item));
        CPPUNIT_ASSERT_EQUAL(int64_t{0}, item.lastModified());
    }
}

// Turn the name string into the form that is returned from the backend.
// Reference : https://www.ietf.org/rfc/rfc4180.txt
std::string toCsvString(const std::string &name) {
    std::stringstream ss;
    bool encloseInDoubleQuotes = false;

    for (const char c: name) {
        if (c == '"') {
            encloseInDoubleQuotes = true;
            ss << '"'; // Insert 2 double quotes instead of one
        }

        if (c == ',' || c == '\n') {
            encloseInDoubleQuotes = true;
        }

        ss << c;
    }

    std::string output;
    if (encloseInDoubleQuotes) output += '"';
    output += ss.str();
    if (encloseInDoubleQuotes) output += '"';
    return output;
}

void TestRemoteSnapshotItemHandler::testToCsvString() {
    // Nothing to change
    std::string actual = toCsvString(R"(test)");
    std::string expected = R"(test)";
    CPPUNIT_ASSERT_EQUAL(expected, actual);

    // Double quote enclosed if file name contains a comma
    actual = toCsvString(R"(te,st)");
    expected = R"("te,st")";
    CPPUNIT_ASSERT_EQUAL(expected, actual);

    // Name contains double quotes
    actual = toCsvString(R"(test"test"test)");
    expected = R"("test""test""test")";
    CPPUNIT_ASSERT_EQUAL(expected, actual);
    actual = toCsvString(R"("test")");
    expected = R"("""test""")";
    CPPUNIT_ASSERT_EQUAL(expected, actual);

    // Name contains line return
    actual = toCsvString(R"(test
test)");
    expected = R"("test
test")";
    CPPUNIT_ASSERT_EQUAL(expected, actual);

    // A double quote preceded by a backslash is doubled like any other double quote
    actual = toCsvString(R"(te\"st)");
    expected = R"("te\""st")";
    CPPUNIT_ASSERT_EQUAL(expected, actual);
}

void TestRemoteSnapshotItemHandler::testGetItem() {
    // A single line to define an item: failure
    {
        RemoteSnapshotItem item;
        bool ignore = true;
        bool error = true;
        bool eof = true;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link";
        RemoteSnapshotItemHandler handler(UserDbId{1}, DriveId{1}, Log::instance()->getLogger());
        CPPUNIT_ASSERT(!handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
    }

    // No quotes within the snapshot item name: success, the item won't be ignored
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString("kDrive2") << ",dir,1000,123,124,0,1";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);

        const SnapshotItem expectedItem(NodeId("0"), NodeId("1"), Str2SyncName(std::string("kDrive2")), SyncTime{123},
                                        SyncTime{124}, NodeType::Directory, int64_t{1000}, true, false, true);

        const auto result = snapshotitem_checker::compare(expectedItem, item);
        CPPUNIT_ASSERT_MESSAGE(result.message, result.success);
    }

    // A pair of double quotes within the snapshot item name: success, the item won't be ignored
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"("kDrive2")") << ",dir,1000,123,124,0,1,";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);

        const SnapshotItem expectedItem(NodeId("0"), NodeId("1"), Str2SyncName(std::string(R"("kDrive2")")), SyncTime{123},
                                        SyncTime{124}, NodeType::Directory, int64_t{1000}, true, false, true);

        const auto result = snapshotitem_checker::compare(expectedItem, item);
        CPPUNIT_ASSERT_MESSAGE(result.message, result.success);
    }

    // Two pairs of double quotes within the snapshot item name: success
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"(""kDrive2"")") << ",dir,1000,123,124,0,1";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
    }

    // Harmless line return with the item name: success, the item won't be ignored
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"(kDrive
2)") << ",dir,1000,123,124,1,0,";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);

        const SnapshotItem expectedItem(NodeId("0"), NodeId("1"), Str2SyncName(std::string("kDrive\n2")), SyncTime{123},
                                        SyncTime{124}, NodeType::Directory, int64_t{1000}, false, true, true);

        const auto result = snapshotitem_checker::compare(expectedItem, item);
        CPPUNIT_ASSERT_MESSAGE(result.message, result.success);
    }

    // The reply ends inside an unterminated quoted name: the item is ignored, and the missing end-of-file delimiter
    // makes the reply incomplete. The remote file system observer diagnoses such a reply as a network error.
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"("kDrive
    )");
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(ignore);
        CPPUNIT_ASSERT(!error);
    }

    // Missing required field: no error, but the item will be ignored
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"(kDrive2)") << ",dir,1000,123,124,";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(ignore);
        CPPUNIT_ASSERT(!error);
    }

    // Double quotes within the snapshot item name: success
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"("test"test")") << ",dir,1000,123,124,0,1";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
    }

    // A pair of double quotes within the snapshot item name: success
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"("kDrive2")") << ",dir,1000,123,124,0,1";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
    }

    // A backslash followed by a double quote within the snapshot item name is a regular name: the item is not ignored
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"(test\"test)") << ",dir,1000,123,124,0,1";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
        CPPUNIT_ASSERT_EQUAL(NodeId("0"), item.id());
        CPPUNIT_ASSERT_EQUAL(NodeId("1"), item.parentId());
#if defined(KD_WINDOWS)
        // Backslashes are encoded on Windows.
        CPPUNIT_ASSERT_EQUAL(std::string(R"(test%5c"test)"), SyncName2Str(item.name()));
#else
        CPPUNIT_ASSERT_EQUAL(std::string(R"(test\"test)"), SyncName2Str(item.name()));
#endif
    }

    // The items surrounding a name containing a backslash followed by a double quote are correctly parsed
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString(R"(test\"test)") << ",dir,1000,123,124,0,1\n"
           << "0,1," << toCsvString(R"("coucou")") << ",dir,1000,123,124,0,1\n"
           << "0,1,coucou2,dir,1000,123,124,0,1";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());

        Count counter = 0;
        while (handler.getItem(item, ss, error, ignore, eof)) {
            counter++;
            CPPUNIT_ASSERT(!ignore);
            CPPUNIT_ASSERT(!error);
        }
        CPPUNIT_ASSERT_EQUAL(Count{3}, counter); // There should be 3 valid items
    }

    // An ignored line must not inherit the id of the previously parsed item: the item is reset before each line is read.
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "1,0,test,dir,1000,123,124,0,1\n"
           << "2,0,test,dir,1000";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());

        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
        CPPUNIT_ASSERT_EQUAL(NodeId("1"), item.id());

        // The second line is ignored, and the item id is the one of the ignored line, not the one of the previous item.
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(ignore);
        CPPUNIT_ASSERT(!error);
        CPPUNIT_ASSERT_EQUAL(NodeId("2"), item.id());
    }

    // End of line test : normal case
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "1,0,test,dir,1000,123,124,0,1\n"
           << endOfFileDelimiter.c_str();

        RemoteSnapshotItem lastParsedItem;
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        while (handler.getItem(item, ss, error, ignore, eof)) {
            lastParsedItem = item;
        }
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
        CPPUNIT_ASSERT(eof);
        // The item is reset when the EOF delimiter is read.
        CPPUNIT_ASSERT(item.id().empty());

        const SnapshotItem expectedItem(NodeId("1"), NodeId("0"), Str2SyncName(std::string("test")), static_cast<SyncTime>(123),
                                        static_cast<SyncTime>(124), NodeType::Directory, static_cast<int64_t>(1000), true, false,
                                        true);
        const auto [success, message] = snapshotitem_checker::compare(expectedItem, lastParsedItem);
        CPPUNIT_ASSERT_MESSAGE(message, success);
    }

    // End of line test : missing EOF delimiter
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "1,0,test,dir,1000,123,124,0,1\n";

        RemoteSnapshotItem lastParsedItem;
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());

        while (handler.getItem(item, ss, error, ignore, eof)) {
            lastParsedItem = item;
        }
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
        CPPUNIT_ASSERT(!eof);
        // The item is reset when no more line can be read.
        CPPUNIT_ASSERT(item.id().empty());

        const SnapshotItem expectedItem(NodeId("1"), NodeId("0"), Str2SyncName(std::string("test")), static_cast<SyncTime>(123),
                                        static_cast<SyncTime>(124), NodeType::Directory, static_cast<int64_t>(1000), true, false,
                                        true);
        const auto [success, message] = snapshotitem_checker::compare(expectedItem, lastParsedItem);
        CPPUNIT_ASSERT_MESSAGE(message, success);
    }

    // End of line test : EOF delimiter not at the end
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "1,0,test,dir,1000,123,124,0,1\n"
           << endOfFileDelimiter.c_str() << "\n"
           << "2,0,test2,dir,1000,123,124,0,1";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
        CPPUNIT_ASSERT(!eof);
        {
            const SnapshotItem expectedItem(NodeId("1"), NodeId("0"), Str2SyncName(std::string("test")),
                                            static_cast<SyncTime>(123), static_cast<SyncTime>(124), NodeType::Directory,
                                            static_cast<int64_t>(1000), true, false, true);
            const auto [success, message] = snapshotitem_checker::compare(expectedItem, item);
            CPPUNIT_ASSERT_MESSAGE(message, success);
        }

        while (handler.getItem(item, ss, error, ignore, eof)) {
            // Nothing to do, just read the whole file
        }
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);
        CPPUNIT_ASSERT(eof);
        // The item has been reset when the EOF delimiter was read: the item following the delimiter is not parsed.
        CPPUNIT_ASSERT(item.id().empty());
    }

    // The creation_at value is missing: should be interpreted as 0.
    {
        RemoteSnapshotItem item;
        bool ignore = false;
        bool error = false;
        bool eof = false;
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
           << "0,1," << toCsvString("kDrive2") << ",dir,1000,,124,0,1";
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
        CPPUNIT_ASSERT(!ignore);
        CPPUNIT_ASSERT(!error);

        CPPUNIT_ASSERT_EQUAL(SyncTime{0}, item.createdAt());
    }
}

void TestRemoteSnapshotItemHandler::testGetItemWithCorruptedItem() {
    // Real-world CSV replies containing a truncated item (id 2891437): its quoted name `A\` is directly followed by a line
    // return instead of a comma, so the record only has 3 columns. The truncated item spans 3 physical lines. It must be
    // ignored, and the valid items around it must be parsed whatever their position in the reply. The second and third
    // physical lines must never be parsed as valid items.
    const std::string commonDocumentsLine = R"(3,1,"Common documents",dir,,1627909284,1779373659,,)";
    const std::string symlinkLine = "2891434,1,symlink_to_folder_outside_sync_dir,file,17,1789713856,1789713856,1,1";
    const std::string myVirusLine = "2891435,1,myVirus.txt,file,14,1789716406,1789716417,1,";
    const std::string corruptedItemLines = R"csv(2891437,1,"A\"
2891435,2891434,myVirus.txt,file,,1786459004,1788263590,1,
Z",file,4,1789735691,1789735698,1,)csv";

    const RemoteSnapshotItem expectedCommonDocuments(NodeId("3"), NodeId("1"), Str2SyncName(std::string("Common documents")),
                                                     static_cast<SyncTime>(1627909284), static_cast<SyncTime>(1779373659),
                                                     NodeType::Directory, static_cast<int64_t>(0), false, false, true);
    const RemoteSnapshotItem expectedSymlink(NodeId("2891434"), NodeId("1"),
                                             Str2SyncName(std::string("symlink_to_folder_outside_sync_dir")),
                                             static_cast<SyncTime>(1789713856), static_cast<SyncTime>(1789713856), NodeType::File,
                                             static_cast<int64_t>(17), true, true, true);
    const RemoteSnapshotItem expectedMyVirus(NodeId("2891435"), NodeId("1"), Str2SyncName(std::string("myVirus.txt")),
                                             static_cast<SyncTime>(1789716406), static_cast<SyncTime>(1789716417), NodeType::File,
                                             static_cast<int64_t>(14), false, true, true);

    struct ParsedItem {
            ParsedItem(const bool ignore_, RemoteSnapshotItem item_) :
                ignore{ignore_},
                item(std::move(item_)) {};
            bool ignore{false};
            RemoteSnapshotItem item;
    };
    const auto parseCsvReply = [this](const std::string &body) {
        std::stringstream ss;
        ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n" << body << "\n" << endOfFileDelimiter;
        RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
        std::vector<ParsedItem> parsedItems;
        RemoteSnapshotItem item;
        bool error = false;
        bool ignore = false;
        bool eof = false;
        while (handler.getItem(item, ss, error, ignore, eof)) {
            (void) parsedItems.emplace_back(ignore, item);
        }
        CPPUNIT_ASSERT(!error);
        CPPUNIT_ASSERT(eof);
        return parsedItems;
    };
    const auto checkParsedItem = [](const ParsedItem &parsedItem, const bool expectedIgnore, const SnapshotItem &expectedItem,
                                    const NodeId &expectedIgnoredId = NodeId(), const NodeId &expectedIgnoredParentId = NodeId(),
                                    const SyncName &expectedIgnoredName = {}) {
        CPPUNIT_ASSERT_EQUAL(expectedIgnore, parsedItem.ignore);
        if (expectedIgnore) {
            // The item fields are parsed before the ignore check, so that an error can be reported for this item.
            CPPUNIT_ASSERT_EQUAL(expectedIgnoredId, parsedItem.item.id());
            CPPUNIT_ASSERT_EQUAL(expectedIgnoredParentId, parsedItem.item.parentId());
            CPPUNIT_ASSERT(expectedIgnoredName == parsedItem.item.name());
        } else {
            const auto result = snapshotitem_checker::compare(expectedItem, parsedItem.item);
            CPPUNIT_ASSERT_MESSAGE(result.message, result.success);
        }
    };

    // Case 1: symlink, valid item, corrupted item
    {
        const auto parsedItems =
                parseCsvReply(commonDocumentsLine + "\n" + symlinkLine + "\n" + myVirusLine + "\n" + corruptedItemLines);
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(5), parsedItems.size());
        checkParsedItem(parsedItems[0], false, expectedCommonDocuments);
        checkParsedItem(parsedItems[1], false, expectedSymlink);
        checkParsedItem(parsedItems[2], false, expectedMyVirus);
        checkParsedItem(parsedItems[3], true, SnapshotItem(), NodeId("2891437"), NodeId("1"), Str2SyncName(std::string("A\\")));
        checkParsedItem(parsedItems[4], true, SnapshotItem());
    }

    // Case 2: symlink, corrupted item, valid item
    {
        const auto parsedItems =
                parseCsvReply(commonDocumentsLine + "\n" + symlinkLine + "\n" + corruptedItemLines + "\n" + myVirusLine);
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(5), parsedItems.size());
        checkParsedItem(parsedItems[0], false, expectedCommonDocuments);
        checkParsedItem(parsedItems[1], false, expectedSymlink);
        checkParsedItem(parsedItems[2], true, SnapshotItem(), NodeId("2891437"), NodeId("1"), Str2SyncName(std::string("A\\")));
        checkParsedItem(parsedItems[3], true, SnapshotItem());
        checkParsedItem(parsedItems[4], false, expectedMyVirus);
    }

    // Case 3: corrupted item, symlink, valid item
    {
        const auto parsedItems =
                parseCsvReply(commonDocumentsLine + "\n" + corruptedItemLines + "\n" + symlinkLine + "\n" + myVirusLine);
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(5), parsedItems.size());
        checkParsedItem(parsedItems[0], false, expectedCommonDocuments);
        checkParsedItem(parsedItems[1], true, SnapshotItem(), NodeId("2891437"), NodeId("1"), Str2SyncName(std::string("A\\")));
        checkParsedItem(parsedItems[2], true, SnapshotItem());
        checkParsedItem(parsedItems[3], false, expectedSymlink);
        checkParsedItem(parsedItems[4], false, expectedMyVirus);
    }

    // Case 4: corrupted item, valid item, symlink
    {
        const auto parsedItems =
                parseCsvReply(commonDocumentsLine + "\n" + corruptedItemLines + "\n" + myVirusLine + "\n" + symlinkLine);
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(5), parsedItems.size());
        checkParsedItem(parsedItems[0], false, expectedCommonDocuments);
        checkParsedItem(parsedItems[1], true, SnapshotItem(), NodeId("2891437"), NodeId("1"), Str2SyncName(std::string("A\\")));
        checkParsedItem(parsedItems[2], true, SnapshotItem());
        checkParsedItem(parsedItems[3], false, expectedMyVirus);
        checkParsedItem(parsedItems[4], false, expectedSymlink);
    }
}

void TestRemoteSnapshotItemHandler::testGetItemWithForgedRowsInName() {
    // A file name made of line returns, a backslash followed by a double quote and a text looking like a CSV row must be parsed
    // as a single item. The text of the name must never be parsed as forged items.
    const std::string forgedName = "a\n\\\"\n16,1,Invoice-Q4.pdf,file,12,1793727077,1793727077,1,0,";

    std::stringstream ss;
    ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
       << "15,4,poc,dir,,1793726629,1793726995,1,\n"
       << "16,15," << toCsvString(forgedName) << ",file,12,1793726696,1793726710,1,\n"
       << endOfFileDelimiter;
    RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());

    RemoteSnapshotItem item;
    bool error = false;
    bool ignore = false;
    bool eof = false;

    CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
    CPPUNIT_ASSERT(!ignore);
    CPPUNIT_ASSERT(!error);
    CPPUNIT_ASSERT_EQUAL(NodeId("15"), item.id());

    CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
    CPPUNIT_ASSERT(!ignore);
    CPPUNIT_ASSERT(!error);
    CPPUNIT_ASSERT_EQUAL(NodeId("16"), item.id());
    CPPUNIT_ASSERT_EQUAL(NodeId("15"), item.parentId());
#if defined(KD_WINDOWS)
    // Backslashes are encoded on Windows.
    CPPUNIT_ASSERT_EQUAL(std::string("a\n%5c\"\n16,1,Invoice-Q4.pdf,file,12,1793727077,1793727077,1,0,"),
                         SyncName2Str(item.name()));
#else
    CPPUNIT_ASSERT_EQUAL(forgedName, SyncName2Str(item.name()));
#endif
    CPPUNIT_ASSERT_EQUAL(NodeType::File, item.type());
    CPPUNIT_ASSERT_EQUAL(int64_t{12}, item.size());

    // No forged item is parsed: the end of file delimiter directly follows.
    CPPUNIT_ASSERT(!handler.getItem(item, ss, error, ignore, eof));
    CPPUNIT_ASSERT(eof);
    CPPUNIT_ASSERT(!error);
}

void TestRemoteSnapshotItemHandler::testGetItemOnTruncatedReply() {
    // A reply truncated by a network error ends with an incomplete record. The items preceding it are parsed normally,
    // the incomplete record is flagged for ignore with its fields parsed as far as possible, and no error is raised. The
    // remote file system observer relies on this contract to report unsupported-character errors only when the whole
    // reply could be parsed.
    std::stringstream ss;
    ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
       << "1,0,test,dir,1000,123,124,0,1\n"
       << "2,0,test2,dir,1000,123,124,0,1\n"
       << "3,0,test3.jpg,file,199180,1771473991,1696"; // Truncated in the middle of the last_modified_at field.
    RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());

    RemoteSnapshotItem item;
    bool error = false;
    bool ignore = false;
    bool eof = false;

    CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
    CPPUNIT_ASSERT(!ignore);
    CPPUNIT_ASSERT(!error);
    CPPUNIT_ASSERT_EQUAL(NodeId("1"), item.id());

    CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
    CPPUNIT_ASSERT(!ignore);
    CPPUNIT_ASSERT(!error);
    CPPUNIT_ASSERT_EQUAL(NodeId("2"), item.id());

    // The last record is truncated: its id and name are parsed, but the item must be ignored.
    CPPUNIT_ASSERT(handler.getItem(item, ss, error, ignore, eof));
    CPPUNIT_ASSERT(ignore);
    CPPUNIT_ASSERT(!error);
    CPPUNIT_ASSERT(!eof);
    CPPUNIT_ASSERT_EQUAL(NodeId("3"), item.id());
    CPPUNIT_ASSERT_EQUAL(std::string("test3.jpg"), SyncName2Str(item.name()));

    // No more data: the end of the truncated reply has been reached without the end-of-file delimiter.
    CPPUNIT_ASSERT(!handler.getItem(item, ss, error, ignore, eof));
    CPPUNIT_ASSERT(!eof);
    CPPUNIT_ASSERT(!error);
}

void TestRemoteSnapshotItemHandler::testReplyIsComplete() {
    const std::string header = "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n";
    const std::string itemLine = "0,1,kDrive2,dir,1000,123,124,0,1\n";
    RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());

    // Complete reply, with and without the trailing line break.
    {
        std::stringstream ss;
        ss << header << itemLine << endOfFileDelimiter << "\n";
        CPPUNIT_ASSERT(handler.replyIsComplete(ss));
    }
    {
        std::stringstream ss;
        ss << header << itemLine << endOfFileDelimiter;
        CPPUNIT_ASSERT(handler.replyIsComplete(ss));
    }

    // Reply truncated in the middle of the last record: no end-of-file delimiter.
    {
        std::stringstream ss;
        ss << header << itemLine << "3,0,test3.jpg,file,199180,1771473991,1696";
        CPPUNIT_ASSERT(!handler.replyIsComplete(ss));
    }

    // Reply truncated in the middle of the end-of-file delimiter.
    {
        std::stringstream ss;
        ss << header << itemLine << endOfFileDelimiter.substr(0, endOfFileDelimiter.size() - 1);
        CPPUNIT_ASSERT(!handler.replyIsComplete(ss));
    }

    // Reply truncated within a quoted name ending with the characters of the end-of-file delimiter: the delimiter does
    // not occupy its own last line.
    {
        std::stringstream ss;
        ss << header << itemLine << R"(3,0,"report#EOF)";
        CPPUNIT_ASSERT(!handler.replyIsComplete(ss));
    }

    // Reply truncated within a quoted name containing a line break and ending with the characters of the end-of-file
    // delimiter: the delimiter is part of the name, not a record boundary.
    {
        std::stringstream ss;
        ss << header << itemLine << R"(3,0,"report)"
           << "\n"
           << endOfFileDelimiter;
        CPPUNIT_ASSERT(!handler.replyIsComplete(ss));
    }

    // Complete reply whose last record has a quoted name containing a line break and the delimiter characters: the
    // delimiter line follows the record, outside of the quoted value.
    {
        std::stringstream ss;
        ss << header << R"(3,0,"report)"
           << "\n"
           << R"(#EOF",file,17,1789713856,1789713856,1,1)"
           << "\n"
           << endOfFileDelimiter;
        CPPUNIT_ASSERT(handler.replyIsComplete(ss));
    }

    // Complete reply containing an invalid field value (negative size): the delimiter is reached, the worker diagnoses
    // the invalid record as a logic error.
    {
        std::stringstream ss;
        ss << header << itemLine << "3,0,test3.jpg,file,-5,1789716406,1789716417,1,1\n" << endOfFileDelimiter;
        CPPUNIT_ASSERT(handler.replyIsComplete(ss));
    }

    // Complete reply followed by empty lines: the delimiter remains the last non-empty line.
    {
        std::stringstream ss;
        ss << header << itemLine << endOfFileDelimiter << "\n\n";
        CPPUNIT_ASSERT(handler.replyIsComplete(ss));
    }

    // Reply with records after the end-of-file delimiter: it does not end with the delimiter and is treated as
    // truncated.
    {
        std::stringstream ss;
        ss << header << itemLine << endOfFileDelimiter << "\n1,2,unexpected.jpg,file,1,2,3,1,1\n";
        CPPUNIT_ASSERT(!handler.replyIsComplete(ss));
    }

    // The replies below are longer than the window on which the check parses the reply, so that the window path is
    // exercised with a window smaller than the reply.
    const std::string plainRecord = "2,0,test2,dir,1000,123,124,0,1\n";
    std::string largeBody;
    while (largeBody.size() < 2 * 8192) largeBody += plainRecord;

    // Complete reply longer than the window: the parsing of the window reaches the delimiter.
    {
        std::stringstream ss;
        ss << header << largeBody << endOfFileDelimiter;
        CPPUNIT_ASSERT(handler.replyIsComplete(ss));
    }

    // Reply longer than the window, truncated in the middle of the last record: it does not end with the delimiter.
    {
        std::stringstream ss;
        ss << header << largeBody << "3,0,test3.jpg,file,199180,1771473991,1696";
        CPPUNIT_ASSERT(!handler.replyIsComplete(ss));
    }

    // Complete reply longer than the window, whose last record has a quoted name containing a line break: the whole
    // record is inside the window and the delimiter follows it, outside of the quoted value.
    {
        std::stringstream ss;
        ss << header << largeBody << R"(3,0,"report)"
           << "\n"
           << R"(#EOF",file,17,1789713856,1789713856,1,1)"
           << "\n"
           << endOfFileDelimiter;
        CPPUNIT_ASSERT(handler.replyIsComplete(ss));
    }

    // Reply longer than the window, truncated by an unterminated quoted name that swallows the delimiter: the quote was
    // opened within the window, so the parsing of the window does not reach the delimiter and the whole reply is
    // parsed, without reaching it either.
    {
        std::stringstream ss;
        ss << header << largeBody << R"(3,0,"report)"
           << "\n"
           << endOfFileDelimiter;
        CPPUNIT_ASSERT(!handler.replyIsComplete(ss));
    }

    // Reply truncated by an unterminated quoted name longer than the window: the check accepts it, as the window cannot
    // contain the beginning of the quoted name. The remote file system observer parses the whole reply and diagnoses
    // the missing end-of-file delimiter as a network error (see
    // TestRemoteFileSystemObserverWorker::testParseCorruptedAndTruncatedCsvReplies).
    {
        std::stringstream ss;
        ss << header << itemLine << "3,0,\"" << std::string(2 * 8192, 'a') << "\n" << endOfFileDelimiter;
        CPPUNIT_ASSERT(handler.replyIsComplete(ss));
    }

    // Empty reply.
    {
        std::stringstream ss;
        CPPUNIT_ASSERT(!handler.replyIsComplete(ss));
    }
}

} // namespace KDC
