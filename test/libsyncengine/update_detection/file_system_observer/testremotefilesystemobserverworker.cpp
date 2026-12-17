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

#include "testremotefilesystemobserverworker.h"
#include "update_detection/file_system_observer/remotefilesystemobserverworker.h"
#include "jobs/network/kDrive_API/listing/remotesnapshotitemhandler.h"
#include "jobs/network/kDrive_API/listing/csvfullfilelistwithcursorjob.h"
#include "requests/syncnodecache.h"

#include "libcommon/utility/utility.h"

#include "libcommonserver/utility/utility.h"
#include "libcommonserver/keychainmanager/keychainmanager.h"
#include "mocks/mockkeychainstorage.h"

#include "libsyncengine/jobs/syncjobmanager.h"
#include "libsyncengine/jobs/network/kDrive_API/apitranslator.h"
#include "libsyncengine/jobs/network/kDrive_API/deletejob.h"
#include "libsyncengine/jobs/network/kDrive_API/movejob.h"
#include "libsyncengine/jobs/network/kDrive_API/renamejob.h"
#include "libsyncengine/jobs/network/kDrive_API/upload/uploadjob.h"
#include "libsyncengine/jobs/network/networkjobsparams.h"

#include "mocks/libcommonserver/db/mockdb.h"

#include "test_utility/localtemporarydirectory.h"
#include "test_utility/remotetemporarydirectory.h"
#include "test_utility/testhelpers_requests.h"
#include "test_utility/testhelpers.h"

#include <array>
#include <fstream>
#include <memory>

using namespace CppUnit;
using namespace std::literals;

namespace KDC {

// Test in drive "kDrive Desktop Team"
static const uint64_t nbFileInTestDir = 5; // "Common documents/Test kDrive/test_ci/test_remote_FSO/" contains 5 files
static const std::string endOfFileDelimiter("#EOF");
const RemoteNodeId testRemoteFsoDirId = "59541"; // Common documents/Test kDrive/test_ci/test_remote_FSO/
const RemoteNodeId testBlackListedDirId = "56851"; // Common documents/Test kDrive/test_ci/test_pictures/
const RemoteNodeId testBlackListedFileId = "97373"; // Common documents/Test kDrive/test_ci/test_pictures/picture-1.jpg

void TestRemoteFileSystemObserverWorker::setUp() {
    TestBase::start();
    _logger = Log::instance()->getLogger();

    LOG_DEBUG(_logger, "$$$$$ Set Up $$$$$");

    const testhelpers::TestVariables testVariables;

    _testFolderId = testVariables.remoteDirId;

    // Insert api token into keystore
    ApiToken apiToken;
    apiToken.setAccessToken(testVariables.apiToken);

    std::string keychainKey("123");
    (void) KeyChainManager::instance(std::make_shared<MockKeyChainStorage>());
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    // Create parmsDb
    (void) ParmsDb::instance(_localTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);


    // Insert user, account, drive & sync
    const UserId userId(atoi(testVariables.userId.c_str()));
    User user(_userDbId, userId, keychainKey);
    (void) ParmsDb::instance()->insertUser(user);

    const AccountId accountId(atoi(testVariables.accountId.c_str()));
    Account account(AccountDbId{1}, accountId, user.dbId(), "account1");
    (void) ParmsDb::instance()->insertAccount(account);

    _driveDbId = 1;
    _driveId = atoi(testVariables.driveId.c_str());
    Drive drive(_driveDbId, _driveId, account.dbId(), std::string(), 0, std::string());
    (void) ParmsDb::instance()->insertDrive(drive);

    Sync sync(SyncDbId{1}, drive.dbId(), testhelpers::localTestDirPath(), "", "/");
    const auto syncDbPath = MockDb::makeDbName(userId, accountId, _driveId, 1);
    sync.setDbPath(syncDbPath);
    (void) ParmsDb::instance()->insertSync(sync);

    _syncPal = std::make_shared<SyncPalTest>(sync.dbId(), KDRIVE_VERSION_STRING);
    _syncPal->syncDb()->setAutoDelete(true);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers();
    /// Insert node in blacklist
    SyncNodeCache::instance()->update(_syncPal->syncDbId(), SyncNodeType::BlackList, {testBlackListedDirId});

    _syncPal->_remoteFSObserverWorker =
            std::make_shared<RemoteFileSystemObserverWorker>(_syncPal, "Remote File System Observer", "RFSO");
}

void TestRemoteFileSystemObserverWorker::tearDown() {
    LOG_DEBUG(_logger, "$$$$$ Tear Down $$$$$");

    // Delete file
    if (!_testFileId.empty()) {
        DeleteJob job(_driveDbId, _testFileId, "", "", NodeType::Directory);
        job.setBypassCheck(true);
        job.runSynchronously();
    }

    ParmsDb::instance()->close();
    ParmsDb::reset();
    SyncJobManagerSingleton::instance()->stop();
    SyncJobManagerSingleton::clear();
    if (_syncPal && _syncPal->syncDb()) {
        _syncPal->syncDb()->close();
    }
    TestBase::stop();
}

void TestRemoteFileSystemObserverWorker::testGenerateRemoteInitialSnapshot() {
    // Generating the initial snapshot requires access to the remote drive: it is only done by the tests that need it.
    bool blackListHasChanged = false;
    auto rfso = std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker);
    CPPUNIT_ASSERT(rfso->setBlackList(blackListHasChanged));
    const ExitInfo exitInfo = rfso->generateInitialSnapshot();
    CPPUNIT_ASSERT_MESSAGE("Failed to generate the initial remote snapshot", exitInfo);

    RemoteNodeIdSet ids;
    _syncPal->liveSnapshot(ReplicaSide::Remote).ids(ids);

