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

#include "testlocaljobs.h"

#include "config.h"
#include "io/cachedirectory.h"
#include "jobs/local/genericlocaldeletejob.h"
#include "jobs/local/openfilejob.h"
#include "jobs/local/localcreatedirjob.h"
#include "jobs/local/synclocaldeletejob.h"
#include "jobs/local/localmovejob.h"
#include "test_utility/localtemporarydirectory.h"
#include "jobs/local/localcopyjob.h"
#include "keychainmanager/apitoken.h"
#include "keychainmanager/keychainmanager.h"
#include "libcommonserver/io/iohelper.h"
#include "mocks/mockkeychainstorage.h"
#include "mocks/libcommonserver/db/mockdb.h"
#include "requests/parameterscache.h"
#if defined(KD_MACOS) || defined(KD_WINDOWS)
#include "requests/exclusiontemplatecache.h"
#endif
#include "test_classes/syncpaltest.h"
#include "test_utility/testhelpers.h"

using namespace CppUnit;

namespace KDC {

class LocalDeleteJobMockingTrash : public SyncLocalDeleteJob {
    public:
        explicit LocalDeleteJobMockingTrash(const std::shared_ptr<SyncPal> syncPal, const SyncPath &absolutePath) :
            SyncLocalDeleteJob(syncPal, absolutePath){};
        void setMoveToTrashFailed(const bool failed) { _moveToTrashFailed = failed; };
        void setLiteSyncEnabled(const bool enabled) { _liteSyncIsEnabled = enabled; };
        void setMockMoveToTrash(const bool mocked) { _moveToTrashIsMocked = mocked; }

    protected:
        ExitInfo moveToTrash() final {
            if (_moveToTrashIsMocked) {
                (void) IoHelper::deleteItem(absoluteLocalPath());
                moveToTrashOrHardDeleteIfNeeded(absoluteLocalPath());
                return _moveToTrashFailed ? ExitCode::SystemError : ExitCode::Ok;
            }

            return SyncLocalDeleteJob::moveToTrash();
        };

