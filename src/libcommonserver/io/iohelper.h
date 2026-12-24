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

#include "utility/types.h"

#include "libcommon/utility/utility.h"

#include "libcommonserver/log/log.h"

#if defined(KD_WINDOWS)
#include <AccCtrl.h>
#endif

namespace KDC {

#if defined(KD_MACOS)
namespace litesync_attrs {

//! Item status
static constexpr std::string_view status("com.infomaniak.drive.desktopclient.litesync.status");
//! Request
static constexpr std::string_view pinState("com.infomaniak.drive.desktopclient.litesync.pinstate");

//! The status of a dehydrated item
static constexpr std::string_view statusOnline("O");
//! The status of an hydrated item
static constexpr std::string_view statusOffline("F");
//! The status of a file during hydration is Hxx where xx is the % of progress
static constexpr std::string_view statusHydrating("H");

//! The placeholder’s content must be dehydrated
static constexpr std::string_view pinStateUnpinned("U");
//! The placeholder’s content must be hydrated
static constexpr std::string_view pinStatePinned("P");
//! The placeholder will not be synced
static constexpr std::string_view pinStateExcluded("E");

} // namespace litesync_attrs
#endif

class CacheDirectory;
struct FileStat;

struct IoHelper {
    public:
        class DirectoryIterator {
            public:
                DirectoryIterator(const SyncPath &directoryPath, bool recursive, IoError &ioError,
                                  bool skipPermissionDenied = true);

                DirectoryIterator() = default;
                //! Get the next directory entry.
                /*!
                  \param nextEntry is set with the next directory entry.
                  \param ioError holds the error returned when an underlying OS API call fails.
                  \return true if no error occurred, false otherwise.
                */
                bool next(DirectoryEntry &nextEntry, bool &endOfDirectory, IoError &ioError);
                void disableRecursionPending();

            private:
                bool _recursive = false;
                bool _firstElement = true;
                bool _invalid = false;
                SyncPath _directoryPath;
                std::filesystem::recursive_directory_iterator _dirIterator;
        };

        enum class PathCheckOption {
            Sensitive = 0,
            Insensitive,
            EnumEnd
        };

        static ExitInfo toExitInfo(const IoError ioError,
                                   const ExitInfo &defaultExitInfo = ExitInfo(ExitCode::SystemError, ExitCause::Unknown));

        static PathCheckOption getDefaultPathCheckOption() noexcept {
#if defined(KD_WINDOWS) || defined(KD_MACOS)
            return PathCheckOption::Insensitive;
#elif defined(KD_LINUX)
            return PathCheckOption::Sensitive;
#else
            static_assert(false, "Unknown platform");
            return PathCheckOption::Insensitive;
#endif
        }

        IoHelper() = default;

        inline static void setLogger(const log4cplus::Logger &logger) { _logger = logger; }
        static IoError stdError2ioError(int error) noexcept;
        static IoError stdError2ioError(const std::error_code &ec) noexcept;
        static IoError posixError2ioError(int error) noexcept;

        //! Get the item type of the item indicated by `path`.
        //! Hardlinks are not supported
        /*!
          \param path is the file system path of the inspected item.
          \param itemType is the type of the item indicated by `path`.
          \return true if no unexpected error occurred, false otherwise.
            See isExpectedError for the definition of an expected error.
        */
        [[nodiscard]] static bool getItemType(const SyncPath &path, ItemType &itemType) noexcept;
        [[nodiscard]] static bool getItemTypeAndProcessIoError(
                const SyncPath &path, ItemType &itemType,
                const std::source_location &location = std::source_location::current()) noexcept;

