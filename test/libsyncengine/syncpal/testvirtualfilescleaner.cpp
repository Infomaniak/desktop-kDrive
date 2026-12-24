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

#include "testvirtualfilescleaner.h"

#include "db/syncdb.h"
#include "requests/exclusiontemplatecache.h"

#include "libcommonserver/io/iohelper.h"
#include "libcommonserver/keychainmanager/keychainmanager.h"
#include "libparms/db/parmsdb.h"

#include "mocks/libcommonserver/db/mockdb.h"
#include "mocks/mockkeychainstorage.h"
#include "test_utility/testhelpers.h"

#include <set>

#if defined(KD_WINDOWS)
#include <Windows.h>
#endif

namespace KDC {

namespace {
constexpr UserId userId = 12321;
constexpr AccountId accountId = 23432;
constexpr DriveId driveId = 34543;
constexpr DriveDbId driveDbId = 1;
} // namespace

void TestVirtualFilesCleaner::setUp() {
    TestBase::start();

    const std::string keychainKey("test_virtual_files_cleaner_key");
    (void) KeyChainManager::instance(std::make_shared<MockKeyChainStorage>());
    ApiToken apiToken;
    apiToken.setAccessToken("dummy_access_token");
    (void) KeyChainManager::instance()->writeData(keychainKey, apiToken.reconstructJsonString());

    (void) ParmsDb::instance(_parmsDbTempDir.path() / MockDb::makeDbMockFileName(), KDRIVE_VERSION_STRING, true, true);

    const User user(1, userId, keychainKey);
    (void) ParmsDb::instance()->insertUser(user);
    const Account account(1, accountId, user.dbId(), "account1");
    (void) ParmsDb::instance()->insertAccount(account);
    const Drive drive(driveDbId, driveId, account.dbId(), std::string(), 0, std::string());
    (void) ParmsDb::instance()->insertDrive(drive);

    _syncRoot = _localTempDir.path() / "sync";
    CPPUNIT_ASSERT(std::filesystem::create_directory(_syncRoot));

    _sync = Sync(1, drive.dbId(), _syncRoot, "", "/");
    _sync.setDbPath(MockDb::makeDbName(userId, accountId, driveId, _sync.dbId()));
    (void) ParmsDb::instance()->insertSync(_sync);

    _mockVfs = std::make_shared<MockVfs<VfsOff>>(VfsSetupParams(Log::instance()->getLogger()));
    _syncPal = std::make_shared<SyncPal>(_mockVfs, _sync.dbId(), KDRIVE_VERSION_STRING);
    _syncPal->setLocalPath(_syncRoot);
    _syncPal->createSharedObjects();
    _syncPal->createWorkers(std::chrono::seconds(0));
    _syncPal->syncDb()->setAutoDelete(true);
}

void TestVirtualFilesCleaner::tearDown() {
    if (_syncPal && _syncPal->syncDb()) {
        _syncPal->syncDb()->close();
    }
    _syncPal.reset();
    ParmsDb::instance()->close();
    ParmsDb::reset();
    TestBase::stop();
}

SyncPath TestVirtualFilesCleaner::createItem(const SyncPath &relativePath, const NodeType type, const bool inDb) {
    const SyncPath absolutePath = _syncRoot / relativePath;
    if (type == NodeType::Directory) {
        CPPUNIT_ASSERT(std::filesystem::create_directory(absolutePath));
    } else {
        testhelpers::generateOrEditTestFile(absolutePath);
    }

    if (!inDb) return absolutePath;

    NodeId localNodeId;
    CPPUNIT_ASSERT(IoHelper::getNodeId(absolutePath, localNodeId));

    std::optional<DbNodeId> parentDbId = _syncPal->syncDb()->rootNode().nodeId();
    if (relativePath.has_parent_path()) {
        DbNodeId dbId = 0;
        bool found = false;
        CPPUNIT_ASSERT(_syncPal->syncDb()->dbId(ReplicaSide::Local, relativePath.parent_path(), dbId, found) && found);
        parentDbId = dbId;
    }

    const auto size = type == NodeType::Directory ? testhelpers::defaultDirSize : testhelpers::defaultFileSize;
    const DbNode dbNode(parentDbId, relativePath.filename().native(), relativePath.filename().native(), localNodeId,
                        "remote_" + localNodeId, testhelpers::defaultTime, testhelpers::defaultTime, testhelpers::defaultTime,
                        type, size);
    CPPUNIT_ASSERT(_syncPal->syncDb()->insertNode(dbNode));

    return absolutePath;
}

bool TestVirtualFilesCleaner::existsOnDisk(const SyncPath &relativePath) const {
    std::error_code ec;
    return std::filesystem::exists(_syncRoot / relativePath, ec);
}

bool TestVirtualFilesCleaner::existsInDb(const SyncPath &relativePath) const {
    DbNodeId dbId = 0;
    bool found = false;
    CPPUNIT_ASSERT(_syncPal->syncDb()->dbId(ReplicaSide::Local, relativePath, dbId, found));
    return found;
}

void TestVirtualFilesCleaner::mockVfsStatusFromName() const {
    _mockVfs->setMockStatus([](const SyncPath &path, VfsStatus &vfsStatus) {
        const SyncName name = path.filename().native();
        vfsStatus.isPlaceholder = name.starts_with(Str("dehydrated")) || name.starts_with(Str("hydrated"));
        vfsStatus.isHydrated = name.starts_with(Str("hydrated"));
        return ExitInfo(ExitCode::Ok);
    });
}

void TestVirtualFilesCleaner::setSyncVfsMode(const VirtualFileMode mode) const {
    Sync sync = _sync;
    sync.setVirtualFileMode(mode);
    bool found = false;
    CPPUNIT_ASSERT(ParmsDb::instance()->updateSync(sync, found) && found);
}

void TestVirtualFilesCleaner::testWipeRemovesDehydratedPlaceholders() {
    (void) createItem("dir", NodeType::Directory);
    (void) createItem("dehydrated_root.txt", NodeType::File);
    (void) createItem(SyncPath("dir") / "dehydrated_nested.txt", NodeType::File);
    (void) createItem(SyncPath("dir") / "sub", NodeType::Directory);
    (void) createItem(SyncPath("dir") / "sub" / "dehydrated_deep.txt", NodeType::File);
    mockVfsStatusFromName();

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), _syncPal->wipeVirtualFiles());

    // Once converted to VFS_OFF, the content of a dehydrated placeholder is not available locally: it must be removed from
    // the file system and from the DB so that it is downloaded again instead of being uploaded as an empty file.
    for (const SyncPath &path: {SyncPath("dehydrated_root.txt"), SyncPath("dir") / "dehydrated_nested.txt",
                                SyncPath("dir") / "sub" / "dehydrated_deep.txt"}) {
        CPPUNIT_ASSERT_MESSAGE(path.string(), !existsOnDisk(path));
        CPPUNIT_ASSERT_MESSAGE(path.string(), !existsInDb(path));
    }
}

