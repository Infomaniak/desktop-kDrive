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

#include "testio.h"
#include "config.h"
#include "io/filestat.h"
#include "test_utility/testhelpers.h"

#include <filesystem>

using namespace CppUnit;

namespace KDC {

SyncPath makeVeryLonPath(const SyncPath &rootPath) {
    const std::string pathSegment(50, 'a');
    SyncPath path = rootPath;
    for (int i = 0; i < 1000; ++i) {
        path /= pathSegment; // Eventually exceeds the max allowed path length on every file system of interest.
    }

    return path;
}

SyncPath makeFileNameWithEmojis() {
    return u8"🫃😋🌲👣🍔🕉️⛎";
}

TestIo::TestIo() :
    CppUnit::TestFixture(),
    _localTestDirPath(testhelpers::localTestDirPath()) {}

void TestIo::setUp() {
    TestBase::start();
    _testObj = new IoHelperTestUtilities();
}

void TestIo::tearDown() {
    delete _testObj;
    TestBase::stop();
}

void TestIo::testGetCanonicalPath() {
    const LocalTemporaryDirectory temporaryDirectory("TestIo-getCanonicalPath");
    const SyncPath targetPath = temporaryDirectory.path() / "target";
    const SyncPath symlinkPath = temporaryDirectory.path() / "link";
    std::error_code ec;
    CPPUNIT_ASSERT(std::filesystem::create_directory(targetPath, ec));
    CPPUNIT_ASSERT_EQUAL(0, ec.value());

    IoError ioError = IoError::Unknown;
    CPPUNIT_ASSERT(IoHelper::createSymlink(targetPath, symlinkPath, true, ioError));
    CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

    SyncPath canonicalPath;
    CPPUNIT_ASSERT_EQUAL(IoError::Success, IoHelper::getWeakCanonicalPath(symlinkPath / "." / ".." / "target", canonicalPath));
    CPPUNIT_ASSERT_EQUAL(std::filesystem::canonical(targetPath), canonicalPath);

    const SyncPath missingPath = temporaryDirectory.path() / "does-not-exist";
    CPPUNIT_ASSERT_EQUAL(IoError::Success, IoHelper::getWeakCanonicalPath(missingPath, canonicalPath));
    CPPUNIT_ASSERT_EQUAL(std::filesystem::weakly_canonical(missingPath), canonicalPath);
}

void TestIo::testAccessDeniedOnLockedFiles() {
#if defined(KD_WINDOWS) // This test is only relevant on Windows, as on Unix systems, there is no standard way to lock files.
    LocalTemporaryDirectory tmpDir("TestIo-testAccessDeniedOnLockedFiles");
    const SyncPath lockedFile = tmpDir.path() / "lockedFile.txt";
    std::ofstream file(lockedFile);
    CPPUNIT_ASSERT(file.is_open());
    file.close();

    // Lock the file
    auto hFile = CreateFile(lockedFile.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    CPPUNIT_ASSERT(hFile != INVALID_HANDLE_VALUE);

    // Try to delete the file
    auto ioError = IoError::Unknown;
    (void) IoHelper::deleteItem(lockedFile, ioError);

    // Unlock the file
    CloseHandle(hFile);
    CPPUNIT_ASSERT_EQUAL(IoError::AccessDenied, ioError);
#endif
}

void TestIo::testSetFileDates() {
    SyncPath filepath;
    const auto timestamp = testhelpers::defaultTime;

    {
        const LocalTemporaryDirectory tempDir("testSetFileDates");
        filepath = tempDir.path() / "test.txt";
        testhelpers::generateOrEditTestFile(filepath);

        // Test on a normal file.
        auto ioError = IoHelper::setFileDates(filepath, timestamp, timestamp + 10, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        FileStat filestat;
        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);

        // Test on a normal folder.
        const SyncPath folderPath = tempDir.path() / "test_dir";
        std::error_code ec;
        (void) std::filesystem::create_directory(folderPath, ec);
        ioError = IoHelper::setFileDates(folderPath, timestamp, timestamp + 10, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(folderPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);

        // Test on a file without access right.
#if defined(KD_WINDOWS)
        // On Windows, we can edit a file even if we do not have access to its parent.
        const auto &rightPath = filepath;
#else
        const auto &rightPath = tempDir.path();
#endif
        bool result = IoHelper::setRights(rightPath, false, false, false, ioError);
        result &= ioError == IoError::Success;
        if (!result) {
            (void) IoHelper::setRights(rightPath, true, true, true, ioError);
            CPPUNIT_ASSERT_MESSAGE("setRights failed", false);
        }
        ioError = IoHelper::setFileDates(filepath, timestamp, timestamp + 10, false);
        CPPUNIT_ASSERT_EQUAL(IoError::AccessDenied, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);

        (void) IoHelper::setRights(rightPath, true, true, true, ioError);

        // Test on a symlink on a file.
        auto linkTimestamp = timestamp + 10;
        SyncPath linkPath = tempDir.path() / "test_link_file";
        (void) IoHelper::createSymlink(filepath, linkPath, false, ioError);
        ioError = IoHelper::setFileDates(linkPath, linkTimestamp, linkTimestamp + 10, true);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(linkPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(linkTimestamp, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(linkTimestamp + 10, filestat.modificationTime);
        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);

        // Test on a symlink on a folder.
        linkPath = tempDir.path() / "test_link_folder";
        (void) IoHelper::createSymlink(folderPath, linkPath, true, ioError);
        ioError = IoHelper::setFileDates(linkPath, linkTimestamp, linkTimestamp + 10, true);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(linkPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(linkTimestamp, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(linkTimestamp + 10, filestat.modificationTime);
        (void) IoHelper::getFileStat(folderPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);

#if defined(KD_MACOS)
        // Test on an alias on a file.
        linkPath = tempDir.path() / "test_alias_file";

        (void) IoHelper::createAliasFromPath(filepath, linkPath, ioError);

        ioError = IoHelper::setFileDates(linkPath, linkTimestamp, linkTimestamp + 10, true);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(linkPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(linkTimestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(linkTimestamp + 10, filestat.modificationTime);
        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);

        // Test on an alias on a folder.
        linkPath = tempDir.path() / "test_alias_folder";

        (void) IoHelper::createAliasFromPath(filepath, linkPath, ioError);

        ioError = IoHelper::setFileDates(linkPath, linkTimestamp, linkTimestamp + 10, true);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(linkPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(linkTimestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(linkTimestamp + 10, filestat.modificationTime);
        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);
#endif

#if defined(KD_WINDOWS)
        // Test on an alias on a file.
        linkPath = tempDir.path() / "test_junction_file";

        (void) IoHelper::createJunctionFromPath(filepath, linkPath, ioError);

        ioError = IoHelper::setFileDates(linkPath, linkTimestamp, linkTimestamp + 10, true);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(linkPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(linkTimestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(linkTimestamp + 10, filestat.modificationTime);
        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);

        // Test on an alias on a folder.
        linkPath = tempDir.path() / "test_junction_folder";

        (void) IoHelper::createJunctionFromPath(filepath, linkPath, ioError);

        ioError = IoHelper::setFileDates(linkPath, linkTimestamp, linkTimestamp + 10, true);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(linkPath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(linkTimestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(linkTimestamp + 10, filestat.modificationTime);
        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.modificationTime);
#endif

        // Test with creation date > modification date.
        filepath = tempDir.path() / "test2.txt";
        testhelpers::generateOrEditTestFile(filepath);

        ioError = IoHelper::setFileDates(filepath, timestamp + 10, timestamp, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS)
        // Creation date is set to modification date
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
#elif defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(timestamp + 10, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.modificationTime);

        // Test with creation date = 0.
        filepath = tempDir.path() / "test3.txt";
        testhelpers::generateOrEditTestFile(filepath);

        ioError = IoHelper::setFileDates(filepath, 0, timestamp, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS)
        // Invalid creation dates are ignored: the file keeps its current creation date.
        CPPUNIT_ASSERT(filestat.creationTime != 0);
#elif defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(SyncTime{0}, filestat.creationTime);
#endif
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.modificationTime);

        // Test with the macOS placeholder creation date that the kDrive backend may return for an existing file.
#if defined(KD_MACOS)
        filepath = tempDir.path() / "test6.txt";
        testhelpers::generateOrEditTestFile(filepath);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        const auto initialCreationTime = filestat.creationTime;

        const SyncTime placeholderCreationDate = 443779200; // 1984-01-24 08:00:00 UTC
        ioError = IoHelper::setFileDates(filepath, placeholderCreationDate, initialCreationTime + 10, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(initialCreationTime, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(initialCreationTime + 10, filestat.modificationTime);
#endif

        // Test with modification date = 0.
        filepath = tempDir.path() / "test4.txt";
        testhelpers::generateOrEditTestFile(filepath);

        ioError = IoHelper::setFileDates(filepath, timestamp, 0, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
#if defined(KD_MACOS)
        // Creation date is set to modification date = 0
        CPPUNIT_ASSERT(filestat.creationTime == 0);
        CPPUNIT_ASSERT(filestat.modificationTime == 0);
#elif defined(KD_WINDOWS)
        CPPUNIT_ASSERT_EQUAL(timestamp, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(SyncTime(0), filestat.modificationTime);
#endif

        // Test with out of bounds creation date & modification date.
        filepath = tempDir.path() / "test5.txt";
        testhelpers::generateOrEditTestFile(filepath);

#if defined(KD_MACOS)
        // APFS limits: [≈1677, ≈2262]
        const SyncTime macOSMinDate = -9223372037LL; // ≈1677
        ioError = IoHelper::setFileDates(filepath, macOSMinDate, macOSMinDate, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(macOSMinDate, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(macOSMinDate, filestat.modificationTime);

        const SyncTime macOSOutOfBoundsDate = macOSMinDate - 1;
        ioError = IoHelper::setFileDates(filepath, macOSOutOfBoundsDate, macOSOutOfBoundsDate, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(macOSMinDate, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(macOSMinDate, filestat.modificationTime);
#elif defined(KD_WINDOWS)
        // NTFS limits: [1601-01-01, ≈30828]
        const SyncTime windowsMinDate = -11644473600LL; // 1601-01-01
        ioError = IoHelper::setFileDates(filepath, windowsMinDate, windowsMinDate, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(windowsMinDate, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(windowsMinDate, filestat.modificationTime);

        const SyncTime windowsOutOfBoundsDate = windowsMinDate - 1;
        ioError = IoHelper::setFileDates(filepath, windowsOutOfBoundsDate, windowsOutOfBoundsDate, false);
        CPPUNIT_ASSERT_EQUAL(IoError::Success, ioError);

        (void) IoHelper::getFileStat(filepath, &filestat, ioError, IoHelper::PathCheckOption::Insensitive);
        CPPUNIT_ASSERT_EQUAL(windowsMinDate, filestat.creationTime);
        CPPUNIT_ASSERT_EQUAL(windowsMinDate, filestat.modificationTime);
#endif
    }

    // Test on a non-existing file.
    const auto ioError = IoHelper::setFileDates(filepath, timestamp, timestamp, false);
    CPPUNIT_ASSERT_EQUAL(IoError::NoSuchFileOrDirectory, ioError);
}

} // namespace KDC