        //! Retrieves the node identifier of the item indicated by a file system path.
        /*!
         \param path is a file system path to a directory entry (we also call it an item).
         \param nodeId is set with the node identifier of the item indicated by path, if the item exists, otherwise an empty
         string. The node identifier is the nodeid of the item on Linux and Mac systems; the Windows file id otherwise.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool getNodeId(const SyncPath &path, NodeId &nodeId) noexcept;

        //! Retrieves the file status of the item indicated by a file system path.
        /*!
         \param path is a file system path to a directory entry (we also call it an item).
         \param filestat is set with the file status of the item indicated by path, if the item exists and the status could be
         successfully retrieved, nullptr otherwise.
         !!! For a symlink, filestat.nodeType is set with the type of the target !!!
         \param ioError holds the error returned when an underlying OS API call fails.
         \param option is an enum value. Set it with PathCheckOption::Sensitive for a case & encoding sensitive check,
         PathCheckOption::Insensitive otherwise.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool getFileStat(const SyncPath &path, FileStat *filestat, IoError &ioError, PathCheckOption option) noexcept;

        // The following prototype throws a std::runtime_error if some unexpected error is encountered when trying to retrieve the
        // file status. This is a convenience function to be used in tests only.
        static void getFileStat(const SyncPath &path, FileStat *filestat, bool &exists, PathCheckOption option);

        //! Get the checksum of the file indicated by `path`.
        /*!
         \param path is a file system path to a directory entry (we also call it an item).
         \param checksum is set with the checksum of the file indicated by `path`, or empty on error.
         \param chunkSize is the size of the chunks to be used for computing the checksum.
         \return the IoError representing the success or failure of the operation.
         */
        static IoError getFileChecksum(const SyncPath &path, std::string &checksum, size_t chunkSize = 0) noexcept;

        //! Check if the item indicated by path has a size or a modification date different from the specified ones.
        /*!
         \param path is a file system path to a directory entry (we also call it an item).
         \param previousSize is a file size in bytes to be checked against.
         \param previousMtime is the previous modification date to be checked against.
         \param previousCreationTime is the previous creation date to be checked against.
         \param ioError holds the error returned when an underlying OS API call fails.
         \param changed is a boolean set with true if the check is successful and the file has changed with respect to size or
         modification time. False otherwise.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool checkIfFileChanged(const SyncPath &path, int64_t previousSize, SyncTime previousMtime,
                                       SyncTime previousCreationTime, bool &changed, IoError &ioError) noexcept;

        //! Check if the item indicated by path is hidden.
        /*!
         \param path is a file system path to a directory entry (we also call it an item).
         \param isHidden is a boolean set true if the item indicated by path is hidden, or if the check failed. Typically, a file
         or directory is hidden if it is not visible in a file finder or in a terminal using a sheer `ls` command.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool checkIfIsHiddenFile(const SyncPath &path, bool checkAncestors, bool &isHidden, IoError &ioError) noexcept;
        static bool checkIfIsHiddenFile(const SyncPath &path, bool &isHidden, IoError &ioError) noexcept;

        static bool isPathOnMountedDisk(const SyncPath &path, bool &isMounted, IoError &ioError) noexcept;

        //! Hides or reveals the item indicated by path.
        /*!
         \param path is a file system path to a directory entry (we also call it an item).
         \param hidden is a boolean indicating whether the item should be hidden or visible (e.g. in a file finder or in a
         terminal when using a sheer `ls` command).
         */
        static void setFileHidden(const SyncPath &path, bool hidden) noexcept;

        //! Checks if the item indicated by the specified path exists.
        /*!
         \param path is the file system path indicating the item to check.
         \param exists is a boolean set with true if an item indicated by the path exists, false otherwise.
         \param ioError holds the error returned when an underlying OS API call fails.
         \param option is an enum value. Set it with PathCheckOption::Sensitive for a case & encoding sensitive check,
         PathCheckOption::Insensitive otherwise.
         \return true if no unexpected error occurred, false otherwise.

         \note This method never sets ioError with `IoError::NoSuchFileOrDirectory`.
         */
        static bool checkIfPathExists(const SyncPath &path, bool &exists, IoError &ioError, PathCheckOption option) noexcept;

