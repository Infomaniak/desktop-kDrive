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

#include "testappserver.h"

#include "comm/guijobmanager.h"
#include "comm/guijobs/syncsetsupportsvirtualfilesjob.h"
#include "utility/types.h"
#include "requests/parameterscache.h"
#include "libcommonserver/keychainmanager/keychainmanager.h"
#include "mocks/mockkeychainstorage.h"
#include "libcommon/utility/utility.h"
#include "libsyncengine/jobs/syncjobmanager.h"
#include "libsyncengine/db/syncdb.h"
#include "libcommonserver/utility/utility.h"
#include "mocks/libcommonserver/db/mockdb.h"

#include "test_utility/testhelpers.h"

#include <algorithm>
#include <fstream>
#include <set>

namespace KDC {

namespace {
// The converted sync belongs to a dedicated user holding a dummy token: the job restarts the sync once converted, and the
// sync must not be able to reach the test drive.
constexpr UserDbId vfsConversionUserDbId = 901;
constexpr AccountDbId vfsConversionAccountDbId = 901;
constexpr DriveDbId vfsConversionDriveDbId = 901;
constexpr SyncDbId vfsConversionSyncDbId = 901;
#if defined(KD_WINDOWS)
// The conversion from VFS_ON to VFS_OFF restores the legacy navigation pane entry of the sync: use a dedicated CLSID.
const std::string vfsConversionClsid = "{5E7D8C2A-4B3F-4E1D-9A6C-7B8E9F0A1D2C}";
#endif

#if defined(KD_WINDOWS) || defined(KD_MACOS)
VirtualFileMode vfsOnMode() {
#if defined(KD_WINDOWS)
    return VirtualFileMode::Win;
#else
    return VirtualFileMode::Mac;
#endif
}
#endif
} // namespace

void TestAppServer::setUp() {
    TestBase::start();

    // Create parmsDb
    const SyncPath parmsDbPath = _localTempDir.path() / MockDb::makeDbMockFileName();
    (void) ParmsDb::instance(parmsDbPath, KDRIVE_VERSION_STRING, true, true);
    ParametersCache::instance()->parameters().setExtendedLog(true);

    if (QCoreApplication::instance()) {
        _appPtr = dynamic_cast<MockAppServer *>(QCoreApplication::instance());
        return;
    }

    const testhelpers::TestVariables testVariables;

    // Insert api token into keystore
    ApiToken apiToken;
    apiToken.setAccessToken(testVariables.apiToken);

    const std::string keychainKey("123");
    (void) KeyChainManager::instance(std::make_shared<MockKeyChainStorage>());
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    // Insert user, account, drive & sync
    const int userId(atoi(testVariables.userId.c_str()));
    const User user(1, userId, keychainKey);
    (void) ParmsDb::instance()->insertUser(user);

    const int accountId(atoi(testVariables.accountId.c_str()));
    const Account account(1, accountId, user.dbId(), "account1");
    (void) ParmsDb::instance()->insertAccount(account);

    const int driveId = atoi(testVariables.driveId.c_str());
    const Drive drive(1, driveId, account.dbId());
    (void) ParmsDb::instance()->insertDrive(drive);

    const auto localPath = _localTempDir.path() / "local_sync_directory";
    std::filesystem::create_directories(localPath);

    Sync sync(1, drive.dbId(), localPath, "", testVariables.remotePath);
    (void) ParmsDb::instance()->insertSync(sync);

    // Create AppServer
    SyncPath exePath = KDC::CommonUtility::applicationFilePath();
    try {
        const std::vector<std::string> args = {Path2Str(exePath)};
        std::vector<char *> argv;
        for (size_t i = 0; i < args.size(); ++i) argv.push_back(const_cast<char *>(args[i].c_str()));
        auto argc = static_cast<int>(args.size());
        _appPtr = new MockAppServer(argc, &argv[0]);
        _appPtr->setParmsDbPath(parmsDbPath);
        _appPtr->init();
    } catch (const std::exception &e) {
        std::cerr << "kDrive server initialization error: " << e.what() << std::endl;
        return;
    }

    // /!\ No event handling (no call to _appPtr->exec())
}

void TestAppServer::tearDown() {
    if (_vfsConversionSyncCreated) {
        // Also reached when an assertion of a conversion test failed, so that the next tests are not affected.
        tearDownVfsConversionSync();
    }
    TestBase::stop();
}

void TestAppServer::testInitAndStopSyncPal() {
    const int syncDbId = 1;

    Sync sync;
    bool found = false;

    CPPUNIT_ASSERT(ParmsDb::instance()->selectSync(syncDbId, sync, found) && found);

    // Check sync nesting
    ExitInfo exitInfo = _appPtr->checkIfSyncIsValid(sync);
    CPPUNIT_ASSERT(exitInfo);
    // Start Vfs
    exitInfo = _appPtr->createAndStartVfs(sync);
    CPPUNIT_ASSERT(exitInfo);
    // Start SyncPal
    const std::chrono::seconds startDelay{0};
    exitInfo = _appPtr->initSyncPal(sync, QSet<QString>(), /*start*/ true, startDelay,
                                    /*resumedByUser*/ false, /*firstInit*/ true);
    CPPUNIT_ASSERT(exitInfo);
    CPPUNIT_ASSERT(syncIsActive(syncDbId));
    // Stop SyncPal (pause by user)
    exitInfo = _appPtr->stopSyncPal(syncDbId, SyncPal::PauseCaller::User);
    CPPUNIT_ASSERT(exitInfo);
    CPPUNIT_ASSERT(waitForSyncStatus(syncDbId, SyncStatus::Stopped));
    // Resume SyncPal
    exitInfo = _appPtr->initSyncPal(sync, QSet<QString>(), /*start*/ true, startDelay,
                                    /*resumedByUser*/ true, /*firstInit*/ false);
    CPPUNIT_ASSERT(exitInfo);
    CPPUNIT_ASSERT(syncIsActive(syncDbId));

    // Stop SyncPal (cleanup)
    exitInfo = _appPtr->stopSyncPal(syncDbId, SyncPal::PauseCaller::Sync, SyncPal::DbBehaviorAfterStop::Remove);
    CPPUNIT_ASSERT(exitInfo);
    CPPUNIT_ASSERT(waitForSyncStatus(syncDbId, SyncStatus::Stopped));

    // Stop Vfs
    exitInfo = _appPtr->stopVfs(syncDbId, /*unregister*/ false);
    CPPUNIT_ASSERT(exitInfo);
}

void TestAppServer::testStartAndStopSync() {
    const int userDbId = 1;
    const int syncDbId = 1;

    User user;
    bool found = false;
    CPPUNIT_ASSERT(ParmsDb::instance()->selectUser(userDbId, user, found) && found);

    // Start syncs (i.e. Vfs & SyncPal) for a user
    ExitInfo exitInfo = _appPtr->startSyncs(user);
    CPPUNIT_ASSERT(exitInfo);
    CPPUNIT_ASSERT(_appPtr->syncPalMap[syncDbId]->isRunning());
    CPPUNIT_ASSERT(syncIsActive(syncDbId));

    const auto syncDbPath = _appPtr->syncPalMap[syncDbId]->syncDb()->dbPath();

    // Stop sync & clear maps
    CPPUNIT_ASSERT(_appPtr->stopSyncTask(syncDbId));
    CPPUNIT_ASSERT(_appPtr->syncPalMap.empty());
    CPPUNIT_ASSERT(_appPtr->vfsMap.empty());

    // Start syncs for all users
    std::unordered_set<SyncDbId> toIgnoreSyncDbIds;
    std::unordered_set<SyncDbId> startedSyncDbIds;
    exitInfo = _appPtr->startSyncs(toIgnoreSyncDbIds, startedSyncDbIds);
    CPPUNIT_ASSERT(exitInfo);
    CPPUNIT_ASSERT(_appPtr->syncPalMap[syncDbId]->isRunning());
    CPPUNIT_ASSERT(syncIsActive(syncDbId));
    CPPUNIT_ASSERT(startedSyncDbIds.contains(syncDbId));

    // Stop syncs & clear maps for all users
    CPPUNIT_ASSERT(_appPtr->stopAllSyncsTask({syncDbId}));
    CPPUNIT_ASSERT(_appPtr->syncPalMap.empty());
    CPPUNIT_ASSERT(_appPtr->vfsMap.empty());
    auto exists = false;
    auto ioError = IoError::Unknown;
    CPPUNIT_ASSERT(IoHelper::checkIfPathExists(syncDbPath, exists, ioError, IoHelper::PathCheckOption::Insensitive));
    CPPUNIT_ASSERT(exists);

    // Start syncs for all users with an ignored syncDbId
    toIgnoreSyncDbIds = {syncDbId};
    startedSyncDbIds.clear();
    exitInfo = _appPtr->startSyncs(toIgnoreSyncDbIds, startedSyncDbIds);
    CPPUNIT_ASSERT(exitInfo);
    CPPUNIT_ASSERT(!_appPtr->syncPalMap.contains(syncDbId));
    CPPUNIT_ASSERT(!startedSyncDbIds.contains(syncDbId));

    // Update sync local folder with a dummy value
    Sync sync;
    found = false;
    CPPUNIT_ASSERT(ParmsDb::instance()->selectSync(syncDbId, sync, found) && found);
    const auto originalLocalPath = sync.localPath();
    CPPUNIT_ASSERT(!originalLocalPath.empty());

#ifdef KD_WINDOWS
    sync.setLocalPath("Y:\\dummy");
#elif KD_MACOS
    sync.setLocalPath("/Volumes/dummy");
#else
    sync.setLocalPath("/mnt/dummy");
#endif

    CPPUNIT_ASSERT(ParmsDb::instance()->updateSync(sync, found) && found);

    // Start syncs
    exitInfo = _appPtr->startSyncs();
    CPPUNIT_ASSERT_EQUAL(ExitCode::SystemError, exitInfo.code());
    CPPUNIT_ASSERT(exitInfo.cause() == ExitCause::SyncDirDiskMissing);

    // Update sync local folder with the good value
    sync.setLocalPath(originalLocalPath);
    CPPUNIT_ASSERT(ParmsDb::instance()->updateSync(sync, found) && found);

    // Check that DB file is removed when sync is deleted
    CPPUNIT_ASSERT(_appPtr->startSyncs());
    CPPUNIT_ASSERT(_appPtr->stopAllSyncsTask({syncDbId}, SyncPal::DbBehaviorAfterStop::Remove));
    CPPUNIT_ASSERT(_appPtr->syncPalMap.empty());
    CPPUNIT_ASSERT(_appPtr->vfsMap.empty());
    CPPUNIT_ASSERT(IoHelper::checkIfPathExists(syncDbPath, exists, ioError, IoHelper::PathCheckOption::Insensitive));
    CPPUNIT_ASSERT(!exists);
}

void TestAppServer::testConvertSyncFromVfsOnToVfsOff() {
#if defined(KD_WINDOWS) || defined(KD_MACOS)
    const auto mockVfs = setUpVfsConversionSync(vfsOnMode());
    createVfsConversionItem(Str("dehydrated.txt"), true);
    createVfsConversionItem(Str("hydrated.txt"), true);
    createVfsConversionItem(Str("regular.txt"), true);
#if defined(KD_WINDOWS)
    // A placeholder already deleted by the unregistration of the sync root: it is still in the DB but no longer on disk.
    createVfsConversionItem(Str("deleted_by_unregistration.txt"), false, "missing_local_node_id");
#endif

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), runSetSupportsVirtualFilesJob(false));

    // The job restarts the converted sync: stop it before checking the local state.
    CPPUNIT_ASSERT(_appPtr->stopSyncPal(vfsConversionSyncDbId, SyncPal::PauseCaller::User));
    CPPUNIT_ASSERT(waitForSyncStatus(vfsConversionSyncDbId, SyncStatus::Stopped));

    // The sync is stored as VFS_OFF, with a VFS registration time reset so that the next registration does not revert local
    // deletes.
    const Sync sync = selectVfsConversionSync();
    CPPUNIT_ASSERT_EQUAL(VirtualFileMode::Off, sync.virtualFileMode());
    CPPUNIT_ASSERT_EQUAL(static_cast<SyncTime>(0), sync.vfsRegisteredAt());

    // The VFS_ON plugin is replaced by a VFS_OFF plugin, which is also the one used by the SyncPal.
    std::shared_ptr<Vfs> newVfs;
    {
        const std::scoped_lock lock(_appPtr->vfsMapMutex);
        CPPUNIT_ASSERT(_appPtr->getVfs(vfsConversionSyncDbId, newVfs));
    }
    CPPUNIT_ASSERT(newVfs != mockVfs);
    CPPUNIT_ASSERT_EQUAL(VirtualFileMode::Off, newVfs->mode());
    CPPUNIT_ASSERT(_appPtr->syncPalMap[vfsConversionSyncDbId]->vfs() == newVfs);

    // The dehydrated placeholder is removed from the disk and from the DB, so that it is downloaded again instead of being
    // uploaded as an empty file. The other items are kept.
    CPPUNIT_ASSERT(!vfsConversionItemExistsOnDisk(Str("dehydrated.txt")));
    CPPUNIT_ASSERT(!vfsConversionItemExistsInDb(Str("dehydrated.txt")));
    for (const SyncName &name: {SyncName(Str("hydrated.txt")), SyncName(Str("regular.txt"))}) {
        CPPUNIT_ASSERT(vfsConversionItemExistsOnDisk(name));
        CPPUNIT_ASSERT(vfsConversionItemExistsInDb(name));
    }

