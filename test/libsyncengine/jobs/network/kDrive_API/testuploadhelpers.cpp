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

#include "testuploadhelpers.h"

#include "jobs/network/kDrive_API/upload/uploadhelpers.h"

#include <filesystem>
#include <fstream>

using namespace CppUnit;

namespace KDC {

void TestUploadHelpers::setUp() {
    TestBase::start();
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ Set Up");
}

void TestUploadHelpers::tearDown() {
    LOGW_DEBUG(Log::instance()->getLogger(), L"$$$$$ Tear Down");
    TestBase::stop();
}

static SyncPath createFileWithContent(const SyncPath &dirPath, const std::string &name, const std::string &content) {
    const SyncPath filePath = dirPath / name;
    std::ofstream ofs(filePath, std::ios::binary);
    ofs << content;
    return filePath;
}

void TestUploadHelpers::testCaptureUploadFileIdentity() {
    const SyncPath filePath = createFileWithContent(_localTestDirPath.path(), "test.txt", "some content");

    const log4cplus::Logger &logger = Log::instance()->getLogger();
    const NodeId nodeId = captureUploadFileIdentity(logger, filePath);
    CPPUNIT_ASSERT(!nodeId.empty());
}

void TestUploadHelpers::testCheckUploadFileIdentityUnchanged() {
    const SyncPath filePath = createFileWithContent(_localTestDirPath.path(), "test.txt", "some content");

    const log4cplus::Logger &logger = Log::instance()->getLogger();
    const NodeId nodeId = captureUploadFileIdentity(logger, filePath);

    // Same file, content modified but identity unchanged (in-place write)
    {
        std::ofstream ofs(filePath, std::ios::binary | std::ios::trunc);
        ofs << "new content";
    }
    CPPUNIT_ASSERT(checkUploadFileIdentity(logger, filePath, nodeId));
}

void TestUploadHelpers::testCheckUploadFileIdentityAfterReplacement() {
    const SyncPath filePath = createFileWithContent(_localTestDirPath.path(), "test.txt", "some content");

    const log4cplus::Logger &logger = Log::instance()->getLogger();
    const NodeId nodeId = captureUploadFileIdentity(logger, filePath);

    // Replace the file with another one: the identity must change
    IoError ioError = IoError::Success;
    CPPUNIT_ASSERT(IoHelper::deleteItem(filePath, ioError));
    (void) createFileWithContent(_localTestDirPath.path(), "test.txt", "substituted content");

    const ExitInfo exitInfo = checkUploadFileIdentity(logger, filePath, nodeId);
    CPPUNIT_ASSERT(!exitInfo);
    CPPUNIT_ASSERT_EQUAL(ExitCode::SystemError, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL(ExitCause::FileIdentityMismatch, exitInfo.cause());
}

void TestUploadHelpers::testCheckUploadFileIdentitySkippedWhenUnknown() {
    const SyncPath filePath = createFileWithContent(_localTestDirPath.path(), "test.txt", "some content");

    const log4cplus::Logger &logger = Log::instance()->getLogger();
    CPPUNIT_ASSERT(checkUploadFileIdentity(logger, filePath, NodeId{}));
}

void TestUploadHelpers::testCheckUploadFileIdentityAfterSymlinkSwap() {
    // Simulates the attack: the file path is swapped to a path traversing a symbolic link while the upload is waiting.
    const SyncPath realDirPath = _localTestDirPath.path() / "real_dir";
    (void) std::filesystem::create_directory(realDirPath);
    (void) createFileWithContent(realDirPath, "test.txt", "planned content");

    const SyncPath otherDirPath = _localTestDirPath.path() / "other_dir";
    (void) std::filesystem::create_directory(otherDirPath);
    (void) createFileWithContent(otherDirPath, "test.txt", "attacker content");

    const SyncPath swappedPath = _localTestDirPath.path() / "swap_dir";
    (void) std::filesystem::create_directory(swappedPath);
    const SyncPath filePath = swappedPath / "test.txt";
    (void) createFileWithContent(swappedPath, "test.txt", "planned content");

    const log4cplus::Logger &logger = Log::instance()->getLogger();
    const NodeId nodeId = captureUploadFileIdentity(logger, filePath);
    CPPUNIT_ASSERT(!nodeId.empty());

    // Swap the directory for a symbolic link to another directory holding a different file
    IoError ioError = IoError::Success;
    CPPUNIT_ASSERT(IoHelper::deleteItem(swappedPath, ioError));
    CPPUNIT_ASSERT_MESSAGE(toString(ioError), IoHelper::createSymlink(otherDirPath, swappedPath, true, ioError));

    const ExitInfo exitInfo = checkUploadFileIdentity(logger, filePath, nodeId);
    CPPUNIT_ASSERT(!exitInfo);
    CPPUNIT_ASSERT_EQUAL(ExitCode::SystemError, exitInfo.code());
    CPPUNIT_ASSERT_EQUAL(ExitCause::FileIdentityMismatch, exitInfo.cause());
}

} // namespace KDC