    private:
        bool _moveToTrashFailed = false;
        bool _moveToTrashIsMocked = true;
};

void KDC::TestLocalJobs::setUp() {
    TestBase::start();
    const testhelpers::TestVariables testVariables;
    // Insert api token into keystore
    ApiToken apiToken;
    apiToken.setAccessToken(testVariables.apiToken);

    const std::string keychainKey("123");
    (void) KeyChainManager::instance(std::make_shared<MockKeyChainStorage>());
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    // Create parmsDb
    (void) ParmsDb::instance(_localTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);

    // Insert user, account, drive & sync
    int userId(12321);
    User user(1, userId, keychainKey);
    (void) ParmsDb::instance()->insertUser(user);

    int accountId(atoi(testVariables.accountId.c_str()));
    Account account(1, accountId, user.dbId(), "account1");
    (void) ParmsDb::instance()->insertAccount(account);

    int driveId = atoi(testVariables.driveId.c_str());
    Drive drive(1, driveId, account.dbId(), std::string(), 0, std::string());
    (void) ParmsDb::instance()->insertDrive(drive);

    // Use a unique SyncDb path to avoid cross-test collisions on Windows when SQLite runs in EXCLUSIVE mode.
    auto sync = Sync(1, drive.dbId(), _localTempDir.path(), "", testVariables.remotePath);
    const auto syncDbPath = MockDb::makeDbName(userId, accountId, driveId, 1);
    sync.setDbPath(syncDbPath);
    (void) ParmsDb::instance()->insertSync(sync);

    _syncPal = std::make_shared<SyncPalTest>(1, KDRIVE_VERSION_STRING);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers(std::chrono::seconds(0));
    _syncPal->syncDb()->setAutoDelete(true);
}

void TestLocalJobs::tearDown() {
    ParametersCache::reset();

    if (_syncPal && _syncPal->syncDb()) {
        _syncPal->syncDb()->close();
    }
    _syncPal.reset();

    ParmsDb::instance()->close();
    ParmsDb::reset();

    TestBase::stop();
}

void KDC::TestLocalJobs::testLocalJobs() {
    // Create
    const SyncName testDirName = Str("testLocalJobs");
    const SyncPath testDirPath = _localTempDir.path() / testDirName;
    LocalCreateDirJob createJob(_localTempDir.path(), testDirPath);
    createJob.runSynchronously();

    CPPUNIT_ASSERT(std::filesystem::exists(testDirPath));

    // Add a file in `localDirPath`
    const SyncPath picturesPath = testhelpers::localTestDirPath() / SyncPath("test_pictures");
    std::filesystem::copy(picturesPath / "picture-1.jpg", testDirPath / "tmp_picture.jpg");

    // Copy
    const auto suffix = CommonUtility::generateRandomStringAlphaNum(10);
    const SyncPath copyDirPath = _localTempDir.path() / (testDirName + Str("_copy_") + Str2SyncName(suffix));
    LocalCopyJob copyJob(_localTempDir.path(), testDirPath, copyDirPath);
    copyJob.runSynchronously();

    CPPUNIT_ASSERT(std::filesystem::exists(copyDirPath));
    CPPUNIT_ASSERT(std::filesystem::exists(copyDirPath / "tmp_picture.jpg"));

    // Move
    LocalMoveJob moveJob(_localTempDir.path(), testDirPath, copyDirPath / testDirName);
    moveJob.runSynchronously();

    CPPUNIT_ASSERT(std::filesystem::exists(copyDirPath / testDirName));
    CPPUNIT_ASSERT(std::filesystem::exists(copyDirPath / testDirName / "tmp_picture.jpg"));

    // Delete
    LocalDeleteJobMockingTrash deleteJob(_syncPal, copyDirPath);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
    const SyncName dehydratedPlaceholderName = Str("dehydrated_placeholder.jpg");
    testhelpers::createFileWithDehydratedStatus(copyDirPath / testDirName / dehydratedPlaceholderName);
    deleteJob.setLiteSyncEnabled(true);

    DbNode copyDirDbNode(0, 1, Str2SyncName(copyDirPath.filename().string()), Str2SyncName(copyDirPath.filename().string()),
                         "0123", "4567", testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime,
                         NodeType::Directory, testhelpers::defaultDirSize);
    bool constraintError = false;
    DbNodeId copyDirDbNodeId = 0;
    (void) _syncPal->syncDb()->insertNode(copyDirDbNode, copyDirDbNodeId, constraintError);

    DbNode testDirDbNode(0, copyDirDbNodeId, testDirName, testDirName, "8910", "1112", testhelpers::defaultTime,
                         testhelpers::defaultTime, testhelpers::defaultTime, NodeType::Directory, testhelpers::defaultDirSize);
    DbNodeId testDirDbNodeId = 0;
    (void) _syncPal->syncDb()->insertNode(testDirDbNode, testDirDbNodeId, constraintError);

    DbNode dehydratedPlaceholderDbNode(0, testDirDbNodeId, dehydratedPlaceholderName, dehydratedPlaceholderName, "1314", "1516",
                                       testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime,
                                       NodeType::File, testhelpers::defaultFileSize);
    DbNodeId dehydratedPlaceholderDbNodeId = 0;
    (void) _syncPal->syncDb()->insertNode(dehydratedPlaceholderDbNode, dehydratedPlaceholderDbNodeId, constraintError);
#endif
    deleteJob.setMockMoveToTrash(false);
    deleteJob.runSynchronously();

    CPPUNIT_ASSERT(!std::filesystem::exists(copyDirPath));

    LOGW_INFO(Log::instance()->getLogger(),
              L"copyDirPath in TestLocalJobs::testLocalJobs: " << Utility::formatSyncPath(copyDirPath));
#if defined(KD_MACOS) || defined(KD_WINDOWS)
    CPPUNIT_ASSERT(testhelpers::isInTrash(copyDirPath.filename()));
    CPPUNIT_ASSERT(testhelpers::isInTrash(copyDirPath.filename() / testDirName / "tmp_picture.jpg"));
    CPPUNIT_ASSERT(!testhelpers::isInTrash(copyDirPath.filename() / testDirName / "dehydrated_placeholder.jpg"));
#else
    CPPUNIT_ASSERT(testhelpers::hasTrashInfo());

    if (!testhelpers::isInTrash(copyDirPath)) {
        std::cout << "\n The item " << copyDirPath << " was not found in trash." << std::endl;
        testhelpers::showTrashInfo();
    }

    CPPUNIT_ASSERT(testhelpers::isInTrash(copyDirPath));
    CPPUNIT_ASSERT(testhelpers::isInTrash(copyDirPath / testDirName / "tmp_picture.jpg"));
    CPPUNIT_ASSERT(!testhelpers::isInTrash(copyDirPath / testDirName / "dehydrated_placeholder.jpg"));

#endif
#if defined(KD_MACOS) || defined(KD_LINUX)
    testhelpers::eraseFromTrash(copyDirPath.filename());
#endif
}

void KDC::TestLocalJobs::testLocalMoveJobThroughSymlink() {
    const LocalTemporaryDirectory temporaryDirectory("testLocalJobs_testLocalMoveJobThroughSymlink");

    // Create a regular directory with a file inside, and a symbolic link to it.
    const SyncPath realDirPath = temporaryDirectory.path() / "real_dir";
    std::error_code ec;
    CPPUNIT_ASSERT(std::filesystem::create_directories(realDirPath, ec) && ec.value() == 0);
    const SyncPath filePath = realDirPath / "tmp_file.txt";
    { std::ofstream ofs(filePath); }

    const SyncPath linkPath = temporaryDirectory.path() / "dir_link";
    IoError ioError = IoError::Unknown;
    CPPUNIT_ASSERT_MESSAGE(toString(ioError), IoHelper::createSymlink(realDirPath, linkPath, true, ioError));

    // A move whose source path traverses the symbolic link is forbidden.
    {
        const SyncPath destPath = temporaryDirectory.path() / "moved_file.txt";
        LocalMoveJob moveJob(temporaryDirectory.path(), linkPath / "tmp_file.txt", destPath);
        moveJob.runSynchronously();

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::PathContainsSymlink), moveJob.exitInfo());
        CPPUNIT_ASSERT(std::filesystem::exists(filePath));
        CPPUNIT_ASSERT(!std::filesystem::exists(destPath));
    }

    // A move whose destination path traverses the symbolic link is forbidden.
    {
        LocalMoveJob moveJob(temporaryDirectory.path(), filePath, linkPath / "moved_file.txt");
        moveJob.runSynchronously();

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::PathContainsSymlink), moveJob.exitInfo());
        CPPUNIT_ASSERT(std::filesystem::exists(filePath));
        CPPUNIT_ASSERT(!std::filesystem::exists(realDirPath / "moved_file.txt"));
    }

    // The interdiction is not bypassable with bypassCheck().
    {
        LocalMoveJob moveJob(temporaryDirectory.path(), linkPath / "tmp_file.txt", temporaryDirectory.path() / "moved_file.txt");
        moveJob.setBypassCheck(true);
        moveJob.runSynchronously();

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::PathContainsSymlink), moveJob.exitInfo());
        CPPUNIT_ASSERT(std::filesystem::exists(filePath));
    }
}