void TestVirtualFilesCleaner::testWipeKeepsHydratedPlaceholdersAndRegularFiles() {
    (void) createItem("dir", NodeType::Directory);
    (void) createItem("hydrated.txt", NodeType::File);
    (void) createItem("regular.txt", NodeType::File);
    (void) createItem(SyncPath("dir") / "hydrated_nested.txt", NodeType::File);
    (void) createItem(SyncPath("dir") / "regular_nested.txt", NodeType::File);
    mockVfsStatusFromName();

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), _syncPal->wipeVirtualFiles());

    for (const SyncPath &path: {SyncPath("dir"), SyncPath("hydrated.txt"), SyncPath("regular.txt"),
                                SyncPath("dir") / "hydrated_nested.txt", SyncPath("dir") / "regular_nested.txt"}) {
        CPPUNIT_ASSERT_MESSAGE(path.string(), existsOnDisk(path));
        CPPUNIT_ASSERT_MESSAGE(path.string(), existsInDb(path));
    }
}

void TestVirtualFilesCleaner::testWipeKeepsDirectories() {
    // A directory is kept even if it is reported as a dehydrated placeholder, but its content is still processed.
    (void) createItem("dehydrated_dir", NodeType::Directory);
    (void) createItem(SyncPath("dehydrated_dir") / "dehydrated_file.txt", NodeType::File);
    (void) createItem(SyncPath("dehydrated_dir") / "regular.txt", NodeType::File);
    mockVfsStatusFromName();

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), _syncPal->wipeVirtualFiles());

    CPPUNIT_ASSERT(existsOnDisk("dehydrated_dir"));
    CPPUNIT_ASSERT(existsInDb("dehydrated_dir"));
    CPPUNIT_ASSERT(!existsOnDisk(SyncPath("dehydrated_dir") / "dehydrated_file.txt"));
    CPPUNIT_ASSERT(!existsInDb(SyncPath("dehydrated_dir") / "dehydrated_file.txt"));
    CPPUNIT_ASSERT(existsOnDisk(SyncPath("dehydrated_dir") / "regular.txt"));
    CPPUNIT_ASSERT(existsInDb(SyncPath("dehydrated_dir") / "regular.txt"));
}

