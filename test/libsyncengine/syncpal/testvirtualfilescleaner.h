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
#include "test_utility/localtemporarydirectory.h"

#include "syncpal/syncpal.h"
#include "mocks/libsyncengine/vfs/mockvfs.h"

namespace KDC {

// Covers the clean-up steps of a sync conversion from VFS_ON to VFS_OFF: removal of the dehydrated placeholders from the
// file system and from the sync DB, and revert of the local deletions caused by the unregistration of the sync root.
class TestVirtualFilesCleaner : public CppUnit::TestFixture, public TestBase {
        CPPUNIT_TEST_SUITE(TestVirtualFilesCleaner);
        CPPUNIT_TEST(testWipeRemovesDehydratedPlaceholders);
        CPPUNIT_TEST(testWipeKeepsHydratedPlaceholdersAndRegularFiles);
        CPPUNIT_TEST(testWipeKeepsDirectories);
        CPPUNIT_TEST(testWipeRemovesUntrackedDehydratedPlaceholders);
        CPPUNIT_TEST(testWipeSkipsExcludedItems);
        CPPUNIT_TEST(testWipeClearsFileAttributes);
        CPPUNIT_TEST(testWipeIsIdempotent);
        CPPUNIT_TEST(testWipePropagatesVfsStatusError);
        CPPUNIT_TEST(testWipeWithoutVfs);
        CPPUNIT_TEST(testWipeMissingSyncRoot);
        CPPUNIT_TEST(testRevertLocalDeletesOfRemovedPlaceholders);
        CPPUNIT_TEST(testRevertLocalDeletesIgnoredWhenNotWinVfs);
        CPPUNIT_TEST(testWipeOldPlaceholders);
        CPPUNIT_TEST(testWipeOldPlaceholdersIsBestEffort);
        CPPUNIT_TEST_SUITE_END();

    public:
        void setUp() override;
        void tearDown() override;

    private:
        void testWipeRemovesDehydratedPlaceholders();
        void testWipeKeepsHydratedPlaceholdersAndRegularFiles();
        void testWipeKeepsDirectories();
        void testWipeRemovesUntrackedDehydratedPlaceholders();
        void testWipeSkipsExcludedItems();
        void testWipeClearsFileAttributes();
        void testWipeIsIdempotent();
        void testWipePropagatesVfsStatusError();
        void testWipeWithoutVfs();
        void testWipeMissingSyncRoot();
        void testRevertLocalDeletesOfRemovedPlaceholders();
        void testRevertLocalDeletesIgnoredWhenNotWinVfs();
        void testWipeOldPlaceholders();
        void testWipeOldPlaceholdersIsBestEffort();

        // Creates a file or a directory in the sync folder and, if `inDb` is true, the corresponding node in the sync DB.
        SyncPath createItem(const SyncPath &relativePath, NodeType type, bool inDb = true);
        bool existsOnDisk(const SyncPath &relativePath) const;
        bool existsInDb(const SyncPath &relativePath) const;
        // Simulates the VFS status of the items according to their name prefix: `dehydrated` for a dehydrated placeholder,
        // `hydrated` for a hydrated placeholder, anything else for an item that is not a placeholder.
        void mockVfsStatusFromName() const;
        void setSyncVfsMode(VirtualFileMode mode) const;

        std::shared_ptr<SyncPal> _syncPal;
        std::shared_ptr<MockVfs<VfsOff>> _mockVfs;
        Sync _sync;
        SyncPath _syncRoot;
        LocalTemporaryDirectory _localTempDir{"TestVirtualFilesCleaner"};
        LocalTemporaryDirectory _parmsDbTempDir{"TestVirtualFilesCleanerParmsDb"};
};

} // namespace KDC