void KDC::TestLocalJobs::testDeleteFilesWithDuplicateNames() {
    ParametersCache::instance()->parameters().setMoveToTrash(false);

    const LocalTemporaryDirectory temporaryDirectory("testLocalJobs_testDeleteFilesWithDuplicateNames", _syncPal->localPath());
    const SyncPath localDirPath = temporaryDirectory.path() / _localTempDir.path().filename();

    // Create two files with the same name but distinct encodings.
    {
        std::ofstream{temporaryDirectory.path() / testhelpers::makeNfcSyncName()};
        std::ofstream{temporaryDirectory.path() / testhelpers::makeNfdSyncName()};
    }
    // Delete the two files
    {
        LocalDeleteJobMockingTrash nfcDeleteJob(_syncPal, temporaryDirectory.path() / testhelpers::makeNfcSyncName());
        nfcDeleteJob.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, nfcDeleteJob.exitInfo().code());
        CPPUNIT_ASSERT_EQUAL(ExitCause::Unknown, nfcDeleteJob.exitInfo().cause());
    }
    {
        LocalDeleteJobMockingTrash nfdDeleteJob(_syncPal, temporaryDirectory.path() / testhelpers::makeNfdSyncName());
        nfdDeleteJob.runSynchronously();
        CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, nfdDeleteJob.exitInfo().code());
        CPPUNIT_ASSERT_EQUAL(ExitCause::Unknown, nfdDeleteJob.exitInfo().cause());
    }

    CPPUNIT_ASSERT(!std::filesystem::exists(temporaryDirectory.path() / testhelpers::makeNfcSyncName()));
    CPPUNIT_ASSERT(!std::filesystem::exists(temporaryDirectory.path() / testhelpers::makeNfdSyncName()));
}