#if defined(KD_WINDOWS)
    // The local deletes are reverted while the sync is still stored as VFS_ON (the revert is skipped otherwise), so that the
    // placeholders deleted by the unregistration are not deleted on the server.
    CPPUNIT_ASSERT(!vfsConversionItemExistsInDb(Str("deleted_by_unregistration.txt")));

    // The legacy navigation pane entry replaces the one of the unregistered sync root.
    CPPUNIT_ASSERT(Utility::registryExistKeyTree(HKEY_CURRENT_USER,
                                                 L"Software\\Classes\\CLSID\\" + CommonUtility::s2ws(vfsConversionClsid)));
#endif
#endif
}

void TestAppServer::testConvertSyncAbortedWhenWipeFails() {
#if defined(KD_WINDOWS) || defined(KD_MACOS)
    const auto mockVfs = setUpVfsConversionSync(vfsOnMode());
    createVfsConversionItem(Str("dehydrated.txt"), true);
    mockVfs->setMockStatus(
            [](const SyncPath &, VfsStatus &) { return ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError); });

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::SystemError, ExitCause::FileAccessError), runSetSupportsVirtualFilesJob(false));

    // The conversion stops before the mode change: the sync must not be restarted as VFS_OFF with dehydrated placeholders left
    // on disk, as they would be uploaded as empty files.
    CPPUNIT_ASSERT_EQUAL(vfsOnMode(), selectVfsConversionSync().virtualFileMode());
    CPPUNIT_ASSERT(!_appPtr->syncPalMap[vfsConversionSyncDbId]->isRunning());
    {
        const std::scoped_lock lock(_appPtr->vfsMapMutex);
        CPPUNIT_ASSERT(_appPtr->vfsMap[vfsConversionSyncDbId] == mockVfs);
    }
    CPPUNIT_ASSERT(vfsConversionItemExistsOnDisk(Str("dehydrated.txt")));
    CPPUNIT_ASSERT(vfsConversionItemExistsInDb(Str("dehydrated.txt")));