        //! Checks if the item indicated by the specified path exists and has the specified node identifier.
        /*!
         \param path is the file system path indicating the item to check.
         \param nodeId is node identifier that is checked against the identifier indicated by path.
         \param existsWithSameId is a boolean set with true if an item indicated by the path exists with the specified node
         identifier, false otherwise.
         \param ioError holds the error returned when an underlying OS API call fails.
         \param option is an enum value. Set it with PathCheckOption::Sensitive for a case & encoding sensitive check,
         PathCheckOption::Insensitive otherwise.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool checkIfPathExistsWithSameNodeId(const SyncPath &path, const NodeId &nodeId, bool &existsWithSameId,
                                                    NodeId &otherNodeId, IoError &ioError, PathCheckOption option) noexcept;

        //! Checks whether any intermediate component (i.e., any ancestor directory) of the specified path, located strictly
        //! below the specified sync root, is a link that the operating system follows during path resolution: a symbolic link,
        //! or a junction on Windows. The sync root and its own ancestors are not inspected, as they are chosen by the user or
        //! by the system (e.g. "/var" -> "private/var" on macOS).
        /*!
          \param path is the file system path whose ancestors are inspected. The final component of the path is ignored.
          \param syncRootPath is the file system path of the sync root containing path. If it is empty, no check is performed.
          \param traversesLink is a boolean set with true if at least one inspected ancestor of path is a followed link, false
          otherwise.
          \param linkPath is set with the path of the first ancestor found to be a followed link, and with an empty path
          otherwise.
          \return IoError::PathContainsSymlink if an inspected ancestor of path is a followed link, IoError::Success if none is,
          IoError::InvalidArgument if path is not located under syncRootPath, or the error returned by the underlying OS API call
          otherwise (e.g. IoError::NoSuchFileOrDirectory if an ancestor does not exist).
         */
        static IoError checkIfPathTraversesLink(const SyncPath &path, const SyncPath &syncRootPath, bool &traversesLink,
                                                SyncPath &linkPath) noexcept;
        //! Same as above, for callers that only need the returned error.
        static IoError checkIfPathTraversesLink(const SyncPath &path, const SyncPath &syncRootPath) noexcept;

        //! Get the size of the file indicated by `path`, in bytes.
        /*!
          \param path is the file system path of a file.
          \param size holds the size in bytes of the file indicated by path in case of success.
          \param ioError holds the error associated to a failure of the underlying OS API call, if any.
          \return true if no unexpected error occurred, false otherwise. If path indicates a directory, the function returns false
          and ioError is set with IoError::IsADirectory.
        */
        [[nodiscard]] static bool getFileSize(const SyncPath &path, uint64_t &size, IoError &ioError);

        //! Get the Valid Data Length (VDL) of the file indicated by `path`, i.e. the length of the valid region starting at
        //! offset zero. On Windows, relies on FSCTL_QUERY_FILE_REGIONS. On other platforms, the file size is returned.
        /*!
          \param path is the file system path of a file.
          \param validDataLength holds the VDL in bytes in case of success, 0 if the whole file contains invalid data, or
          the file size if the operation is not supported by the file system.
          \param ioError holds the error associated to a failure of the underlying OS API call, if any.
          \return true if no unexpected error occurred, false otherwise.
        */
        [[nodiscard]] static bool getValidDataLength(const SyncPath &path, uint64_t &validDataLength, IoError &ioError);

        //! Check whether the file indicated by `path` is potentially open by another process with write access.
        /*!
          \param path is the file system path of a file.
          \param isOpenForWriting is set to true if a sharing violation occurs when opening the file without write sharing, always
          false on non-Windows platforms.
          \param ioError holds the error associated to a failure of the underlying OS API call, if any.
          \return true if no unexpected error occurred, false otherwise.
        */
        [[nodiscard]] static bool isFileOpenForWriting(const SyncPath &path, bool &isOpenForWriting, IoError &ioError);

        //! Get the size of the directory indicated by `path` expressed in bytes.
        //! This function is recursive.
        /*!
          \param path is the file system path of a directory.
          \param size holds the size in bytes of the directory indicated by path in case of success.
          \param ioError holds the error associated to a failure of the underlying OS API call, if any.
          \param maxDepth is the maximum depth of the recursion. Defaults to 50.
          \return true if no unexpected error occurred, false otherwise. If path indicates a File,
            the function returns false and ioError is set with IoError::IsADirectory.
        */
        static bool getDirectorySize(const SyncPath &path, uint64_t &size, IoError &ioError, unsigned int maxDepth = 50);

        //! Check if the file indicated by `path` is accessible.
        //! This is especially useful on Windows where the OS will send a CREATE event while the file is still being copied.
        /*!
          \param absolutePath is the file system path of a file.
          \param ioError holds the error associated to a failure of the underlying OS API call, if any.
          \return true if file is accessible, false otherwise.
        */
        static bool isFileAccessible(const SyncPath &absolutePath, IoError &ioError);