    NodeSet childrenIds;
    CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).getChildrenIds(testRemoteFsoDirId, childrenIds));
    CPPUNIT_ASSERT_EQUAL(size_t(nbFileInTestDir), childrenIds.size());

    // Blacklisted folder should not appear in liveSnapshot.
    CPPUNIT_ASSERT(!_syncPal->liveSnapshot(ReplicaSide::Remote).exists(testBlackListedDirId));
    CPPUNIT_ASSERT(!_syncPal->liveSnapshot(ReplicaSide::Remote).exists(testBlackListedFileId));
}

void TestRemoteFileSystemObserverWorker::testUpdateSnapshot() {
    const ExitInfo exitInfo = _syncPal->_remoteFSObserverWorker->generateInitialSnapshot();
    CPPUNIT_ASSERT_MESSAGE("Failed to generate the initial remote snapshot", exitInfo);

    // Create test file locally
    const LocalTemporaryDirectory temporaryDirectory("testRFSO");
    const SyncName testFileName = Str("test_file_") + Str2SyncName(CommonUtility::generateRandomStringAlphaNum()) + Str(".txt");
    SyncPath testFilePath = temporaryDirectory.path() / testFileName;
    {
        std::ofstream testFile(testFilePath);
        testFile << "File creation\n";
        CPPUNIT_ASSERT(testFile.good());
    }
    RemoteTemporaryDirectory remoteTmpDir(_driveDbId, _testFolderId, "test_remote_FSO");
    const RemoteNodeId nestedRemoteTmpDirId =
            testhelpers::createRemoteDir(_driveDbId, remoteTmpDir.id(), Str("test_remote_FSO_nested"));
    const RemoteNodeId nodeIdA = testhelpers::createRemoteDir(_driveDbId, remoteTmpDir.id(), Str("A"));
    const RemoteNodeId nodeIdAA = testhelpers::createRemoteDir(_driveDbId, nodeIdA, Str("AA"));
    const RemoteNodeId nodeIdB = testhelpers::createRemoteDir(_driveDbId, remoteTmpDir.id(), Str("B"));

    // The watched folder of the RFSO worker is the root folder of the remote drive.
    const RemoteNodeId watchedFolderId = ApiTranslator::v2RootFolderRemoteId();

    {
        LOG_DEBUG(_logger, "***** test create file *****");

        // Upload in Common documents subdirectory
        {
            using namespace std::chrono;
            const auto time = system_clock::to_time_t(system_clock::now());
            UploadJob job(_driveDbId, testFilePath, testFileName, remoteTmpDir.id(), time, time);
            (void) job.runSynchronously();

            // Extract file ID
            Poco::JSON::Object::Ptr resObj = job.jsonRes();
            Poco::JSON::Object::Ptr dataObj = resObj->getObject(dataKey);
            if (dataObj) {
                _testFileId = dataObj->get(idKey).toString();
            }
        }

        // Get activity from the server
        (void) _syncPal->_remoteFSObserverWorker->processEvents(watchedFolderId);

        CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).exists(_testFileId));
        CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).canWrite(_testFileId));
    }

    {
        LOG_DEBUG(_logger, "***** test create directory *****");

        const RemoteNodeId nodeIdC = testhelpers::createRemoteDir(_driveDbId, remoteTmpDir.id(), Str("C"));
        const RemoteNodeId nodeIdCC = testhelpers::createRemoteDir(_driveDbId, nodeIdC, Str("CC"));

        // Get activity from the server
        (void) _syncPal->_remoteFSObserverWorker->processEvents(watchedFolderId);

        CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).exists(nodeIdC));
        CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).exists(nodeIdCC));
    }

    {
        LOG_DEBUG(_logger, "***** test edit file *****");

        {
            std::ofstream testFile(testFilePath, std::ios::app);
            testFile << "This is an edit test\n";
            CPPUNIT_ASSERT(testFile.good());
        }

        SyncTime prevCreationTime = _syncPal->liveSnapshot(ReplicaSide::Remote).createdAt(_testFileId);
        SyncTime prevModificationTime = _syncPal->liveSnapshot(ReplicaSide::Remote).lastModified(_testFileId);

        Utility::msleep(1000);

        const std::time_t time = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        UploadJob job(_driveDbId, testFilePath, _testFileId, time);
        (void) job.runSynchronously();

        // Get activity from the server
        (void) _syncPal->_remoteFSObserverWorker->processEvents(watchedFolderId);

        CPPUNIT_ASSERT_EQUAL(prevCreationTime, _syncPal->liveSnapshot(ReplicaSide::Remote).createdAt(_testFileId));
        CPPUNIT_ASSERT_GREATER(prevModificationTime, _syncPal->liveSnapshot(ReplicaSide::Remote).lastModified(_testFileId));
    }

    {
        LOG_DEBUG(_logger, "***** test move file *****");

        MoveJob job(_driveDbId, testhelpers::localTestDirPath(), _testFileId, nestedRemoteTmpDirId);
        (void) job.runSynchronously();

        // Get activity from the server
        (void) _syncPal->_remoteFSObserverWorker->processEvents(watchedFolderId);

        CPPUNIT_ASSERT_EQUAL(nestedRemoteTmpDirId, _syncPal->liveSnapshot(ReplicaSide::Remote).parentId(_testFileId));

        CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).exists(nodeIdA));
        CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).exists(nodeIdAA));
    }

    {
        LOG_DEBUG(_logger, "***** test move directory *****");

        // Move /A to /B/A
        testhelpers::moveRemoteItem(_driveDbId, nodeIdA, nodeIdB);

        // Get activity from the server
        (void) _syncPal->_remoteFSObserverWorker->processEvents(watchedFolderId);

        CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).exists(nodeIdA));
        CPPUNIT_ASSERT(_syncPal->liveSnapshot(ReplicaSide::Remote).exists(nodeIdAA));
        CPPUNIT_ASSERT_EQUAL(nodeIdA, _syncPal->liveSnapshot(ReplicaSide::Remote).parentId(nodeIdAA));
    }

    {
        LOG_DEBUG(_logger, "***** test rename file *****");

        const SyncName newFileName =
                Str("test_file_renamed_") + Str2SyncName(CommonUtility::generateRandomStringAlphaNum()) + Str(".txt");

        RenameJob job(_driveDbId, _testFileId, newFileName);
        (void) job.runSynchronously();

        // Get activity from the server
        (void) _syncPal->_remoteFSObserverWorker->processEvents(watchedFolderId);

        CPPUNIT_ASSERT_EQUAL(SyncName2Str(newFileName),
                             SyncName2Str(_syncPal->liveSnapshot(ReplicaSide::Remote).name(_testFileId)));
    }

    {
        LOG_DEBUG(_logger, "***** test delete file *****");

        DeleteJob job(_driveDbId, _testFileId, "", "", NodeType::File);
        job.setBypassCheck(true);
        (void) job.runSynchronously();

        // Get activity from the server
        (void) _syncPal->_remoteFSObserverWorker->processEvents(watchedFolderId);

        CPPUNIT_ASSERT(!_syncPal->liveSnapshot(ReplicaSide::Remote).exists(_testFileId));
    }
}