void TestVirtualFilesCleaner::testWipeRemovesUntrackedDehydratedPlaceholders() {
    // A dehydrated placeholder unknown to the DB (e.g. left over by a previous sync) is removed as well.
    (void) createItem("dehydrated_untracked.txt", NodeType::File, false);
    mockVfsStatusFromName();

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), _syncPal->wipeVirtualFiles());
    CPPUNIT_ASSERT(!existsOnDisk("dehydrated_untracked.txt"));
}

void TestVirtualFilesCleaner::testWipeSkipsExcludedItems() {
    const auto initialTemplates = ExclusionTemplateCache::instance()->exclusionTemplates(false);
    auto templates = initialTemplates;
    (void) templates.emplace_back("*.excluded");
    (void) templates.emplace_back("excluded_dir");
    (void) ExclusionTemplateCache::instance()->update(false, templates);

    (void) createItem("dehydrated_file.excluded", NodeType::File);
    (void) createItem("excluded_dir", NodeType::Directory);
    (void) createItem(SyncPath("excluded_dir") / "dehydrated_inside.txt", NodeType::File);
    (void) createItem("dehydrated_synced.txt", NodeType::File);
    mockVfsStatusFromName();

    const auto exitInfo = _syncPal->wipeVirtualFiles();
    (void) ExclusionTemplateCache::instance()->update(false, initialTemplates);

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), exitInfo);
    CPPUNIT_ASSERT(existsOnDisk("dehydrated_file.excluded"));
    CPPUNIT_ASSERT(existsOnDisk(SyncPath("excluded_dir") / "dehydrated_inside.txt"));
    CPPUNIT_ASSERT(!existsOnDisk("dehydrated_synced.txt"));
}

void TestVirtualFilesCleaner::testWipeClearsFileAttributes() {
    (void) createItem("dir", NodeType::Directory);
    (void) createItem("regular.txt", NodeType::File);
    (void) createItem(SyncPath("dir") / "hydrated.txt", NodeType::File);
    mockVfsStatusFromName();

    std::set<SyncPath> clearedPaths;
    _mockVfs->setMockClearFileAttributes([&clearedPaths](const SyncPath &path) { (void) clearedPaths.insert(path); });

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), _syncPal->wipeVirtualFiles());

    // The VFS metadata must not survive the conversion on the items kept on disk.
    CPPUNIT_ASSERT(clearedPaths.contains(_syncRoot));
    CPPUNIT_ASSERT(clearedPaths.contains(_syncRoot / "dir"));
    CPPUNIT_ASSERT(clearedPaths.contains(_syncRoot / "regular.txt"));
    CPPUNIT_ASSERT(clearedPaths.contains(_syncRoot / "dir" / "hydrated.txt"));
}