        //! Create a symlink located under `path` to the item indicated by `targetPath`.
        /*!
          \param targetPath is the file system path of the item to link. This can be a path to a directory.
          \param path is the file system path of the symlink to create.
          \param isFolder is a boolean set with true if the targetPath is a directory
          \param ioError holds the error associated to a failure of the underlying OS API call, if any.
          \return true if no unexpected error occurred, false otherwise.
        */
        static bool createSymlink(const SyncPath &targetPath, const SyncPath &path, bool isFolder, IoError &ioError,
                                  const SyncPath &syncRootPath = {}) noexcept;

#if defined(KD_MACOS)
        //! Create a Finder alias file for the specified target under the specified path.
        /*!
         \param targetPath is the file system path of the target item.
         \param aliasPath is the file system location of the alias file to create.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool createAliasFromPath(const SyncPath &targetPath, const SyncPath &aliasPath, IoError &ioError,
                                        const SyncPath &syncRootPath = {}) noexcept;

        static bool createAlias(const std::string &data, const SyncPath &aliasPath, IoError &ioError,
                                const SyncPath &syncRootPath = {}) noexcept;

        //! Read a Finder alias file.
        /*!
         \param aliasPath is the file system location of the alias file to read.
         \param data is set with the alias data read from the alias file.
         \param targetPath is set with the file system path of the target item. Empty if the alias target is not resolvable.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool readAlias(const SyncPath &aliasPath, std::string &data, SyncPath &targetPath, IoError &ioError) noexcept;

        //! Check if a file is a Finder corrupted alias.
        /*!
         \param path is the file system location of the file to read.
         \param isCorruptedAlias is true for a corrupted alias.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool checkForCorruptedAlias(const SyncPath &path, bool &isCorruptedAlias, IoError &ioError) noexcept;
#endif

        //! Check if the item indicated by `path` is a directory.
        /*!
         \param path is the file system path of the item to check for.
         \param isDirectory is boolean that is set to true if the type of the item indicated by path is `NodeType::File`, false
         otherwise.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise. If the return value is false, isDirectory is also set with
         false.
         */
        static bool checkIfIsDirectory(const SyncPath &path, bool &isDirectory, IoError &ioError) noexcept;

        //! Create a directory located under the specified path.
        /*!
         \param path is the file system path of the directory to create.
         \param recursive is a boolean indicating whether the missing parent directories should be created as well.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise. If path indicates an existing directory, then the function
         returns false and sets ioError with IoError::DirectoryExists.
         */
        static bool createDirectory(const SyncPath &path, bool recursive, IoError &ioError,
                                    const SyncPath &syncRootPath = {}) noexcept;

        /** Move an item located under the specified path (actually calls renameItem).
         *
         * @param sourcePath is the source file system path of the item to move.
         * @param destinationPath is the destination file system path of the item to move.
         * @param ioError holds the error returned when an underlying OS API call fails.
         * @return true if no unexpected error occurred, false otherwise.
         */
        static bool moveItem(const SyncPath &sourcePath, const SyncPath &destinationPath, IoError &ioError,
                             const SyncPath &syncRootPath = {}) noexcept;
        static IoError moveItem(const SyncPath &sourcePath, const SyncPath &destinationPath,
                                const SyncPath &syncRootPath = {}) noexcept;

        /** Rename an item located under the specified path.
         *
         * @param sourcePath is the source file system path of the item to rename.
         * @param destinationPath is the destination file system path of the item to rename.
         * @param ioError holds the error returned when an underlying OS API call fails.
         * @return true if no unexpected error occurred, false otherwise.
         */
        static bool renameItem(const SyncPath &sourcePath, const SyncPath &destinationPath, IoError &ioError,
                               const SyncPath &syncRootPath = {}) noexcept;
        static IoError renameItem(const SyncPath &sourcePath, const SyncPath &destinationPath,
                                  const SyncPath &syncRootPath = {}) noexcept;

        //! Remove an item located under the specified path. If the item is a link, the link is removed, not its target.
        /*!
         \param path is the file system path of the item to remove.
         \param ioError holds the error returned when an underlying OS API call fails. It is set with
         IoError::PathContainsSymlink if an ancestor of path is a link followed by the operating system.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool deleteItem(const SyncPath &path, IoError &ioError, const SyncPath &syncRootPath = {}) noexcept;
        /**
         * @brief Remove an item located under the specified path silently.
         * @param path is the file system path of the item to remove.
         * @return true if no unexpected error occurred, false otherwise.
         */
        static bool deleteItem(const SyncPath &path, const SyncPath &syncRootPath = {}) noexcept;

