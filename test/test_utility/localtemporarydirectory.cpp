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

#include "localtemporarydirectory.h"

#include "utility/utility.h"

#include "libcommon/utility/utility.h"

#include "libcommonserver/io/filestat.h"
#include "libcommonserver/io/iohelper.h"

#include <sstream>

namespace KDC {

AbstractLocalTemporaryDirectory::AbstractLocalTemporaryDirectory(const SyncPath &inputPath) :
    _inputPath(inputPath) {}

AbstractLocalTemporaryDirectory::~AbstractLocalTemporaryDirectory() {
    auto ioError = IoError::Success;

    // Set full access to temp directory.
    (void) IoHelper::unlock(_path);
    (void) IoHelper::setRights(_path, true, true, true, ioError);

    // Set full access to all children of temp directory.
    IoHelper::DirectoryIterator dir;
    IoHelper::getDirectoryIterator(_path, true, ioError, dir);
    DirectoryEntry entry;
    ioError = IoError::Success;
    bool endOfDirectory = false;
    while (dir.next(entry, endOfDirectory, ioError) && !endOfDirectory) {
        (void) IoHelper::unlock(entry.path());
        (void) IoHelper::setRights(entry.path(), true, true, true, ioError);
    }

    if (!IoHelper::deleteItem(_path, ioError)) {
        // Cannot remove directory
        std::cout << CommonUtility::ws2s(Utility::formatIoError(_path, ioError)) << std::endl;
        assert(false);
    }
}

LocalTemporaryDirectory::LocalTemporaryDirectory(const std::string &testType, const SyncPath &destinationPath /*= {}*/) :
    AbstractLocalTemporaryDirectory(destinationPath),
    _testType(testType) {
    LocalTemporaryDirectory::createDirectory();
}

void LocalTemporaryDirectory::createDirectory() {
    // Process-wide counter: guarantees distinct names for directories created within the same second
    // (CppUnit builds all the fixtures, hence all the temporary directories, upfront).
    static std::atomic<uint32_t> counter{0};

    const std::time_t now = std::time(nullptr);
    const std::tm tm = *std::localtime(&now);
    std::ostringstream woss;
    woss << std::put_time(&tm, "%Y%m%d_%H%M%S");

    const auto basePath = _inputPath.empty() ? std::filesystem::temp_directory_path() : _inputPath;
    // CppUnit constructs the fixture of every registered test before running the first test, so several directories can be
    // created within the same second. A timestamp alone does not provide unique names: append a random suffix.
    _path = basePath /
            ("kdrive_" + _testType + "_unit_tests_" + woss.str() + "_" + CommonUtility::generateRandomStringAlphaNum());
    int retryCount = 0;
    const int maxRetry = 100;
    while (!std::filesystem::create_directory(_path) && retryCount < maxRetry) {
        retryCount++;
        _path = basePath /
                ("kdrive_" + _testType + "_unit_tests_" + woss.str() + "_" + CommonUtility::generateRandomStringAlphaNum());
    }

    if (!created) {
        throw std::runtime_error("Failed to create local temporary directory");
    }

    _path = std::filesystem::canonical(_path); // Follows symlinks to work around the symlink /var -> private/var on MacOSX.
    FileStat fileStat;
    IoError ioError = IoError::Success;
    (void) IoHelper::getFileStat(_path, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
    _id = std::to_string(fileStat.inode);
}

LocalTemporaryDirectoryFromAbsolutePath::LocalTemporaryDirectoryFromAbsolutePath(
        const SyncPath &absolutePath, const RecursiveMode recursiveMode /*= RecursiveMode::NonRecursive*/) :
    AbstractLocalTemporaryDirectory(absolutePath),
    _recursiveMode(recursiveMode) {
    LocalTemporaryDirectoryFromAbsolutePath::createDirectory();
}

void LocalTemporaryDirectoryFromAbsolutePath::createDirectory() {
    if (const auto ok = _recursiveMode == RecursiveMode::Recursive ? std::filesystem::create_directories(_inputPath)
                                                                   : std::filesystem::create_directory(_inputPath);
        !ok) {
        throw std::runtime_error("Failed to create local temporary directory");
    }

    _path = std::filesystem::canonical(_inputPath); // Follows symlinks to work around the symlink /var -> private/var on MacOSX.
    FileStat fileStat;
    IoError ioError = IoError::Success;
    (void) IoHelper::getFileStat(_path, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive);
    _id = std::to_string(fileStat.inode);
}


} // namespace KDC
