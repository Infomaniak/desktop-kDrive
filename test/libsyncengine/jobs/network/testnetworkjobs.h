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

#include "testincludes.h"

#include "libsyncengine/testbasewithparmsdb.h"
#include "test_utility/localtemporarydirectory.h"

#include "keychainmanager/apitoken.h"
#include "utility/types.h"
#include "io/cachedirectory.h"
#include "libcommonserver/io/iohelper.h"

using namespace CppUnit;

namespace KDC {
class TestNetworkJobs : public CppUnit::TestFixture, public TestBaseWithParmsDb {
    public:
        CPPUNIT_TEST_SUITE(TestNetworkJobs);
        CPPUNIT_TEST(testCreateDir);
        CPPUNIT_TEST(testCopyToDir);
        CPPUNIT_TEST(testDelete);
        CPPUNIT_TEST(testDownload);
        CPPUNIT_TEST(testDownloadAborted);
        CPPUNIT_TEST(testGetAvatar);
        CPPUNIT_TEST(testDownloadChecksumHandling);
        CPPUNIT_TEST(testGetDriveList);
        CPPUNIT_TEST(testGetFileInfo);
        CPPUNIT_TEST(testCheckHashMatch);
        CPPUNIT_TEST(testGetFilesInDirectory);
        CPPUNIT_TEST(testFullFileListWithCursorCsv);
        CPPUNIT_TEST(testFullFileListWithCursorCsvZip);
        CPPUNIT_TEST(testFullFileListWithCursorCsvBlacklist);
        CPPUNIT_TEST(testFullFileListWithCursorMissingEof);
        CPPUNIT_TEST(testGetInfoUser);
        CPPUNIT_TEST(testGetInfoDrive);
        CPPUNIT_TEST(testGetInfoDriveSharedLinkQuota);
        CPPUNIT_TEST(testDuplicateRenameMove);
        CPPUNIT_TEST(testThumbnail);
        CPPUNIT_TEST(testRename);
        CPPUNIT_TEST(testUpload);
        CPPUNIT_TEST(testUploadAborted);
        CPPUNIT_TEST(testUploadChecksum);
        CPPUNIT_TEST(testUploadSessionChecksum);
        CPPUNIT_TEST(testDriveUploadSessionConstructorException);
        CPPUNIT_TEST(testDriveUploadSessionSynchronous);
        CPPUNIT_TEST(testDriveUploadSessionAsynchronous);
        CPPUNIT_TEST(testDriveUploadSessionWithSizeMismatchError);
        CPPUNIT_TEST(testDriveUploadSessionWithNullChunkSizeError);
        CPPUNIT_TEST(testDefuncted);
        CPPUNIT_TEST(testDriveUploadSessionSynchronousAborted);
        CPPUNIT_TEST(testDriveUploadSessionAsynchronousAborted);
        CPPUNIT_TEST(testUploadSessionCancelDetachesQueuedChunks);
        CPPUNIT_TEST(testUploadSessionDestructionDetachesLateCallback);
        CPPUNIT_TEST(testUploadSessionCancelWaitsForCallback);
        CPPUNIT_TEST(testGetAppVersionInfo);
        CPPUNIT_TEST(testGetAppVersionInfoParsingEdgeCases);
        CPPUNIT_TEST(testDirectDownload);
        CPPUNIT_TEST(testDownloadHasEnoughSpace);
        CPPUNIT_TEST(testSearch);
        CPPUNIT_TEST(testGetInfoUserTrialsOn401Error);
        CPPUNIT_TEST(testGetInfoDriveOn401Error);
        CPPUNIT_TEST(testExists);
        CPPUNIT_TEST(testGetAllFilesInDirectory);
        CPPUNIT_TEST(testPostFileModificationDate);
        CPPUNIT_TEST(testLongPollJobWithoutToken);
        CPPUNIT_TEST(testPostFileLinkErrorCauses);
        CPPUNIT_TEST(testGetNetworkErrorCode);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp() override;
        void tearDown() override;

    protected:
        void testCreateDir();
        void testCopyToDir();
        void testDelete();
        void testDownload();
        void testDownloadChecksumHandling();
        void testDownloadAborted();
        void testGetAvatar();
        void testGetDriveList();
        void testGetFileInfo();
        void testCheckHashMatch();
        void testGetFilesInDirectory();
        void testFullFileListWithCursorCsv();
        void testFullFileListWithCursorCsvZip();
        void testFullFileListWithCursorCsvBlacklist();
        void testFullFileListWithCursorMissingEof();
        void testGetInfoUser();
        void testGetInfoDrive();
        void testGetInfoDriveSharedLinkQuota();
        void testDuplicateRenameMove();
        void testThumbnail();
        void testRename();
        void testUpload();
        void testUploadChecksum();
        void testUploadSessionChecksum();
        void testUploadAborted();
        void testDriveUploadSessionConstructorException();
        void testDriveUploadSessionSynchronous();
        void testDriveUploadSessionAsynchronous();
        void testDriveUploadSessionWithSizeMismatchError();
        void testDriveUploadSessionWithNullChunkSizeError();
        void testDefuncted();
        void testDriveUploadSessionSynchronousAborted();
        void testDriveUploadSessionAsynchronousAborted();
        void testUploadSessionCancelDetachesQueuedChunks();
        void testUploadSessionDestructionDetachesLateCallback();
        void testUploadSessionCancelWaitsForCallback();
        void testGetAppVersionInfo();
        void testGetAppVersionInfoParsingEdgeCases();
        void testDirectDownload();
        void testDownloadHasEnoughSpace();
        void testSearch();
        void testGetInfoUserTrialsOn401Error();
        void testGetInfoDriveOn401Error();
        void testExists();
        void testGetAllFilesInDirectory();
        void testPostFileModificationDate();
        void testLongPollJobWithoutToken();
        void testPostFileLinkErrorCauses();
        void testGetNetworkErrorCode();

    private:
        bool createTestFiles();
        bool existsInRemoteDirectory(const SyncName &fileName, const RemoteNodeId &remoteDirId,
                                     NodeType nodeType = NodeType::File);

        void testUpload(SyncTime creationTimeIn, SyncTime modificationTimeIn, SyncTime &creationTimeOut,
                        SyncTime &modificationTimeOut);
        void clearAccessTokenCache();

        RemoteNodeId _remoteDirId;

        SyncName _dummyFileName;
        SyncPath _dummyLocalFilePath;
        NodeId _dummyLocalFileId;
        NodeId _dummyRemoteFileId;

        static uint64_t _nbParallelThreads;

        LocalTemporaryDirectory _localTempDir{"testNetworkJobs"};
        std::shared_ptr<CacheDirectory> _cacheDirectory;
};
} // namespace KDC
