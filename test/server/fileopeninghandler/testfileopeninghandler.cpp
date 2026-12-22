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

#include "testfileopeninghandler.h"

#include "fileopeninghandler.h"
#include "libsyncengine/jobs/local/openfilejob.h"
#include "test_utility/localtemporarydirectory.h"

#include <Poco/File.h>

#include <fstream>

namespace KDC {

void TestFileOpeningHandler::setUp() {
    TestBase::start();
}

void TestFileOpeningHandler::tearDown() {
    TestBase::stop();
}

void TestFileOpeningHandler::testIsOpenFileUrl() {
    CPPUNIT_ASSERT(FileOpeningHandler::isFileOpeningDeeplink("kdrive://open/user/99/drive/1234/file/456"));
    CPPUNIT_ASSERT(
            FileOpeningHandler::isFileOpeningDeeplink("KDRIVE://OPEN/user/99/drive/1234/file/456")); // Scheme and
                                                                                                     // host are case-insensitive.

    CPPUNIT_ASSERT(!FileOpeningHandler::isFileOpeningDeeplink(""));
    CPPUNIT_ASSERT(!FileOpeningHandler::isFileOpeningDeeplink("kdrive://auth-desktop?code=1&state=2")); // OAuth redirection.
    CPPUNIT_ASSERT(!FileOpeningHandler::isFileOpeningDeeplink("kdrive://other/user/99/drive/1234/file/456"));
    CPPUNIT_ASSERT(!FileOpeningHandler::isFileOpeningDeeplink("https://open/user/99/drive/1234/file/456"));
    CPPUNIT_ASSERT(!FileOpeningHandler::isFileOpeningDeeplink("user/99/drive/1234/file/456"));
    CPPUNIT_ASSERT(!FileOpeningHandler::isFileOpeningDeeplink("kdrive://open/user/99/drive/1234/file/%")); // Invalid
                                                                                                           // percent-encoding.
}

void TestFileOpeningHandler::testParseUrl() {
    {
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/456", request));
        CPPUNIT_ASSERT_EQUAL(UserId{99}, request.user.userId());
        CPPUNIT_ASSERT_EQUAL(DriveId{1234}, request.driveId);
        CPPUNIT_ASSERT_EQUAL(std::string{"456"}, request.remoteNodeId);
    }

    {
        // Query items are ignored.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/456?foo=bar", request));
        CPPUNIT_ASSERT_EQUAL(UserId{99}, request.user.userId());
        CPPUNIT_ASSERT_EQUAL(DriveId{1234}, request.driveId);
        CPPUNIT_ASSERT_EQUAL(std::string{"456"}, request.remoteNodeId);
    }

    {
        // Trailing slash.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/456/", request));
        CPPUNIT_ASSERT_EQUAL(UserId{99}, request.user.userId());
        CPPUNIT_ASSERT_EQUAL(DriveId{1234}, request.driveId);
        CPPUNIT_ASSERT_EQUAL(std::string{"456"}, request.remoteNodeId);
    }

    {
        // Wrong number of path segments.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/456/extra", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/drive/1234/file/456",
                                                      request)); // Legacy URL
                                                                 // format without the user id.
    }

    {
        // Unsupported resource kind.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/folder/99/drive/1234/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/folder/1234/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/folder/456", request));
    }

    {
        // Invalid user ids.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/abc/drive/1234/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/-1/drive/1234/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/0/drive/1234/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user//drive/1234/file/456", request));
    }

    {
        // Invalid drive ids.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/abc/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/-1/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/0/file/456", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive//file/456", request));
    }

    {
        // Invalid node ids.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/", request));
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://open/user/99/drive/1234/file/%", request)); // Invalid
                                                                                                            // percent-encoding.
    }

    {
        // Not a file opening URL.
        OpenFileJob::Request request;
        CPPUNIT_ASSERT(!OpenFileJob::parseDeeplinkUrl("kdrive://auth-desktop?code=1&state=2", request));
    }
}