#if defined(KD_WINDOWS)
    CPPUNIT_ASSERT(!Utility::registryExistKeyTree(HKEY_CURRENT_USER,
                                                  L"Software\\Classes\\CLSID\\" + CommonUtility::s2ws(vfsConversionClsid)));
#endif
#endif
}

void TestAppServer::testConvertSyncWithoutModeChange() {
    const auto mockVfs = setUpVfsConversionSync(VirtualFileMode::Off);
    createVfsConversionItem(Str("dehydrated.txt"), true);

    // Disabling the VFS of a sync already in VFS_OFF mode is a no-op.
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), runSetSupportsVirtualFilesJob(false));

    CPPUNIT_ASSERT_EQUAL(VirtualFileMode::Off, selectVfsConversionSync().virtualFileMode());
    CPPUNIT_ASSERT(!_appPtr->syncPalMap[vfsConversionSyncDbId]->isRunning());
    {
        const std::scoped_lock lock(_appPtr->vfsMapMutex);
        CPPUNIT_ASSERT(_appPtr->vfsMap[vfsConversionSyncDbId] == mockVfs);
    }
    CPPUNIT_ASSERT(vfsConversionItemExistsOnDisk(Str("dehydrated.txt")));
    CPPUNIT_ASSERT(vfsConversionItemExistsInDb(Str("dehydrated.txt")));
}