void KDC::TestLocalJobs::testLocalDeleteJob() {
    SyncLocalDeleteJob dummyJob(_syncPal, "");
    {
        const SyncPath targetPath = {};
        const SyncPath localRelativePath = SyncPath("Commons") / "me" / "secrets" / "nothing";
        CPPUNIT_ASSERT(dummyJob.matchRelativePaths(targetPath, localRelativePath, SyncPath{localRelativePath}));
        CPPUNIT_ASSERT(!dummyJob.matchRelativePaths(targetPath, localRelativePath, SyncPath{"different"}));
    }

    {
        const SyncPath targetPath = SyncPath{} / "dir" / "subdir" / "targetDir";
        const SyncPath localRelativePath = SyncPath("somewhere") / "deep" / "deeper";
        CPPUNIT_ASSERT(dummyJob.matchRelativePaths(targetPath, localRelativePath,
                                                   SyncPath{"dir"} / "subdir" / "targetDir" / localRelativePath));
        CPPUNIT_ASSERT(!dummyJob.matchRelativePaths(targetPath, localRelativePath,
                                                    SyncPath("above") / "notTheTargetDir" / localRelativePath));
        CPPUNIT_ASSERT(!dummyJob.matchRelativePaths(targetPath, localRelativePath,
                                                    SyncPath("above") / "targetDir" / "elsewhere" / "deep" / "deeper"));
    }

    {
        const SyncPath targetPath = SyncPath{} / "dir" / "targetDir";
        const SyncPath localRelativePath = SyncPath{"targetDir"} / "deep";
        CPPUNIT_ASSERT(!dummyJob.matchRelativePaths(targetPath, localRelativePath, SyncPath{"targetDir"} / "deep"));
    }

    {
        const auto targetPath = SyncPath{"/"};
        CPPUNIT_ASSERT(dummyJob.matchRelativePaths(targetPath, {}, {}));
        CPPUNIT_ASSERT(!dummyJob.matchRelativePaths(targetPath, SyncPath{"nonEmpty"}, {}));
        CPPUNIT_ASSERT(!dummyJob.matchRelativePaths(targetPath, {}, SyncPath{"nonEmpty"}));
    }


    const LocalTemporaryDirectory temporaryDirectory("testLocalJobs_testLocalDeleteJob");
    const SyncPath localDirPath = temporaryDirectory.path() / _localTempDir.path().filename();
    (void) std::filesystem::create_directories(localDirPath);

    class LocalDeleteJobMock : public SyncLocalDeleteJob {
        public:
            LocalDeleteJobMock(const std::shared_ptr<SyncPal> syncPal, const SyncPath &relativePath, const bool isLiteSyncEnabled,
                               RemoteNodeId remoteNodeId, ForceToTrash forceToTrash = ForceToTrash::No) :
                SyncLocalDeleteJob(syncPal, relativePath, isLiteSyncEnabled, std::move(remoteNodeId), forceToTrash){

                };
            void setRemoteItemRelativePath(const SyncPath &remoteItemPath) { _remoteItemRelativePath = remoteItemPath; }

        protected:
            bool findRemoteItemRelativePath(SyncPath &remoteItemRelativePath) const override {
                remoteItemRelativePath = _remoteItemRelativePath;

                return true;
            };
            SyncPath _remoteItemRelativePath;
    };

    const bool liteSyncIsEnabled = false;
    _syncPal->_syncInfo.targetPath = SyncPath{}; // Standard synchronisation.

    // The local file does not exist: cannot run, returns ExitCode::SystemError and ExitCause::NotFound
    {
        LocalDeleteJobMock deleteJob(_syncPal, "non-existing-file.txt", liteSyncIsEnabled, NodeId{});
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::NotFound), deleteJob.canRun());
    }


    _syncPal->setLocalPath(temporaryDirectory.path());
    {
        LocalDeleteJobMock deleteJob(_syncPal, SyncPath{localDirPath.filename()}, liteSyncIsEnabled, NodeId{});

        CPPUNIT_ASSERT(!deleteJob.canRun()); // Empty node ID.
    }

    // Local and remote item paths are different: can run
    {
        LocalDeleteJobMock deleteJob(_syncPal, SyncPath{localDirPath.filename()}, liteSyncIsEnabled, NodeId{"1234"});

        CPPUNIT_ASSERT(deleteJob.checkIfRemoteFileHasBeenMoved());
    }

    // Local and remote item paths are the same: cannot run
    {
        LocalDeleteJobMock deleteJob(_syncPal, SyncPath{localDirPath.filename()}, liteSyncIsEnabled, RemoteNodeId{"1234"});

        deleteJob.setRemoteItemRelativePath(SyncPath{localDirPath.filename()});

        CPPUNIT_ASSERT(!deleteJob.checkIfRemoteFileHasBeenMoved());
    }

    // Advanced synchronisation, local and remote item paths are the same: cannot run
    _syncPal->_syncInfo.targetPath = "/";
    {
        LocalDeleteJobMock deleteJob(_syncPal, SyncPath{localDirPath.filename()}, liteSyncIsEnabled, NodeId{"1234"});
        deleteJob.setRemoteItemRelativePath(SyncPath{localDirPath.filename()});

        CPPUNIT_ASSERT(!deleteJob.checkIfRemoteFileHasBeenMoved());
    }

    // Advanced synchronisation, local and remote item paths are different: can run
    {
        LocalDeleteJobMock deleteJob(_syncPal, SyncPath{localDirPath.filename()}, liteSyncIsEnabled, NodeId{"1234"});
        deleteJob.setRemoteItemRelativePath(SyncPath{"tmp_dir_diff"});

        CPPUNIT_ASSERT(deleteJob.checkIfRemoteFileHasBeenMoved());

        deleteJob.runSynchronously();

        CPPUNIT_ASSERT(!std::filesystem::exists(temporaryDirectory.path() / localDirPath.filename()));
    }

#if defined(KD_MACOS) || defined(KD_LINUX)
    testhelpers::eraseFromTrash(localDirPath.filename());
#endif
}