void TestRemoteFileSystemObserverWorker::testCheckSnapshotIntegrity() {
    // This test does not require any remote drive access.
    const auto remoteFSObserverWorker =
            std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker);
    CPPUNIT_ASSERT(remoteFSObserverWorker);

    LiveSnapshot &liveSnapshot = remoteFSObserverWorker->_liveSnapshot;
    const NodeId rootId = liveSnapshot.rootFolderId();
    CPPUNIT_ASSERT(!rootId.empty());

    int nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors](const Error &) { ++nbErrors; });

    // Insert a consistent directory with a file inside.
    const RemoteSnapshotItem dirItem("dir", rootId, Str("dir"), testhelpers::defaultTime, testhelpers::defaultTime,
                                     NodeType::Directory, testhelpers::defaultFileSize, false, true, true);
    CPPUNIT_ASSERT(liveSnapshot.updateItem(dirItem));

    const RemoteSnapshotItem fileItem("file", "dir", Str("file.txt"), testhelpers::defaultTime, testhelpers::defaultTime,
                                      NodeType::File, testhelpers::defaultFileSize, false, true, true);
    CPPUNIT_ASSERT(liveSnapshot.updateItem(fileItem));

    // Insert an item whose parent is a file. Such items are skipped by getItemsInDir before being inserted into the
    // snapshot, the integrity check must leave them untouched.
    const RemoteSnapshotItem childOfFileItem("child", "file", Str("child.txt"), testhelpers::defaultTime,
                                             testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize, false, true,
                                             true);
    CPPUNIT_ASSERT(liveSnapshot.updateItem(childOfFileItem));
    CPPUNIT_ASSERT(liveSnapshot.exists("child"));

    // Insert an orphan item. The integrity check must remove it from the snapshot.
    // Note: `exists` returns false for orphan items, so `type` is used to check the presence of the item in the snapshot.
    const RemoteSnapshotItem orphanItem("orphan", "missingParentId", Str("orphan.txt"), testhelpers::defaultTime,
                                        testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize, false, true,
                                        true);
    CPPUNIT_ASSERT(liveSnapshot.updateItem(orphanItem));
    CPPUNIT_ASSERT_EQUAL(NodeType::File, liveSnapshot.type("orphan"));

    const ExitInfo exitInfo = remoteFSObserverWorker->deleteOrphans();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);

    // Items whose parent is a file are left untouched.
    CPPUNIT_ASSERT(liveSnapshot.exists("child"));

    // Consistent items are left untouched.
    CPPUNIT_ASSERT(liveSnapshot.exists("dir"));
    CPPUNIT_ASSERT(liveSnapshot.exists("file"));

    // Orphan items are removed from the snapshot.
    CPPUNIT_ASSERT_EQUAL(NodeType::Unknown, liveSnapshot.type("orphan"));

    // No error is reported by the integrity check.
    CPPUNIT_ASSERT_EQUAL(0, nbErrors);
}

void TestRemoteFileSystemObserverWorker::testParseCorruptedAndTruncatedCsvReplies() {
    // This test does not require any remote drive access.
    const auto remoteFSObserverWorker =
            std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker);
    CPPUNIT_ASSERT(remoteFSObserverWorker);

    LiveSnapshot &liveSnapshot = remoteFSObserverWorker->_liveSnapshot;
    const NodeId rootId = liveSnapshot.rootFolderId();
    CPPUNIT_ASSERT(!rootId.empty());

    // The items of the CSV replies have "1" as parent id (the kDrive root folder). If the snapshot root folder id
    // differs from "1", insert the corresponding directory item so that these items are not considered as orphans.
    if (rootId != NodeId("1")) {
        const SnapshotItem driveRootItem("1", rootId, Str("kDrive"), testhelpers::defaultTime, testhelpers::defaultTime,
                                         NodeType::Directory, testhelpers::defaultFileSize, false, true, true);
        CPPUNIT_ASSERT(liveSnapshot.updateItem(driveRootItem));
    }

    // Real-world CSV replies containing a truncated item (id 2891437): its quoted name `A\` is directly followed by a line
    // return instead of a comma.
    // Same replies as in TestSnapshotItemHandler::testGetItemWithCorruptedItem.
    const std::string commonDocumentsLine = R"(3,1,"Common documents",dir,,1627909284,1779373659,,)";
    const std::string symlinkLine = "2891434,1,symlink_to_folder_outside_sync_dir,file,17,1789713856,1789713856,1,1";
    const std::string myVirusLine = "2891435,1,myVirus.txt,file,14,1789716406,1789716417,1,";
    const std::string corruptedItemLines = R"csv(2891437,1,"A\"