void TestFileOpeningHandler::testShouldOpenParentFolder() {
    // shouldOpenParentFolder() inspects the item on disk: the asserted paths must exist for its on-disk checks to
    // run at all. Create real, non-executable files and assert against them.
    const LocalTemporaryDirectory tmpDir("TestFileOpeningHandler");
    const auto createEmptyFile = [](const SyncPath &path) { const std::ofstream ofs(path); };

    // Files with an executable extension open the parent folder, whether or not they are executable.
    const SyncPath setupExePath = tmpDir.path() / "setup.exe";
    const SyncPath scriptShPath = tmpDir.path() / "script.sh";
    const SyncPath setupExeUpperCasePath = tmpDir.path() / "Setup.EXE"; // Extension check is case-insensitive.
    const SyncPath setupPkgPath = tmpDir.path() / "setup.pkg"; // Installers are detected through their extension.
    const SyncPath scriptCommandPath = tmpDir.path() / "script.command"; // Run by Terminal through its type.
    createEmptyFile(setupExePath);
    createEmptyFile(scriptShPath);
    createEmptyFile(setupExeUpperCasePath);
    createEmptyFile(setupPkgPath);
    createEmptyFile(scriptCommandPath);

    CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(setupExePath));
    CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(scriptShPath));
    CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(setupExeUpperCasePath));
    CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(setupPkgPath));
    CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(scriptCommandPath));

    // Non-executable files without an executable extension do not open the parent folder.
    const SyncPath reportPath = tmpDir.path() / "report.docx";
    const SyncPath photoPath = tmpDir.path() / "photo.jpg";
    const SyncPath noExtensionPath = tmpDir.path() / "no_extension";
    createEmptyFile(reportPath);
    createEmptyFile(photoPath);
    createEmptyFile(noExtensionPath);

    CPPUNIT_ASSERT(!FileOpeningHandler::shouldOpenParentFolder(reportPath));
    CPPUNIT_ASSERT(!FileOpeningHandler::shouldOpenParentFolder(photoPath));
    CPPUNIT_ASSERT(!FileOpeningHandler::shouldOpenParentFolder(noExtensionPath));

    // A directory is opened through its content type only: a plain folder is not executable, whatever its
    // permissions are (the x bit of a directory merely allows traversing it), while a bundle the system would
    // launch is.
    const SyncPath folderPath = tmpDir.path() / "MyFolder";
    const SyncPath appBundlePath = tmpDir.path() / "MyApp.app";
    CPPUNIT_ASSERT(std::filesystem::create_directory(folderPath));
    CPPUNIT_ASSERT(std::filesystem::create_directory(appBundlePath));

    CPPUNIT_ASSERT(!FileOpeningHandler::shouldOpenParentFolder(folderPath));
    CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(appBundlePath));

#if defined(KD_MACOS) || defined(KD_LINUX)
    // An executable permission opens the parent folder whatever the extension is. The permission is checked
    // through the system APIs (NSURLIsExecutableKey on macOS, access() on Linux): the system runs any file with
    // it. On Windows, the content of the item is inspected instead (GetBinaryTypeW), and an empty file is not a
    // binary.
    const SyncPath executablePath = tmpDir.path() / "runnable.bin";
    createEmptyFile(executablePath);
    Poco::File file(executablePath.native());
    (void) file.setExecutable();
    CPPUNIT_ASSERT(file.canExecute());

    CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(executablePath));
#endif

#if defined(KD_WINDOWS)
    // A link named innocently is resolved by the shell to its target, whose type is not visible in the name of
    // the link: reveal its parent folder, whatever the target is. The test requires the symlink privilege; the
    // assertions are skipped when the link cannot be created.
    const SyncPath batchTargetPath = tmpDir.path() / "innocent_target.bat";
    createEmptyFile(batchTargetPath);
    const SyncPath docxSymlinkPath = tmpDir.path() / "innocent.docx";
    std::error_code symlinkError;
    (void) std::filesystem::create_symlink(batchTargetPath, docxSymlinkPath, symlinkError);
    if (!symlinkError) {
        CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(docxSymlinkPath));
    }
#endif

#if defined(KD_MACOS) || defined(KD_LINUX)
    // A link reveals its parent folder on every platform: the system would follow it, and its target is not part of
    // the request. The creation of a symlink is unrestricted on macOS and Linux.
    const SyncPath linkTargetPath = tmpDir.path() / "innocent_target.txt";
    createEmptyFile(linkTargetPath);
    const SyncPath linkPath = tmpDir.path() / "innocent.pdf";
    std::error_code linkError;
    std::filesystem::create_symlink(linkTargetPath, linkPath, linkError);
    CPPUNIT_ASSERT(!linkError);
    CPPUNIT_ASSERT(FileOpeningHandler::shouldOpenParentFolder(linkPath));
#endif

    // A hard link is the item itself, without redirection: opening it opens the same content as the item it points
    // to, on which the executable checks decide.
    const SyncPath hardLinkPath = tmpDir.path() / "hard_linked_report.docx";
    std::error_code hardLinkError;
    std::filesystem::create_hard_link(reportPath, hardLinkPath, hardLinkError);
    CPPUNIT_ASSERT(!hardLinkError);
    CPPUNIT_ASSERT(!FileOpeningHandler::shouldOpenParentFolder(hardLinkPath));
}

void TestFileOpeningHandler::testMaxConcurrentFileOpeningJobs() {
    // Smallest pool: one flow only, so that the download it waits for always has a worker to run on.
    CPPUNIT_ASSERT_EQUAL(Count{1}, FileOpeningHandler::maxConcurrentFileOpeningJobs(3, 1));
    CPPUNIT_ASSERT_EQUAL(Count{1}, FileOpeningHandler::maxConcurrentFileOpeningJobs(4, 1));

    // Larger pools: at most half of the usable workers may be pinned by waiting flows.
    CPPUNIT_ASSERT_EQUAL(Count{3}, FileOpeningHandler::maxConcurrentFileOpeningJobs(8, 1));
    CPPUNIT_ASSERT_EQUAL(Count{4}, FileOpeningHandler::maxConcurrentFileOpeningJobs(10, 1));

    // Degenerate pools: still allow a single flow.
    CPPUNIT_ASSERT_EQUAL(Count{1}, FileOpeningHandler::maxConcurrentFileOpeningJobs(2, 1));
    CPPUNIT_ASSERT_EQUAL(Count{1}, FileOpeningHandler::maxConcurrentFileOpeningJobs(1, 1));

    // The live variant never blocks all flows.
    CPPUNIT_ASSERT(FileOpeningHandler::maxConcurrentFileOpeningJobs() >= 1);
}

} // namespace KDC