#if defined(KD_MACOS) || defined(KD_WINDOWS)
void KDC::TestLocalJobs::testDeleteExcludedDehydratedPlaceholderJob() {
    class LocalDeleteJobMock : public SyncLocalDeleteJob {
        public:
            LocalDeleteJobMock(const std::shared_ptr<SyncPal> syncPal, const SyncPath &relativePath, const bool isLiteSyncEnabled,
                               RemoteNodeId remoteNodeId, ForceToTrash forceToTrash = ForceToTrash::No) :
                SyncLocalDeleteJob(syncPal, relativePath, isLiteSyncEnabled, std::move(remoteNodeId), forceToTrash){};

        protected:
            bool findRemoteItemRelativePath(SyncPath &remoteItemRelativePath) const override {
                remoteItemRelativePath = NodeId{"1234"};

                return true;
            };
    };

    _syncPal->_syncInfo.targetPath = SyncPath{}; // Standard synchronisation.
    // The deleted items must be located under the sync directory, as in production, so that the cache directory guards
    // accept them. Names are kept short so that the full path stays below the Windows MAX_PATH limit.
    const LocalTemporaryDirectory temporaryDirectory("deleteDehydrated", _localTempDir.path());
    const SyncPath localDirPath = temporaryDirectory.path() / "dir";

    _syncPal->setLocalPath(temporaryDirectory.path());
    (void) std::filesystem::create_directories(localDirPath);

    const bool liteSyncIsEnabled = true;
    LocalDeleteJobMock deleteJob(_syncPal, SyncPath{localDirPath.filename()}, liteSyncIsEnabled, NodeId{"1234"});
    // The excluded dehydrated placeholder will be excluded from sync because of the pattern `_blacklisted_20220913_130102` found
    // in its name.
    const auto excludedDehydratedPlaceholderName = Str("dehydrated_placeholder_blacklisted_20220913_130102_666.txt");

    { std::ofstream ofs(localDirPath / excludedDehydratedPlaceholderName); }
    CPPUNIT_ASSERT(std::filesystem::exists(localDirPath / excludedDehydratedPlaceholderName));
    auto ioError = IoError::Success;
    CPPUNIT_ASSERT(testhelpers::setDehydratedPlaceholderStatus(localDirPath / excludedDehydratedPlaceholderName, ioError));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);
    CPPUNIT_ASSERT(ExclusionTemplateCache::instance()->isExcluded(localDirPath.filename() / excludedDehydratedPlaceholderName));

    // Removes the excluded dehydrated placeholder from the local file system without error.
    CPPUNIT_ASSERT(deleteJob.hardDeleteDehydratedPlaceholders());
    CPPUNIT_ASSERT(!std::filesystem::exists(localDirPath / excludedDehydratedPlaceholderName));
}
#endif

void KDC::TestLocalJobs::testGenericLocalDeleteJobHardDelete() {
    // The deleted items must be located under the sync directory, as in production, so that the cache directory guards
    // accept them.
    const LocalTemporaryDirectory temporaryDirectory("genericHardDelete", _localTempDir.path());
    SyncPath cacheDirectoryPath;
    CPPUNIT_ASSERT(_syncPal->cacheDirectory()->path(cacheDirectoryPath));

    // A regular file is first atomically moved to the cache directory by the delete job and is then deleted from it.
    const SyncPath filePath = temporaryDirectory.path() / "test_file.txt";
    { std::ofstream ofs(filePath); }
    GenericLocalDeleteJob deleteJob(_syncPal->localPath(), filePath, _syncPal->cacheDirectory(),
                                    GenericLocalDeleteJob::ForceHardDelete::Yes);
    deleteJob.runSynchronously();

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, deleteJob.exitInfo().code());
    CPPUNIT_ASSERT(!std::filesystem::exists(filePath));
    CPPUNIT_ASSERT(std::filesystem::is_empty(cacheDirectoryPath));

    // Non-existing items do not raise deletion errors.
    const SyncPath nonExistingPath = temporaryDirectory.path() / "non-existing-item.txt";
    GenericLocalDeleteJob nonExistingItemDeleteJob(_syncPal->localPath(), nonExistingPath, _syncPal->cacheDirectory(),
                                                   GenericLocalDeleteJob::ForceHardDelete::Yes);
    nonExistingItemDeleteJob.runSynchronously();
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), nonExistingItemDeleteJob.exitInfo());

    // With the "move to trash" parameter disabled, the deletion also relies on GenericLocalDeleteJob::hardDelete.
    ParametersCache::instance()->parameters().setMoveToTrash(false);
    const SyncPath anotherFilePath = temporaryDirectory.path() / "another_test_file.txt";
    { std::ofstream ofs(anotherFilePath); }
    GenericLocalDeleteJob moveToTrashDisabledDeleteJob(_syncPal->localPath(), anotherFilePath, _syncPal->cacheDirectory());
    moveToTrashDisabledDeleteJob.runSynchronously();

    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, moveToTrashDisabledDeleteJob.exitInfo().code());
    CPPUNIT_ASSERT(!std::filesystem::exists(anotherFilePath));

    // A file within a directory that misses owner write and execute permissions cannot be hard deleted and is left unmodified.
    const SyncPath permissionLessSubdir = temporaryDirectory.path() / "permission_less_subdirectory";
    CPPUNIT_ASSERT(std::filesystem::create_directory(permissionLessSubdir));
    const SyncPath filePathInSubdir = permissionLessSubdir / "test_file.txt";
    { std::ofstream ofs(filePathInSubdir); }
    const testhelpers::RightsSet rightSet(true, true, false);
    auto rightsError = IoError::Unknown;
    CPPUNIT_ASSERT(IoHelper::setRights(permissionLessSubdir, rightSet.read, rightSet.write, rightSet.execute, rightsError));

    GenericLocalDeleteJob permissionLessDeleteJob(_syncPal->localPath(), filePathInSubdir, _syncPal->cacheDirectory(),
                                                  GenericLocalDeleteJob::ForceHardDelete::Yes);
    permissionLessDeleteJob.runSynchronously();