void TestAppServer::testCleanup() {
    CPPUNIT_ASSERT(_appPtr->_loadSyncsProgressTimer.isActive());
    CPPUNIT_ASSERT(_appPtr->_sendFilesNotificationsTimer.isActive());
    CPPUNIT_ASSERT(_appPtr->_restartSyncsTimer.isActive());

    _appPtr->cleanup();

    // Timers must be stopped, their slots access resources released by cleanup
    CPPUNIT_ASSERT(!_appPtr->_loadSyncsProgressTimer.isActive());
    CPPUNIT_ASSERT(!_appPtr->_sendFilesNotificationsTimer.isActive());
    CPPUNIT_ASSERT(!_appPtr->_restartSyncsTimer.isActive());

    delete _appPtr;
}

/**
 * Test:
 * - "driveA" has been moved from "accountA" to "accountB"
 */

ExitInfo mockLoadUserInfo([[maybe_unused]] User &user, bool &updated) {
    updated = false;
    return ExitCode::Ok;
}

const std::string accountNameA = "accountA";
const std::string accountNameB = "accountB";
const uint64_t accountIdA = 111;
const uint64_t accountIdB = 222;
ExitInfo mockLoadAccountInfo(Account &account, bool &updated) {
    const auto accountName = account.dbId() == 11 ? accountNameA : accountNameB;
    updated = account.name() == accountName;
    account.setName(accountName);
    return ExitCode::Ok;
}

ExitInfo mockLoadDriveInfo(const Drive &drive, const AccountId previousAccountId, AccountId &newAccountId, bool &updated,
                           bool &quotaUpdated) {
    if (drive.dbId() == 11 && previousAccountId == accountIdA) {
        newAccountId = accountIdB;
        updated = true;
    }
    quotaUpdated = false;
    return ExitCode::Ok;
}

void TestAppServer::testUpdateUserInfo() {
    _appPtr->setLoadUserInfoFunction(mockLoadUserInfo);
    _appPtr->setLoadAccountInfoFunction(mockLoadAccountInfo);
    _appPtr->setLoadDriveInfoFunction(mockLoadDriveInfo);

    // Insert user, account, drive & sync
    User userA(11, 111, "dummy", "userA", "userA@mail.com");
    (void) ParmsDb::instance()->insertUser(userA);

    Account accountA(11, accountIdA, userA.dbId(), accountNameA);
    (void) ParmsDb::instance()->insertAccount(accountA);

    Drive driveA(11, 111, accountA.dbId(), "driveA", 123, "#FF0000");
    (void) ParmsDb::instance()->insertDrive(driveA);

    _appPtr->updateUserInfo(userA);

    std::vector<Account> accounts;
    (void) ParmsDb::instance()->selectAllAccounts(accounts);
    bool foundAccountA = false;
    bool foundAccountB = false;
    uint64_t accountDbIdB = 0;
    for (const auto &account: accounts) {
        if (account.accountId() == accountIdA) foundAccountA = true;
        if (account.accountId() == accountIdB) {
            foundAccountB = true;
            accountDbIdB = static_cast<uint64_t>(account.dbId());
        }
    }
    CPPUNIT_ASSERT(!foundAccountA);
    CPPUNIT_ASSERT(foundAccountB);

    Drive drive;
    bool found = false;
    (void) ParmsDb::instance()->selectDrive(driveA.dbId(), drive, found);
    CPPUNIT_ASSERT(found);
    CPPUNIT_ASSERT(drive.accountDbId() != 11);
    CPPUNIT_ASSERT_EQUAL(accountDbIdB, static_cast<uint64_t>(drive.accountDbId()));
}