        //! Remove an item located under the specified path.
        //! If the function fails, the item is left unmodified and an error ExitInfo is returned.
        //! If it succeeds, the item is removed from its original path and ExitCode::Ok is returned.
        /*!
         \param path is the file system path of the item to remove.
         \param cacheDirectory holds the cache directory pointer. The item to delete is first moved to the cache directory before
         being deleted.
         \return ExitInfo.
         */
        static ExitInfo deleteItemAtomically(const SyncPath &path, std::shared_ptr<CacheDirectory> cacheDirectory) noexcept;

        //! Create a directory iterator for the specified path. The iterator can be used to iterate over the items in the
        //! directory.
        /*!
         \param path is the file system path of the directory to iterate over.
         \param recursive is a boolean indicating whether the iterator should be recursive or not.
         \param ioError holds the error returned when an underlying OS API call fails.
         \param iterator is the directory iterator that is set with the directory iterator for the specified path.
         \param skipPermissionDenied is a flag that enables the omission of permission-less directories.
         \return true if no unexpected error occurred, false otherwise.
        */
        static bool getDirectoryIterator(const SyncPath &path, bool recursive, IoError &ioError, DirectoryIterator &iterator,
                                         bool skipPermissionDenied = true) noexcept;

        //! Create a recursive directory iterator for the specified path. The iterator can be used to iterate over the items in
        //! the directory.
        /*!
         \param path is the file system path of the directory to iterate over.
         \param ioError holds the error returned when an underlying OS API call fails.
         \param iterator is the directory iterator that is set with the directory iterator for the specified path.
         \param skipPermissionDenied is a flag that enables the omission of permission-less directories.
         \return true if no unexpected error occurred, false otherwise.
        */
        static bool getRecursiveDirectoryIterator(const SyncPath &path, IoError &ioError, DirectoryIterator &iterator,
                                                  bool skipPermissionDenied = true) noexcept;

        //! Create a directory entry for the specified path.
        /*!
         * \param path is the file system path of the directory entry to create.
         * \param ioError holds the error returned when an underlying OS API call fails.
         * \param entry is the directory entry that is set with the directory entry for the specified path.
         * \return true if no unexpected error occurred, false otherwise.
         */
        static bool getDirectoryEntry(const SyncPath &path, IoError &ioError, DirectoryEntry &entry) noexcept;

        //! Computes the canonical form of the parent directory of the indicated path, followed by the file name of the path.
        // Only the parent directory is canonicalized, not the file name. The canonical form of a path is an absolute path with
        // all symbolic links and relative path components resolved except for the file itself.
        /*!
         \param path is the file system path whose parent directory is to be canonicalized.
         \param canonicalPath is set with the canonical form of the parent directory of path followed by the file name of path,
         or left empty if an error occurred.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
        */
        static bool getPathWithCanonicalParent(const SyncPath &path, SyncPath &canonicalPath, IoError &ioError) noexcept;