#if defined(KD_MACOS) || defined(KD_LINUX)
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError), permissionLessDeleteJob.exitInfo());
#elif defined(KD_WINDOWS)
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), permissionLessDeleteJob.exitInfo());
#endif

    // Restore the rights so that the temporary directory can be inspected and then deleted.
    CPPUNIT_ASSERT(IoHelper::setRights(permissionLessSubdir, true, true, true, rightsError));

#if defined(KD_MACOS) || defined(KD_LINUX)
    CPPUNIT_ASSERT(std::filesystem::exists(filePathInSubdir));
#elif defined(KD_WINDOWS)
    CPPUNIT_ASSERT(!std::filesystem::exists(filePathInSubdir));
#endif
}

void KDC::TestLocalJobs::testGenericLocalDeleteJobWithUndeletableItem() {
    // Reproduces a real user-reported blocking issue: a folder that the application failed to move to the trash
    // because of an access permission error, and that could not be hard deleted either. The deletion failure must be
    // reported as a handled file access error, so that the executor can temporarily blacklist the item and continue
    // the synchronization instead of aborting it.
    const LocalTemporaryDirectory temporaryDirectory("genericHardDeleteUndeletableItem", _localTempDir.path());

    const bool originalMoveToTrash = ParametersCache::instance()->parameters().moveToTrash();
    ParametersCache::instance()->parameters().setMoveToTrash(true);

    // A directory located in a parent directory that misses owner write permission can neither be moved to the trash
    // nor hard deleted.
    const SyncPath parentDirPath = temporaryDirectory.path() / "parent_directory";
    CPPUNIT_ASSERT(std::filesystem::create_directory(parentDirPath));
    const SyncPath undeletableDirPath = parentDirPath / "undeletable_directory";
    CPPUNIT_ASSERT(std::filesystem::create_directory(undeletableDirPath));

    auto rightsError = IoError::Unknown;
    const testhelpers::RightsSet rightSet(true, false, true); // Read & execute, but no write.
    CPPUNIT_ASSERT(IoHelper::setRights(parentDirPath, rightSet.read, rightSet.write, rightSet.execute, rightsError));

    GenericLocalDeleteJob deleteJob(_syncPal->localPath(), undeletableDirPath, _syncPal->cacheDirectory());
    deleteJob.runSynchronously();

#if defined(KD_MACOS) || defined(KD_LINUX)
    // Both the trash operation and the hard deletion fail. The job reports a file access error, which the executor
    // handles by blacklisting the item and restarting the sync, instead of an unclassified error that would abort it.
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError), deleteJob.exitInfo());
    CPPUNIT_ASSERT(std::filesystem::exists(undeletableDirPath));
#elif defined(KD_WINDOWS)
    CPPUNIT_ASSERT_EQUAL(ExitCode::Ok, deleteJob.exitInfo().code());
#endif

    // Restore the rights so that the temporary directory can be deleted.
    CPPUNIT_ASSERT(IoHelper::setRights(parentDirPath, true, true, true, rightsError));

    ParametersCache::instance()->parameters().setMoveToTrash(originalMoveToTrash);
}

void KDC::TestLocalJobs::testGenericLocalDeleteJobWithUnclassifiedDeleteFailure() {
    // `IoHelper::deleteItemAtomically` can report an unclassified `SystemError-Unknown` failure, e.g. when the OS
    // raises an error that the platform error mapping does not know. Such a failure has blocked the synchronization
    // of real users: the job must remap it to a handled file access error so that the executor temporarily
    // blacklists the item and continues the synchronization instead of aborting it.
    // A cache directory rooted outside of the item's sync directory makes the guards of
    // `IoHelper::deleteItemAtomically` reject the atomic rename with an unclassified error, exercising the remapping
    // through the real code path.
    const LocalTemporaryDirectory temporaryDirectory("genericHardDeleteUnclassifiedFailure", _localTempDir.path());
    const SyncPath filePath = temporaryDirectory.path() / "test_file.txt";
    { std::ofstream ofs(filePath); }

    const LocalTemporaryDirectory unrelatedSyncDirectory("genericHardDeleteUnclassifiedFailure_cacheDir");
    const auto unrelatedCacheDirectory = std::make_shared<CacheDirectory>(unrelatedSyncDirectory.path());

    GenericLocalDeleteJob deleteJob(_syncPal->localPath(), filePath, unrelatedCacheDirectory,
                                    GenericLocalDeleteJob::ForceHardDelete::Yes);
    deleteJob.runSynchronously();

    // Without the remapping, the job would report the unclassified `SystemError-Unknown` failure that aborts the
    // whole synchronization.
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError), deleteJob.exitInfo());
    CPPUNIT_ASSERT(std::filesystem::exists(filePath)); // The item is left unmodified.
}