void TestVirtualFilesCleaner::testWipeIsIdempotent() {
    // A conversion can be retried after a failure: wiping an already wiped folder must succeed and keep it unchanged.
    (void) createItem("dir", NodeType::Directory);
    (void) createItem("regular.txt", NodeType::File);
    (void) createItem(SyncPath("dir") / "dehydrated.txt", NodeType::File);
    mockVfsStatusFromName();

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), _syncPal->wipeVirtualFiles());
    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::Ok), _syncPal->wipeVirtualFiles());

    CPPUNIT_ASSERT(existsOnDisk("dir") && existsInDb("dir"));
    CPPUNIT_ASSERT(existsOnDisk("regular.txt") && existsInDb("regular.txt"));
    CPPUNIT_ASSERT(!existsOnDisk(SyncPath("dir") / "dehydrated.txt"));
}

void TestVirtualFilesCleaner::testWipePropagatesVfsStatusError() {
    // If the status of an item cannot be read, the conversion must fail with the exact error instead of silently leaving
    // dehydrated placeholders behind.
    (void) createItem("dehydrated.txt", NodeType::File);
    const ExitInfo statusError(ExitCode::SystemError, ExitCause::FileAccessError);
    _mockVfs->setMockStatus(
            [&statusError]([[maybe_unused]] const SyncPath &path, [[maybe_unused]] VfsStatus &vfsStatus) { return statusError; });

    CPPUNIT_ASSERT_EQUAL(statusError, _syncPal->wipeVirtualFiles());
    CPPUNIT_ASSERT(existsOnDisk("dehydrated.txt"));
    CPPUNIT_ASSERT(existsInDb("dehydrated.txt"));
}

void TestVirtualFilesCleaner::testWipeWithoutVfs() {
    (void) createItem("dehydrated.txt", NodeType::File);
    _syncPal->setVfs(nullptr);

    CPPUNIT_ASSERT_EQUAL(ExitInfo(ExitCode::LogicError), _syncPal->wipeVirtualFiles());
    CPPUNIT_ASSERT(existsOnDisk("dehydrated.txt"));
}

void TestVirtualFilesCleaner::testWipeMissingSyncRoot() {
    _syncPal->setLocalPath(_localTempDir.path() / "missing");
    mockVfsStatusFromName();

    const auto exitInfo = _syncPal->wipeVirtualFiles();
    CPPUNIT_ASSERT(!exitInfo);
    CPPUNIT_ASSERT_EQUAL(ExitCode::SystemError, exitInfo.code());
}

void TestVirtualFilesCleaner::testRevertLocalDeletesOfRemovedPlaceholders() {
    // On Windows, unregistering the sync root removes dehydrated placeholders from the disk. These local deletions must be
    // reverted in the DB, otherwise the next sync would propagate them as deletions on the server.
    setSyncVfsMode(VirtualFileMode::Win);
    (void) createItem("dir", NodeType::Directory);
    (void) createItem("kept.txt", NodeType::File);
    const auto removedPath = createItem("removed_by_unregistration.txt", NodeType::File);
    const auto removedNestedPath = createItem(SyncPath("dir") / "removed_nested.txt", NodeType::File);
    CPPUNIT_ASSERT(std::filesystem::remove(removedPath));
    CPPUNIT_ASSERT(std::filesystem::remove(removedNestedPath));

    CPPUNIT_ASSERT(_syncPal->syncDb()->revertAllLocalDeletes());

    CPPUNIT_ASSERT(existsInDb("dir"));
    CPPUNIT_ASSERT(existsInDb("kept.txt"));
    CPPUNIT_ASSERT(!existsInDb("removed_by_unregistration.txt"));
    CPPUNIT_ASSERT(!existsInDb(SyncPath("dir") / "removed_nested.txt"));
}

