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

#include "log/sentry/handler.h"
#include "filestat.h"
#include "iohelper.h"
#include "cachedirectory.h"

#include "config.h" // APPLICATION

#include <filesystem>
#include <system_error>

#if defined(KD_MACOS) || defined(KD_LINUX)
#include <sys/stat.h>
#endif

#include <fstream>

#include <new>
#include <vector>
#include <xxhash.h>

#include <log4cplus/loggingmacros.h> // LOGW_WARN

namespace KDC {

// Default `std::filesytem` implementation. This can be changed in unit tests.
std::function<bool(const SyncPath &path, std::error_code &ec)> IoHelper::_isDirectory =
        static_cast<bool (*)(const SyncPath &path, std::error_code &ec)>(&std::filesystem::is_directory);
std::function<bool(const SyncPath &path, std::error_code &ec)> IoHelper::_isSymlink =
        static_cast<bool (*)(const SyncPath &path, std::error_code &ec)>(&std::filesystem::is_symlink);
std::function<void(const SyncPath &srcPath, const SyncPath &destPath, std::error_code &ec)> IoHelper::_rename =
        static_cast<void (*)(const SyncPath &srcPath, const SyncPath &destPath, std::error_code &ecc)>(std::filesystem::rename);
std::function<SyncPath(const SyncPath &path, std::error_code &ec)> IoHelper::_readSymlink =
        static_cast<SyncPath (*)(const SyncPath &path, std::error_code &ec)>(&std::filesystem::read_symlink);
std::function<std::uintmax_t(const SyncPath &path, std::error_code &ec)> IoHelper::_fileSize =
        static_cast<std::uintmax_t (*)(const SyncPath &path, std::error_code &ec)>(&std::filesystem::file_size);

std::function<bool(const SyncPath &path, FileStat *filestat, IoError &ioError)> IoHelper::_getFileStat = IoHelper::_getFileStatFn;

#if defined(KD_MACOS) || defined(KD_WINDOWS)
std::function<bool(const SyncPath &path, const std::filesystem::file_status &status, bool &exists, IoError &ioError)>
        IoHelper::_checkIfPathExistsSensitive = IoHelper::_checkIfPathExistsSensitiveFn;
#endif

std::function<bool(const SyncPath &path, NodeId &nodeId)> IoHelper::_getNodeId = IoHelper::_getNodeIdFn;


bool IoHelper::_unsuportedFSLogged = false;

#if defined(KD_MACOS)
std::function<bool(const SyncPath &path, SyncPath &targetPath, IoError &ioError)> IoHelper::_readAlias =
        [](const SyncPath &path, SyncPath &targetPath, IoError &ioError) -> bool {
    std::string data;
    return IoHelper::readAlias(path, data, targetPath, ioError);
};
#endif

#ifndef KD_WINDOWS
IoError IoHelper::stdError2ioError(int error) noexcept {
    switch (error) {
        case 0:
            return IoError::Success;
        case static_cast<int>(std::errc::file_exists):
            return IoError::FileExists;
        case static_cast<int>(std::errc::filename_too_long):
            return IoError::FileNameTooLong;
        case static_cast<int>(std::errc::invalid_argument):
            return IoError::InvalidArgument;
        case static_cast<int>(std::errc::is_a_directory):
            return IoError::IsADirectory;
        case static_cast<int>(std::errc::no_such_file_or_directory):
        case static_cast<int>(std::errc::not_a_directory): // Occurs in particular when converting a bundle into a single file
            return IoError::NoSuchFileOrDirectory;
        case static_cast<int>(std::errc::no_space_on_device):
            return IoError::DiskFull;
        case static_cast<int>(std::errc::permission_denied):
        case static_cast<int>(std::errc::operation_not_permitted):
            return IoError::AccessDenied;
        case static_cast<int>(std::errc::cross_device_link):
            return IoError::CrossDeviceLink;
        case static_cast<int>(std::errc::too_many_symbolic_link_levels):
            return IoError::TooManySymbolicLinkLevels;
        default:
            return IoError::Unknown;
    }
}
#endif

#if defined(KD_MACOS)
bool isLocked(const SyncPath &path);
#endif

log4cplus::Logger IoHelper::_logger;

IoError IoHelper::stdError2ioError(const std::error_code &ec) noexcept {
    return stdError2ioError(ec.value());
}

IoError IoHelper::posixError2ioError(int error) noexcept {
    switch (error) {
        case 0:
            return IoError::Success;
        case EPERM:
        case EACCES:
            return IoError::AccessDenied;
        case EEXIST:
            return IoError::FileExists;
        case EISDIR:
            return IoError::IsADirectory;
        case EINVAL:
            return IoError::InvalidArgument;
        case ENAMETOOLONG:
            return IoError::FileNameTooLong;
#if defined(KD_WINDOWS)
        case ESRCH:
#endif
        case ENOENT:
            return IoError::NoSuchFileOrDirectory;
#if defined(KD_MACOS)
        case ENOATTR:
            return IoError::AttrNotFound;
#endif
        case ENOSPC:
            return IoError::DiskFull;
        case ERANGE:
            return IoError::ResultOutOfRange;
        default:
            return IoError::Unknown;
    }
}

//! Check whether the file is possibly still being written (e.g. a preallocated file during a copy on Windows).
/*!
  \param fileWriteCompleted is set to false if the file is possibly still being written, true otherwise.
  \param fileSize is the size of the file. If not provided, it is retrieved with IoHelper::getFileSize.
  \return the result of the check operation.
*/
[[nodiscard]] inline IoError IoHelper::checkFileWriteCompleted(const SyncPath &filePath, bool &fileWriteCompleted,
                                                               std::optional<uint64_t> fileSize) {
    fileWriteCompleted = true;
    if (!fileSize) {
        uint64_t size = 0;
        auto ioError = IoError::Success;
        if (!getFileSize(filePath, size, ioError)) {
            LOGW_WARN(logger(), L"Error in IoHelper::getFileSize: " << Utility::formatIoError(filePath, ioError));
            return ioError;
        }
        if (ioError != IoError::Success) return ioError;
        fileSize = size;
    }

    uint64_t validDataLength = 0;
    auto ioError = IoError::Success;
    if (!getValidDataLength(filePath, validDataLength, ioError)) {
        LOGW_WARN(logger(), L"Error in IoHelper::getValidDataLength: " << Utility::formatIoError(filePath, ioError));
        return ioError;
    }

    if (validDataLength >= *fileSize) return IoError::Success;

    bool isOpenForWriting = false;
    if (!IoHelper::isFileOpenForWriting(filePath, isOpenForWriting, ioError)) {
        LOGW_WARN(logger(), L"Error in IoHelper::isFileOpenForWriting: " << Utility::formatIoError(filePath, ioError));
        return ioError;
    }

    if (isOpenForWriting) {
        LOGW_INFO(logger(), L"File is possibly still being written (VDL=" << validDataLength << L", size=" << *fileSize << L"): "
                                                                          << Utility::formatSyncPath(filePath));
        fileWriteCompleted = false;
    }

    return IoError::Success;
}

bool IoHelper::openFile(const SyncPath &path, std::ifstream &file, IoError &ioError, int timeOut /*in seconds*/) {
    int count = 0;
    if (file.is_open()) file.close();
    do {
        bool fileWriteCompleted = true;
        if (ioError = checkFileWriteCompleted(path, fileWriteCompleted); ioError != IoError::Success) {
            LOGW_WARN(logger(), L"Error in checkFileWriteCompleted: " << ioError);
            if (ioError != IoError::AccessDenied) return isExpectedError(ioError);
            if (count < timeOut) Utility::msleep(1000);
            continue;
        }
        if (!fileWriteCompleted) {
            LOGW_INFO(logger(), L"File is still being written, cannot open: " << Utility::formatSyncPath(path));
            ioError = IoError::AccessDenied;
            if (count < timeOut) Utility::msleep(1000);
            continue;
        }

        file.open(path.native(), std::ifstream::binary);
        if (!file.is_open()) {
            bool exists = false;
            if (!IoHelper::checkIfPathExists(path, exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
                LOGW_WARN(logger(), L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(path, ioError));
                return isExpectedError(ioError);
            }
            if (ioError == IoError::AccessDenied) {
                LOGW_DEBUG(logger(), L"Access denied to " << Utility::formatSyncPath(path));
                return isExpectedError(ioError);
            }
            if (!exists) {
                LOGW_DEBUG(logger(), L"Item does not exist anymore - " << Utility::formatSyncPath(path));
                ioError = IoError::NoSuchFileOrDirectory;
                return isExpectedError(ioError);
            }
            LOGW_DEBUG(logger(), L"File is locked, retrying in one second " << Utility::formatSyncPath(path));

            if (count < timeOut) Utility::msleep(1000);
        }
    } while (++count < timeOut && !file.is_open());

    if (!file.is_open()) {
        LOGW_DEBUG(logger(), L"Failed to open file - " << Utility::formatSyncPath(path));
        ioError = IoError::AccessDenied;
        return isExpectedError(ioError);
    }

    ioError = IoError::Success;
    return true;
}

ExitInfo IoHelper::openFile(const SyncPath &path, std::ifstream &file, int timeOut /*in seconds*/) {
    IoError ioError = IoError::Success;
    openFile(path, file, ioError, timeOut);
    switch (ioError) {
        case IoError::Success:
            return ExitCode::Ok;
        case IoError::AccessDenied:
            return ExitInfo{ExitCode::SystemError, ExitCause::FileAccessError};
        case IoError::NoSuchFileOrDirectory:
            return ExitInfo{ExitCode::SystemError, ExitCause::NotFound};
        default:
            LOGW_WARN(logger(), L"Unexpected read error for " << Utility::formatIoError(path, ioError));
            return ExitCode::SystemError;
    }
}

bool IoHelper::isExpectedError(IoError ioError) noexcept {
    return ioError == IoError::NoSuchFileOrDirectory || ioError == IoError::AccessDenied;
}
//! Set the target type of link item.
/*!
  \param targetPath is the file system path of the target of inspected link item.
  \param itemType is the type of link item whose targetPath is `targetPath`.
  \return true if no error occurred or if the error is expected, false otherwise.
*/
bool IoHelper::_setTargetType(ItemType &itemType) noexcept {
    if (itemType.targetPath.empty()) {
        itemType.targetType = NodeType::Unknown;
        return true;
    }

    std::error_code ec;
    const bool isDir = _isDirectory(itemType.targetPath, ec);
    IoError ioError = stdError2ioError(ec);

    if (ioError != IoError::Success) {
        const bool expected = isExpectedError(ioError);
        if (!expected) {
            itemType.ioError = ioError;
            LOGW_WARN(logger(),
                      L"Failed to check if the item is a directory: " << Utility::formatStdError(itemType.targetPath, ec));
        }
        return expected;
    }

    itemType.targetType = isDir ? NodeType::Directory : NodeType::File;

    return true;
}

bool IoHelper::getNodeId(const SyncPath &path, NodeId &nodeId) noexcept {
    return _getNodeId(path, nodeId);
}

#if defined(KD_MACOS) || defined(KD_LINUX)
bool IoHelper::_getNodeIdFn(const SyncPath &path, NodeId &nodeId) noexcept {
    struct stat sb;

    if (lstat(path.string().c_str(), &sb) < 0) {
        return false;
    }

    nodeId = std::to_string(sb.st_ino);
    return true;
}

bool IoHelper::isFileAccessible(const SyncPath &, IoError &ioError) {
    ioError = IoError::Success;

    return true;
}

bool IoHelper::_checkIfIsHiddenFile(const SyncPath &path, bool &isHidden, IoError &ioError) noexcept {
    ioError = IoError::Success;

    isHidden = path.filename().string()[0] == '.';
    if (isHidden) {
        return true;
    }

#if defined(KD_MACOS)
    static const std::string VolumesFolder = "/Volumes";

    if (path == VolumesFolder) {
        // `VolumesFolder` is always hidden on MacOSX whereas kDrive needs to consider it as visible.
        isHidden = false;
        return true;
    }

    FileStat filestat;
    if (!getFileStat(path, &filestat, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(logger(), L"Error in IoHelper::getFileStat: " << Utility::formatIoError(path, ioError));
        return false;
    }

    if (ioError != IoError::Success) {
        return isExpectedError(ioError);
    }

    isHidden = filestat.isHidden;
#endif

    return true;
}

bool IoHelper::getRights(const SyncPath &path, bool &read, bool &write, bool &exec, IoError &ioError) noexcept {
    ioError = getRights(path, read, write, exec);
    return ioError == IoError::Success || isExpectedError(ioError);
}

IoError IoHelper::getRights(const SyncPath &path, bool &read, bool &write, bool &exec) noexcept {
    read = false;
    write = false;
    exec = false;

    ItemType itemType;
    const bool success = getItemType(path, itemType);
    if (!success || itemType.ioError != IoError::Success) {
        LOGW_WARN(logger(), L"Failed to get item type: " << Utility::formatIoError(path, itemType.ioError));
        return itemType.ioError;
    }

    std::error_code ec;
    std::filesystem::perms perms = isLinkFollowedByDefault(itemType.linkType)
                                           ? std::filesystem::symlink_status(path, ec).permissions()
                                           : std::filesystem::status(path, ec).permissions();
    if (ec) {
        const bool exists = (ec.value() != static_cast<int>(std::errc::no_such_file_or_directory));
        IoError ioError = stdError2ioError(ec);
        if (!exists) {
            ioError = IoError::NoSuchFileOrDirectory;
        }
        LOGW_WARN(logger(), L"Failed to get permissions: " << Utility::formatStdError(path, ec));
        return ioError;
    }

    read = ((perms & std::filesystem::perms::owner_read) != std::filesystem::perms::none);
#if defined(KD_MACOS)
    bool isLocked = false;
    if (const auto ioError = IoHelper::isLocked(path, isLocked); ioError != IoError::Success) {
        LOGW_DEBUG(logger(), L"Failed to check if file is locked for " << Utility::formatSyncPath(path));
        return ioError;
    }
    write = isLocked ? false : ((perms & std::filesystem::perms::owner_write) != std::filesystem::perms::none);
#elif defined(KD_LINUX)
    write = ((perms & std::filesystem::perms::owner_write) != std::filesystem::perms::none);
#endif
    exec = ((perms & std::filesystem::perms::owner_exec) != std::filesystem::perms::none);
    return IoError::Success;
}
#endif


bool IoHelper::getItemType(const SyncPath &path, ItemType &itemType) noexcept {
    itemType = ItemType{};

    // Check whether the item indicated by `path` is a symbolic link.
    std::error_code ec;
    const bool isSymlink = _isSymlink(path, ec);

    itemType.ioError = stdError2ioError(ec);
#if defined(KD_WINDOWS)
    const bool fsSupportsSymlinks = CommonUtility::isNTFS(path);
#else
    const bool fsSupportsSymlinks =
            itemType.ioError != IoError::InvalidArgument; // If true, we assume that the file system in use does support symlinks.
#endif

    if (!isSymlink && itemType.ioError != IoError::Success && fsSupportsSymlinks) {
        if (isExpectedError(itemType.ioError)) {
            return true;
        }
        LOGW_WARN(logger(), L"Failed to check if the item is a symlink: " << Utility::formatStdError(path, ec));
        return false;
    }

    if (isSymlink) {
        itemType.targetPath = _readSymlink(path, ec);
        itemType.ioError = IoHelper::stdError2ioError(ec);
        if (itemType.ioError != IoError::Success) {
            const bool success = isExpectedError(itemType.ioError);
            if (!success) {
                LOGW_WARN(logger(), L"Failed to read symlink: " << Utility::formatStdError(path, ec));
            }
            return success;
        }

        itemType.nodeType = NodeType::File;
        itemType.linkType = LinkType::Symlink;

        // Get target type
        FileStat filestat;
        if (!getFileStat(path, &filestat, itemType.ioError, IoHelper::PathCheckOption::Insensitive)) {
            LOGW_WARN(logger(), L"Error in IoHelper::getFileStat: " << Utility::formatIoError(path, itemType.ioError));
            return false;
        }

        if (itemType.ioError != IoError::Success) {
            return isExpectedError(itemType.ioError);
        }

        itemType.targetType = filestat.nodeType;
        return true;
    }

#if defined(KD_MACOS)
    // Check whether the item indicated by `path` is an alias.
    bool isAlias = false;
    if (!_checkIfItemIsSymLinkOrAlias(path, isAlias, itemType.ioError)) {
        LOGW_WARN(logger(), L"Failed to check if the item is an alias: " << Utility::formatIoError(path, itemType.ioError));
        return false;
    }

    if (itemType.ioError != IoError::Success) {
        return isExpectedError(itemType.ioError);
    }

    if (isAlias) {
        if (!_readAlias(path, itemType.targetPath, itemType.ioError)) {
            LOGW_WARN(logger(),
                      L"Failed to read an item first identified as an alias: " << Utility::formatIoError(path, itemType.ioError));
            return false;
        }

        itemType.nodeType = NodeType::File;
        itemType.linkType = LinkType::FinderAlias;

        if (itemType.ioError != IoError::Success) {
            const bool success = isExpectedError(itemType.ioError);
            if (!success) {
                LOGW_WARN(logger(), L"Failed to read alias: " << Utility::formatStdError(path, ec));
            }
            return success;
        }

        return _setTargetType(itemType);
    }
#endif

#if defined(KD_WINDOWS)
    // Check whether the item indicated by `path` is a junction.
    if (fsSupportsSymlinks) {
        bool isJunction = false;
        if (!checkIfIsJunction(path, isJunction, itemType.ioError)) {
            LOGW_WARN(logger(), L"Failed to check if the item is a junction: " << Utility::formatIoError(path, itemType.ioError));

            return false;
        }

        if (itemType.ioError != IoError::Success) {
            return isExpectedError(itemType.ioError);
        }

        if (isJunction) {
            itemType.nodeType = NodeType::File;
            itemType.linkType = LinkType::Junction;
            itemType.targetType = NodeType::Directory;

            std::string data;
            if (!IoHelper::readJunction(path, data, itemType.targetPath, itemType.ioError)) {
                LOGW_WARN(logger(),
                          L"Failed to read an item identified as a junction: " << Utility::formatIoError(path, itemType.ioError));
                return false;
            }

            return true;
        }
    }
#endif

    // The remaining case: a file or a directory which is not a link
    const bool isDir = _isDirectory(path, ec);
    itemType.ioError = stdError2ioError(ec);
    if (itemType.ioError != IoError::Success) {
        const bool success = isExpectedError(itemType.ioError);
        if (!success) {
            LOGW_WARN(logger(), L"Failed to check that item is a directory: " << Utility::formatStdError(path, ec));
        }
        return success;
    }

    itemType.nodeType = isDir ? NodeType::Directory : NodeType::File;

    return true;
}

bool IoHelper::getItemTypeAndProcessIoError(const SyncPath &path, ItemType &itemType,
                                            const std::source_location &location) noexcept {
    if (!getItemType(path, itemType)) {
        LOGW_WARN(logger(), CommonUtility::s2ws(toString(location))
                                    << L"Error in IoHelper::getItemType for " << Utility::formatIoError(path, itemType.ioError));
        return false;
    }

    if (itemType.ioError == IoError::NoSuchFileOrDirectory) {
        LOGW_WARN(logger(), CommonUtility::s2ws(toString(location))
                                    << L"Item does not exist anymore: " << Utility::formatSyncPath(path));
        return true;
    } else if (itemType.ioError == IoError::AccessDenied) {
        LOGW_WARN(logger(), CommonUtility::s2ws(toString(location))
                                    << L"Item misses search permission: " << Utility::formatSyncPath(path));
        return true;
    } else if (itemType.ioError != IoError::Success) {
        // Should not happen
        LOGW_WARN(logger(), CommonUtility::s2ws(toString(location)) << L"Unexpected error in IoHelper::getItemType: "
                                                                    << Utility::formatIoError(path, itemType.ioError));
        assert(false);
        return false;
    }

    return true;
}

#ifndef KD_WINDOWS
bool IoHelper::getValidDataLength(const SyncPath &path, uint64_t &validDataLength, IoError &ioError) {
    return getFileSize(path, validDataLength, ioError) && ioError == IoError::Success;
}

bool IoHelper::isFileOpenForWriting(const SyncPath &, bool &isOpenForWriting, IoError &ioError) {
    isOpenForWriting = false;
    ioError = IoError::Success;
    return true;
}
#endif

bool IoHelper::getFileSize(const SyncPath &path, uint64_t &size, IoError &ioError) {
    size = 0;
    ioError = IoError::Unknown;

    ItemType itemType;
    const bool success = getItemType(path, itemType);
    ioError = itemType.ioError;
    if (!success) {
        LOGW_WARN(logger(), L"Error in IoHelper::getItemType for " << Utility::formatSyncPath(path));
        return false;
    }

    if (ioError != IoError::Success) {
        LOGW_DEBUG(logger(), L"Failed to get item type for " << Utility::formatSyncPath(path));
        return isExpectedError(ioError);
    }

    if (itemType.nodeType == NodeType::Directory) {
        LOGW_WARN(logger(), L"Logic error for " << Utility::formatSyncPath(path));
        ioError = IoError::IsADirectory;
        return false;
    }

    switch (itemType.linkType) {
        case LinkType::Symlink:
            // The size of a symlink file is the target path length
            size = itemType.targetPath.native().length();
            break;
        case LinkType::Junction:
            // The size of a junction is 0 (consistent with IoHelper::getFileStat)
            size = 0;
            break;
        default:
            if (itemType.nodeType != NodeType::File) {
                LOGW_WARN(logger(), L"Logic error for " << Utility::formatSyncPath(path));
                return false;
            }

            std::error_code ec;
            size = _fileSize(path, ec); // The std::filesystem implementation reports the correct size for a MacOSX alias.
            ioError = stdError2ioError(ec);

            if (ioError != IoError::Success) {
                LOGW_DEBUG(logger(), L"Failed to get item type for " << Utility::formatSyncPath(path));
                return isExpectedError(ioError);
            }
    }

    return true;
}

bool IoHelper::getDirectorySize(const SyncPath &path, uint64_t &size, IoError &ioError, unsigned int maxDepth) {
    size = 0;
    ItemType itemType;
    const bool success = getItemType(path, itemType);
    ioError = itemType.ioError;
    if (!success) {
        LOGW_WARN(logger(), L"Error in IoHelper::getItemType for " << Utility::formatSyncPath(path));
        return false;
    }

    if (ioError != IoError::Success) {
        LOGW_DEBUG(logger(), L"Failed to get item type for " << Utility::formatSyncPath(path));
        return isExpectedError(ioError);
    }

    if (itemType.nodeType != NodeType::Directory) {
        LOGW_WARN(logger(), L"Logic error for " << Utility::formatSyncPath(path));
        ioError = IoError::IsAFile;
        return false;
    }

    IoHelper::DirectoryIterator dir;
    IoHelper::getDirectoryIterator(path, true, ioError, dir);
    if (ioError != IoError::Success) {
        LOGW_WARN(logger(), L"Error in DirectoryIterator for " << Utility::formatIoError(path, ioError));
        return isExpectedError(ioError);
    }

    DirectoryEntry entry;
    ioError = IoError::Success;
    bool endOfDirectory = false;
    while (dir.next(entry, endOfDirectory, ioError) && !endOfDirectory) {
        std::error_code ec;
        const auto isSymlink = entry.is_symlink(ec);
        if (ec.value()) {
            LOGW_WARN(logger(),
                      L"Error in std::filesystem::directory_entry::is_symlink " << Utility::formatStdError(entry.path(), ec));
            const auto entryIoError = stdError2ioError(ec);
            if (isExpectedError(entryIoError))
                continue;
            else {
                ioError = entryIoError;
                return false;
            }
        }

        const auto isDirectory = entry.is_directory(ec);
        if (ec.value()) {
            LOGW_WARN(logger(),
                      L"Error in std::filesystem::directory_entry::is_directory " << Utility::formatStdError(entry.path(), ec));
            const auto entryIoError = stdError2ioError(ec);
            if (isExpectedError(entryIoError))
                continue;
            else {
                ioError = entryIoError;
                return false;
            }
        }

        if (!isSymlink && isDirectory) {
            if (maxDepth == 0) {
                LOGW_WARN(logger(), L"Max depth reached in getDirectorySize, skipping deeper directories for "
                                            << Utility::formatSyncPath(path));
                ioError = IoError::MaxDepthExceeded;
                return isExpectedError(ioError);
            }
            uint64_t entrySize = 0;
            if (!getDirectorySize(entry.path(), entrySize, ioError, maxDepth - 1)) {
                LOGW_WARN(logger(), L"Error in IoHelper::getDirectorySize for " << Utility::formatSyncPath(entry.path()));
                return false;
            }

            if (ioError != IoError::Success) {
                if (isExpectedError(ioError)) {
                    // Ignore the directory
                    LOGW_DEBUG(logger(), L"Failed to get directory size, ignoring " << Utility::formatSyncPath(entry.path()));
                    continue;
                } else {
                    LOGW_WARN(logger(), L"Failed to get directory size for " << Utility::formatSyncPath(entry.path()));
                    return false;
                }
            }

            size += entrySize;
            continue;
        }

        uint64_t entrySize = 0;
        if (!getFileSize(entry.path(), entrySize, ioError)) {
            LOGW_WARN(logger(), L"Error in IoHelper::getFileSize for " << Utility::formatSyncPath(entry.path()));
            return false;
        }

        if (ioError != IoError::Success) {
            if (isExpectedError(ioError)) {
                // Ignore the file
                LOGW_DEBUG(logger(), L"Failed to get file size, ignoring " << Utility::formatSyncPath(entry.path()));
                continue;
            } else {
                LOGW_WARN(logger(), L"Failed to get file size for " << Utility::formatSyncPath(entry.path()));
                return false;
            }
        }

        size += entrySize;
    }

    if (ioError != IoError::Success) {
        LOGW_WARN(logger(), L"Error in DirectoryIterator for " << Utility::formatIoError(path, ioError));
        return isExpectedError(ioError);
    }

    return true;
}

bool IoHelper::checkIfPathExists(const SyncPath &path, bool &exists, IoError &ioError,
                                 [[maybe_unused]] const PathCheckOption option) noexcept {
    exists = false;
    ioError = IoError::Success;
    std::error_code ec;

    [[maybe_unused]] const auto status = std::filesystem::symlink_status(path, ec); // symlink_status does not follow symlinks.

    ioError = stdError2ioError(ec);
    if (ioError == IoError::NoSuchFileOrDirectory) {
        ioError = IoError::Success;
        return true;
    }

    exists = ioError != IoError::FileNameTooLong;

#if defined(KD_MACOS) || defined(KD_WINDOWS)
    if (exists && option == PathCheckOption::Sensitive) {
        // Case & encoding check
        // NB:
        // - On Windows, the standard check is encoding insensitive
        // - On macOS, the standard check is case & encoding insensitive
        return _checkIfPathExistsSensitive(path, status, exists, ioError);
    }
#endif

    return ioError == IoError::Success || ioError == IoError::FileNameTooLong || isExpectedError(ioError);
}

bool IoHelper::checkIfPathExistsWithSameNodeId(const SyncPath &path, const NodeId &nodeId, bool &existsWithSameId,
                                               NodeId &otherNodeId, IoError &ioError, PathCheckOption option) noexcept {
    existsWithSameId = false;
    otherNodeId.clear();
    ioError = IoError::Success;

    bool exists = false;
    if (!checkIfPathExists(path, exists, ioError, option)) {
        return false;
    }

    if (exists) {
        // Check nodeId
        if (!getNodeId(path, otherNodeId)) {
            LOGW_WARN(logger(), L"Error in IoHelper::getNodeId for " << Utility::formatSyncPath(path));
        }

        existsWithSameId = (nodeId == otherNodeId);
    }

    return true;
}

bool IoHelper::getFileStat(const SyncPath &path, FileStat *const filestat, IoError &ioError, PathCheckOption option) noexcept {
    ioError = IoError::Success;

    bool exists = false;
    if (!checkIfPathExists(path, exists, ioError, option)) {
        return false;
    }

    if (!exists) {
        if (ioError == IoError::Success) ioError = IoError::NoSuchFileOrDirectory;
        return true;
    }

    return _getFileStat(path, filestat, ioError);
}

void IoHelper::getFileStat(const SyncPath &path, FileStat *const buf, bool &exists, const PathCheckOption option) {
    exists = true;
    auto ioError = IoError::Success;
    if (!getFileStat(path, buf, ioError, option)) {
        throw std::runtime_error("IoHelper::getFileStat error: " + toString(ioError));
    }

    exists = (ioError != IoError::NoSuchFileOrDirectory) && (ioError != IoError::FileNameTooLong);
}

IoError IoHelper::setLastModifiedTime(const SyncPath &absoluteLocalPath, SyncTime lastModifiedTime) noexcept {
    // Check that the item exists and retrieve its creation date, as setFileDates sets both dates.
    FileStat fileStat;
    IoError ioError = IoError::Success;
    if (!getFileStat(absoluteLocalPath, &fileStat, ioError, PathCheckOption::Insensitive)) return ioError;
    if (ioError != IoError::Success) return ioError; // The item does not exist or another expected error occurred.

    // Check whether the item is a symlink, so that setFileDates does not follow it.
    ItemType itemType;
    if (!getItemType(absoluteLocalPath, itemType)) return itemType.ioError;

    return setFileDates(absoluteLocalPath, fileStat.creationTime, lastModifiedTime, itemType.linkType == LinkType::Symlink);
}

IoError IoHelper::getFileChecksum(const SyncPath &path, std::string &checksum, size_t chunkSize /*= 0*/) noexcept {
    using enum IoError;
    checksum.clear();

    try {
        std::error_code ec;
        const bool isSymlink = _isSymlink(path, ec);
        if (const IoError ioError = stdError2ioError(ec); ioError != IoError::Success) return ioError;
        if (isSymlink) return IoError::InvalidArgument;

#if defined(KD_MACOS)
        bool isAlias = false;
        if (auto aliasError = Success; !IoHelper::_checkIfItemIsSymLinkOrAlias(path, isAlias, aliasError)) return aliasError;
        if (isAlias) return InvalidArgument;
#endif

        const bool chunked = chunkSize != 0;
        if (!chunked) {
            constexpr size_t defaultBufferSize = 8 * 1024 * 1024;
            chunkSize = defaultBufferSize;
        }

        std::ifstream ifs;
        if (auto openError = IoError::Success; !IoHelper::openFile(path, ifs, openError) || !ifs) return openError;

        std::vector<char> buffer(chunkSize);

        XXH3_state_t *state = XXH3_createState();
        if (state == nullptr) {
            return IoError::Unknown;
        }

        if (XXH3_64bits_reset(state) == XXH_ERROR) {
            (void) XXH3_freeState(state);
            return Unknown;
        }

        std::streamsize readBytes(0);
        while ((readBytes = ifs.read(buffer.data(), static_cast<std::streamsize>(buffer.size())).gcount()) > 0) {
            if (chunked) {
                const auto chunkHash = Utility::computeXxHash(buffer.data(), static_cast<size_t>(readBytes));
                if (XXH3_64bits_update(state, chunkHash.data(), chunkHash.length()) == XXH_ERROR) {
                    (void) XXH3_freeState(state);
                    return Unknown;
                }
            } else {
                if (XXH3_64bits_update(state, buffer.data(), static_cast<size_t>(readBytes)) == XXH_ERROR) {
                    (void) XXH3_freeState(state);
                    return Unknown;
                }
            }
        }

        if (ifs.bad()) {
            (void) XXH3_freeState(state);
            return Unknown;
        }

        const XXH64_hash_t hash = XXH3_64bits_digest(state);
        (void) XXH3_freeState(state);

        checksum = (chunked ? "N:xxh3:" : "xxh3:") + Utility::xxHashToStr(hash);
        return Success;
    } catch (const std::bad_alloc &) {
        LOGW_WARN(logger(), L"Memory allocation failed in getFileChecksum");
        return IoError::Unknown;
    } catch (const std::exception &e) {
        LOGW_WARN(logger(), L"Exception in getFileChecksum: " << CommonUtility::s2ws(e.what()));
        return IoError::Unknown;
    } catch (...) {
        LOGW_WARN(logger(), L"Unknown exception in getFileChecksum");
        return IoError::Unknown;
    }

    return IoError::Success;
}

bool IoHelper::checkIfFileChanged(const SyncPath &path, int64_t previousSize, SyncTime previousMtime,
                                  SyncTime previousCreationTime, bool &changed, IoError &ioError) noexcept {
    changed = false;

    FileStat fileStat;
    if (!getFileStat(path, &fileStat, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(logger(), L"Error in IoHelper::getFileStat: " << Utility::formatIoError(path, ioError));
        return false;
    }

    if (ioError != IoError::Success) {
        return isExpectedError(ioError);
    }

    changed = (previousSize != fileStat.size) || (previousMtime != fileStat.modificationTime) ||
              (previousCreationTime != fileStat.creationTime);

    return true;
}

bool IoHelper::checkIfIsHiddenFile(const SyncPath &path, bool checkAncestors, bool &isHidden, IoError &ioError) noexcept {
    ioError = IoError::Success;
    isHidden = false;

    if (!checkAncestors) {
        return _checkIfIsHiddenFile(path, isHidden, ioError);
    }

    // Check if any item in path is hidden
    SyncPath tmpPath = path;
    SyncPath parentPath = tmpPath.parent_path();
    while (tmpPath != parentPath) {
        if (!_checkIfIsHiddenFile(tmpPath, isHidden, ioError)) {
            return false;
        }

        if (isHidden) {
            break;
        }

        tmpPath = parentPath;
        parentPath = tmpPath.parent_path();
    }

    return true;
}

bool IoHelper::checkIfIsHiddenFile(const SyncPath &path, bool &isHidden, IoError &ioError) noexcept {
    return checkIfIsHiddenFile(path, true, isHidden, ioError);
}

IoError IoHelper::checkIfPathTraversesLink(const SyncPath &path, const SyncPath &syncRootPath, bool &traversesLink,
                                           SyncPath &linkPath) noexcept {
    traversesLink = false;
    linkPath.clear();

    if (syncRootPath.empty()) return IoError::Success;

    if (!CommonUtility::isDescendantOrEqual(path, syncRootPath)) {
        LOGW_WARN(logger(), L"Path " << Utility::formatSyncPath(path) << L" is not located under the sync root "
                                     << Utility::formatSyncPath(syncRootPath));
        return IoError::InvalidArgument;
    }

    // Reject parent references below the sync root, e.g. "/sync_root/../outside". The path is intentionally not normalized,
    // since lexical normalization could hide the traversal of a link (e.g. "/sync_root/link/..").
    auto componentIt = path.begin();
    const SyncPath rootPath = CommonUtility::trimTrailingSeparator(syncRootPath);
    std::advance(componentIt, std::distance(rootPath.begin(), rootPath.end()));
    for (; componentIt != path.end(); ++componentIt) {
        if (*componentIt == Str("..")) {
            LOGW_WARN(logger(), L"Path " << Utility::formatSyncPath(path) << L" contains a parent reference");
            return IoError::InvalidArgument;
        }
    }

    // Check each ancestor directory of `path` located strictly below the sync root, from the closest to the farthest. The final
    // component of the path is ignored.
    for (SyncPath tmpPath = path.parent_path(); CommonUtility::isStrictDescendant(tmpPath, syncRootPath);
         tmpPath = tmpPath.parent_path()) {
        ItemType itemType;
        if (auto result = getItemTypeAndProcessIoError(tmpPath, itemType); !result || itemType.ioError != IoError::Success) {
            return itemType.ioError;
        }

        if (isLinkFollowedByDefault(itemType.linkType)) {
            linkPath = tmpPath;
            traversesLink = true;
            LOGW_WARN(logger(),
                      L"Path " << Utility::formatSyncPath(path) << L" traverses the link " << Utility::formatSyncPath(linkPath));
            return IoError::PathContainsSymlink;
        }
    }

    return IoError::Success;
}

IoError IoHelper::checkIfPathTraversesLink(const SyncPath &path, const SyncPath &syncRootPath) noexcept {
    bool traversesLink = false;
    SyncPath linkPath;
    return checkIfPathTraversesLink(path, syncRootPath, traversesLink, linkPath);
}

bool IoHelper::checkIfIsDirectory(const SyncPath &path, bool &isDirectory, IoError &ioError) noexcept {
    isDirectory = false;

    ItemType itemType;
    const bool success = getItemType(path, itemType);
    ioError = itemType.ioError;

    if (!success) {
        LOGW_WARN(logger(), L"Error in IoHelper::getItemType: " << Utility::formatIoError(path, ioError));
        return false;
    }

    isDirectory = itemType.nodeType == NodeType::Directory;

    return true;
}

bool IoHelper::createDirectory(const SyncPath &path, const bool recursive, IoError &ioError,
                               const SyncPath &syncRootPath /*= {}*/) noexcept {
    if (!syncRootPath.empty()) {
        // Validate the whole path before shortening it to its first missing component: parent references (..) located below
        // a missing ancestor would otherwise escape the check, as the shortening discards them, while create_directories
        // still receives the whole path and resolves them once the missing ancestors have been created.
        ioError = IoHelper::checkIfPathTraversesLink(path, syncRootPath);
        if (ioError != IoError::Success && ioError != IoError::NoSuchFileOrDirectory) {
            LOGW_WARN(logger(), L"Error in IoHelper::checkIfPathTraversesLink: " << Utility::formatIoError(path, ioError));
            return false;
        }

        // Some ancestors of `path` may not exist yet (e.g. recursive creation). Only the deepest existing ancestor and its own
        // ancestors can be links, so the check is done on the first missing component of `path` (or on `path` itself).
        SyncPath firstMissingPath = path;
        if (recursive) {
            for (SyncPath ancestorPath = path.parent_path(); CommonUtility::isStrictDescendant(ancestorPath, syncRootPath);
                 ancestorPath = ancestorPath.parent_path()) {
                bool exists = false;
                if (!checkIfPathExists(ancestorPath, exists, ioError, PathCheckOption::Insensitive)) return false;
                if (exists) break;
                firstMissingPath = ancestorPath;
            }
        }

        ioError = IoHelper::checkIfPathTraversesLink(firstMissingPath, syncRootPath);
        if (ioError != IoError::Success) {
            LOGW_WARN(logger(),
                      L"Error in IoHelper::checkIfPathTraversesLink: " << Utility::formatIoError(firstMissingPath, ioError));
            return false;
        }
    }

    std::error_code ec;
    const bool creationSuccess =
            recursive ? std::filesystem::create_directories(path, ec) : std::filesystem::create_directory(path, ec);
    ioError = stdError2ioError(ec);

    if (!creationSuccess && ioError == IoError::Success) {
        // The directory wasn't created because it already existed,
        // see https://en.cppreference.com/w/cpp/filesystem/create_directory
        ioError = IoError::DirectoryExists;
    }

    return creationSuccess;
}

bool IoHelper::moveItem(const SyncPath &sourcePath, const SyncPath &destinationPath, IoError &ioError,
                        const SyncPath &syncRootPath /*= {}*/) noexcept {
    return renameItem(sourcePath, destinationPath, ioError, syncRootPath);
}

IoError IoHelper::moveItem(const SyncPath &sourcePath, const SyncPath &destinationPath,
                           const SyncPath &syncRootPath /*= {}*/) noexcept {
    return renameItem(sourcePath, destinationPath, syncRootPath);
}

bool IoHelper::renameItem(const SyncPath &sourcePath, const SyncPath &destinationPath, IoError &ioError,
                          const SyncPath &syncRootPath /*= {}*/) noexcept {
    ioError = renameItem(sourcePath, destinationPath, syncRootPath);
    return ioError == IoError::Success;
}

IoError IoHelper::renameItem(const SyncPath &sourcePath, const SyncPath &destinationPath,
                             const SyncPath &syncRootPath /*= {}*/) noexcept {
    // Refuse to move an item if one of the intermediate components of the source or destination path is a link that would be
    // followed by the operating system during the move. This check is intentionally not bypassable with bypassCheck().
    for (const SyncPath &path: {sourcePath, destinationPath}) {
        if (const auto ioError = IoHelper::checkIfPathTraversesLink(path, syncRootPath); ioError != IoError::Success) {
            LOGW_WARN(logger(), L"Error in IoHelper::checkIfPathTraversesLink: " << Utility::formatIoError(path, ioError));
            return ioError;
        }
    }

    std::error_code ec;
    _rename(sourcePath, destinationPath, ec);
    return stdError2ioError(ec);
}

bool IoHelper::deleteItem(const SyncPath &path, IoError &ioError, const SyncPath &syncRootPath /*= {}*/) noexcept {
    // If `path` itself is a link, the link is removed, not its target. However, links found among the ancestors of `path`
    // would be followed by the operating system during path resolution, possibly removing items outside the expected tree:
    // such paths are rejected.
    ioError = IoHelper::checkIfPathTraversesLink(path, syncRootPath);
    if (ioError != IoError::Success) {
        LOGW_WARN(logger(), L"Error in IoHelper::checkIfPathTraversesLink: " << Utility::formatIoError(path, ioError));
        return false;
    }

    std::error_code ec;
    (void) std::filesystem::remove_all(
            path,
            ec); // No error is raised if the path does not exist, see https://en.cppreference.com/w/cpp/filesystem/remove_all
    ioError = stdError2ioError(ec);
    if (ec) {
        LOGW_WARN(logger(), L"Error in std::filesystem::remove_all: " << Utility::formatStdError(path, ec));
    } else {
        LOGW_DEBUG(logger(), L"Item deleted: " << Utility::formatSyncPath(path));
    }

    return ioError == IoError::Success;
}

ExitInfo IoHelper::deleteItemAtomically(const SyncPath &path, const std::shared_ptr<CacheDirectory> cacheDirectory) noexcept {
    SyncPath cacheDirectoryPath;
    if (!cacheDirectory) return {ExitCode::LogicError, ExitCause::InvalidArgument};

    // If the cache directory is invalid and if the path does not exist, return success.
    if (const auto exitInfo = cacheDirectory->path(cacheDirectoryPath); !exitInfo) {
        bool sourceItemExists = true;
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        const auto checkOption = PathCheckOption::Insensitive;
#elif defined(KD_LINUX)
        const auto checkOption = PathCheckOption::Sensitive;
#endif
        if (auto checkIfPathExistsError = IoError::Success;
            checkIfPathExists(path, sourceItemExists, checkIfPathExistsError, checkOption) && !sourceItemExists) {
            return ExitCode::Ok;
        }
        return exitInfo;
    }

    const SyncPath destPath = cacheDirectoryPath / CacheDirectory::createTmpFileName();
    // Refuse to move an item that is not located under the sync directory or whose path traverses a symbolic link: the
    // rename operation would otherwise follow the link and move an item located outside of the sync directory into the
    // cache directory, where it would be permanently deleted.
    const SyncPath &syncRootPath = cacheDirectory->syncDirectoryPath();
    auto ioError = IoError::Success;
    (void) IoHelper::renameItem(path, destPath, ioError, syncRootPath);
    if (ioError != IoError::Success && ioError != IoError::NoSuchFileOrDirectory) {
        LOGW_WARN(logger(), L"Error in IoHelper::renameItem: source " << Utility::formatSyncPath(path) << L", destination "
                                                                      << Utility::formatSyncPath(destPath) << L", error: "
                                                                      << Utility::formatIoError(ioError));
    }

    // If `ioError` is `NoSuchFileOrDirectory`, this is due to a non-existent source item or to a non-existent parent
    // directory of the rename target. Check if the source item exists. If it does not exist, return success.
    if (ioError == IoError::NoSuchFileOrDirectory) {
        bool sourceItemExists = true;
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        const auto checkOption = PathCheckOption::Insensitive;
#elif defined(KD_LINUX)
        const auto checkOption = PathCheckOption::Sensitive;
#endif
        if (auto checkIfPathExistsError = IoError::Success;
            !checkIfPathExists(path, sourceItemExists, checkIfPathExistsError, checkOption)) {
            LOGW_WARN(logger(),
                      L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(path, checkIfPathExistsError));
            return ExitInfo{ExitCode::SystemError, ExitCause::Unknown};
        }
        if (!sourceItemExists) return ExitCode::Ok;
    }

    if (ioError == IoError::Success) {
        LOGW_DEBUG(logger(),
                   L"Item deleted (moved outside the sync folder, deletion pending): " << Utility::formatSyncPath(path));

        if (!deleteItem(destPath, ioError, syncRootPath) || ioError != IoError::Success) {
            LOGW_DEBUG(logger(), L"Error in IoHelper::deleteItem: "
                                         << Utility::formatIoError(destPath, ioError)
                                         << L". The item will be deleted later by the cache directory cleanup process.");
        }
        return ExitCode::Ok;
    }

    return toExitInfo(ioError);
}

bool IoHelper::deleteItem(const SyncPath &path, const SyncPath &syncRootPath /*= {}*/) noexcept {
    auto ioError = IoError::Unknown;
    return IoHelper::deleteItem(path, ioError, syncRootPath);
}

bool IoHelper::copyFileOrDirectory(const SyncPath &sourcePath, const SyncPath &destinationPath, IoError &ioError,
                                   const SyncPath &syncRootPath /*= {}*/) noexcept {
    ioError = IoHelper::checkIfPathTraversesLink(destinationPath, syncRootPath);
    if (ioError != IoError::Success) {
        LOGW_WARN(logger(), L"Error in IoHelper::checkIfPathTraversesLink: " << Utility::formatIoError(destinationPath, ioError));
        return false;
    }

    // Get the destination type.
    ItemType destinationType;
    if (!getItemType(destinationPath, destinationType)) {
        LOGW_WARN(logger(),
                  L"Error in IoHelper::getItemType: " << Utility::formatIoError(destinationPath, destinationType.ioError));
        ioError = destinationType.ioError;
        return false;
    }

    std::error_code ec;
    if (destinationType.ioError == IoError::Success && isLink(destinationType.linkType)) {
        // Remove the destination path.
        if (!deleteItem(destinationPath, ioError, syncRootPath)) {
            LOGW_WARN(logger(), L"Error in IoHelper::deleteItem: " << Utility::formatIoError(destinationPath, ioError));
            return false;
        }
    }

#if defined(KD_WINDOWS)
    if (destinationType.ioError == IoError::Success && destinationType.nodeType == NodeType::File &&
        !isLink(destinationType.linkType)) {
        const auto sourceStatus = std::filesystem::symlink_status(sourcePath, ec);
        if (ec) {
            ioError = stdError2ioError(ec);
            LOGW_WARN(logger(), L"Error in std::filesystem::symlink_status: " << Utility::formatStdError(sourcePath, ec));
            return false;
        }
        if (std::filesystem::is_regular_file(sourceStatus) &&
            _copyExistingFile(sourcePath, destinationPath,
                              ioError)) { // Avoid std::filesystem::copy's file identity check, which can fail on exFAT.
            return true;
        }
        // Fall back to std::filesystem::copy
    }
#endif

    // Copy the source path to the destination path
    // - Overwrite if the destination path already exists
    // - Copy recursively if it is a directory
    // - Allow symlinks copy
    std::filesystem::copy(sourcePath, destinationPath,
                          std::filesystem::copy_options::overwrite_existing | std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::copy_symlinks,
                          ec);
    ioError = IoHelper::stdError2ioError(ec);

    return ioError == IoError::Success;
}

bool IoHelper::getDirectoryIterator(const SyncPath &path, const bool recursive, IoError &ioError, DirectoryIterator &iterator,
                                    const bool skipPermissionDenied) noexcept {
    iterator = DirectoryIterator(path, recursive, ioError, skipPermissionDenied);
    return ioError == IoError::Success;
}

bool IoHelper::getRecursiveDirectoryIterator(const SyncPath &path, IoError &ioError, DirectoryIterator &iterator,
                                             const bool skipPermissionDenied) noexcept {
    return getDirectoryIterator(path, true, ioError, iterator, skipPermissionDenied);
}

bool IoHelper::getDirectoryEntry(const SyncPath &path, IoError &ioError, DirectoryEntry &entry) noexcept {
    std::error_code ec;
    entry = std::filesystem::directory_entry(path, ec);
    ioError = stdError2ioError(ec);
    return ioError == IoError::Success;
}

bool IoHelper::getPathWithCanonicalParent(const SyncPath &path, SyncPath &canonicalPath, IoError &ioError) noexcept {
    canonicalPath.clear();
    ioError = IoError::Success;

    std::error_code ec;
    const SyncPath canonicalParentPath = std::filesystem::canonical(path.parent_path(), ec);
    ioError = stdError2ioError(ec);

    if (ec) {
        LOGW_WARN(logger(), L"Error in std::filesystem::canonical: " << Utility::formatStdError(path.parent_path(), ec));
        return false;
    }

    canonicalPath = canonicalParentPath / path.filename();

    return true;
}

bool IoHelper::createSymlink(const SyncPath &targetPath, const SyncPath &path, const bool isFolder, IoError &ioError,
                             const SyncPath &syncRootPath /*= {}*/) noexcept {
    if (targetPath == path) {
        LOGW_DEBUG(logger(), L"Cannot create symlink on itself: " << Utility::formatSyncPath(path));
        ioError = IoError::InvalidArgument;
        return false;
    }

    if (targetPath.empty()) {
        LOGW_DEBUG(logger(), L"Cannot create symlink on an empty target: " << Utility::formatSyncPath(path));
        ioError = IoError::InvalidArgument;
        return false;
    }

    ioError = IoHelper::checkIfPathTraversesLink(path, syncRootPath);
    if (ioError != IoError::Success) {
        LOGW_WARN(logger(), L"Error in IoHelper::checkIfPathTraversesLink: " << Utility::formatIoError(path, ioError));
        return false;
    }

    std::error_code ec;
    if (isFolder) {
        LOGW_DEBUG(logger(), L"Create directory symlink: target " << Utility::formatSyncPath(targetPath) << L", "
                                                                  << Utility::formatSyncPath(path));
        std::filesystem::create_directory_symlink(targetPath, path, ec);
    } else {
        LOGW_DEBUG(logger(), L"Create file symlink: target " << Utility::formatSyncPath(targetPath) << L", "
                                                             << Utility::formatSyncPath(path));
        std::filesystem::create_symlink(targetPath, path, ec);
    }

    ioError = stdError2ioError(ec);

    return ioError == IoError::Success;
}

// DirectoryIterator

IoHelper::DirectoryIterator::DirectoryIterator(const SyncPath &directoryPath, bool recursive, IoError &ioError,
                                               bool skipPermissionDenied) :
    _recursive(recursive),
    _directoryPath(directoryPath) {
    ioError = IoError::Success;

    const auto option = skipPermissionDenied ? DirectoryOptions::skip_permission_denied : DirectoryOptions::none;
    std::error_code ec;

    try {
        _dirIterator = std::filesystem::begin(std::filesystem::recursive_directory_iterator(directoryPath, option, ec));
    } catch (const std::bad_alloc &e) {
        LOG_WARN(logger(), "Exception caught in std::filesystem::recursive_directory_iterator: error=" << e.what());
        ioError = IoError::InvalidDirectoryIterator;
        _invalid = true;
        return;
    } catch (...) {
        LOG_WARN(logger(), "Exception caught in std::filesystem::recursive_directory_iterator.");
        ioError = IoError::InvalidDirectoryIterator;
        _invalid = true;
        return;
    }

    if (ec) {
        LOGW_WARN(logger(),
                  L"Error in std::filesystem::recursive_directory_iterator: " << Utility::formatStdError(directoryPath, ec));
        ioError = IoHelper::stdError2ioError(ec);
        _invalid = true;
    }
}


bool IoHelper::DirectoryIterator::next(DirectoryEntry &nextEntry, bool &endOfDirectory, IoError &ioError) {
    endOfDirectory = false;
    ioError = IoError::Success;

    if (_invalid) {
        ioError = IoError::InvalidDirectoryIterator;
        return false;
    }

    if (_directoryPath == "") {
        ioError = IoError::InvalidArgument;
        return false;
    }

    const auto dirIteratorEnd = std::filesystem::end(_dirIterator);
    if (_dirIterator == dirIteratorEnd) {
        endOfDirectory = true;
        return true;
    }

    if (!_recursive) {
        disableRecursionPending();
    }

    if (!_firstElement) {
        const auto prevEntryPath = (*_dirIterator).path();

        std::error_code ec;
        try {
            (void) _dirIterator.increment(ec);
        } catch (const std::bad_alloc &e) {
            LOG_WARN(logger(),
                     "Exception caught in std::filesystem::recursive_directory_iterator::increment: error=" << e.what());
            ioError = IoError::InvalidDirectoryIterator;
            _invalid = true;
            return false;
        } catch (...) {
            LOG_WARN(logger(), "Exception caught in std::filesystem::recursive_directory_iterator::increment.");
            ioError = IoError::InvalidDirectoryIterator;
            _invalid = true;
            return false;
        }

        if (ec) {
            LOGW_WARN(logger(), L"Error in recursive_directory_iterator::increment: previous "
                                        << Utility::formatStdError(prevEntryPath, ec));
            ioError = IoHelper::stdError2ioError(ec);
            if (ioError == IoError::Unknown) {
                // TODO: once known, manage this error in IoHelper::stdError2ioError
                const std::string message = "ec=" + std::to_string(ec.value());
                sentry::Handler::captureMessage(sentry::Level::Warning, "recursive_directory_iterator::increment error", message);
                ioError = IoError::FileOrDirectoryCorrupted;
            }
            _invalid = true;
            return false;
        }
    } else {
        _firstElement = false;
    }

    if (_dirIterator != dirIteratorEnd) {
#if defined(KD_WINDOWS)
        // skip_permission_denied doesn't work on Windows
        try {
            bool dummy = _dirIterator->exists();
            (void) dummy;
            nextEntry = *_dirIterator;
            return true;
        } catch (std::filesystem::filesystem_error &) {
            disableRecursionPending();
            return next(nextEntry, endOfDirectory, ioError);
        }
#endif
        nextEntry = *_dirIterator;
    } else {
        endOfDirectory = true;
    }

    return true;
}

void IoHelper::DirectoryIterator::disableRecursionPending() {
    if (_dirIterator != std::filesystem::end(_dirIterator)) _dirIterator.disable_recursion_pending();
}

ExitInfo IoHelper::toExitInfo(const IoError ioError, const ExitInfo &defaultExitInfo) {
    switch (ioError) {
        case IoError::Success:
            return ExitCode::Ok;
        case IoError::AccessDenied:
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        case IoError::FileOrDirectoryCorrupted:
            return {ExitCode::SystemError, ExitCause::FileOrDirectoryCorrupted};
        case IoError::NoSuchFileOrDirectory:
            return {ExitCode::SystemError, ExitCause::NotFound};
        case IoError::DirectoryExists:
            return {ExitCode::SystemError, ExitCause::DirExists};
        case IoError::FileExists:
            return {ExitCode::SystemError, ExitCause::FileExists};
        case IoError::PathContainsSymlink:
            return {ExitCode::SystemError, ExitCause::PathContainsSymlink};
        case IoError::HardlinkNotSupported:
            return {ExitCode::SystemError, ExitCause::HardlinkNotSupported};
        case IoError::DiskFull:
            return {ExitCode::SystemError, ExitCause::NotEnoughDiskSpace};
        case IoError::FileNameTooLong:
            return {ExitCode::SystemError, ExitCause::InvalidName};
        default:
            return defaultExitInfo;
    }
}

#ifndef KD_WINDOWS
// See iohelper_win.cpp for the Windows implementation
bool IoHelper::setRights(const SyncPath &path, bool read, bool write, bool exec, IoError &ioError) noexcept {
    return _setRightsStd(path, read, write, exec, ioError);
}

IoError IoHelper::setRights(const SyncPath &path, const bool read, const bool write, const bool exec) noexcept {
    IoError ioError = IoError::Unknown;
    (void) setRights(path, read, write, exec, ioError);
    return ioError;
}
#endif

bool IoHelper::_setRightsStd(const SyncPath &path, bool read, bool write, bool exec, IoError &ioError) noexcept {
    ioError = IoError::Success;
    std::filesystem::perms perms = std::filesystem::perms::none;
    if (read) {
        perms |= std::filesystem::perms::owner_read;
    }
    if (write) {
        perms |= std::filesystem::perms::owner_write;
    }
    if (exec) {
        perms |= std::filesystem::perms::owner_exec;
    }

    std::error_code ec;
    std::filesystem::permissions(path, perms, ec);
    if (ec) {
        ioError = posixError2ioError(ec.value());
        return isExpectedError(ioError);
    }

    return true;
}

#if defined(KD_MACOS) || defined(KD_LINUX)
NodeType IoHelper::getTargetNodeType(const SyncPath &path) {
    auto nodeType = NodeType::Unknown;
    if (struct stat sbTarget; stat(path.string().c_str(), &sbTarget) >= 0) {
        nodeType = S_ISDIR(sbTarget.st_mode) ? NodeType::Directory : NodeType::File;
    }

    return nodeType;
}
#endif

IoError IoHelper::setReadOnly(const SyncPath &path) noexcept {
    // Retrieve the `exec` right.
    bool dummyRead = false;
    bool dummyWrite = false;
    bool exec = false;
    if (const auto ioError = IoHelper::getRights(path, dummyRead, dummyWrite, exec); ioError != IoError::Success) {
        LOGW_DEBUG(logger(), L"Failed to get rights for " << Utility::formatSyncPath(path));
        return IoError::Unknown;
    }

    // Remove the `write` right and force the `read` right. `exec` right is not modified.
    if (const auto ioError = IoHelper::setRights(path, true, false, exec); ioError != IoError::Success) {
        LOGW_DEBUG(logger(), L"Failed to set rights for " << Utility::formatSyncPath(path));
        return ioError;
    }

    // Lock the file.
    return lock(path);
}

IoError IoHelper::setFullAccess(const SyncPath &path) noexcept {
    // Retrieve `exec` rights. It is not modified by this method.
    bool dummyRead = false;
    bool dummyWrite = false;
    bool exec = true;
    if (const auto ioError = IoHelper::getRights(path, dummyRead, dummyWrite, exec); ioError != IoError::Success) {
        LOGW_DEBUG(logger(), L"Failed to get rights for " << Utility::formatIoError(path, ioError));
        // This is the best effort to re-apply the existing exec rights, therefore we do not return in case of error.
    }

    // The file must be unlocked before changing its access rights.
    if (const auto ioError = unlock(path); ioError != IoError::Success) {
        return ioError;
    }

    // Set full access rights.
    if (const auto ioError = IoHelper::setRights(path, true, true, exec); ioError != IoError::Success) {
        LOGW_DEBUG(logger(), L"Failed to set rights for " << Utility::formatIoError(path, ioError));
        return ioError;
    }

    return IoError::Success;
}

IoError IoHelper::getWeakCanonicalPath(const SyncPath &path, SyncPath &canonicalPath) noexcept {
    std::error_code ec;
    canonicalPath = std::filesystem::weakly_canonical(path, ec);
    if (ec) {
        LOGW_WARN(logger(), L"Failed to get canonical: " << Utility::formatStdError(path, ec));
        return stdError2ioError(ec);
    }

    return IoError::Success;
}

} // namespace KDC