void KDC::TestLocalJobs::testGenericLocalDeleteJobDeleteFailureExitInfo() {
    // An unclassified SystemError-Unknown raised by a failed hard deletion, as witnessed on real user systems, must
    // be remapped to a handled file access error.
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError),
                         GenericLocalDeleteJob::deleteFailureExitInfo(ExitInfo(ExitCode::SystemError, ExitCause::Unknown)));

    // Failures with a specific exit info are reported as is.
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::NotFound),
                         GenericLocalDeleteJob::deleteFailureExitInfo(ExitInfo(ExitCode::SystemError, ExitCause::NotFound)));
    CPPUNIT_ASSERT_EQUAL(
            ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError),
            GenericLocalDeleteJob::deleteFailureExitInfo(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError)));
    CPPUNIT_ASSERT_EQUAL(
            ExitInfo(ExitCode::LogicError, ExitCause::InvalidArgument),
            GenericLocalDeleteJob::deleteFailureExitInfo(ExitInfo(ExitCode::LogicError, ExitCause::InvalidArgument)));
}

void KDC::TestLocalJobs::testGenericLocalDeleteJobWithLinkedParent() {
    // The item to delete is reached through a directory link located inside the sync directory and pointing outside of
    // it. Whatever the deletion mode, the job must refuse the deletion instead of moving the item located outside of
    // the sync directory into the cache directory and permanently deleting it.
    const LocalTemporaryDirectory outsideDirectory("testLocalJobs_linkedParent_outsideDirectory");
    const SyncPath victimFilePath = outsideDirectory.path() / "test_file.txt";
    { std::ofstream ofs(victimFilePath); }

    const LocalTemporaryDirectory temporaryDirectorySync("testLocalJobs_linkedParent_syncDir", _localTempDir.path());
    IoError ioError = IoError::Success;
    const SyncPath linkPath = temporaryDirectorySync.path() / "link";
    CPPUNIT_ASSERT_MESSAGE(toString(ioError), IoHelper::createSymlink(outsideDirectory.path(), linkPath, true, ioError));
    const SyncPath linkedFilePath = linkPath / "test_file.txt";

    // With the "move to trash" parameter enabled, the trash operation is rejected and the fallback to hard delete is
    // guarded as well.
    ParametersCache::instance()->parameters().setMoveToTrash(true);
    {
        GenericLocalDeleteJob deleteJob(temporaryDirectorySync.path(), linkedFilePath, _syncPal->cacheDirectory());
        deleteJob.runSynchronously();

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::PathContainsSymlink), deleteJob.exitInfo());
        CPPUNIT_ASSERT(std::filesystem::exists(victimFilePath));
    }

    // Forced hard deletion is guarded as well.
    {
        GenericLocalDeleteJob deleteJob(temporaryDirectorySync.path(), linkedFilePath, _syncPal->cacheDirectory(),
                                        GenericLocalDeleteJob::ForceHardDelete::Yes);
        deleteJob.runSynchronously();

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::PathContainsSymlink), deleteJob.exitInfo());
        CPPUNIT_ASSERT(std::filesystem::exists(victimFilePath));
    }

    // With the "move to trash" parameter disabled, the deletion also relies on GenericLocalDeleteJob::hardDelete and is
    // guarded as well.
    ParametersCache::instance()->parameters().setMoveToTrash(false);
    {
        GenericLocalDeleteJob deleteJob(temporaryDirectorySync.path(), linkedFilePath, _syncPal->cacheDirectory());
        deleteJob.runSynchronously();

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::PathContainsSymlink), deleteJob.exitInfo());
        CPPUNIT_ASSERT(std::filesystem::exists(victimFilePath));
    }
}

namespace {

//! OpenFileJob whose remote-existence check always succeeds without accessing the API, letting the tests reach the
//! resolution deadline.
class TestOpenFileJobWithExistingRemoteItem : public OpenFileJob {
    public:
        using OpenFileJob::OpenFileJob;

    private:
        ExitInfo checkRemoteItemExistence(bool &exists) const override {
            exists = true;
            return ExitCode::Ok;
        }
};

} // namespace