void TestVirtualFilesCleaner::testRevertLocalDeletesIgnoredWhenNotWinVfs() {
    // Outside of the Windows VFS mode, a missing file is a genuine local deletion that must be propagated.
    setSyncVfsMode(VirtualFileMode::Off);
    const auto removedPath = createItem("deleted_by_user.txt", NodeType::File);
    CPPUNIT_ASSERT(std::filesystem::remove(removedPath));

    CPPUNIT_ASSERT(_syncPal->syncDb()->revertAllLocalDeletes());
    CPPUNIT_ASSERT(existsInDb("deleted_by_user.txt"));
}

void TestVirtualFilesCleaner::testWipeOldPlaceholders() {
#if defined(KD_MACOS) || defined(KD_WINDOWS)
    // Dehydrated placeholders left over by a previous sync are removed from the disk, without any call to the VFS.
    (void) createItem("dir", NodeType::Directory, false);
    const auto dehydratedPath = createItem("dehydrated.txt", NodeType::File, false);
    const auto nestedDehydratedPath = createItem(SyncPath("dir") / "dehydrated_nested.txt", NodeType::File, false);
    const auto hydratedPath = createItem("hydrated.txt", NodeType::File, false);
    (void) createItem("regular.txt", NodeType::File, false);

    IoError ioError = IoError::Unknown;
    CPPUNIT_ASSERT(testhelpers::setDehydratedPlaceholderStatus(dehydratedPath, ioError) && ioError == IoError::Success);
    CPPUNIT_ASSERT(testhelpers::setDehydratedPlaceholderStatus(nestedDehydratedPath, ioError) && ioError == IoError::Success);
    CPPUNIT_ASSERT(testhelpers::setHydratedPlaceholderStatus(hydratedPath, ioError) && ioError == IoError::Success);

    CPPUNIT_ASSERT(_syncPal->wipeOldPlaceholders());

    CPPUNIT_ASSERT(!existsOnDisk("dehydrated.txt"));
    CPPUNIT_ASSERT(!existsOnDisk(SyncPath("dir") / "dehydrated_nested.txt"));
    CPPUNIT_ASSERT(existsOnDisk("dir"));
    CPPUNIT_ASSERT(existsOnDisk("hydrated.txt"));
    CPPUNIT_ASSERT(existsOnDisk("regular.txt"));
#endif
}

void TestVirtualFilesCleaner::testWipeOldPlaceholdersIsBestEffort() {
#if defined(KD_WINDOWS)
    // A placeholder that cannot be removed must not prevent the removal of the other ones, and the failure is reported.
    const auto lockedPath = createItem("dehydrated_locked.txt", NodeType::File, false);
    const auto otherPath = createItem("dehydrated_other.txt", NodeType::File, false);

    IoError ioError = IoError::Unknown;
    CPPUNIT_ASSERT(testhelpers::setDehydratedPlaceholderStatus(lockedPath, ioError) && ioError == IoError::Success);
    CPPUNIT_ASSERT(testhelpers::setDehydratedPlaceholderStatus(otherPath, ioError) && ioError == IoError::Success);

    // Open the file without sharing the delete access so that it cannot be removed.
    const HANDLE lockHandle = CreateFileW(lockedPath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                          FILE_ATTRIBUTE_NORMAL, nullptr);
    CPPUNIT_ASSERT(lockHandle != INVALID_HANDLE_VALUE);

    const bool success = _syncPal->wipeOldPlaceholders();
    (void) CloseHandle(lockHandle);

    CPPUNIT_ASSERT(!success);
    CPPUNIT_ASSERT(existsOnDisk("dehydrated_locked.txt"));
    CPPUNIT_ASSERT(!existsOnDisk("dehydrated_other.txt"));
#endif
}

} // namespace KDC
