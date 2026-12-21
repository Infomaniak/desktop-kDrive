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

#import "iohelper.h"

#import "utility/utility.h"
#import "utility/types.h"

#import "libcommon/utility/utility.h"

#import "config.h"

#include <sys/stat.h>
#include <sys/mount.h>
#include <filesystem>

#import <AppKit/NSApplication.h>
#import <IOKit/pwr_mgt/IOPMLib.h>

#include <log4cplus/loggingmacros.h>

namespace KDC {

IoError nsError2ioError(NSError *nsError) noexcept {
    // See https://developer.apple.com/documentation/foundation/
    if ([nsError.domain isEqualToString:NSCocoaErrorDomain]) {
        switch (nsError.code) {
            case NSFileNoSuchFileError:
            case NSFileReadNoSuchFileError:
                return IoError::NoSuchFileOrDirectory;
            case NSFileReadNoPermissionError:
            case NSFileWriteNoPermissionError:
                return IoError::AccessDenied;
            case NSFileReadInvalidFileNameError:
                return IoError::InvalidFileName;
            default:
                return IoError::Unknown;
        }
    } else {
        return IoError::Unknown;
    }
}

std::wstring formatCFError(const SyncPath &path, CFErrorRef error) {
    std::wstringstream ss;
    ss << L"path='" << Path2WStr(path) << L"', CF err='";

    if (CFStringRef errorDescription = CFErrorCopyDescription(error); errorDescription) {
        const char *utf8Description = [(__bridge NSString *) errorDescription UTF8String];
        if (utf8Description) {
            ss << CommonUtility::s2ws(std::string(utf8Description));
        } else {
            ss << L"<unavailable (non-UTF8)>";
        }
        CFRelease(errorDescription);
    } else {
        ss << L"<unavailable>";
    }

    ss << L"'";
    return ss.str();
}

bool IoHelper::_checkIfItemIsSymLinkOrAlias(const SyncPath &path, bool &isLink, IoError &ioError) noexcept {
    isLink = false;
    ioError = IoError::Success;

    NSString *pathStr = [NSString stringWithCString:path.c_str() encoding:NSUTF8StringEncoding];
    if (pathStr == nil) {
        LOGW_WARN(logger(), L"Bad parameters");
        return false;
    }

    NSURL *pathURL = [NSURL fileURLWithPath:pathStr];

    NSError *error = nil;
    NSNumber *isAliasNumber = nil;
    BOOL ret = [pathURL getResourceValue:&isAliasNumber forKey:NSURLIsAliasFileKey error:&error];
    if (!ret) {
        if (error) {
            ioError = nsError2ioError(error);
            if (ioError != IoError::Unknown) {
                return true;
            } else {
                LOGW_WARN(logger(), L"Error in getResourceValue: " << Utility::formatIoError(path, ioError));
                return false;
            }
        }
        LOGW_WARN(logger(), L"Error in getResourceValue: " << Utility::formatSyncPath(path));
        return false;
    } else if (isAliasNumber == nil) {
        // Property not available (should not happen)
        LOGW_WARN(logger(), L"No NSURLIsAliasFileKey: " << Utility::formatSyncPath(path));
        return false;
    }

    isLink = [isAliasNumber boolValue];
    return true;
}

bool IoHelper::createAlias(const std::string &data, const SyncPath &aliasPath, IoError &ioError,
                           const SyncPath &syncRootPath /*= {}*/) noexcept {
    if (data.empty()) {
        LOG_WARN(logger(), "Invalid parameters");
        ioError = IoError::InvalidArgument;
        return false;
    }

    ioError = IoHelper::checkIfPathTraversesLink(aliasPath, syncRootPath);
    if (ioError != IoError::Success) return false;

    const auto bookmarkRef = CFDataCreate(nullptr, (const UInt8 *) data.data(), static_cast<CFIndex>(data.size()));
    if (!bookmarkRef) {
        LOGW_WARN(logger(), L"Error in CFDataCreate: " << Utility::formatSyncPath(aliasPath));
        ioError = IoError::Unknown;
        return false;
    }

    const auto aliasPathStr = CFStringCreateWithCString(NULL, aliasPath.native().c_str(), kCFStringEncodingUTF8);
    if (!aliasPathStr) {
        LOGW_WARN(logger(), L"Error in CFStringCreateWithCString: " << Utility::formatSyncPath(aliasPath));
        ioError = IoError::InvalidFileName;
        CFRelease(bookmarkRef);
        return false;
    }

    const auto aliasUrl = CFURLCreateWithFileSystemPath(NULL, aliasPathStr, kCFURLPOSIXPathStyle, false);
    CFRelease(aliasPathStr);
    if (!aliasUrl) {
        LOGW_WARN(logger(), L"Error in CFURLCreateWithFileSystemPath: " << Utility::formatSyncPath(aliasPath));
        ioError = IoError::InvalidFileName;
        CFRelease(bookmarkRef);
        return false;
    }

    CFErrorRef error = NULL;
    const auto ret = CFURLWriteBookmarkDataToFile(bookmarkRef, aliasUrl, kCFURLBookmarkCreationSuitableForBookmarkFile, &error);
    CFRelease(bookmarkRef);
    CFRelease(aliasUrl);
    if (!ret) {
        assert(error);
        ioError = nsError2ioError((__bridge NSError *) error);
        LOGW_WARN(logger(), L"Error in CFURLWriteBookmarkDataToFile: "
                                    << (ioError == IoError::Unknown ? formatCFError(aliasPath, error)
                                                                    : Utility::formatIoError(aliasPath, ioError)));
        CFRelease(error);
        return isExpectedError(ioError);
    }

    return true;
}

bool IoHelper::readAlias(const SyncPath &aliasPath, std::string &data, SyncPath &targetPath, IoError &ioError) noexcept {
    data = std::string{};
    targetPath = SyncPath{};
    ioError = IoError::Success;

    // Read data
    const auto aliasPathStr = CFStringCreateWithCString(NULL, aliasPath.native().c_str(), kCFStringEncodingUTF8);
    if (!aliasPathStr) {
        LOGW_WARN(logger(), L"Error in CFStringCreateWithCString: " << Utility::formatSyncPath(aliasPath));
        ioError = IoError::InvalidFileName;
        return false;
    }

    const auto aliasUrl = CFURLCreateWithFileSystemPath(NULL, aliasPathStr, kCFURLPOSIXPathStyle, false);
    CFRelease(aliasPathStr);
    if (!aliasUrl) {
        LOGW_WARN(logger(), L"Error in CFURLCreateWithFileSystemPath: " << Utility::formatSyncPath(aliasPath));
        ioError = IoError::InvalidFileName;
        return false;
    }

    CFErrorRef error = NULL;
    const auto bookmarkRef = CFURLCreateBookmarkDataFromFile(NULL, aliasUrl, &error);
    CFRelease(aliasUrl);
    if (!bookmarkRef) {
        assert(error);
        ioError = nsError2ioError((__bridge NSError *) error);
        LOGW_WARN(logger(), L"Error in CFURLCreateBookmarkDataFromFile: "
                                    << (ioError == IoError::Unknown ? formatCFError(aliasPath, error)
                                                                    : Utility::formatIoError(aliasPath, ioError)));
        CFRelease(error);
        return isExpectedError(ioError);
    }

    data.assign(reinterpret_cast<const char *>(CFDataGetBytePtr(bookmarkRef)), CFDataGetLength(bookmarkRef));

    // Read target. If it is not resolvable, it's not an error for us, we just don't have a target path.
    Boolean isStale = false;
    error = NULL;
    const auto targetUrl =
            CFURLCreateByResolvingBookmarkData(NULL, bookmarkRef,
                                               kCFBookmarkResolutionWithoutUIMask // No UI feedback
                                                       | kCFBookmarkResolutionWithoutMountingMask, // No volume should be mounted,
                                               NULL, NULL, &isStale, &error);
    CFRelease(bookmarkRef);
    (void) isStale;
    if (!targetUrl) {
        // Target is not resolvable
        assert(error);
        const auto targetIoError = nsError2ioError((__bridge NSError *) error);
        LOGW_WARN(logger(), L"Error in CFURLCreateByResolvingBookmarkData: "
                                    << (targetIoError == IoError::Unknown ? formatCFError(aliasPath, error)
                                                                          : Utility::formatIoError(aliasPath, targetIoError)));
        CFRelease(error);
        return true;
    }

    const auto targetPathStr = CFURLCopyFileSystemPath(targetUrl, kCFURLPOSIXPathStyle);
    CFRelease(targetUrl);
    if (!targetPathStr) {
        LOGW_WARN(logger(), L"Error in CFURLCopyFileSystemPath: " << Utility::formatSyncPath(aliasPath));
        return true;
    }

    const char *targetPathUtf8Str = [(__bridge NSString *) targetPathStr UTF8String];
    if (!targetPathUtf8Str) {
        LOGW_WARN(logger(), L"Invalid target path: " << Utility::formatSyncPath(aliasPath));
        CFRelease(targetPathStr);
        return true;
    }

    targetPath = SyncPath(std::string(targetPathUtf8Str));
    CFRelease(targetPathStr);

    return true;
}

bool IoHelper::checkForCorruptedAlias(const SyncPath &path, bool &isCorruptedAlias, IoError &ioError) noexcept {
    isCorruptedAlias = false;
    ioError = IoError::Unknown;

    // Check whether the item indicated by `path` is a symbolic link.
    std::error_code ec;
    const bool isSymlink = _isSymlink(path, ec);

    ioError = stdError2ioError(ec);
    const bool fsSupportsSymlinks =
            ioError != IoError::InvalidArgument; // If true, we assume that the file system in use does support symlinks.

    if (!isSymlink && ioError != IoError::Success && fsSupportsSymlinks) {
        if (isExpectedError(ioError)) {
            return true;
        }
        LOGW_WARN(logger(), L"Failed to check if the item is a symlink: " << Utility::formatStdError(path, ec));
        return false;
    }

    if (isSymlink) {
        isCorruptedAlias = false;
        ioError = IoError::Success;
        return true;
    }

    // Check whether the item indicated by `path` is an alias.
    bool isAlias = false;
    if (!_checkIfItemIsSymLinkOrAlias(path, isAlias, ioError)) {
        LOGW_WARN(logger(), L"Failed to check if the item is an alias: " << Utility::formatIoError(path, ioError));
        return false;
    }

    if (ioError != IoError::Success) {
        return isExpectedError(ioError);
    }

    if (isAlias) {
        SyncPath targetPath;
        auto readAliasIoError = IoError::Unknown;
        if (!_readAlias(path, targetPath, readAliasIoError)) {
            LOGW_WARN(logger(),
                      L"Failed to read an item first identified as an alias: " << Utility::formatIoError(path, readAliasIoError));
            isCorruptedAlias = true;
            ioError = IoError::Success;
            return true;
        }

        if (readAliasIoError != IoError::Success) {
            ioError = readAliasIoError;
            return isExpectedError(ioError);
        }
    }

    return true;
}

bool IoHelper::createAliasFromPath(const SyncPath &targetPath, const SyncPath &aliasPath, IoError &ioError,
                                   const SyncPath &syncRootPath /*= {}*/) noexcept {
    ioError = IoHelper::checkIfPathTraversesLink(aliasPath, syncRootPath);
    if (ioError != IoError::Success) return false;

    const CFStringRef targetPathStr = CFStringCreateWithCString(NULL, targetPath.native().c_str(), kCFStringEncodingUTF8);
    const CFURLRef targetUrl = CFURLCreateWithFileSystemPath(NULL, targetPathStr, kCFURLPOSIXPathStyle, false);
    CFRelease(targetPathStr);

    CFErrorRef error = NULL;
    const CFDataRef bookmarkRef = CFURLCreateBookmarkData(
            // The obj-c/swift doc: https://developer.apple.com/documentation/corefoundation/1542923-cfurlcreatebookmarkdata
            nullptr, targetUrl, kCFURLBookmarkCreationSuitableForBookmarkFile, CFArrayRef{}, NULL, &error);
    if (targetUrl) CFRelease(targetUrl);
    if (!bookmarkRef) {
        assert(error);
        ioError = nsError2ioError((__bridge NSError *) error);
        CFRelease(error);
        LOGW_WARN(logger(), L"Error in CFURLCreateBookmarkData: " << Utility::formatSyncPath(targetPath));
        return false;
    }

    const CFStringRef aliasPathStr = CFStringCreateWithCString(NULL, aliasPath.native().c_str(), kCFStringEncodingUTF8);
    const CFURLRef aliasUrl = CFURLCreateWithFileSystemPath(NULL, aliasPathStr, kCFURLPOSIXPathStyle, false);
    CFRelease(aliasPathStr);

    const bool result =
            CFURLWriteBookmarkDataToFile(bookmarkRef, aliasUrl, kCFURLBookmarkCreationSuitableForBookmarkFile, &error);
    CFRelease(bookmarkRef);
    if (aliasUrl) CFRelease(aliasUrl);
    if (!result) {
        assert(error);
        ioError = nsError2ioError((__bridge NSError *) error);
        CFRelease(error);
        LOGW_WARN(logger(), L"Error in CFURLWriteBookmarkDataToFile: " << Utility::formatSyncPath(aliasPath));
        return false;
    }

    return true;
}

void IoHelper::setFileHidden(const SyncPath &path, bool hidden) noexcept {
    NSString *pathStr = [NSString stringWithCString:path.c_str() encoding:NSUTF8StringEncoding];
    if (pathStr == nil) {
        return;
    }

    NSURL *pathURL = [NSURL fileURLWithPath:pathStr];
    NSNumber *value = [NSNumber numberWithBool:hidden];

    [pathURL setResourceValue:value forKey:NSURLIsHiddenKey error:NULL];
}

IoError IoHelper::setFileDates(const SyncPath &filePath, SyncTime creationDate, SyncTime modificationDate,
                               bool symlink) noexcept {
    // NSDate stores an NSTimeInterval (Double) in seconds relative to the reference date: January 1, 2001, 00:00:00 UTC
    // => NSDate can represent a date in ≈ [2001-01-01 - 1,8×10^308 sec, 2001-01-01 + 1,8×10^308 sec]
    // SyncTime stores a int64_t number in seconds relative to the reference date: January 1, 1970, 00:00:00 UTC
    // => SyncTime can represent a date in [1970-01-01 - 2^63 sec, 1970-01-01 + 2^63 - 1 sec], interval included within that of
    // NSDate
    // Never apply invalid creation dates (e.g. epoch zero or the macOS placeholder date of January 24, 1984, 08:00:00 UTC):
    // Finder would then display the item as greyed out. The item keeps its current creation date.
    NSDate *cDate = nil;
    if (Utility::isCreationDateValid(creationDate)) {
        cDate = [[NSDate alloc] initWithTimeIntervalSince1970:creationDate];
    } else {
        LOGW_WARN(logger(), L"Ignoring invalid creation date: " << creationDate << L" for " << Utility::formatSyncPath(filePath));
    }
    NSDate *_Nonnull mDate = [[NSDate alloc] initWithTimeIntervalSince1970:modificationDate];
    NSString *_Nonnull filePathStr = (NSString *_Nonnull) [NSString stringWithUTF8String:filePath.native().c_str()];
    NSError *error = nil;
    bool ret = false;
    if (symlink) {
        if (cDate) {
            ret = [[NSURL fileURLWithPath:filePathStr isDirectory:NO] setResourceValue:cDate
                                                                                forKey:NSURLCreationDateKey
                                                                                 error:&error];
            if (!ret) {
                return nsError2ioError(error);
            }
        }

        if (mDate) {
            ret = [[NSURL fileURLWithPath:filePathStr isDirectory:NO] setResourceValue:mDate
                                                                                forKey:NSURLContentModificationDateKey
                                                                                 error:&error];
            if (!ret) {
                return nsError2ioError(error);
            }
        }
    } else {
        NSMutableDictionary *attrDictionary = [[NSMutableDictionary alloc] init];
        if (cDate) {
            [attrDictionary setObject:cDate forKey:NSFileCreationDate];
        }

        if (mDate) {
            [attrDictionary setObject:mDate forKey:NSFileModificationDate];
        }

        if ([[attrDictionary allKeys] count]) {
            NSFileManager *fileManager = [NSFileManager defaultManager];
            ret = [fileManager setAttributes:attrDictionary ofItemAtPath:filePathStr error:&error];
            if (!ret) {
                return nsError2ioError(error);
            }
        }
    }

    return IoError::Success;
}

bool IoHelper::moveItemToTrash(const SyncPath &itemPath, const SyncPath &syncRootPath /*= {}*/) {
    if (itemPath.empty()) {
        LOG_WARN(logger(), "Path is empty");
        return false;
    }

    if (IoHelper::checkIfPathTraversesLink(itemPath, syncRootPath) != IoError::Success) return false;

    NSString *filePath = [NSString stringWithCString:itemPath.c_str() encoding:NSUTF8StringEncoding];

    if (filePath == nullptr) {
        LOGW_WARN(logger(),
                  L"Error in stringWithCString. Failed to cast std filepath to NSString." << Utility::formatSyncPath(itemPath));
        return false;
    }
    NSURL *fileURL = [NSURL fileURLWithPath:filePath];

    NSFileManager *fileManager = [NSFileManager defaultManager];

    NSError *error = nil;
    BOOL success = [fileManager trashItemAtURL:fileURL resultingItemURL:nil error:&error];

    if (error != nil) {
        const auto wcharError = reinterpret_cast<const wchar_t *>(
                [error.localizedDescription cStringUsingEncoding:NSUTF32LittleEndianStringEncoding]);
        const char *domain = [error.domain UTF8String];
        LOGW_WARN(logger(), std::wstring(wcharError) << L" (domain='" << (domain ? CommonUtility::s2ws(domain) : L"<unavailable>")
                                                     << L"', code=" << error.code << L")" << Utility::formatSyncPath(itemPath));
    }

    return success;
}

bool IoHelper::_checkIfPathExistsSensitiveFn(const SyncPath &path, const std::filesystem::file_status &status, bool &exists,
                                             IoError &ioError) noexcept {
    exists = false;
    ioError = IoError::Success;

    std::error_code ec;
    const auto filename = path.filename();
    if (status.type() != std::filesystem::file_type::symlink) {
        const auto canonicalPath = std::filesystem::canonical(path, ec); // canonical does follow symlinks.
        if (!ec) {
            if (CommonUtility::isAPFS(path) || CommonUtility::isHFS(path)) {
                // On an APFS or HFS+ partition, it is not possible to have duplicates except for encoding, so we compare the
                // normalized names. This is necessary with MS Office files because when they are saved, a Move or Edit event is
                // generated with the NFD-normalized name but the file retains its original encoding.
                SyncName normalizedFileName1;
                SyncName normalizedFileName2;
                if (!CommonUtility::normalizedSyncName(canonicalPath.filename().native(), normalizedFileName1,
                                                       UnicodeNormalization::NFD) ||
                    !CommonUtility::normalizedSyncName(filename.native(), normalizedFileName2, UnicodeNormalization::NFD)) {
                    LOGW_WARN(logger(), L"Failed to NFD-normalize " << Utility::formatSyncPath(canonicalPath.filename())
                                                                    << L" and " << Utility::formatSyncPath(filename));
                    // Fallback to direct comparison if normalization fails
                    exists = canonicalPath.filename() == filename;
                } else {
                    exists = normalizedFileName1 == normalizedFileName2;
                }
            } else {
                exists = canonicalPath.filename() == filename;
            }
        }
    } else {
        // Inefficient method used only for symlinks
        for (auto const &dir_entry: std::filesystem::directory_iterator{path.parent_path(), ec}) {
            if (dir_entry.path().filename() == filename) {
                exists = true;
                break;
            }
        }
    }

    if (ec) {
        ioError = stdError2ioError(ec);
        exists = (ioError != IoError::NoSuchFileOrDirectory) && (ioError != IoError::FileNameTooLong);
    }

    if (ioError == IoError::NoSuchFileOrDirectory) ioError = IoError::Success;

    return ioError == IoError::Success || ioError == IoError::FileNameTooLong || isExpectedError(ioError);
}

bool IoHelper::isPathOnMountedDisk(const SyncPath &path, bool &isMounted, IoError &ioError) noexcept {
    isMounted = false;
    ioError = IoError::Success;
    std::error_code ec;

    std::string absPath = std::filesystem::absolute(path, ec).string();
    if (ec) {
        ioError = IoHelper::stdError2ioError(ec);
        LOGW_WARN(logger(), L"Error in std::filesystem::absolute - " << Utility::formatStdError(ec));
        return false;
    }

    struct statfs *mounts;
    int count = getmntinfo(&mounts, MNT_NOWAIT);
    if (count <= 0) {
        ioError = posixError2ioError(errno);
        LOGW_WARN(logger(), L"Error in getmntinfo: " << Utility::formatIoError(path, ioError));
        return false;
    }

    size_t bestMatchLen = 0;
    std::string bestMount;
    for (int i = 0; i < count; ++i) {
        std::string mountPoint = mounts[i].f_mntonname;
        bool matches = false;
        if (mountPoint == "/") {
            matches = true;
        } else if (absPath.compare(0, mountPoint.size(), mountPoint) == 0 &&
                   (absPath.size() == mountPoint.size() || absPath[mountPoint.size()] == '/')) {
            matches = true;
        }

        if (matches && mountPoint.size() > bestMatchLen) {
            bestMatchLen = mountPoint.size();
            bestMount = std::move(mountPoint);
        }
    }

    if (bestMatchLen == 0) {
        isMounted = false;
        return true;
    }

    if (bestMount == "/" && absPath.starts_with("/Volumes/")) {
        isMounted = false;
        return true;
    }

    isMounted = true;
    return true;
}

} // namespace KDC