void KDC::TestLocalJobs::testOpenFileJob() {
    // URL parsing.
    {
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/456", request));
        CPPUNIT_ASSERT_EQUAL(UserId{99}, request.user.userId());
        CPPUNIT_ASSERT_EQUAL(DriveId{1234}, request.driveId);
        CPPUNIT_ASSERT_EQUAL(std::string{"456"}, request.remoteNodeId);
    }
    {
        // The scheme and the host are case-insensitive.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(OpenFileJob::parseDeeplinkUrl("KDRIVE://OPEN/user/99/drive/1234/file/456", request));
        CPPUNIT_ASSERT_EQUAL(UserId{99}, request.user.userId());
    }
    {
        // Invalid URLs.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://auth-desktop?code=1&state=2", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("https://open/user/99/drive/1234/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/-1/drive/1234/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/456/789", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/", request));
    }

    // An invalid URL makes the job fail immediately, without accessing any database or the network.
    {
        OpenFileJob job(
                "not a url", [](const SyncDbId) { return nullptr; }, [](const SyncDbId) { return nullptr; });
        job.runSynchronously();

        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::LogicError, ExitCause::InvalidArgument), job.exitInfo());
        CPPUNIT_ASSERT(job.outcome() == OpenFileJob::Outcome::Failed);
    }

    // Wait-for-sync notification cadence: first notification after 5 seconds of waiting, then every 2 minutes.
    {
        const auto waitStart = std::chrono::steady_clock::now();
        const auto neverNotified = std::chrono::steady_clock::time_point{};

        CPPUNIT_ASSERT(!OpenFileJob::isWaitNotificationDue(waitStart + std::chrono::seconds(4), waitStart, neverNotified));
        CPPUNIT_ASSERT(OpenFileJob::isWaitNotificationDue(waitStart + std::chrono::seconds(5), waitStart, neverNotified));

        const auto firstNotify = waitStart + std::chrono::seconds(5);
        CPPUNIT_ASSERT(!OpenFileJob::isWaitNotificationDue(firstNotify + std::chrono::seconds(119), waitStart, firstNotify));
        CPPUNIT_ASSERT(OpenFileJob::isWaitNotificationDue(firstNotify + std::chrono::minutes(2), waitStart, firstNotify));
    }

    // Silent hydration threshold: items smaller than the threshold hydrate without reporting the download progress,
    // items of at least the threshold size report it.
    {
        CPPUNIT_ASSERT(!OpenFileJob::hydrationProgressEnabled(OpenFileJob::defaultSilentHydrationMaxFileSize - 1));
        CPPUNIT_ASSERT(OpenFileJob::hydrationProgressEnabled(OpenFileJob::defaultSilentHydrationMaxFileSize));

        // The environment variable overrides the threshold.
        (void) CommonUtility::setenv("KDRIVE_SILENT_HYDRATION_MAX_SIZE", "1000", 1);
        CPPUNIT_ASSERT(!OpenFileJob::hydrationProgressEnabled(999));
        CPPUNIT_ASSERT(OpenFileJob::hydrationProgressEnabled(1000));
#if defined(KD_WINDOWS)
        _putenv_s("KDRIVE_SILENT_HYDRATION_MAX_SIZE", "");
#else
        (void) unsetenv("KDRIVE_SILENT_HYDRATION_MAX_SIZE");
#endif
        // The default threshold is back in place.
        CPPUNIT_ASSERT(!OpenFileJob::hydrationProgressEnabled(OpenFileJob::defaultSilentHydrationMaxFileSize - 1));
        CPPUNIT_ASSERT(OpenFileJob::hydrationProgressEnabled(OpenFileJob::defaultSilentHydrationMaxFileSize));

        // An invalid or non-positive value leaves the default threshold in place.
        (void) CommonUtility::setenv("KDRIVE_SILENT_HYDRATION_MAX_SIZE", "not a number", 1);
        CPPUNIT_ASSERT(!OpenFileJob::hydrationProgressEnabled(OpenFileJob::defaultSilentHydrationMaxFileSize - 1));
        CPPUNIT_ASSERT(OpenFileJob::hydrationProgressEnabled(OpenFileJob::defaultSilentHydrationMaxFileSize));
        (void) CommonUtility::setenv("KDRIVE_SILENT_HYDRATION_MAX_SIZE", "0", 1);
        CPPUNIT_ASSERT(!OpenFileJob::hydrationProgressEnabled(OpenFileJob::defaultSilentHydrationMaxFileSize - 1));
        CPPUNIT_ASSERT(OpenFileJob::hydrationProgressEnabled(OpenFileJob::defaultSilentHydrationMaxFileSize));
#if defined(KD_WINDOWS)
        _putenv_s("KDRIVE_SILENT_HYDRATION_MAX_SIZE", "");
#else
        (void) unsetenv("KDRIVE_SILENT_HYDRATION_MAX_SIZE");
#endif
    }

    // A file that is not synchronized within the resolve deadline: the job gives up with a dedicated outcome, and the
    // client interface informs the user that the item could not be synchronized.
    {
        const testhelpers::TestVariables testVariables;
        TestOpenFileJobWithExistingRemoteItem job(
                "kdrive://open/user/12321/drive/" + testVariables.driveId + "/file/456", [](const SyncDbId) { return nullptr; },
                [](const SyncDbId) { return nullptr; });
        job.setSyncWaitTimeout(std::chrono::milliseconds(1));
        job.runSynchronously();

        // The job completes successfully: the resolve timeout is reported through the outcome only.
        CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), job.exitInfo());
        CPPUNIT_ASSERT(job.outcome() == OpenFileJob::Outcome::ResolveTimedOut);
    }
}

} // namespace KDC