2891435,2891434,myVirus.txt,file,,1786459004,1788263590,1,
Z",file,4,1789735691,1789735698,1,)csv";

    const std::string header = "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n";

    const std::vector csvBodies = {
            commonDocumentsLine + "\n" + symlinkLine + "\n" + myVirusLine + "\n" + corruptedItemLines, // Case 1
            commonDocumentsLine + "\n" + symlinkLine + "\n" + corruptedItemLines + "\n" + myVirusLine, // Case 2
            commonDocumentsLine + "\n" + corruptedItemLines + "\n" + symlinkLine + "\n" + myVirusLine, // Case 3
            commonDocumentsLine + "\n" + corruptedItemLines + "\n" + myVirusLine + "\n" + symlinkLine, // Case 4
    };

    int nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors](const Error &reportedError) {
        ++nbErrors;
        CPPUNIT_ASSERT_EQUAL(ExitCode::Unknown, reportedError.exitCode());
        CPPUNIT_ASSERT_EQUAL(ExitCause::Unknown, reportedError.exitCause());
        CPPUNIT_ASSERT_EQUAL(InconsistencyType::ForbiddenChar, reportedError.inconsistencyType());
    });

    // Feed a reply body to a job as if it had been received from the backend. The test suite is a friend of
    // CsvFullFileListWithCursorJob, whose handleResponse() is protected.
    const auto feedReply = [](const std::shared_ptr<CsvFullFileListWithCursorJob> &job, const std::string &replyBody) {
        std::stringstream replyStream(replyBody);
        return job->handleResponse(replyStream);
    };

    // Complete replies containing a malformed record: whatever the position of the malformed item, the valid items must
    // be inserted into the snapshot, exactly one error must be reported for the malformed item (id 2891437), which must
    // remain absent from the snapshot.
    for (const auto &csvBody: csvBodies) {
        nbErrors = 0;

        const auto job =
                std::make_shared<CsvFullFileListWithCursorJob>(_driveDbId, "1", CsvFullFileListWithCursorJob::FolderType::Regular,
                                                               RemoteNodeIdSet{}, CsvFullFileListWithCursorJob::Zip::Off);
        CPPUNIT_ASSERT(feedReply(job, header + csvBody + "\n" + endOfFileDelimiter));

        const auto exitInfo = remoteFSObserverWorker->parseCsvReply(RemoteFileSystemObserverWorker::CursorPersistence::None, job);
        CPPUNIT_ASSERT(exitInfo);
        CPPUNIT_ASSERT_EQUAL(1, nbErrors);

        CPPUNIT_ASSERT(liveSnapshot.exists("3"));
        CPPUNIT_ASSERT(liveSnapshot.exists("2891434"));
        CPPUNIT_ASSERT(liveSnapshot.exists("2891435"));
        CPPUNIT_ASSERT_EQUAL(NodeId("1"), liveSnapshot.parentId("2891435"));
        CPPUNIT_ASSERT_EQUAL(NodeType::Unknown, liveSnapshot.type("2891437"));

        // Reset the snapshot for the next case.
        CPPUNIT_ASSERT(liveSnapshot.removeItem("3"));
        CPPUNIT_ASSERT(liveSnapshot.removeItem("2891434"));
        CPPUNIT_ASSERT(liveSnapshot.removeItem("2891435"));
    }

    // Replies truncated by a network error: no item with unsupported characters must ever be reported, even if the
    // last, incomplete record looks like a corrupted one. Whatever the truncation shape, the reply is incomplete and
    // must be diagnosed as a network error: the completeness check rejects it, and the parse below, which is a defense
    // in depth for the replies that the check cannot detect, ends without the end-of-file delimiter as well.
    const std::vector truncatedBodies = {
            // Truncated in the middle of the last_modified_at field of the last record.
            header + commonDocumentsLine + "\n" + "157082,4842,picture.jpg,file,199180,1771473991,1696",
            // Truncated within a quoted name ending with the characters of the end-of-file delimiter: the delimiter
            // does not occupy its own last line.
            header + commonDocumentsLine + "\n" + R"(3,0,"report#EOF)",
            // Truncated within a quoted name containing a line break and ending with the delimiter characters: the
            // last line is the delimiter, but it belongs to the quoted name.
            header + commonDocumentsLine + "\n" + R"(3,0,"report)" + "\n" + endOfFileDelimiter,
    };

    for (const auto &truncatedBody: truncatedBodies) {
        nbErrors = 0;

        const auto job =
                std::make_shared<CsvFullFileListWithCursorJob>(_driveDbId, "1", CsvFullFileListWithCursorJob::FolderType::Regular,
                                                               RemoteNodeIdSet{}, CsvFullFileListWithCursorJob::Zip::Off);
        // CsvFullFileListWithCursorJob::handleResponse rejects a truncated reply before it can be parsed.
        CPPUNIT_ASSERT(!feedReply(job, truncatedBody));

        // handleResponse rejected the reply and left its stream at the end: reset the stream state and rewind it so
        // that parseCsvReply actually parses the truncated content and the discarding of the ignored items is
        // exercised.
        job->_csvStream.clear();
        CPPUNIT_ASSERT(job->_csvStream.seekg(0, std::ios_base::beg));

        const auto exitInfo = remoteFSObserverWorker->parseCsvReply(RemoteFileSystemObserverWorker::CursorPersistence::None, job);
        CPPUNIT_ASSERT_EQUAL(ExitCode::NetworkError, exitInfo.code());
        CPPUNIT_ASSERT_EQUAL(ExitCause::FullListParsingError, exitInfo.cause());
        CPPUNIT_ASSERT_EQUAL(0, nbErrors);
    }

    // A reply truncated inside a quoted name longer than the window on which the completeness check parses the reply:
    // the check accepts it, as the window cannot contain the beginning of the unterminated quoted name. The worker
    // parses the whole reply and diagnoses the missing end-of-file delimiter as a network error.
    {
        nbErrors = 0;

        const auto job =
                std::make_shared<CsvFullFileListWithCursorJob>(_driveDbId, "1", CsvFullFileListWithCursorJob::FolderType::Regular,
                                                               RemoteNodeIdSet{}, CsvFullFileListWithCursorJob::Zip::Off);
        CPPUNIT_ASSERT(feedReply(
                job, header + commonDocumentsLine + "\n" + "3,0,\"" + std::string(2 * 8192, 'a') + "\n" + endOfFileDelimiter));

        const auto exitInfo = remoteFSObserverWorker->parseCsvReply(RemoteFileSystemObserverWorker::CursorPersistence::None, job);
        CPPUNIT_ASSERT_EQUAL(ExitCode::NetworkError, exitInfo.code());
        CPPUNIT_ASSERT_EQUAL(ExitCause::FullListParsingError, exitInfo.cause());
        CPPUNIT_ASSERT_EQUAL(0, nbErrors);
    }

    // A complete reply containing an invalid field value is not considered truncated: the worker parses it and
    // diagnoses a logic error rather than reporting a network issue.
    {
        nbErrors = 0;

        const auto job =
                std::make_shared<CsvFullFileListWithCursorJob>(_driveDbId, "1", CsvFullFileListWithCursorJob::FolderType::Regular,
                                                               RemoteNodeIdSet{}, CsvFullFileListWithCursorJob::Zip::Off);
        CPPUNIT_ASSERT(feedReply(job, header + commonDocumentsLine + "\n" +
                                              "2891435,1,myVirus.txt,file,-5,1789716406,1789716417,1,\n" + endOfFileDelimiter));

        const auto exitInfo = remoteFSObserverWorker->parseCsvReply(RemoteFileSystemObserverWorker::CursorPersistence::None, job);
        CPPUNIT_ASSERT_EQUAL(ExitCode::LogicError, exitInfo.code());
        CPPUNIT_ASSERT_EQUAL(ExitCause::FullListParsingError, exitInfo.cause());
        CPPUNIT_ASSERT_EQUAL(0, nbErrors);
    }

    _syncPal->setAddErrorCallback(nullptr);
}