void TestAppServer::testResolveErrorsForNode() {
    const SyncDbId syncDbId = 1;
    const NodeId localId = "resolve_local_1";
    const NodeId remoteId = "resolve_remote_1";
    const SyncPath path = "dir/file.txt";

    // Resolvable: FileAccessError
    Error errAccess(syncDbId, localId, remoteId, NodeType::File, path, ConflictType::None, InconsistencyType::None,
                    CancelType::None, "", ExitCode::SystemError, ExitCause::FileAccessError);
    CPPUNIT_ASSERT(ParmsDb::instance()->insertError(errAccess));

    // Temporary blacklist errors are removed after the item is retried.
    Error errTmp(syncDbId, localId, remoteId, NodeType::File, path, ConflictType::None, InconsistencyType::None,
                 CancelType::TmpBlacklisted);
    CPPUNIT_ASSERT(ParmsDb::instance()->insertError(errTmp));

    // Canceled operations remain visible after the item is retried.
    Error errCanceled(syncDbId, localId, remoteId, NodeType::File, path, ConflictType::None, InconsistencyType::None,
                      CancelType::Edit);
    CPPUNIT_ASSERT(ParmsDb::instance()->insertError(errCanceled));

    // Non-cancellation errors are resolved when the file is synchronized.
    Error errChar(syncDbId, localId, remoteId, NodeType::File, path, ConflictType::None, InconsistencyType::ForbiddenChar);
    CPPUNIT_ASSERT(ParmsDb::instance()->insertError(errChar));

    // Non-resolvable: EditEdit conflict — must survive
    Error errConflict(syncDbId, localId, remoteId, NodeType::File, path, ConflictType::EditEdit, InconsistencyType::None);
    CPPUNIT_ASSERT(ParmsDb::instance()->insertError(errConflict));

    // Call the actual function under test
    SyncFileItem item;
    item.setLocalNodeId(localId);
    item.setRemoteNodeId(remoteId);
    item.setPath(path);
    _appPtr->resolveItemErrors(syncDbId, item);

    // Cancellation errors and conflicts remain; other errors are resolved.
    std::vector<Error> errorList;
    bool found = false;
    CPPUNIT_ASSERT(ParmsDb::instance()->selectErrorByNodeInfo(syncDbId, localId, remoteId, std::nullopt, std::nullopt, errorList,
                                                              found));
    CPPUNIT_ASSERT(found);
    CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(2), errorList.size());
    const auto containsError = [&errorList](const Error &error) {
        return std::any_of(errorList.begin(), errorList.end(),
                           [&error](const Error &entry) { return entry.dbId() == error.dbId(); });
    };
    CPPUNIT_ASSERT(!containsError(errAccess));
    CPPUNIT_ASSERT(!containsError(errTmp));
    CPPUNIT_ASSERT(containsError(errCanceled));
    CPPUNIT_ASSERT(!containsError(errChar));
    CPPUNIT_ASSERT(containsError(errConflict));
}

void TestAppServer::testManageInvalidTokenErrorForUser() {
    const UserDbId userDbId = 1;

    User user;
    bool found = false;
    CPPUNIT_ASSERT(ParmsDb::instance()->selectUser(userDbId, user, found) && found);
    const auto keychainKey = user.keychainKey();
    CPPUNIT_ASSERT(!keychainKey.empty());

    // The token is found invalid outside of any sync (e.g. while listing the available drives): only the user is known
    _appPtr->manageInvalidTokenError(userDbId);

    // The user is disconnected: their keychain key is cleared
    CPPUNIT_ASSERT(ParmsDb::instance()->selectUser(userDbId, user, found) && found);
    CPPUNIT_ASSERT(user.keychainKey().empty());

    // Restore the user's token for the following tests
    user.setKeychainKey(keychainKey);
    CPPUNIT_ASSERT(ParmsDb::instance()->updateUser(user, found) && found);
}

