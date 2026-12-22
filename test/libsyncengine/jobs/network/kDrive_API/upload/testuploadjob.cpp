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

#include "testuploadjob.h"

#include "jobs/network/abstracttokennetworkjob.h"
#include "jobs/network/kDrive_API/upload/uploadjob.h"
#include "jobs/network/kDrive_API/upload/upload_session/driveuploadsession.h"
#include "libcommonserver/keychainmanager/keychainmanager.h"
#include "keychainmanager/apitoken.h"
#include "libparms/db/parmsdb.h"
#include "mocks/mockkeychainstorage.h"
#include "mocks/libcommonserver/db/mockdb.h"
#include "requests/parameterscache.h"
#include "test_utility/iohelpertestutilities.h"
#include "test_utility/testhelpers.h"
#include "version.h"

namespace KDC {

void TestUploadJob::setUp() {
    TestBase::start();

    // In-memory keychain: no request is expected to reach the network in this suite.
    (void) KeyChainManager::instance(std::make_shared<MockKeyChainStorage>());

    ApiToken apiToken;
    apiToken.setAccessToken("dummy_access_token");
    const std::string keychainKey("test_upload_job_key");
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    (void) ParmsDb::instance(_localTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);

    const User user(1, 12345, keychainKey);
    (void) ParmsDb::instance()->insertUser(user);

    const Account account(1, 67890, user.dbId(), "test_account");
    (void) ParmsDb::instance()->insertAccount(account);

    const Drive drive(_driveDbId, 99999, account.dbId(), "test_drive", 0, std::string());
    (void) ParmsDb::instance()->insertDrive(drive);

    // A dehydrated placeholder exposes the size of the remote file while its content is not available locally.
    _placeholderPath = _localTempDir.path() / "placeholder.txt";
    testhelpers::generateOrEditTestFile(_placeholderPath);

    IoHelperTestUtilities::setIsDehydratedPlaceholderFunction([this](const SyncPath &path, bool &isDehydrated, IoError &ioError) {
        ioError = IoError::Success;
        isDehydrated = (path == _placeholderPath);
        return true;
    });
}

void TestUploadJob::tearDown() {
    IoHelperTestUtilities::resetFunctions();
    AbstractTokenNetworkJob::clearCache();
    ParmsDb::instance()->close();
    ParmsDb::reset();
    ParametersCache::reset();
    TestBase::stop();
}

void TestUploadJob::testUploadDehydratedPlaceholder() {
    // An upload can be started on a dehydrated placeholder left over by an incomplete VFS_ON -> VFS_OFF conversion, even
    // when the sync is in VFS_OFF mode. Its content must never be sent, otherwise an empty file ends up on the server.
    UploadJob job(_driveDbId, _placeholderPath, _placeholderPath.filename().native(), "remoteParentDirId",
                  testhelpers::defaultTime, testhelpers::defaultTime);

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::UnexpectedDehydratedPlaceholder), job.runSynchronously());
    CPPUNIT_ASSERT(job.nodeId().empty());
    CPPUNIT_ASSERT(std::filesystem::exists(_placeholderPath));
}

void TestUploadJob::testUploadSessionDehydratedPlaceholder() {
    // Large files are uploaded through an upload session, which must reject dehydrated placeholders as well, both for a
    // file creation and for a file edition.
    {
        DriveUploadSession job(_driveDbId, nullptr, _placeholderPath, _placeholderPath.filename().native(), "remoteParentDirId",
                               testhelpers::defaultTime, testhelpers::defaultTime, 1);

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::UnexpectedDehydratedPlaceholder), job.runSynchronously());
        CPPUNIT_ASSERT(job.nodeId().empty());
    }

    {
        DriveUploadSession job(_driveDbId, nullptr, _placeholderPath, "remoteFileId", testhelpers::defaultTime, 1);

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::UnexpectedDehydratedPlaceholder), job.runSynchronously());
    }
}

void TestUploadJob::testUploadDehydratedPlaceholderCheckError() {
    // If the placeholder state cannot be read, the upload is aborted rather than risking to upload an empty file.
    IoHelperTestUtilities::setIsDehydratedPlaceholderFunction(
            []([[maybe_unused]] const SyncPath &path, bool &isDehydrated, IoError &ioError) {
                isDehydrated = false;
                ioError = IoError::AccessDenied;
                return false;
            });

    UploadJob job(_driveDbId, _placeholderPath, _placeholderPath.filename().native(), "remoteParentDirId",
                  testhelpers::defaultTime, testhelpers::defaultTime);
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError), job.runSynchronously());

    DriveUploadSession session(_driveDbId, nullptr, _placeholderPath, _placeholderPath.filename().native(), "remoteParentDirId",
                               testhelpers::defaultTime, testhelpers::defaultTime, 1);
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError), session.runSynchronously());
}

} // namespace KDC