void TestRemoteFileSystemObserverWorker::testInsertItemWithUnsafeName() {
    // This test does not require any remote drive access.
    const auto remoteFSObserverWorker =
            std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker);
    CPPUNIT_ASSERT(remoteFSObserverWorker);

    LiveSnapshot &liveSnapshot = remoteFSObserverWorker->_liveSnapshot;
    const NodeId rootId = liveSnapshot.rootFolderId();
    CPPUNIT_ASSERT(!rootId.empty());
    if (rootId != NodeId("1")) {
        const SnapshotItem driveRootItem("1", rootId, Str("kDrive"), testhelpers::defaultTime, testhelpers::defaultTime,
                                         NodeType::Directory, testhelpers::defaultFileSize, false, true, true);
        CPPUNIT_ASSERT(liveSnapshot.updateItem(driveRootItem));
    }

    auto nbErrors = 0;
    _syncPal->setAddErrorCallback([&nbErrors](const Error &reportedError) {
        ++nbErrors;
        CPPUNIT_ASSERT_EQUAL(InconsistencyType::ForbiddenChar, reportedError.inconsistencyType());
    });

    // The kDrive API accepts and returns names with an embedded NUL character. Native APIs truncate "..\0x" to "..", which
    // would make the sync engine act on the parent of the target directory (e.g. the sync root itself). Such names are
    // renamed with the unsafe characters replaced by their hexadecimal representation, and only reserved path elements such
    // as ".." are rejected.
    const std::string unsafeLines = std::string("18,1,..") + '\0' + "x,dir,,1789735691,1789735698,1,\n" + "19,1,Documents" +
                                    '\0' + ",file,4,1789735691,1789735698,1,\n";
    std::stringstream ss;
    ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
       << unsafeLines << "20,1,..,dir,,1789735691,1789735698,1,\n"
       << "21,1,safe.txt,file,4,1789735691,1789735698,1,\n"
       << endOfFileDelimiter;

    RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
    RemoteSnapshotItem item;
    bool error = false;
    bool ignore = false;
    bool eof = false;
    SyncNameSet existingFiles;
    while (handler.getItem(item, ss, error, ignore, eof)) {
        if (ignore) continue;
        if (eof) break;
        CPPUNIT_ASSERT(remoteFSObserverWorker->insertItemInRemoteSnapshot(item, existingFiles));
    }
    CPPUNIT_ASSERT(!error);
    CPPUNIT_ASSERT(eof);

    CPPUNIT_ASSERT_EQUAL(1, nbErrors);
    CPPUNIT_ASSERT_EQUAL(NodeType::Directory, liveSnapshot.type("18"));
    CPPUNIT_ASSERT_EQUAL(std::string("..%0x"), SyncName2Str(liveSnapshot.name("18")));
    CPPUNIT_ASSERT_EQUAL(NodeType::File, liveSnapshot.type("19"));
    CPPUNIT_ASSERT_EQUAL(std::string("Documents%0"), SyncName2Str(liveSnapshot.name("19")));
    CPPUNIT_ASSERT_EQUAL(NodeType::Unknown, liveSnapshot.type("20"));
    CPPUNIT_ASSERT(liveSnapshot.exists("21"));

    _syncPal->setAddErrorCallback(nullptr);
}