void TestAppServer::testDriveAccessErrorWithInvalidToken() {
    const UserDbId userDbId = 1;
    const SyncDbId syncDbId = 1;

    User user;
    bool found = false;
    CPPUNIT_ASSERT(ParmsDb::instance()->selectUser(userDbId, user, found) && found);
    const auto keychainKey = user.keychainKey();

    // The user lost access to the drive but the token is valid: the error is kept
    {
        _appPtr->setLoadUserInfoFunction([](User &, bool &updated) -> ExitInfo {
            updated = false;
            return ExitCode::Ok;
        });
        _appPtr->addError(Error(syncDbId, "RFSO", ExitCode::BackError, ExitCause::DriveAccessError));
        CPPUNIT_ASSERT(waitForTokenCheck(userDbId));

        std::vector<Error> errorList;
        CPPUNIT_ASSERT(ParmsDb::instance()->selectAllErrors(ErrorLevel::SyncPal, syncDbId, INT_MAX, errorList));
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), errorList.size());
        CPPUNIT_ASSERT_EQUAL(ExitCause::DriveAccessError, errorList[0].exitCause());

        CPPUNIT_ASSERT(ParmsDb::instance()->selectUser(userDbId, user, found) && found);
        CPPUNIT_ASSERT_EQUAL(keychainKey, user.keychainKey());
        CPPUNIT_ASSERT(ParmsDb::instance()->deleteErrors(ErrorLevel::SyncPal));
    }

    // The token is revoked but still cached: the asynchronous check disconnects the user. The DriveAccessError is kept, it is
    // cleared when the syncs restart after the user logs in again.
    {
        _appPtr->setLoadUserInfoFunction([](User &, bool &updated) -> ExitInfo {
            updated = false;
            return ExitCode::InvalidToken;
        });
        _appPtr->addError(Error(syncDbId, "RFSO", ExitCode::BackError, ExitCause::DriveAccessError));
        CPPUNIT_ASSERT(waitForTokenCheck(userDbId));

        CPPUNIT_ASSERT(ParmsDb::instance()->selectUser(userDbId, user, found) && found);
        CPPUNIT_ASSERT(user.keychainKey().empty());

        std::vector<Error> errorList;
        CPPUNIT_ASSERT(ParmsDb::instance()->selectAllErrors(ErrorLevel::SyncPal, syncDbId, INT_MAX, errorList));
        CPPUNIT_ASSERT_EQUAL(static_cast<size_t>(1), errorList.size());
        CPPUNIT_ASSERT_EQUAL(ExitCause::DriveAccessError, errorList[0].exitCause());
        CPPUNIT_ASSERT(ParmsDb::instance()->deleteErrors(ErrorLevel::SyncPal));
    }

    // Restore the user's token for the following tests
    user.setKeychainKey(keychainKey);
    CPPUNIT_ASSERT(ParmsDb::instance()->updateUser(user, found) && found);
}

void TestAppServer::testProxyConfigUpdate() {
    // Set proxy configuration without authentication
    {
        const ProxyConfig proxyConfigTest(ProxyType::HTTP, "proxy.example.com", 8080, false);

        auto newParameters = ParametersCache::instance()->parameters();
        newParameters.setProxyConfig(proxyConfigTest);

        CPPUNIT_ASSERT(_appPtr->updateParametersAndPropagateChanges(newParameters));

        ServerParameters parametersFromDb;
        auto found = false;
        CPPUNIT_ASSERT(ParmsDb::instance()->selectParameters(parametersFromDb, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.hostName(), parametersFromDb.proxyConfig().hostName());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.port(), parametersFromDb.proxyConfig().port());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.needsAuth(), parametersFromDb.proxyConfig().needsAuth());
        CPPUNIT_ASSERT(parametersFromDb.proxyConfig().user().empty());
        CPPUNIT_ASSERT(parametersFromDb.proxyConfig().pwd().empty());
        CPPUNIT_ASSERT(parametersFromDb.proxyConfig().keychainKey().empty());
    }

    // Modify the configuration to require authentication
    {
        const ProxyConfig proxyConfigTest(ProxyType::HTTP, "proxy.example.com", 8080, true, "user", "password");

        ServerParameters newParameters = ParametersCache::instance()->parameters();
        newParameters.setProxyConfig(proxyConfigTest);

        CPPUNIT_ASSERT(_appPtr->updateParametersAndPropagateChanges(newParameters));

        ServerParameters parametersFromDb;
        auto found = false;
        CPPUNIT_ASSERT(ParmsDb::instance()->selectParameters(parametersFromDb, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.hostName(), parametersFromDb.proxyConfig().hostName());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.port(), parametersFromDb.proxyConfig().port());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.needsAuth(), parametersFromDb.proxyConfig().needsAuth());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.user(), parametersFromDb.proxyConfig().user());
        CPPUNIT_ASSERT(!parametersFromDb.proxyConfig().keychainKey().empty()); // Keychain key should be set

        std::string pwdFromKeychain;
        CPPUNIT_ASSERT(
                KeyChainManager::instance()->readData(parametersFromDb.proxyConfig().keychainKey(), pwdFromKeychain, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.pwd(), pwdFromKeychain); // Password retrieved from keychain should match
    }

    // Keep the authentication required but change the password
    std::string previousKeychainKey;
    {
        const ProxyConfig proxyConfigTest(ProxyType::HTTP, "proxy.example.com", 8080, true, "user", "newpassword");

        ServerParameters newParameters = ParametersCache::instance()->parameters();
        newParameters.setProxyConfig(proxyConfigTest);

        CPPUNIT_ASSERT(_appPtr->updateParametersAndPropagateChanges(newParameters));

        ServerParameters parametersFromDb;
        auto found = false;
        CPPUNIT_ASSERT(ParmsDb::instance()->selectParameters(parametersFromDb, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.hostName(), parametersFromDb.proxyConfig().hostName());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.port(), parametersFromDb.proxyConfig().port());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.needsAuth(), parametersFromDb.proxyConfig().needsAuth());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.user(), parametersFromDb.proxyConfig().user());
        CPPUNIT_ASSERT(!parametersFromDb.proxyConfig().keychainKey().empty()); // Keychain key should be set

        std::string pwdFromKeychain;
        CPPUNIT_ASSERT(
                KeyChainManager::instance()->readData(parametersFromDb.proxyConfig().keychainKey(), pwdFromKeychain, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.pwd(), pwdFromKeychain); // Password retrieved from keychain should match
        previousKeychainKey = parametersFromDb.proxyConfig().keychainKey();
    }

    // Disable authentication again
    {
        const ProxyConfig proxyConfigTest(ProxyType::HTTP, "proxy.example.com", 8080, false);

        ServerParameters newParameters = ParametersCache::instance()->parameters();
        newParameters.setProxyConfig(proxyConfigTest);

        CPPUNIT_ASSERT(_appPtr->updateParametersAndPropagateChanges(newParameters));

        ServerParameters parametersFromDb;
        auto found = false;
        CPPUNIT_ASSERT(ParmsDb::instance()->selectParameters(parametersFromDb, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.hostName(), parametersFromDb.proxyConfig().hostName());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.port(), parametersFromDb.proxyConfig().port());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.needsAuth(), parametersFromDb.proxyConfig().needsAuth());
        CPPUNIT_ASSERT(parametersFromDb.proxyConfig().user().empty());
        CPPUNIT_ASSERT(parametersFromDb.proxyConfig().keychainKey().empty()); // Keychain key should be cleared

        std::string pwdFromKeychain;
        CPPUNIT_ASSERT(KeyChainManager::instance()->readData(previousKeychainKey, pwdFromKeychain, found));
        CPPUNIT_ASSERT(!found);
        CPPUNIT_ASSERT(pwdFromKeychain.empty());
    }

    // Disable proxy
    {
        const ProxyConfig proxyConfigTest(ProxyType::None, "", 0, false);

        ServerParameters newParameters = ParametersCache::instance()->parameters();
        newParameters.setProxyConfig(proxyConfigTest);

        CPPUNIT_ASSERT(_appPtr->updateParametersAndPropagateChanges(newParameters));

        ServerParameters parametersFromDb;
        auto found = false;
        CPPUNIT_ASSERT(ParmsDb::instance()->selectParameters(parametersFromDb, found));
        CPPUNIT_ASSERT(found);
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.type(), parametersFromDb.proxyConfig().type());
        CPPUNIT_ASSERT(parametersFromDb.proxyConfig().hostName().empty());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.port(), parametersFromDb.proxyConfig().port());
        CPPUNIT_ASSERT_EQUAL(proxyConfigTest.needsAuth(), parametersFromDb.proxyConfig().needsAuth());
        CPPUNIT_ASSERT(parametersFromDb.proxyConfig().user().empty());
        CPPUNIT_ASSERT(parametersFromDb.proxyConfig().keychainKey().empty()); // Keychain key should be cleared
    }
}