        //! Copy the item indicated by `sourcePath` to the location indicated by `destinationPath`.
        //! If the destination item is a link, remove it before copying.
        /*!
          \param sourcePath is the file system path of the item to copy.
          \param destinationPath is the file system path of the location to copy the item to.
          \param ioError holds the error associated to a failure of the underlying OS API call, if any.
          \return true if no unexpected error occurred, false otherwise.
        */
        static bool copyFileOrDirectory(const SyncPath &sourcePath, const SyncPath &destinationPath, IoError &ioError,
                                        const SyncPath &syncRootPath = {}) noexcept;

#if defined(KD_MACOS)
        // From `man xattr`:
        // Extended attributes are arbitrary metadata stored with a file, but separate from the
        // filesystem attributes (such as modification time or file size). The metadata is often a null-terminated UTF-8 string,
        // but can also be arbitrary binary data.
        //! Retrieves the value of the extended attribute with specified name for the item indicated by path.
        /*!
         \param path is the file system path of the item.
         \param attrName is the name of the extended attribute.
         \param value holds the value of the queried attribute. It is set with the empty string if an error occurrs.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool getXAttrValue(const SyncPath &path, const std::string_view &attrName, std::string &value,
                                  IoError &ioError) noexcept;
        //! Sets the value of the extended attribute with specified name for the item indicated by path.
        /*!
         \param path is the file system path of the item.
         \param attrName is the name of the extended attribute to be set.
         \param value holds the value of the attribute to be set with.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool setXAttrValue(const SyncPath &path, const std::string_view &attrName, const std::string_view &value,
                                  IoError &ioError) noexcept;
        //! Remove the extended attributes with specified names for the item indicated by path.
        /*!
         \param path is the file system path of the item.
         \param attrNames is a vector of the names of the extended attributes to remove.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool removeXAttrs(const SyncPath &path, const std::vector<std::string_view> &attrNames, IoError &ioError) noexcept;
        //! Remove the LiteSync extended attributes for the item indicated by path.
        /*!
         \param path is the file system path of the item.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool removeLiteSyncXAttrs(const SyncPath &path, IoError &ioError) noexcept;
        //! Build the 'status' extended attribute value.
        /*!
         \param isSyncing true if the file is hydrating.
         \param progress is the % of progress of the hydration.
         \param isHydrated true if the file is hydrated.
         \return the 'status' extended attribute value.
         */
        static std::string statusXAttr(const bool isSyncing, const int16_t progress, const bool isHydrated) {
            return (isHydrated ? std::string(litesync_attrs::statusOffline)
                               : (isSyncing ? std::string(litesync_attrs::statusHydrating) + std::to_string(progress)
                                            : std::string(litesync_attrs::statusOnline)));
        }
#endif

#if defined(KD_WINDOWS)
#ifndef _WINDEF_
        using DWORD = unsigned long;
#endif
        static bool getXAttrValue(const SyncPath &path, DWORD attrCode, bool &value, IoError &ioError) noexcept;
        static bool setXAttrValue(const SyncPath &path, DWORD attrCode, IoError &ioError) noexcept;

        // TODO: docstring and unit tests
        static bool checkIfIsJunction(const SyncPath &path, bool &isJunction, IoError &ioError) noexcept;
        static bool createJunction(const std::string &data, const SyncPath &path, IoError &ioError,
                                   const SyncPath &syncRootPath = {}) noexcept;
        static bool readJunction(const SyncPath &path, std::string &data, SyncPath &targetPath, IoError &ioError) noexcept;
        static bool createJunctionFromPath(const SyncPath &targetPath, const SyncPath &path, IoError &ioError,
                                           const SyncPath &syncRootPath = {}) noexcept;
        static TRUSTEE &getTrustee();
#endif
        //! Checks if the item indicated by the specified path is dehydrated.
        /*!
         \param path is the file system path indicating the item to check.
         \param isDehydrated is set with true if the item indicated by path is dehydrated and no error occured, false otherwise.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool checkIfFileIsDehydrated(const SyncPath &path, bool &isDehydrated, IoError &ioError) noexcept;

        // Access right management
        //! Get the rights of the item indicated by `path`.
        /*!
         \param path is the file system path of the item.
         \param read is a boolean indicating whether the item is readable.
         \param write is a boolean indicating whether the item is writable.
         \param exec is a boolean indicating whether the item is executable.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
         */
        static bool getRights(const SyncPath &path, bool &read, bool &write, bool &exec, IoError &ioError) noexcept;
        //! Get the rights of the item indicated by `path`.
        /*!
         \param path is the file system path of the item.
         \param read is a boolean indicating whether the item is readable.
         \param write is a boolean indicating whether the item is writable.
         \param exec is a boolean indicating whether the item is executable.
         \return An ioError representing the success or failure of the underlying OS API call.
         */
        static IoError getRights(const SyncPath &path, bool &read, bool &write, bool &exec) noexcept;

        //! Set the rights of the item indicated by `path`.
        /*!
         \param path is the file system path of the item.
         \param read is a boolean indicating whether the item should be readable.
         \param write is a boolean indicating whether the item should be writable.
         \param exec is a boolean indicating whether the item should be executable.
         \param ioError holds the error returned when an underlying OS API call fails.
         \return true if no unexpected error occurred, false otherwise.
        */
        static bool setRights(const SyncPath &path, bool read, bool write, bool exec, IoError &ioError) noexcept;
        //! Set the rights of the item indicated by `path`.
        /*!
         \param path is the file system path of the item.
         \param read is a boolean indicating whether the item should be readable.
         \param write is a boolean indicating whether the item should be writable.
         \param exec is a boolean indicating whether the item should be executable.
         \return An ioError representing the success or failure of the underlying OS API call.
        */
        static IoError setRights(const SyncPath &path, bool read, bool write, bool exec) noexcept;