void TestRemoteFileSystemObserverWorker::testInsertSyncedItemWithUnsafeName() {
    // This test does not require any remote drive access.
    const auto remoteFSObserverWorker =
            std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker);
    CPPUNIT_ASSERT(remoteFSObserverWorker);

    LiveSnapshot &liveSnapshot = remoteFSObserverWorker->_liveSnapshot;
    const NodeId rootId = liveSnapshot.rootFolderId();
    CPPUNIT_ASSERT(!rootId.empty());
    if (rootId != NodeId("1")) {
        const SnapshotItem driveRootItem("1", rootId, Str("kDrive"), testhelpers::defaultTime, testhelpers::defaultTime,
                                         NodeType::Directory, testhelpers::defaultFileSize, false, true, true);
        CPPUNIT_ASSERT(liveSnapshot.updateItem(driveRootItem));
    }

    // A directory is already synchronized.
    const auto syncDb = _syncPal->syncDb();
    DbNodeId dirDbId = 0;
    bool constraintError = false;
    const DbNode dirNode(0, syncDb->rootNode().nodeId(), Str("Docs"), Str("Docs"), "l_18", "18", testhelpers::defaultTime,
                         testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, 0, std::nullopt);
    CPPUNIT_ASSERT(syncDb->insertNode(dirNode, dirDbId, constraintError));

    std::vector<std::tuple<NodeId, SyncPath, ReplicaSide>> blacklistedItems;
    _syncPal->setBlacklistTemporarilyCallback(
            [&blacklistedItems](const NodeId &nodeId, const SyncPath &relativePath, const ReplicaSide side) {
                blacklistedItems.emplace_back(nodeId, relativePath, side);
            });
    _syncPal->setAddErrorCallback([](const Error &reportedError) {
        CPPUNIT_ASSERT_EQUAL(InconsistencyType::ForbiddenChar, reportedError.inconsistencyType());
    });

    // The directory is renamed remotely with a reserved name that cannot be renamed, and items with unsafe names are
    // created and renamed instead.
    std::stringstream ss;
    ss << "id,parent_id,name,type,size,created_at,last_modified_at,can_write,is_link\n"
       << "18,1,..,dir,,1789735691,1789735698,1,\n"
       << std::string("19,1,new") + '\0' + ",file,4,1789735691,1789735698,1,\n"
       << std::string("20,1,..") + '\0' + "x,dir,,1789735691,1789735698,1,\n"
       << endOfFileDelimiter;

    RemoteSnapshotItemHandler handler(_userDbId, _driveId, Log::instance()->getLogger());
    RemoteSnapshotItem item;
    bool error = false;
    bool ignore = false;
    bool eof = false;
    SyncNameSet existingFiles;
    while (handler.getItem(item, ss, error, ignore, eof)) {
        if (ignore) continue;
        if (eof) break;
        CPPUNIT_ASSERT(remoteFSObserverWorker->insertItemInRemoteSnapshot(item, existingFiles));
    }
    CPPUNIT_ASSERT(!error);
    CPPUNIT_ASSERT(eof);
    CPPUNIT_ASSERT_EQUAL(NodeType::Unknown, liveSnapshot.type("18"));

    // The directory is missing from the remote snapshot: it must be blacklisted on both replicas, using its DB paths (not
    // the new remote name), so that it is not deleted locally. The renamed items are present in the snapshot under their
    // escaped names: there is nothing to protect.
    CPPUNIT_ASSERT_EQUAL(NodeType::File, liveSnapshot.type("19"));
    CPPUNIT_ASSERT_EQUAL(std::string("new%0"), SyncName2Str(liveSnapshot.name("19")));
    CPPUNIT_ASSERT_EQUAL(NodeType::Directory, liveSnapshot.type("20"));
    CPPUNIT_ASSERT_EQUAL(std::string("..%0x"), SyncName2Str(liveSnapshot.name("20")));

    const std::vector<std::tuple<NodeId, SyncPath, ReplicaSide>> expectedItems{{"l_18", "Docs", ReplicaSide::Local},
                                                                               {"18", "Docs", ReplicaSide::Remote}};
    CPPUNIT_ASSERT(expectedItems == blacklistedItems);

    _syncPal->setBlacklistTemporarilyCallback(nullptr);
    _syncPal->setAddErrorCallback(nullptr);
}

void TestRemoteFileSystemObserverWorker::testProcessPathlessTrashAction() {
    // This test does not require any remote drive access.
    const auto remoteFSObserverWorker =
            std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker);
    CPPUNIT_ASSERT(remoteFSObserverWorker);

    LiveSnapshot &liveSnapshot = remoteFSObserverWorker->_liveSnapshot;
    const NodeId rootId = liveSnapshot.rootFolderId();
    CPPUNIT_ASSERT(!rootId.empty());
    if (rootId != NodeId("1")) {
        const SnapshotItem driveRootItem("1", rootId, Str("kDrive"), testhelpers::defaultTime, testhelpers::defaultTime,
                                         NodeType::Directory, testhelpers::defaultFileSize, false, true, true);
        CPPUNIT_ASSERT(liveSnapshot.updateItem(driveRootItem));
    }

    const SnapshotItem trashedItem("4242", "1", Str("trashed_dir"), testhelpers::defaultTime, testhelpers::defaultTime,
                                   NodeType::Directory, testhelpers::defaultFileSize, false, true, true);
    CPPUNIT_ASSERT(liveSnapshot.updateItem(trashedItem));
    CPPUNIT_ASSERT(liveSnapshot.exists("4242"));

    // The API drops the path of some trash actions (e.g. for folders located at the root of `Common documents`), so the
    // extracted item name is empty. The action must still remove the item from the snapshot.
    Poco::JSON::Object::Ptr actionObject = new Poco::JSON::Object();
    (void) actionObject->set(actionKey, "file_trash");
    (void) actionObject->set(fileIdKey, 4242);
    (void) actionObject->set(parentIdKey, 1);
    (void) actionObject->set(pathKey, "");

    Poco::JSON::Array::Ptr actionArray = new Poco::JSON::Array();
    (void) actionArray->add(actionObject);
    const Poco::JSON::Array::Ptr actionsFilesArray = new Poco::JSON::Array();

    CPPUNIT_ASSERT(remoteFSObserverWorker->processActions(actionArray, actionsFilesArray));
    CPPUNIT_ASSERT(!liveSnapshot.exists("4242"));
}