bool TestAppServer::waitForSyncStatus(const int syncDbId, const SyncStatus targetStatus) const {
    auto count = 0;
    while (count++ < 100) {
        if (const auto status = _appPtr->syncPalMap[syncDbId]->status(); status == targetStatus) return true;
        Utility::msleep(100);
    }
    return false;
}

bool TestAppServer::waitForTokenCheck(const UserDbId userDbId) const {
    auto count = 0;
    while (count++ < 100) {
        {
            const std::scoped_lock lock(_appPtr->_tokenCheckMutex);
            if (!_appPtr->_tokenCheckInProgress.contains(userDbId)) return true;
        }
        Utility::msleep(100);
    }
    return false;
}

bool TestAppServer::syncIsActive(const int syncDbId) const {
    const auto status = _appPtr->syncPalMap[syncDbId]->status();
    return status == SyncStatus::Starting || status == SyncStatus::Running || status == SyncStatus::Idle;
}

std::shared_ptr<MockVfs<VfsOff>> TestAppServer::setUpVfsConversionSync(const VirtualFileMode mode) {
    _vfsConversionSyncCreated = true;

    const std::string keychainKey("vfs_conversion_key");
    ApiToken apiToken;
    apiToken.setAccessToken("dummy_access_token");
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    const User user(vfsConversionUserDbId, 424242, keychainKey);
    CPPUNIT_ASSERT(ParmsDb::instance()->insertUser(user));
    const Account account(vfsConversionAccountDbId, 434343, user.dbId(), "vfs_conversion_account");
    CPPUNIT_ASSERT(ParmsDb::instance()->insertAccount(account));
    const Drive drive(vfsConversionDriveDbId, 444444, account.dbId());
    CPPUNIT_ASSERT(ParmsDb::instance()->insertDrive(drive));

    _vfsConversionSyncPath = _localTempDir.path() / "vfs_conversion_sync";
    (void) std::filesystem::create_directories(_vfsConversionSyncPath);

    Sync sync(vfsConversionSyncDbId, drive.dbId(), _vfsConversionSyncPath, "", "/vfs_conversion");
    sync.setVirtualFileMode(mode);
    sync.setVfsRegisteredAt(testhelpers::defaultTime);
#if defined(KD_WINDOWS)
    sync.setNavigationPaneClsid(vfsConversionClsid);
#endif
    CPPUNIT_ASSERT(ParmsDb::instance()->insertSync(sync));

    // The VFS plugin of the sync is a mock simulating the VFS status of the items according to their name prefix.
    auto mockVfs = std::make_shared<MockVfs<VfsOff>>(VfsSetupParams(Log::instance()->getLogger()));
    mockVfs->setMockStatus([](const SyncPath &path, VfsStatus &vfsStatus) {
        const SyncName name = path.filename().native();
        vfsStatus.isPlaceholder = name.starts_with(Str("dehydrated")) || name.starts_with(Str("hydrated"));
        vfsStatus.isHydrated = name.starts_with(Str("hydrated"));
        return ExitInfo(ExitCode::Ok);
    });
    {
        const std::scoped_lock lock(_appPtr->vfsMapMutex);
        _appPtr->vfsMap[vfsConversionSyncDbId] = mockVfs;
    }

    CPPUNIT_ASSERT(_appPtr->initSyncPal(sync, NodeSet(), /*start*/ false));

    return mockVfs;
}