        /**
         * @brief Utility function to lock an item.
         * @param path is the file system path of the item.
         * @return An ioError representing the success or failure of the underlying OS API call.
         */
        static IoError lock(const SyncPath &path) noexcept;
        /**
         * @brief Utility function to unlock an item.
         * @param path is the file system path of the item.
         * @return An ioError representing the success or failure of the underlying OS API call.
         */
        static IoError unlock(const SyncPath &path) noexcept;
        /**
         * @brief Utility function to check if an item is locked.
         * @param path is the file system path of the item.
         * @param locked is a boolean indicating whether the item is locked.
         * @return An ioError representing the success or failure of the underlying OS API call.
         */
        static IoError isLocked(const SyncPath &path, bool &locked) noexcept;

        /**
         * @brief Utility function to set, for the current user, read only access to an item.
         * @param path is the file system path of the item.
         * @return An ioError representing the success or failure of the underlying OS API call.
         */
        static IoError setReadOnly(const SyncPath &path) noexcept;
        /**
         * @brief Utility function to set, for the current user, full access to an item.
         * @param path is the file system path of the item.
         * @return An ioError representing the success or failure of the underlying OS API call.
         */
        static IoError setFullAccess(const SyncPath &path) noexcept;

        /**
         * @brief Set the dates using native API.
         * - macOS: If creation date > modification date, creation date is set to modification date
         * - Linux: The creation date cannot be set
         * The valid date range depends on the file system, a date outside the range is adjusted to the value of the nearest
         * boundary.
         * - APFS: ≈292 years (int64_t ns) around 1970-01-01, i.e. [≈1677, ≈2262]
         * - HFS+: ≈136 years (uint32 sec) from 1904-01-01, i.e. [1904-01-01, ≈2040]
         * - NTFS: ≈29227 years (int64_t intervals of 100 ns) from 1601-01-01, i.e. [1601-01-01, ≈30828]
         * - FAT/exFAT: 128 years (2^7 year) from 1980-01-01, i.e. [1980-01-01, 2107-12-31]
         * @param filePath The absolute path to the file to be modified.
         * @param creationDate The creation date to be set.
         * @param modificationDate The modification date to be set.
         * @param symlink A boolean value indicating whether the file is a symlink or not.
         * @return IoErrorSuccess if the process succeeds. An appropriate IoError otherwise.
         */
        static IoError setFileDates(const KDC::SyncPath &filePath, SyncTime creationDate, SyncTime modificationDate,
                                    bool symlink) noexcept;

        //! Set the last modification date of the item indicated by `absoluteLocalPath`.
        //! The creation date is left unchanged. Symlinks are not followed.
        /*!
         \param absoluteLocalPath is the file system path of the item.
         \param lastModifiedTime is the modification date to be set.
         \return IoError::Success if the process succeeds. An appropriate IoError otherwise.
         */
        static IoError setLastModifiedTime(const SyncPath &absoluteLocalPath, SyncTime lastModifiedTime) noexcept;

        static inline bool isLink(LinkType linkType) {
            return linkType == LinkType::Symlink || linkType == LinkType::Hardlink ||
                   (linkType == LinkType::FinderAlias && CommonUtility::isMac()) ||
                   (linkType == LinkType::Junction && CommonUtility::isWindows());
        }

        static inline bool isLinkFollowedByDefault(LinkType linkType) {
            return linkType == LinkType::Symlink || linkType == LinkType::Junction;
        }

        // The most common and expected errors during IO operations
        static bool isExpectedError(IoError ioError) noexcept;

        //! Check whether the file is possibly still being written (e.g. a preallocated file during a copy on Windows).
        /*!
          \param fileWriteCompleted is set to false if the file is possibly still being written, true otherwise (always false on non-windows os)
          \return the result of the check operation.
        */
        static IoError checkFileWriteCompleted(const SyncPath &filePath, bool &fileWriteCompleted);
        static bool openFile(const SyncPath &path, std::ifstream &file, IoError &ioError, int timeOut = 10 /*in seconds*/);
        static ExitInfo openFile(const SyncPath &path, std::ifstream &file, int timeOut = 10 /*in seconds*/);
#if defined(KD_WINDOWS)
        static bool getLongPathName(const SyncPath &path, SyncPath &longPathName, IoError &ioError);
        static bool getShortPathName(const SyncPath &path, SyncPath &shortPathName, IoError &ioError);
        static bool hasShellFolderSuffix(const SyncName &name);
#endif