void TestRemoteFileSystemObserverWorker::testMoveInAndDeleteInSameListingContinue() {
    /* This test verifies that when a listing continue triggers an exploreDirectory (moveIn, rename causing
     * the directory to no longer match an exclusion, etc.) on a directory that has already been deleted remotely,
     * no SyncDirAccessError is triggered and the directory is not inserted into the snapshot.
     */

    class RemoteFileSystemObserverWorkerMock final : public RemoteFileSystemObserverWorker {
        public:
            explicit RemoteFileSystemObserverWorkerMock(const std::shared_ptr<SyncPal> &syncPal) :
                RemoteFileSystemObserverWorker(syncPal, "Remote File System Observer", "RFSO") {}

            ExitInfo exploreDirectory(const NodeId &nodeId) override {
                exploredDirectories.push_back(nodeId);
                return {ExitCode::BackError, ExitCause::NotFound};
            }

            std::vector<NodeId> exploredDirectories;
    };

    auto remoteFSObserverWorker = std::make_shared<RemoteFileSystemObserverWorkerMock>(_syncPal);
    _syncPal->_remoteFSObserverWorker = remoteFSObserverWorker;
    LiveSnapshot &liveSnapshot = remoteFSObserverWorker->_liveSnapshot;
    const NodeId rootId = liveSnapshot.rootFolderId();
    CPPUNIT_ASSERT(!rootId.empty());
    if (rootId != NodeId("1")) {
        const SnapshotItem driveRootItem("1", rootId, Str("kDrive"), testhelpers::defaultTime, testhelpers::defaultTime,
                                         NodeType::Directory, testhelpers::defaultFileSize, false, true, true);
        CPPUNIT_ASSERT(liveSnapshot.updateItem(driveRootItem));
    }

    const SnapshotItem movedFolder("4242", "1", Str("moved_folder"), testhelpers::defaultTime, testhelpers::defaultTime,
                                   NodeType::Directory, testhelpers::defaultFileSize, false, true, true);
    const SnapshotItem deletedFile("4243", "1", Str("deleted_file.txt"), testhelpers::defaultTime, testhelpers::defaultTime,
                                   NodeType::File, testhelpers::defaultFileSize, false, true, true);
    CPPUNIT_ASSERT(liveSnapshot.updateItem(movedFolder));
    CPPUNIT_ASSERT(liveSnapshot.updateItem(deletedFile));

    Poco::JSON::Object::Ptr moveAction = new Poco::JSON::Object();
    (void) moveAction->set(actionKey, "file_move");
    (void) moveAction->set(fileIdKey, 4242);
    (void) moveAction->set(parentIdKey, 1);
    (void) moveAction->set(destinationKey, "/Common documents/moved_folder");
    (void) moveAction->set(pathKey, "/Common documents/outside/moved_folder");
    (void) moveAction->set(fileTypeKey, "folder");
    (void) moveAction->set(createdAtKey, testhelpers::defaultTime);
    (void) moveAction->set(lastModifiedAtKey, testhelpers::defaultTime);

    Poco::JSON::Object::Ptr deleteAction = new Poco::JSON::Object();
    (void) deleteAction->set(actionKey, "file_trash");
    (void) deleteAction->set(fileIdKey, 4243);
    (void) deleteAction->set(parentIdKey, 1);
    (void) deleteAction->set(pathKey, "/Common documents/deleted_file.txt");

    Poco::JSON::Array::Ptr actionsArray = new Poco::JSON::Array();
    (void) actionsArray->add(moveAction);
    (void) actionsArray->add(deleteAction);

    const Poco::JSON::Array::Ptr actionsFilesArray = new Poco::JSON::Array();
    CPPUNIT_ASSERT(remoteFSObserverWorker->processActions(actionsArray, actionsFilesArray));
    CPPUNIT_ASSERT_EQUAL(size_t{1}, remoteFSObserverWorker->exploredDirectories.size());
    CPPUNIT_ASSERT_EQUAL(NodeId{"4242"}, remoteFSObserverWorker->exploredDirectories.front());
    CPPUNIT_ASSERT(!liveSnapshot.exists("4242"));
    CPPUNIT_ASSERT(!liveSnapshot.exists("4243"));
}