void TestAppServer::tearDownVfsConversionSync() {
    _vfsConversionSyncCreated = false;

    if (_appPtr->syncPalMap.contains(vfsConversionSyncDbId)) {
        (void) _appPtr->stopSyncTask(vfsConversionSyncDbId, SyncPal::DbBehaviorAfterStop::Remove);
    }
    {
        const std::scoped_lock lock(_appPtr->vfsMapMutex);
        (void) _appPtr->vfsMap.erase(vfsConversionSyncDbId);
    }
    // The restarted sync can trigger a check of the dummy token.
    (void) waitForTokenCheck(vfsConversionUserDbId);

    bool found = false;
    (void) ParmsDb::instance()->deleteSync(vfsConversionSyncDbId, found);
    (void) ParmsDb::instance()->deleteDrive(vfsConversionDriveDbId, found);
    (void) ParmsDb::instance()->deleteAccount(vfsConversionAccountDbId, found);
    (void) ParmsDb::instance()->deleteUser(vfsConversionUserDbId, found);

    std::error_code ec;
    (void) std::filesystem::remove_all(_vfsConversionSyncPath, ec);

#if defined(KD_WINDOWS)
    Utility::removeLegacySyncRootKeys(CommonUtility::s2ws(vfsConversionClsid));
#endif
}

void TestAppServer::createVfsConversionItem(const SyncName &name, const bool onDisk, const NodeId &localNodeId) {
    NodeId nodeId = localNodeId;
    if (onDisk) {
        const SyncPath path = _vfsConversionSyncPath / name;
        testhelpers::generateOrEditTestFile(path);
        CPPUNIT_ASSERT(IoHelper::getNodeId(path, nodeId));
    }

    const auto syncDb = _appPtr->syncPalMap[vfsConversionSyncDbId]->syncDb();
    const DbNode dbNode(syncDb->rootNode().nodeId(), name, name, nodeId, "remote_" + nodeId, testhelpers::defaultTime,
                        testhelpers::defaultTime, testhelpers::defaultTime, NodeType::File, testhelpers::defaultFileSize);
    CPPUNIT_ASSERT(syncDb->insertNode(dbNode));
}

bool TestAppServer::vfsConversionItemExistsOnDisk(const SyncName &name) const {
    std::error_code ec;
    return std::filesystem::exists(_vfsConversionSyncPath / name, ec);
}

bool TestAppServer::vfsConversionItemExistsInDb(const SyncName &name) const {
    DbNodeId dbId = 0;
    bool found = false;
    CPPUNIT_ASSERT(_appPtr->syncPalMap[vfsConversionSyncDbId]->syncDb()->dbId(ReplicaSide::Local, SyncPath(name), dbId, found));
    return found;
}

ExitInfo TestAppServer::runSetSupportsVirtualFilesJob(const bool value) const {
    // Run the job as if it had been requested by the GUI.
    Poco::DynamicStruct inParams;
    inParams["syncDbId"] = static_cast<int32_t>(vfsConversionSyncDbId);
    inParams["value"] = value;
    const auto job = std::make_shared<SyncSetSupportsVirtualFilesJob>(AppServer::commManager(), 1, inParams, nullptr);
    if (const auto exitInfo = job->deserializeInputParms(); !exitInfo) return exitInfo;

    return job->process();
}

Sync TestAppServer::selectVfsConversionSync() const {
    Sync sync;
    bool found = false;
    CPPUNIT_ASSERT(ParmsDb::instance()->selectSync(vfsConversionSyncDbId, sync, found) && found);
    return sync;
}

std::filesystem::path MockAppServer::makeDbName() {
    return _parmsDbPath;
}

std::shared_ptr<ParmsDb> MockAppServer::initParmsDB(const std::filesystem::path &dbPath, const std::string &version) {
    return ParmsDb::instance(dbPath, version, false, true);
}

void MockAppServer::cleanup() {
    AppServer::cleanup();

    // Reset static variables
    AppServer::reset();
    SyncJobManagerSingleton::clear();
    ParmsDb::reset();
    ParametersCache::reset();
}

} // namespace KDC