        //! Move an item to the trash. Fails if an ancestor is a followed link or a Windows shell-folder suffix is in the path.
        static bool moveItemToTrash(const SyncPath &itemPath, const SyncPath &syncRootPath = {});

        static IoError getWeakCanonicalPath(const SyncPath &path, SyncPath &canonicalPath) noexcept;

    protected:
        friend class DirectoryIterator;
        friend class TestIo;

        // These functions default to the std::filesystem functions.
        // They can be modified in tests.
        static std::function<bool(const SyncPath &path, std::error_code &ec)> _isDirectory;
        static std::function<bool(const SyncPath &path, std::error_code &ec)> _isSymlink;
        static std::function<void(const SyncPath &srcPath, const SyncPath &destPath, std::error_code &ec)> _rename;
        static std::function<SyncPath(const SyncPath &path, std::error_code &ec)> _readSymlink;
        static std::function<std::uintmax_t(const SyncPath &path, std::error_code &ec)> _fileSize;

#if defined(KD_MACOS)
        // Can be modified in tests.
        static std::function<bool(const SyncPath &path, SyncPath &targetPath, IoError &ioError)> _readAlias;
#endif
        static std::function<bool(const SyncPath &path, const std::filesystem::file_status &status, bool &exists,
                                  IoError &ioError)>
                _checkIfPathExistsSensitive;
        static std::function<bool(const SyncPath &path, FileStat *filestat, IoError &ioError)> _getFileStat;
        static std::function<bool(const SyncPath &path, NodeId &nodeId)> _getNodeId;
        static bool _checkIfPathExistsSensitiveFn(const SyncPath &path, const std::filesystem::file_status &status, bool &exists,
                                                  IoError &ioError) noexcept;
        static bool _getFileStatFn(const SyncPath &path, FileStat *filestat, IoError &ioError) noexcept;
        static bool _getNodeIdFn(const SyncPath &path, NodeId &nodeId) noexcept;
        static bool _unsuportedFSLogged;

    private:
        static log4cplus::Logger _logger;
        inline static log4cplus::Logger logger() { return Log::isSet() ? Log::instance()->getLogger() : _logger; }

#if defined(KD_MACOS)
        /**
         * @brief Check if a file with a given path is a symlink or an alias. Relies on the file's metadata; does not check if the
         * alias is valid. To distinguish between the two cases, first test whether the file is a symbolic link.
         * @param path The absolute path to the file.
         * @param isLink A boolean value indicating whether the file is a symbolic link or a Finder alias.
         * @param ioError holds the error returned when an underlying OS API call fails.
         * @return true if the process succeeds, false otherwise.
         */
        static bool _checkIfItemIsSymLinkOrAlias(const SyncPath &path, bool &isLink, IoError &ioError) noexcept;
#endif
        static bool _setTargetType(ItemType &itemType) noexcept;
        static bool _checkIfIsHiddenFile(const SyncPath &path, bool &isHidden, IoError &ioError) noexcept;

        static bool _setRightsStd(const SyncPath &path, bool read, bool write, bool exec, IoError &ioError) noexcept;

#if defined(KD_MACOS) || defined(KD_LINUX)
        static NodeType getTargetNodeType(const SyncPath &path);
#endif

#if defined(KD_WINDOWS)
        static bool _copyExistingFile(const SyncPath &sourcePath, const SyncPath &destinationPath, IoError &ioError) noexcept;
        static bool _setRightsWindowsApiInheritance; // For windows tests only
        static int _getAndSetRightsMethod;
        static std::unique_ptr<BYTE[]> _psid;
        static TRUSTEE _trustee;
        static std::recursive_mutex _windowsRightsApiMutex;
        static void initRightsWindowsApi();
        static bool setRightsWindowsApi(const SyncPath &path, DWORD permission, ACCESS_MODE accessMode, IoError &ioError,
                                        log4cplus::Logger logger, bool inherit = false) noexcept;
        static bool getRightsWindowsApi(const SyncPath &path, bool &read, bool &write, bool &exec, IoError &ioError,
                                        log4cplus::Logger logger) noexcept;
#endif

        friend class TestIo;
};

} // namespace KDC