void TestRemoteFileSystemObserverWorker::testExtractActionInfo() {
    Poco::JSON::Object::Ptr actionObject = new Poco::JSON::Object();

    (void) actionObject->set(actionKey, "file_move");
    (void) actionObject->set(fileIdKey, 1234);
    (void) actionObject->set(parentIdKey, 3);
    (void) actionObject->set(destinationKey, "/Common documents/folder/another_test_file.txt");
    (void) actionObject->set(pathKey, "/Common documents/folder/test_file.txt");
    (void) actionObject->set(fileTypeKey, fileKey);
    (void) actionObject->set(createdAtKey, SyncTime{1000});
    (void) actionObject->set(lastModifiedAtKey, SyncTime{2000});

    RemoteFileSystemObserverWorker::ActionInfo actionInfo;
    std::shared_ptr<RemoteFileSystemObserverWorker> rfso =
            std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker);
    CPPUNIT_ASSERT(rfso->extractActionInfo(actionObject, actionInfo));

    CPPUNIT_ASSERT_EQUAL(RemoteNodeId{"1234"}, actionInfo.snapshotItem.id());
    CPPUNIT_ASSERT_EQUAL(RemoteNodeId{"3"}, actionInfo.snapshotItem.parentId());
    CPPUNIT_ASSERT_EQUAL(NodeType::File, actionInfo.snapshotItem.type());
    CPPUNIT_ASSERT_EQUAL(SyncTime{1000}, actionInfo.snapshotItem.createdAt());
    CPPUNIT_ASSERT_EQUAL(SyncTime{2000}, actionInfo.snapshotItem.lastModified());

    // Since it is a move action, the name should be extracted from the destination field.
    CPPUNIT_ASSERT_EQUAL(std::string("another_test_file.txt"), SyncName2Str(actionInfo.snapshotItem.name()));

    (void) actionObject->set(actionKey, "file_create");
    (void) actionObject->set(destinationKey, "");
    CPPUNIT_ASSERT(rfso->extractActionInfo(actionObject, actionInfo));

    // Since it is not a move action, the name should be extracted from the path field.
    CPPUNIT_ASSERT_EQUAL(std::string("test_file.txt"), SyncName2Str(actionInfo.snapshotItem.name()));

    // Regression test: the private folder name is stripped from a private path while the separators are preserved, so
    // that the name extracted from the translated path stays valid (e.g. on Windows, where a corrupted translation
    // used to leak backslashes into the extracted name).
    (void) actionObject->set(pathKey, "/Private/folder/test_file.txt");
    CPPUNIT_ASSERT(rfso->extractActionInfo(actionObject, actionInfo));
    CPPUNIT_ASSERT_EQUAL(std::string("test_file.txt"), SyncName2Str(actionInfo.snapshotItem.name()));
    CPPUNIT_ASSERT_EQUAL(std::string("/folder/test_file.txt"), SyncName2Str(actionInfo.path()));

    // Check that the function returns an appropriate error if a mandatory key is missing.
    actionObject->remove(actionKey);
    CPPUNIT_ASSERT(ExitInfo(ExitCode::BackError, ExitCause::MissingReplyData) ==
                   rfso->extractActionInfo(actionObject, actionInfo));

    (void) actionObject->set(actionKey, "acl_insert");
    actionObject->remove(fileIdKey);
    CPPUNIT_ASSERT(ExitInfo(ExitCode::BackError, ExitCause::MissingReplyData) ==
                   rfso->extractActionInfo(actionObject, actionInfo));

    (void) actionObject->set(fileIdKey, 1234);
    actionObject->remove(parentIdKey);
    CPPUNIT_ASSERT(ExitInfo(ExitCode::BackError, ExitCause::MissingReplyData) ==
                   rfso->extractActionInfo(actionObject, actionInfo));

    actionObject->remove(parentIdKey);
    CPPUNIT_ASSERT(ExitInfo(ExitCode::BackError, ExitCause::MissingReplyData) ==
                   rfso->extractActionInfo(actionObject, actionInfo));

    (void) actionObject->set(parentIdKey, 1234);

    // Check that the function returns no error if an optional key is missing.
    actionObject->remove(fileTypeKey);
    actionObject->remove(destinationKey);
    actionObject->remove(createdAtKey);
    actionObject->remove(lastModifiedAtKey);
    CPPUNIT_ASSERT(rfso->extractActionInfo(actionObject, actionInfo));
}

void TestRemoteFileSystemObserverWorker::testCreateActionInfoListWithUnsafeName() {
    // This test does not require any remote drive access.
    const auto remoteFSObserverWorker =
            std::dynamic_pointer_cast<RemoteFileSystemObserverWorker>(_syncPal->_remoteFSObserverWorker);
    CPPUNIT_ASSERT(remoteFSObserverWorker);

    // The kDrive API accepts and returns names with an embedded NUL character. The name extracted from a move action
    // destination must be renamed with the unsafe characters replaced by their hexadecimal representation, so that native
    // APIs cannot truncate it.
    Poco::JSON::Object::Ptr actionObject = new Poco::JSON::Object();
    (void) actionObject->set(actionKey, "file_move");
    (void) actionObject->set(fileIdKey, 4242);
    (void) actionObject->set(parentIdKey, 3);
    (void) actionObject->set(destinationKey, std::string("/Common documents/folder/new") + '\0' + "file.txt");
    (void) actionObject->set(pathKey, "/Common documents/folder/test_file.txt");
    (void) actionObject->set(fileTypeKey, fileKey);
    (void) actionObject->set(createdAtKey, SyncTime{1000});
    (void) actionObject->set(lastModifiedAtKey, SyncTime{2000});

    Poco::JSON::Array::Ptr actionArray = new Poco::JSON::Array();
    (void) actionArray->add(actionObject);

    RemoteFileSystemObserverWorker::ActionInfoList actionInfoList;
    CPPUNIT_ASSERT(remoteFSObserverWorker->createActionInfoList(actionArray, actionInfoList));
    CPPUNIT_ASSERT_EQUAL(size_t{1}, actionInfoList.size());
    CPPUNIT_ASSERT_EQUAL(std::string("new%0file.txt"), SyncName2Str(actionInfoList.front().snapshotItem.name()));
}

} // namespace KDC
