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

#include "utility.h"
#include "utility_base.h"
#include "log/sentry/handler.h"
#include "config.h"
#include "version.h"
#include "libcommon/utility/utility.h"

#include <QBuffer>
#include <algorithm>
#include <system_error>
#include <sys/types.h>

#include <array>
#include <fstream>
#include <random>
#include <regex>
#include <sstream>
#include <signal.h>

#include <QDir>
#include <QFileInfo>
#include <QTranslator>
#include <QLibraryInfo>
#include <QMimeDatabase>
#include <QMimeType>
#include <QStorageInfo>
#include <QProcess>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QOperatingSystemVersion>

#include <Poco/UnicodeConverter.h>
#include <Poco/Base64Decoder.h>
#include <Poco/Base64Encoder.h>
#include <Poco/StreamCopier.h>
#include <Poco/Dynamic/Struct.h>

#if defined(KD_MACOS) || defined(KD_LINUX)
#include <sys/statvfs.h>
#include <uuid/uuid.h>
#endif

#if defined(KD_MACOS)
#include <sys/mount.h>
#include <mach-o/dyld.h>
#elif defined(KD_LINUX)
#include <sys/statfs.h>
#elif defined(KD_WINDOWS)
#include <fileapi.h>
#include <Poco/Util/WinRegistryKey.h>
#endif

#ifndef KD_WINDOWS
#include <utf8proc.h>
#endif

#ifdef ZLIB_FOUND
#include <zlib.h>
#endif

#define MAX_PATH_LENGTH_WIN_LONG 32767
#define MAX_PATH_LENGTH_WIN_SHORT 259
#define MAX_PATH_LENGTH_MAC 1023
#define MAX_PATH_LENGTH_LINUX 4096

#if defined(KD_MACOS)
constexpr std::string_view liteSyncExtBundleIdStr = "com.infomaniak.drive.desktopclient.LiteSyncExt";
constexpr std::string_view loginItemAgentIdStr = "com.infomaniak.drive.desktopclient.LoginItemAgent";
#endif

namespace KDC {

std::mutex CommonUtility::_generateRandomStringMutex;

const int CommonUtility::logsPurgeRate = 31; // days
const int CommonUtility::logMaxSize = 500 * 1024 * 1024; // MB

SyncPath CommonUtility::_workingDirPath = "";

QTranslator *CommonUtility::_translator = nullptr;
QTranslator *CommonUtility::_qtTranslator = nullptr;
const QString CommonUtility::englishCode = "en";
const QString CommonUtility::frenchCode = "fr";
const QString CommonUtility::germanCode = "de";
const QString CommonUtility::spanishCode = "es";
const QString CommonUtility::italianCode = "it";
const QString CommonUtility::dutchCode = "nl";
const QString CommonUtility::swedishCode = "sv";
const QString CommonUtility::portugueseCode = "pt";
const QString CommonUtility::polishCode = "pl";
const QString CommonUtility::norwegianCode = "nb";
const QString CommonUtility::finnishCode = "fi";
const QString CommonUtility::danishCode = "da";
const QString CommonUtility::greekCode = "el";

static std::random_device rd;
static std::default_random_engine gen(rd());

std::string CommonUtility::generateRandomString(const char *charArray, std::uniform_int_distribution<int> &distrib,
                                                const int length /*= 10*/) {
    const std::scoped_lock lock(_generateRandomStringMutex);

    std::string tmp;
    tmp.reserve(static_cast<size_t>(length));
    for (int i = 0; i < length; ++i) {
        tmp += charArray[distrib(gen)];
    }

    return tmp;
}

std::string CommonUtility::generateRandomStringAlphaNum(const int length /*= 10*/) {
    static constexpr char charArray[] =
            "0123456789"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
            "abcdefghijklmnopqrstuvwxyz";

    static std::uniform_int_distribution<int> distrib(
            0, sizeof(charArray) - 2); // -2 in order to avoid the null terminating character

    return generateRandomString(charArray, distrib, length);
}

std::string CommonUtility::generateRandomStringPKCE(const int length /*= 10*/) {
    static constexpr char charArray[] =
            "0123456789"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
            "abcdefghijklmnopqrstuvwxyz"
            "-._~";

    static std::uniform_int_distribution<int> distrib(
            0, sizeof(charArray) - 2); // -2 in order to avoid the null terminating character

    return generateRandomString(charArray, distrib, length);
}

int64_t CommonUtility::generateRandomNumber(const int64_t minValue, const int64_t maxValue) {
    std::uniform_int_distribution<int64_t> distrib(minValue, maxValue);
    return distrib(gen);
}

#if defined(KD_MACOS) || defined(KD_LINUX)
std::string CommonUtility::generateUUID() {
    uuid_t uuid = {0};
    char uuidStr[37] = {0}; // 36 characters + '\0'
    uuid_generate(uuid);
    uuid_unparse(uuid, uuidStr);
    return uuidStr;
}
#endif

void CommonUtility::crash() {
    volatile int *a = (int *) (NULL);

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnull-dereference"
    *a = 1;
#pragma clang diagnostic pop
}

QString CommonUtility::platformName() {
    return QSysInfo::prettyProductName();
}

Platform CommonUtility::platform() {
    const QString name = platformName();
    if (name.contains("macos", Qt::CaseInsensitive)) return Platform::MacOS;
    if (name.contains("windows", Qt::CaseInsensitive)) {
        if (name.contains("server", Qt::CaseInsensitive)) return Platform::WindowsServer;
        return Platform::Windows;
    }
    // Otherwise we consider the OS to be Linux based
    if (platformArch().contains("arm", Qt::CaseInsensitive)) return Platform::LinuxARM;
    return Platform::LinuxAMD;
}

QString CommonUtility::platformArch() {
    return QSysInfo::currentCpuArchitecture();
}

const std::string &CommonUtility::userAgentString() {
    static const std::string str =
            std::string(APPLICATION_NAME) + " / " + currentVersion() + " (" + platformName().toStdString() + ")";
    return str;
}

const std::string &CommonUtility::currentVersion() {
    static const std::string str = KDRIVE_VERSION_STRING;
    return str;
}

const std::string &CommonUtility::versionTag() {
    static const std::string str = std::to_string(KDRIVE_VERSION_MAJOR) + "." + std::to_string(KDRIVE_VERSION_MINOR) + "." +
                                   std::to_string(KDRIVE_VERSION_PATCH);
    return str;
}

uint64_t CommonUtility::versionBuild() {
    return KDRIVE_VERSION_BUILD;
}

std::string CommonUtility::fallbackFileSystemType() {
#if defined(KD_WINDOWS)
    return fsType::NTFS;
#elif defined(KD_MACOS)
    return fsType::APFS;
#else
    return fsType::EXT234;
#endif
}

std::string CommonUtility::underlyingFileSystemType(const SyncPath &targetPath) {
    SyncPath targetDirPath;
    std::error_code ec;
    if (std::filesystem::is_directory(targetPath, ec)) {
        targetDirPath = targetPath;
    } else {
        if (ec.value() != 0) {
            return {};
        }
        targetDirPath = targetPath.parent_path();
    }

    // We try a temporary directory creation with an invalid FAT32/exFAT name
    if (const SyncPath invalidExFatFileName{"a:b" + generateRandomStringAlphaNum()};
        !std::filesystem::create_directory(targetDirPath / invalidExFatFileName, ec)) {
#if defined(KD_WINDOWS)
        if (ec.value() == ERROR_INVALID_NAME) {
#else
        if (ec.value() == static_cast<int>(std::errc::illegal_byte_sequence)) {
#endif
            // Invalid name for FAT32/exFAT, we assume that the underlying FS is exFAT as we cannot distinguish between FAT32 and
            // exFAT and both have the same naming rules
            return fsType::EXFAT;
        }

        return {};
    } else {
        (void) std::filesystem::remove(targetDirPath / invalidExFatFileName, ec);
    }

    return fallbackFileSystemType();
}

std::string CommonUtility::fileSystemType(const SyncPath &targetPath, std::string &fsType,
                                          const UseCache useCache /*UseCache::Yes*/) {
    fsType.clear();

    // Cache of FS type & fallback type by mount point ordered by decreasing path depth.
    struct Cache {
            std::map<SyncPath, std::pair<std::string, std::string>, CmpPath> fsTypeMap{CmpPath(CmpPath::SortByDepth::Decreasing)};
            std::mutex fsTypeMapMutex;
    };

    static Cache cache;
    const std::scoped_lock lock(cache.fsTypeMapMutex);

    if (useCache == UseCache::Yes) {
        // Search in cache first.
#if defined(KD_WINDOWS)
        const SyncPath rootPath = targetPath.root_path().native();
        if (const auto it = cache.fsTypeMap.find(rootPath); it != cache.fsTypeMap.end()) {
            fsType = it->second.first;
            return it->second.second;
        }
#else
        for (const auto &it: cache.fsTypeMap) {
            if (CommonUtility::isDescendantOrEqual(targetPath, it.first)) {
                fsType = it.second.first;
                return it.second.second;
            }
        }
#endif
    }

    // If not found in cache, get the FS type and mount point from the OS.
    SyncPath mountPoint;
    if (!CommonUtility::fileSystemInfo(targetPath, fsType, mountPoint)) {
        return fallbackFileSystemType();
    }

    fsType = CommonUtility::toUpper(fsType);

    std::string fallbackFSType;
    if (isManagedFS(fsType)) {
        fallbackFSType = fsType;
    } else {
        fallbackFSType = underlyingFileSystemType(targetPath);
        if (fallbackFSType.empty()) {
            return fallbackFileSystemType();
        }
    }

    (void) cache.fsTypeMap.insert_or_assign(mountPoint, std::make_pair(fsType, fallbackFSType));

    return fallbackFSType;
}

bool CommonUtility::isManagedFS(const std::string &fsType) {
    return fsType == fsType::NTFS || fsType == fsType::APFS || fsType == fsType::HFS || fsType == fsType::FAT ||
           fsType == fsType::EXFAT || fsType == fsType::EXT234;
}

bool CommonUtility::isNTFS(const SyncPath &targetPath) {
    std::string fsType;
    return fileSystemType(targetPath, fsType) == fsType::NTFS;
}

bool CommonUtility::isAPFS(const SyncPath &targetPath) {
    std::string fsType;
    return fileSystemType(targetPath, fsType) == fsType::APFS;
}

bool CommonUtility::isHFS(const SyncPath &targetPath) {
    std::string fsType;
    return fileSystemType(targetPath, fsType) == fsType::HFS;
}

bool CommonUtility::isFAT(const SyncPath &targetPath) {
    std::string fsType;
    return fileSystemType(targetPath, fsType) == fsType::FAT;
}

bool CommonUtility::isEXFAT(const SyncPath &targetPath) {
    std::string fsType;
    return fileSystemType(targetPath, fsType) == fsType::EXFAT;
}

bool CommonUtility::isEXT234(const SyncPath &targetPath) {
    std::string fsType;
    return fileSystemType(targetPath, fsType) == fsType::EXT234;
}

bool CommonUtility::isSyncCompatible([[maybe_unused]] const SyncPath &targetPath) {
#if defined(KD_MACOS)
    // Tested OK: APFS, HFS+, ExFAT
    // Tested KO: FAT32
    return !CommonUtility::isFAT(targetPath);
#elif defined(KD_WINDOWS)
    // Tested OK: NTFS, ExFAT, FAT32
    return true;
#else
    // Tested OK: EXT4
    return true;
#endif
}

bool CommonUtility::isLiteSyncCompatible([[maybe_unused]] const SyncPath &targetPath) {
    // Only File Systems supporting sparse files are compatible
#if defined(KD_MACOS)
    return CommonUtility::isAPFS(targetPath);
#elif defined(KD_WINDOWS)
    return CommonUtility::isNTFS(targetPath);
#else
    return false;
#endif
}

void CommonUtility::resetTranslations() {
    if (qApp) {
        if (_translator) {
            (void) QCoreApplication::removeTranslator(_translator);
            _translator->deleteLater();
            _translator = nullptr;
        }

        if (_qtTranslator) {
            (void) QCoreApplication::removeTranslator(_qtTranslator);
            _qtTranslator->deleteLater();
            _qtTranslator = nullptr;
        }
    }
}

bool CommonUtility::startsWith(const std::string &str, const std::string &prefix) {
    if (prefix.empty()) return false;
    return str.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), str.begin(), [](char c1, char c2) { return c1 == c2; });
}

bool CommonUtility::startsWithInsensitive(const std::string &str, const std::string &prefix) {
    if (prefix.empty()) return false;
    return str.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), str.begin(), [](char c1, char c2) {
               return std::tolower(c1, std::locale()) == std::tolower(c2, std::locale());
           });
}

bool CommonUtility::endsWithInsensitive(const std::string &str, const std::string &suffix) {
    if (suffix.empty()) return false;
    return str.size() >= suffix.size() &&
           std::equal(str.begin() + static_cast<long>(str.length() - suffix.length()), str.end(), suffix.begin(),
                      [](char c1, char c2) { return std::tolower(c1, std::locale()) == std::tolower(c2, std::locale()); });
}

bool CommonUtility::endsWith(const std::string &str, const std::string &suffix) {
    if (suffix.empty()) return false;
    return str.size() >= suffix.size() && std::equal(str.begin() + static_cast<long>(str.length() - suffix.length()), str.end(),
                                                     suffix.begin(), [](const char c1, const char c2) { return c1 == c2; });
}

bool CommonUtility::contains(const std::string &str, const std::string &substr) {
    if (substr.empty()) return false;
    return str.find(substr) != std::string::npos;
}

bool CommonUtility::containsInsensitive(const std::string &str, const std::string &substr) {
    if (substr.empty()) return false;
    if (str.size() < substr.size()) return false;
    const auto it = std::search(str.begin(), str.end(), substr.begin(), substr.end(), [](const char c1, const char c2) {
        return std::tolower(c1, std::locale()) == std::tolower(c2, std::locale());
    });
    return it != str.end();
}

#if defined(KD_WINDOWS)
bool CommonUtility::startsWithInsensitive(const SyncName &str, const SyncName &prefix) {
    if (prefix.empty()) return false;
    return str.size() >= prefix.size() && std::equal(prefix.begin(), prefix.end(), str.begin(), [](SyncChar c1, SyncChar c2) {
               return std::tolower(c1, std::locale()) == std::tolower(c2, std::locale());
           });
}

bool CommonUtility::startsWith(const SyncName &str, const SyncName &prefix) {
    if (prefix.empty()) return false;
    return str.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), str.begin(), [](SyncChar c1, SyncChar c2) { return c1 == c2; });
}

bool CommonUtility::endsWith(const SyncName &str, const SyncName &suffix) {
    if (suffix.empty()) return false;
    return str.size() >= suffix.size() && std::equal(str.begin() + str.length() - suffix.length(), str.end(), suffix.begin(),
                                                     [](char c1, char c2) { return c1 == c2; });
}

bool CommonUtility::endsWithInsensitive(const SyncName &str, const SyncName &suffix) {
    if (suffix.empty()) return false;
    return str.size() >= suffix.size() &&
           std::equal(str.begin() + str.length() - suffix.length(), str.end(), suffix.begin(),
                      [](char c1, char c2) { return std::tolower(c1, std::locale()) == std::tolower(c2, std::locale()); });
}

bool CommonUtility::contains(const SyncName &str, const SyncName &substr) {
    if (substr.empty()) return false;
    return str.find(substr) != std::string::npos;
}

bool CommonUtility::containsInsensitive(const SyncName &str, const SyncName &substr) {
    if (substr.empty()) return false;
    if (str.size() < substr.size()) return false;
    const auto it = std::search(str.begin(), str.end(), substr.begin(), substr.end(), [](const char c1, const char c2) {
        return std::tolower(c1, std::locale()) == std::tolower(c2, std::locale());
    });
    return it != str.end();
}
#endif

std::string CommonUtility::toUpper(const std::string &str) {
    std::string upperStr(str);
    // std::ranges::transform(str, upperStr.begin(), [](unsigned char c) { return std::toupper(c); });   // Needs gcc-11
    (void) std::transform(str.begin(), str.end(), upperStr.begin(), [](unsigned char c) { return std::toupper(c); });
    return upperStr;
}

std::string CommonUtility::toLower(const std::string &str) {
    std::string lowerStr(str);
    // std::ranges::transform(str, lowerStr.begin(), [](unsigned char c) { return std::tolower(c); });   // Needs gcc-11
    (void) std::transform(str.begin(), str.end(), lowerStr.begin(), [](unsigned char c) { return std::tolower(c); });
    return lowerStr;
}

std::wstring CommonUtility::s2ws(const std::string &str) {
    const Poco::UnicodeConverter converter;
    std::wstring output;
    (void) converter.convert(str, output);
    return output;
}

std::string CommonUtility::ws2s(const std::wstring &wstr) {
    const Poco::UnicodeConverter converter;
    std::string output;
    (void) converter.convert(wstr, output);
    return output;
}

std::string CommonUtility::ltrim(const std::string &s) {
    std::string sout(s);
    const auto it =
            std::find_if(sout.begin(), sout.end(), [](const char c) { return !std::isspace<char>(c, std::locale::classic()); });
    (void) sout.erase(sout.begin(), it);
    return sout;
}

std::string CommonUtility::rtrim(const std::string &s) {
    std::string sout(s);
    const auto it =
            std::find_if(sout.rbegin(), sout.rend(), [](const char c) { return !std::isspace<char>(c, std::locale::classic()); });
    (void) sout.erase(it.base(), sout.end());
    return sout;
}

std::string CommonUtility::trim(const std::string &s) {
    return ltrim(rtrim(s));
}

#if defined(KD_WINDOWS)
SyncName CommonUtility::ltrim(const SyncName &s) {
    SyncName sout(s);
    const auto it =
            std::find_if(sout.begin(), sout.end(), [](const char c) { return !std::isspace<char>(c, std::locale::classic()); });
    sout.erase(sout.begin(), it);
    return sout;
}

SyncName CommonUtility::rtrim(const SyncName &s) {
    SyncName sout(s);
    const auto it =
            std::find_if(sout.rbegin(), sout.rend(), [](const char c) { return !std::isspace<char>(c, std::locale::classic()); });
    sout.erase(it.base(), sout.end());
    return sout;
}

SyncName CommonUtility::trim(const SyncName &s) {
    return ltrim(rtrim(s));
}
#endif

SyncPath CommonUtility::trimTrailingSeparator(const SyncPath &path) {
    return path.has_filename() ? path : path.parent_path();
}

bool CommonUtility::isDescendantOrEqual(const SyncPath &potentialDescendant, const SyncPath &path) {
    const SyncPath trimmedPath = trimTrailingSeparator(path);
    const SyncPath trimmedPotentialDescendant = trimTrailingSeparator(potentialDescendant);
    if (trimmedPath == trimmedPotentialDescendant) return true;
    for (auto it = trimmedPotentialDescendant.begin(), it2 = trimmedPath.begin(); it != trimmedPotentialDescendant.end();
         ++it, ++it2) {
        if (it2 == trimmedPath.end()) {
            return true;
        }
        if (*it != *it2) {
            return false;
        }
    }
    return false;
}

bool CommonUtility::isStrictDescendant(const SyncPath &potentialDescendant, const SyncPath &path) {
    if (trimTrailingSeparator(path) == trimTrailingSeparator(potentialDescendant)) return false;
    return isDescendantOrEqual(potentialDescendant, path);
}

bool CommonUtility::isSafeItemName(const SyncName &name) {
    if (name.empty() || name == Str(".") || name == Str("..")) return false;

    // Security belt: those characters should already have been replaced by now
    return std::ranges::none_of(name, isUnsafeChar);
}

bool CommonUtility::isUnsafeChar(const SyncChar c) {
    if (c == static_cast<SyncChar>('\0') || c == static_cast<SyncChar>('/')) return true;
#if defined(KD_WINDOWS)
    if (c == static_cast<SyncChar>('\\') || c == static_cast<SyncChar>(':')) return true;
#endif
    return false;
}

namespace {
SyncName charToHex(const unsigned int c) {
    OStringStream stm;
    stm << '%' << std::hex << c;
    return stm.str();
}
} // namespace

void CommonUtility::fixUnsafeName(SyncName &name) {
    if (isSafeItemName(name)) return;

    bool modified = false;
    SyncName newName;
    newName.reserve(name.size());

    for (const SyncChar c: name) {
        if (isUnsafeChar(c)) {
            newName += charToHex(static_cast<unsigned int>(c));
            modified = true;
        } else {
            newName += c;
        }
    }

    if (modified) {
        name = newName;
    }
}

void CommonUtility::fixUnsafeNameFromPath(SyncName &path) {
    // The '/' characters are separators here, so they are not escaped.
    if (std::ranges::none_of(path, [](const SyncChar c) { return c != static_cast<SyncChar>('/') && isUnsafeChar(c); })) {
        return;
    }

    SyncName fixedPath;
    fixedPath.reserve(path.size());

    SyncName::size_type begin = 0;
    while (true) {
        const auto end = path.find(static_cast<SyncChar>('/'), begin);
        SyncName segment = path.substr(begin, end == SyncName::npos ? SyncName::npos : end - begin);
        fixUnsafeName(segment);
        fixedPath += segment;
        if (end == SyncName::npos) break;

        fixedPath += static_cast<SyncChar>('/');
        begin = end + 1;
    }

    path = fixedPath;
}

std::string CommonUtility::getIconPath(const IconType iconType) {
    switch (iconType) {
        case KDC::CommonUtility::MAIN_FOLDER_ICON:
            return "../Resources/kdrive-mac.icns"; // TODO : To be changed to a specific incs file
            break;
        case KDC::CommonUtility::COMMON_DOCUMENT_ICON:
            // return path to common_document_folder.icns;   // Not implemented yet
            break;
        case KDC::CommonUtility::DROP_BOX_ICON:
            // return path to drop_box_folder.icns;          // Not implemented yet
            break;
        case KDC::CommonUtility::NORMAL_FOLDER_ICON:
            // return path to normal_folder.icns;            // Not implemented yet
            break;
        default:
            break;
    }

    return {};
}

qint64 CommonUtility::freeDiskSpace(const QString &path) {
#if defined(Q_OS_MAC) || defined(Q_OS_FREEBSD) || defined(Q_OS_FREEBSD_KERNEL) || defined(Q_OS_NETBSD) || defined(Q_OS_OPENBSD)
    struct statvfs stat;
    if (statvfs(path.toLocal8Bit().data(), &stat) == 0) {
        return static_cast<qint64>(stat.f_bavail * stat.f_frsize);
    }
#elif defined(Q_OS_UNIX)
    struct statvfs64 stat;
    if (statvfs64(path.toLocal8Bit().data(), &stat) == 0) {
        return static_cast<qint64>(stat.f_bavail * stat.f_frsize);
    }
#elif defined(Q_OS_WIN)
    ULARGE_INTEGER freeBytes;
    freeBytes.QuadPart = 0L;
    if (GetDiskFreeSpaceEx(reinterpret_cast<const wchar_t *>(path.utf16()), &freeBytes, NULL, NULL)) {
        return freeBytes.QuadPart;
    }
#endif
    return -1;
}

QByteArray CommonUtility::toQByteArray(const qint32 source) {
    // Avoid use of cast, this is the Qt way to serialize objects
    QByteArray temp;
    QDataStream data(&temp, QIODevice::ReadWrite);
    data << source;
    return temp;
}

int CommonUtility::toInt(QByteArray source) {
    int temp;
    QDataStream data(&source, QIODevice::ReadWrite);
    data >> temp;
    return temp;
}

QString CommonUtility::escape(const QString &in) {
    return in.toHtmlEscaped();
}

bool CommonUtility::stringToAppStateValue(const std::string &stringFrom, AppStateValue &appStateValueTo) {
    bool res = true;
    std::string appStateValueType = "Unknown";
    if (std::holds_alternative<std::string>(appStateValueTo)) {
        appStateValueTo = stringFrom;
        appStateValueType = "std::string";
    } else if (std::holds_alternative<bool>(appStateValueTo)) {
        appStateValueType = "bool";
        try {
            appStateValueTo = static_cast<bool>(std::stoi(stringFrom));
        } catch (const std::invalid_argument &) {
            res = false;
        }
    } else if (std::holds_alternative<int>(appStateValueTo)) {
        appStateValueType = "int";
        try {
            appStateValueTo = std::stoi(stringFrom);
        } catch (const std::invalid_argument &) {
            res = false;
        }
    } else if (std::holds_alternative<LogUploadState>(appStateValueTo)) {
        appStateValueType = "LogUploadState";
        try {
            appStateValueTo = static_cast<LogUploadState>(std::stoi(stringFrom));
        } catch (const std::invalid_argument &) {
            res = false;
        }
    } else if (std::holds_alternative<int64_t>(appStateValueTo)) {
        appStateValueType = "int64_t";
        try {
            std::get<int64_t>(appStateValueTo) = std::stoll(stringFrom);
        } catch (const std::invalid_argument &) {
            res = false;
        }
    } else {
        res = false;
    }

    if (!res) {
        std::string message = "Failed to convert string (" + stringFrom + ") to AppStateValue of type " + appStateValueType + ".";
        sentry::Handler::captureMessage(sentry::Level::Warning, "CommonUtility::stringToAppStateValue", message);
    }

    return res;
}

bool CommonUtility::appStateValueToString(const AppStateValue &appStateValueFrom, std::string &stringTo) {
    if (std::holds_alternative<std::string>(appStateValueFrom)) {
        stringTo = std::get<std::string>(appStateValueFrom);
    } else if (std::holds_alternative<bool>(appStateValueFrom)) {
        stringTo = std::to_string(static_cast<int>(std::get<bool>(appStateValueFrom)));
    } else if (std::holds_alternative<int>(appStateValueFrom)) {
        stringTo = std::to_string(std::get<int>(appStateValueFrom));
    } else if (std::holds_alternative<LogUploadState>(appStateValueFrom)) {
        stringTo = std::to_string(static_cast<int>(std::get<LogUploadState>(appStateValueFrom)));
    } else if (std::holds_alternative<int64_t>(appStateValueFrom)) {
        stringTo = std::to_string(std::get<int64_t>(appStateValueFrom));
    } else {
        return false;
    }

    return true;
}

bool CommonUtility::compressFile(const std::wstring &originalName, const std::wstring &targetName,
                                 const std::function<bool(int)> &progressCallback) {
    return compressFile(QString::fromStdWString(originalName), QString::fromStdWString(targetName), progressCallback);
}

bool CommonUtility::compressFile(const std::string &originalName, const std::string &targetName,
                                 const std::function<bool(int)> &progressCallback) {
    return compressFile(QString::fromStdString(originalName), QString::fromStdString(targetName), progressCallback);
}

bool CommonUtility::compressFile(const QString &originalName, const QString &targetName,
                                 const std::function<bool(int)> &progressCallback) {
#ifdef ZLIB_FOUND
    const std::function<bool(int)> safeProgressCallback = progressCallback ? progressCallback : [](int) { return true; };

    QFile original(originalName);
    if (!original.open(QIODevice::ReadOnly)) return false;

    auto compressed = gzopen(targetName.toUtf8(), "wb");
    if (!compressed) {
        return false;
    }

    original.seek(0);
    qint64 compressedSize = 0;
    while (!original.atEnd()) {
        auto data = original.read(1024 * 1024);
        if (auto written = gzwrite(compressed, data.data(), static_cast<unsigned int>(data.size())); written != data.size()) {
            gzclose(compressed);
            return false;
        }
        compressedSize += data.size();
        if (!safeProgressCallback(static_cast<int>((100 * compressedSize) / original.size()))) {
            gzclose(compressed);
            return true; // User cancelled
        }
    }
    gzclose(compressed);

    return true;
#else
    return false;
#endif
}

Language CommonUtility::strToLanguage(const QString &lang) {
    if (lang == "en") {
        return Language::English;
    } else if (lang == "fr") {
        return Language::French;
    } else if (lang == "de") {
        return Language::German;
    } else if (lang == "es") {
        return Language::Spanish;
    } else if (lang == "it") {
        return Language::Italian;
    } else if (lang == "sv") {
        return Language::Swedish;
    } else if (lang == "nl") {
        return Language::Dutch;
    } else if (lang == "pt") {
        return Language::Portuguese;
    } else if (lang == "pl") {
        return Language::Polish;
    } else if (lang == "nb" || lang == "no") {
        return Language::Norwegian;
    } else if (lang == "fi") {
        return Language::Finnish;
    } else if (lang == "da") {
        return Language::Danish;
    } else if (lang == "el") {
        return Language::Greek;
    } else {
        return Language::Default;
    }
}

QString applicationTrPath() {
    const auto hasClientQmFiles = [](const QString &path) {
        const QDir dir(path);
        return dir.exists() && !dir.entryList(QStringList() << "client_*.qm", QDir::Files).isEmpty();
    };

#if defined(KD_MACOS)
    const QString legacyDevTrPath = QCoreApplication::applicationDirPath() + QString::fromLatin1("/../../../../src/gui/");
    if (const QString gui4DevTrPath = QCoreApplication::applicationDirPath() + QString::fromLatin1("/../../../../src/");
        hasClientQmFiles(gui4DevTrPath)) {
        // might miss Qt etc.
        qWarning() << "Running from build location! Translations may be incomplete!";
        return gui4DevTrPath;
    }
#else
    const QString legacyDevTrPath = QCoreApplication::applicationDirPath() + QString::fromLatin1("/../src/gui/");
#endif

    if (hasClientQmFiles(legacyDevTrPath)) {
        // might miss Qt etc.
        qWarning() << "Running from build location! Translations may be incomplete!";
        return legacyDevTrPath;
    }

#if defined(KD_WINDOWS)
    return QCoreApplication::applicationDirPath() + QLatin1String("/i18n/");
#elif defined(KD_MACOS)

#ifdef QT_NO_DEBUG
    return QCoreApplication::applicationDirPath() + QLatin1String("/../Resources/Translations"); // path defaults to app dir.
#else
    return QString("%1/kDrive.app/Contents/Resources/Translations").arg(CMAKE_INSTALL_PREFIX);
#endif

#else
    return CommonUtility::applicationDirPath() + QString::fromLatin1("/../" SHAREDIR "/" APPLICATION_CLIENT_EXECUTABLE "/i18n/");
#endif
}

void CommonUtility::setupTranslations(QCoreApplication *app, const KDC::Language enforcedLocale) {
    QStringList uiLanguages = languageCodeList(enforcedLocale);

    resetTranslations();

    _translator = new QTranslator(app);
    _qtTranslator = new QTranslator(app);

    foreach (QString lang, uiLanguages) {
        lang.replace(QLatin1Char('-'), QLatin1Char('_')); // work around QTBUG-25973
        const QString trPath = applicationTrPath();
        const QString trFile = QLatin1String("client_") + lang;
        if (_translator->load(trFile, trPath) || lang.startsWith(QLatin1String("en"))) {
            // Permissive approach: Qt translations
            // may be missing, but Qt translations must be there in order
            // for us to accept the language. Otherwise, we try with the next.
            // "en" is an exception as it is the default language and may not
            // have a translation file provided.
            app->setProperty("ui_lang", lang);
            const QString qtTrPath = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
            const QString qtTrFile = QLatin1String("qt_") + lang;
            const QString qtBaseTrFile = QLatin1String("qtbase_") + lang;
            if (!_qtTranslator->load(qtTrFile, qtTrPath) && !_qtTranslator->load(qtTrFile, trPath) &&
                !_qtTranslator->load(qtBaseTrFile, qtTrPath)) {
                static_cast<void>(_qtTranslator->load(qtBaseTrFile, trPath));
            }
            if (!_translator->isEmpty()) (void) QCoreApplication::installTranslator(_translator);
            if (!_qtTranslator->isEmpty()) (void) QCoreApplication::installTranslator(_qtTranslator);
            break;
        }
        if (app->property("ui_lang").isNull()) app->setProperty("ui_lang", "C");
    }
}

bool CommonUtility::colorThresholdCheck(const int red, const int green, const int blue) {
    return 1.0 - (0.299 * red + 0.587 * green + 0.114 * blue) / 255.0 > 0.5;
}

SyncPath CommonUtility::relativePath(const SyncPath &rootPath, const SyncPath &path) {
    const auto &pathStr = path.native();
    const auto &rootStr = rootPath.native();
    auto rootIt = rootStr.begin();
    auto pathIt = pathStr.begin();
    const auto rootItEnd = rootStr.end();
    const auto pathItEnd = pathStr.end();
    while (rootIt != rootItEnd && pathIt != pathItEnd &&
           (*rootIt == *pathIt || (*rootIt == '/' && *pathIt == '\\') || (*rootIt == '\\' && *pathIt == '/'))) {
        ++rootIt;
        ++pathIt;
    }

    if (rootIt != rootItEnd || pathIt == pathItEnd) {
        // path is not a subpath of rootPath or the relative Path is empty
        return {};
    }
    while (pathIt != pathItEnd && (*pathIt == '\\' || *pathIt == '/')) ++pathIt;
    return {pathIt, pathItEnd};
}

QStringList CommonUtility::languageCodeList(const Language enforcedLocale) {
    QStringList uiLanguages = QLocale::system().uiLanguages();
    uiLanguages.prepend(languageCode(enforcedLocale));

    return uiLanguages;
}

bool CommonUtility::languageCodeIsEnglish(const QString &languageCode) {
    return languageCode.compare(englishCode) == 0;
}

bool CommonUtility::isSupportedLanguage(const QString &languageCode) {
    static const std::unordered_set<QString> supportedLanguages = {
            englishCode,    frenchCode, germanCode,    italianCode, spanishCode, dutchCode, swedishCode,
            portugueseCode, polishCode, norwegianCode, finnishCode, danishCode,  greekCode};
    return supportedLanguages.contains(languageCode);
}

QString CommonUtility::languageCode(const Language language) {
    switch (language) {
        case Language::Default: {
            if (const auto systemLanguage = QLocale::languageToCode(QLocale::system().language());
                isSupportedLanguage(systemLanguage))
                return systemLanguage;
            break;
        }
        case Language::French:
            return frenchCode;
        case Language::German:
            return germanCode;
        case Language::Italian:
            return italianCode;
        case Language::Spanish:
            return spanishCode;
        case Language::Dutch:
            return dutchCode;
        case Language::Swedish:
            return swedishCode;
        case Language::Portuguese:
            return portugueseCode;
        case Language::Polish:
            return polishCode;
        case Language::Norwegian:
            return norwegianCode;
        case Language::Finnish:
            return finnishCode;
        case Language::Danish:
            return danishCode;
        case Language::Greek:
            return greekCode;
        case Language::English:
            break;
        case Language::EnumEnd:
            assert(false && "Invalid enum value in switch statement.");
    }

    return englishCode;
}

SyncPath CommonUtility::getAppSupportDir() {
    SyncPath dirPath(getGenericAppSupportDir());

    dirPath.append(APPLICATION_NAME);

    if (std::error_code ec; !std::filesystem::is_directory(dirPath, ec)) {
        const bool exists = !utility_base::isLikeFileNotFoundError(ec);
        if (exists || !std::filesystem::create_directory(dirPath, ec)) return {};
    }

    return dirPath;
}

SyncPath CommonUtility::getAppWorkingDir() {
    return _workingDirPath;
}

QString CommonUtility::applicationDirPath() {
#if defined(KD_LINUX)
    // Since Qt 6.12, QCoreApplication::applicationDirPath() follows AT_EXECFN, which keeps the symlink the app was
    // started through (e.g. the AppImage AppRun): resolve it to get the directory of the actual binary.
    if (const QString dirPath = QFileInfo(QCoreApplication::applicationFilePath()).canonicalPath(); !dirPath.isEmpty()) {
        return dirPath;
    }
#endif
    return QCoreApplication::applicationDirPath();
}

QString CommonUtility::getFileIconPathFromFileName(const QString &fileName, const NodeType type) {
    if (type == NodeType::Directory) {
        return QString(":/client/resources/icons/document types/folder.svg");
    } else if (type == NodeType::File) {
        QMimeDatabase db;
        QMimeType mime = db.mimeTypeForFile(fileName, QMimeDatabase::MatchExtension);
        if (mime.name().startsWith("image/")) {
            return QString(":/client/resources/icons/document types/file-image.svg");
        } else if (mime.name().startsWith("audio/")) {
            return QString(":/client/resources/icons/document types/file-audio.svg");
        } else if (mime.name().startsWith("video/")) {
            return QString(":/client/resources/icons/document types/file-video.svg");
        } else if (mime.inherits("application/pdf")) {
            return QString(":/client/resources/icons/document types/file-pdf.svg");
        } else if (mime.name().startsWith("application/vnd.ms-powerpoint") ||
                   mime.name().startsWith("application/vnd.openxmlformats-officedocument.presentationml") ||
                   mime.inherits("application/vnd.oasis.opendocument.presentation")) {
            return QString(":/client/resources/icons/document types/file-presentation.svg");
        } else if (mime.name().startsWith("application/vnd.ms-excel") ||
                   mime.name().startsWith("application/vnd.openxmlformats-officedocument.spreadsheetml") ||
                   mime.inherits("application/vnd.oasis.opendocument.spreadsheet")) {
            return QString(":/client/resources/icons/document types/file-sheets.svg");
        } else if (mime.inherits("application/zip") || mime.inherits("application/gzip") || mime.inherits("application/tar") ||
                   mime.inherits("application/rar") || mime.inherits("application/x-bzip2")) {
            return QString(":/client/resources/icons/document types/file-zip.svg");
        } else if (mime.inherits("text/x-csrc") || mime.inherits("text/x-c++src") || mime.inherits("text/x-java") ||
                   mime.inherits("text/x-objcsrc") || mime.inherits("text/x-python") || mime.inherits("text/asp") ||
                   mime.inherits("text/html") || mime.inherits("text/javascript") || mime.inherits("application/x-php") ||
                   mime.inherits("application/x-perl")) {
            return QString(":/client/resources/icons/document types/file-code.svg");
        } else if (mime.inherits("text/plain") || mime.inherits("text/xml")) {
            return QString(":/client/resources/icons/document types/file-text.svg");
        } else if (mime.inherits("application/x-msdos-program")) {
            return QString(":/client/resources/icons/document types/file-application.svg");
        }

        return QString(":/client/resources/icons/document types/file-default.svg");
    } else {
        return QString(":/client/resources/icons/document types/file-default.svg");
    }
}

QString CommonUtility::getRelativePathFromHome(const QString &dirPath) {
    QString home = QDir::homePath();
    if (!home.endsWith('/')) {
        home.append('/');
    }
    QString name(dirPath);
    if (name.startsWith(home)) {
        name = name.mid(home.length());
    }
    if (name.length() > 1 && name.endsWith('/')) {
        name.chop(1);
    }
    return QDir::toNativeSeparators(name);
}

bool CommonUtility::isFileSizeMismatchDetectionEnabled() {
    static const bool enableFileSizeMismatchDetection = !envVarValue("KDRIVE_ENABLE_FILE_SIZE_MISMATCH_DETECTION").empty();
    return enableFileSizeMismatchDetection;
}

size_t CommonUtility::maxPathLength() {
#if defined(KD_WINDOWS)
    static size_t _maxPathWin = 0;
    if (_maxPathWin == 0) {
        Poco::Util::WinRegistryKey key(R"(HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Control\FileSystem)", true);
        bool exist = key.exists("LongPathsEnabled");
        if (exist && key.getInt("LongPathsEnabled")) {
            _maxPathWin = MAX_PATH_LENGTH_WIN_LONG;
        } else {
            _maxPathWin = MAX_PATH_LENGTH_WIN_SHORT;
        }
    }
    // For folders in short path mode, it is MAX_PATH - 12
    // (https://learn.microsoft.com/en-us/windows/win32/fileio/maximum-file-path-limitation?tabs=registry)
    // We decided to apply this rule for files too. We could else encounter issues.
    // If the path length of a folder is > MAX_PATH - 12 and the path length of a file in this folder is between MAX_PATH - 12 and
    // MAX_PATH. It would lead to a synced file in a folder that is not synced (hence excluded because of its path length).
    return (_maxPathWin == MAX_PATH_LENGTH_WIN_LONG) ? MAX_PATH_LENGTH_WIN_LONG : MAX_PATH_LENGTH_WIN_SHORT - 12;
#elif defined(KD_MACOS)
    return MAX_PATH_LENGTH_MAC;
#else
    return MAX_PATH_LENGTH_LINUX;
#endif
}

bool CommonUtility::isSubDir(const SyncPath &path1, const SyncPath &path2) {
    if (path1.compare(path2) == 0) {
        return true;
    }

    auto it1 = path1.begin();
    auto it2 = path2.begin();
    const auto it1End = path1.end();
    const auto it2End = path2.end();
    while (it1 != it1End && it2 != it2End && *it1 == *it2) {
        it1++;
        it2++;
    }
    return (it1 == it1End);
}

bool CommonUtility::isDiskRootFolder(const SyncPath &absolutePath) {
    SyncPath dummyPath;
    return isDiskRootFolder(absolutePath, dummyPath);
}

bool CommonUtility::isDiskRootFolder(const SyncPath &absolutePath, SyncPath &suggestedPath) {
    suggestedPath = SyncPath();
    if (absolutePath == absolutePath.root_path()) {
        // We cannot suggest a path if the absolutePath is "/" or "C:/", etc.
        return true;
    }
#if defined(KD_MACOS)
    // On macOS, external drives appears under "/Volumes/<drivename>"
    if (absolutePath.parent_path() == "/Volumes") {
        suggestedPath = absolutePath / "kDrive"; // i.e., /Volumes/<drivename>/kDrive
        return true;
    }
#elif defined(KD_LINUX)
    // On Linux, external drives usually appears under  "/media/<username>/<drivename>" or "/media/<drivename>"
    if (absolutePath == "/media") {
        // If the absolutePath is "/media", we cannot suggest a path
        return true;
    }

    if (absolutePath.parent_path() == "/media") {
        suggestedPath = absolutePath / "myDocuments" / "kDrive"; // i.e., /media/<drivename>/myDocuments/kDrive
        return true;
    }
    if (absolutePath.parent_path().parent_path() == "/media") {
        suggestedPath = absolutePath / "kDrive"; // i.e., /media/<username>/<drivename>/kDrive
        return true;
    }
#endif
    return false;
}

const std::string CommonUtility::dbVersionNumber(const std::string &dbVersion) {
#if defined(NDEBUG)
    // Release mode
#if defined(KD_MACOS) || defined(KD_WINDOWS)
    // Version format = "X.Y.Z (build yyyymmdd)"
    size_t sepPosition = dbVersion.find(" ");
    return dbVersion.substr(0, sepPosition);
#else
    // Version format = "X.Y.Zmaster"
    size_t sepPosition = dbVersion.find("master");
    return dbVersion.substr(0, sepPosition);
#endif
#else
    // Debug mode
    // Version format = "X.Y.Z"
    return dbVersion;
#endif
}

namespace {
bool appendNumberComponent(const size_t pos, const size_t length, const std::string &versionDigits,
                           std::vector<uint32_t> &tabVersion) {
    try {
        const auto numberComponent = static_cast<uint32_t>(std::stoi(versionDigits.substr(pos, length))); // may throw
        tabVersion.push_back(numberComponent);
        return true;
    } catch (const std::invalid_argument &) { // The conversion string-to-int fails.
        return false;
    }
}
} // namespace

void CommonUtility::extractIntFromStrVersion(const std::string &version, std::vector<uint32_t> &tabVersion) {
    if (version.empty()) return;

    std::string versionDigits = version;

    std::regex versionDigitsRegex(R"(^([0-9]+\.[0-9]+\.[0-9]+)(?:\s*\(build\s*([0-9]+)\))?$)");

    std::smatch words;
    std::regex_match(versionDigits, words, versionDigitsRegex);

    if (!words.empty()) {
        assert(words.size() == 3 && "Wrong version format.");
        if (words.size() != 3) return;

        versionDigits = words[1].str() + "." + words[2].str(); // Example: "3.6.9.20250220"
    }

    // Split `versionDigits` wrt the '.' delimiter
    std::string::size_type prevPos = 0;
    std::string::size_type pos = 0;
    do {
        pos = versionDigits.find('.', prevPos);
        if (pos == std::string::npos) break;
        if (!appendNumberComponent(prevPos, pos - prevPos, versionDigits, tabVersion)) return;
        prevPos = pos + 1;
    } while (true);

    if (prevPos < versionDigits.size()) {
        if (!appendNumberComponent(prevPos, std::string::npos, versionDigits, tabVersion)) return;
    }
}

SyncPath CommonUtility::signalFilePath(AppType appType, SignalCategory signalCategory) {
    SyncPath tmpDir;
    if (const auto exitInfo = CommonUtility::tempDirectoryPath(tmpDir); !exitInfo) {
        return {};
    }

    using namespace KDC::event_dump_files;
    auto sigFilePath = tmpDir / (appType == AppType::Server
                                         ? (signalCategory == SignalCategory::Crash ? serverCrashFileName : serverKillFileName)
                                         : (signalCategory == SignalCategory::Crash ? clientCrashFileName : clientKillFileName));

    return sigFilePath;
}

bool CommonUtility::isVersionLower(const std::string &currentVersion, const std::string &targetVersion) {
    std::vector<uint32_t> currTabVersion;
    extractIntFromStrVersion(currentVersion, currTabVersion);

    std::vector<uint32_t> targetTabVersion;
    extractIntFromStrVersion(targetVersion, targetTabVersion);

    return std::lexicographical_compare(currTabVersion.begin(), currTabVersion.end(), targetTabVersion.begin(),
                                        targetTabVersion.end());
}

#if defined(KD_MACOS)
const std::string CommonUtility::loginItemAgentId() {
    return TEAM_IDENTIFIER_PREFIX + std::string(loginItemAgentIdStr);
}

const std::string CommonUtility::liteSyncExtBundleId() {
    return std::string(liteSyncExtBundleIdStr);
}
#endif

std::string CommonUtility::envVarValue(const std::string &name) {
    bool isSet = false;
    return envVarValue(name, isSet);
}

std::string CommonUtility::envVarValue(const std::string &name, bool &isSet) {
#if defined(KD_WINDOWS)
    char *value = nullptr;
    isSet = false;
    if (size_t sz = 0; _dupenv_s(&value, &sz, name.c_str()) == 0 && value != nullptr) {
        std::string valueStr(value);
        free(value);
        isSet = true;
        return valueStr;
    }
#else
    char *value = std::getenv(name.c_str());
    if (value) {
        isSet = true;
        return std::string(value);
        // Don't free "value"
    }
#endif

    return std::string();
}

bool CommonUtility::logToConsoleEnabled() {
#ifndef NDEBUG
    static const bool value = CommonUtility::envVarValue("KDRIVE_ENABLE_LOG_TO_CONSOLE") == "1";
    return value;
#else
    return false;
#endif
}

int CommonUtility::setenv(const char *const name, const char *const value, const int overwrite) {
#if defined(KD_WINDOWS)
    // https://stackoverflow.com/a/23616164/4675396
    int errcode = 0;
    if (!overwrite) {
        size_t envsize = 0;
        errcode = getenv_s(&envsize, nullptr, 0, name);
        if (errcode || envsize) return errcode;
    }
    return _putenv_s(name, value);
#else
    return ::setenv(name, value, overwrite);
#endif
}

#if defined(KD_LINUX)
void CommonUtility::initAppImageEnvironment() {
    if (const std::string appImageEnvValue = envVarValue("APPIMAGE"); !appImageEnvValue.empty()) {
        // We are running inside an AppImage
        if (const std::string appDirValue = envVarValue("APPDIR"); !appDirValue.empty()) {
            // Use APPDIR which points to the mounted AppImage directory
            _workingDirPath = KDC::SyncPath(appDirValue) / "usr/bin";

            // Prevent loading incompatible system GIO modules by pointing to our AppImage's GIO modules
            // This must be set BEFORE any GLib initialization
            const std::string gioModuleDir = appDirValue + "/usr/lib/gio/modules";
            if (setenv("GIO_MODULE_DIR", gioModuleDir.c_str(), 1) == -1) {
                const int err = errno;
                qWarning() << "Failed to set GIO_MODULE_DIR to " << gioModuleDir.c_str() << " (errno " << err << ": "
                           << strerror(err) << ")";
            }
        } else {
            qWarning() << "APPDIR environment variable is not set, AppImage environment may be incomplete";
        }
    }
}
#endif

void CommonUtility::handleSignals(void (*sigHandler)(int)) {
    // Kills
    signal(SIGTERM, sigHandler); // Termination request, sent to the program
    signal(SIGABRT, sigHandler); // Abnormal termination condition, as is e.g. initiated by abort()
    signal(SIGINT, sigHandler); // External interrupt, usually initiated by the user

    // Crashes
    signal(SIGSEGV, sigHandler); // Invalid memory access (segmentation fault)
    signal(SIGFPE, sigHandler); // Erroneous arithmetic operation such as divide by zero
    signal(SIGILL, sigHandler); // Invalid program image, such as invalid instruction
#ifndef Q_OS_WIN
    signal(SIGBUS, sigHandler); // Access to an invalid address

    signal(SIGPIPE, SIG_IGN);
#endif
}

void CommonUtility::writeSignalFile(const AppType appType, const SignalType signalType) noexcept {
    SignalCategory signalCategory;
    if (signalType == SignalType::Segv || signalType == SignalType::Fpe || signalType == SignalType::Ill
#ifndef Q_OS_WIN
        || signalType == SignalType::Bus
#endif
    ) {
        // Crash
        signalCategory = SignalCategory::Crash;
    } else {
        // Kill
        signalCategory = SignalCategory::Kill;
    }

    SyncPath sigFilePath(signalFilePath(appType, signalCategory));
    std::ofstream sigFile(sigFilePath);
    if (sigFile) {
        sigFile << KDC::toInt(signalType) << std::endl;
        sigFile.close();
    }
}

void CommonUtility::clearSignalFile(const AppType appType, const SignalCategory signalCategory, SignalType &signalType) noexcept {
    signalType = SignalType::None;

    SyncPath sigFilePath(signalFilePath(appType, signalCategory));
    std::error_code ec;
    if (std::filesystem::exists(sigFilePath, ec)) {
        // Read signal value
        int value;
        std::ifstream sigFile(sigFilePath);
        sigFile >> value;
        sigFile.close();

        signalType = KDC::fromInt<SignalType>(value);

        // Remove file
        (void) std::filesystem::remove(sigFilePath, ec);
    }
}

#ifdef KD_MACOS
bool CommonUtility::isLiteSyncExtEnabled() {
    QProcess process;
    process.start("bash", QStringList() << "-c"
                                        << QString("systemextensionsctl list | grep %1 | grep enabled | wc -l")
                                                   .arg(liteSyncExtBundleIdStr.data()));
    process.waitForStarted();
    process.waitForFinished();
    QByteArray result = process.readAll();

    return result.trimmed().toInt() == 1;
}

bool CommonUtility::isLiteSyncExtFullDiskAccessAuthOk(std::string &errorDescr) {
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName("/Library/Application Support/com.apple.TCC/TCC.db");
    if (db.open()) {
        bool macOs13orLater = QSysInfo::productVersion().toDouble() >= 13.0;
        QString serviceStr = macOs13orLater ? "kTCCServiceEndpointSecurityClient" : "kTCCServiceSystemPolicyAllFiles";
        QSqlQuery query(db);
        if (QOperatingSystemVersion::current() < QOperatingSystemVersion::MacOSBigSur) {
            query.prepare(QString("SELECT allowed FROM access"
                                  " WHERE service = \"%1\""
                                  " and client = \"%2\""
                                  " and client_type = 0")
                                  .arg(serviceStr, liteSyncExtBundleIdStr.data()));
        } else {
            query.prepare(QString("SELECT auth_value FROM access"
                                  " WHERE service = \"%1\""
                                  " and client = \"%2\""
                                  " and client_type = 0")
                                  .arg(serviceStr, liteSyncExtBundleIdStr.data()));
        }

        query.exec();

        bool found = false;
        int value = 0;
        if (query.first()) {
            found = true;
            value = query.value(0).toInt();
        }

        db.close();

        if (found) {
            if (QOperatingSystemVersion::current() < QOperatingSystemVersion::MacOSBigSur) {
                return value == 1;
            } else {
                return value == 2;
            }
        } else {
            errorDescr = "Unable to find Full Disk Access auth for Lite Sync Extension!";
        }
    } else {
        errorDescr = "Cannot open TCC database!";
    }

    return false;
}

bool CommonUtility::isFullDiskAccessAuthOk() {
    // Listing this directory is only permitted to processes that have been granted the Full Disk Access authorization.
    static const SyncPath tccDirPath = "/Library/Application Support/com.apple.TCC";

    std::error_code ec;
    (void) std::filesystem::directory_iterator(tccDirPath, ec);

    return !ec;
}

#endif

QString CommonUtility::truncateLongLogMessage(const QString &message) {
    if (static const qsizetype maxLogMessageSize = 2048; message.size() > maxLogMessageSize) {
        return message.left(maxLogMessageSize) + " (truncated)";
    }

    return message;
}

namespace {
void getApplicationPath(std::vector<SyncChar> &pathStr, const size_t maxPathLength, bool &isValid) {
    isValid = false;
#if defined(KD_WINDOWS)
    const auto pathLength = static_cast<DWORD>(maxPathLength);
    const auto count = GetModuleFileNameW(nullptr, pathStr.data(), pathLength);
    isValid = static_cast<bool>(count);
#elif defined(KD_MACOS)
    auto pathLength = static_cast<uint32_t>(maxPathLength);
    const auto ret = _NSGetExecutablePath(pathStr.data(), &pathLength);
    isValid = !ret;
#else
    const auto count = readlink("/proc/self/exe", pathStr.data(), maxPathLength);
    isValid = count != -1;
#endif
}
} // namespace

SyncPath CommonUtility::applicationFilePath() {
    const auto maxPathLength = CommonUtility::maxPathLength();
    std::vector<SyncChar> pathStr(maxPathLength + 1, '\0');

    bool isValid = false;
    getApplicationPath(pathStr, maxPathLength, isValid);
    assert(isValid);

    return SyncPath(pathStr.data());
}

#if defined(KD_MACOS) || defined(KD_LINUX)
// Be careful, some characters have 2 different encodings in Unicode
// For example 'é' can be coded as 0x65 + 0xcc + 0x81  or 0xc3 + 0xa9
bool CommonUtility::normalizedSyncName(const SyncName &name, SyncName &normalizedName,
                                       const UnicodeNormalization normalization) noexcept {
    if (name.empty()) {
        normalizedName = name;
        return true;
    }


    char *strResult = nullptr;
    if (normalization == UnicodeNormalization::NFD) {
        strResult = reinterpret_cast<char *>(utf8proc_NFD(reinterpret_cast<const uint8_t *>(name.c_str())));
    } else {
        strResult = reinterpret_cast<char *>(utf8proc_NFC(reinterpret_cast<const uint8_t *>(name.c_str())));
    }

    if (!strResult) { // Some special characters seem to be not supported, therefore a null pointer is returned if the
        // conversion has failed. e.g.: Linux can sometimes send filesystem events with strange characters in
        // the path
        return false;
    }

    normalizedName = SyncName(strResult);
    std::free((void *) strResult);
    return true;
}

// The full Unicode case folding followed by a canonical composition gives a key with the identity of the name
// comparison of the case-insensitive volumes of macOS: insensitive to the case and to the normalization form of
// the name. The folding of some characters is broader than the one of the file systems (e.g. 'ß' folds to "ss",
// which APFS considers a different name): such names only produce over-restrictive keys, never under-restrictive
// ones, so a false identity can only shift a destination to an occurrence counter, never overwrite one.
bool CommonUtility::caseFoldedSyncName(const SyncName &name, SyncName &foldedName) noexcept {
    if (name.empty()) {
        foldedName = name;
        return true;
    }

    // The same pipeline as utf8proc_map, driven through a local buffer: decompose the name with the case folding,
    // compose it in place, and encode each code point into the folded name.
    const auto options = static_cast<utf8proc_option_t>(UTF8PROC_CASEFOLD | UTF8PROC_COMPOSE);
    const auto codePointCount = utf8proc_decompose(reinterpret_cast<const utf8proc_uint8_t *>(name.c_str()),
                                                   static_cast<utf8proc_ssize_t>(name.size()), nullptr, 0, options);
    if (codePointCount < 0) {
        // Some names cannot be folded, e.g. names with invalid UTF-8 sequences: the caller falls back to the
        // unfolded name, which only makes the derived identity key more restrictive.
        return false;
    }

    std::vector<utf8proc_int32_t> buffer(static_cast<size_t>(codePointCount));
    if (utf8proc_decompose(reinterpret_cast<const utf8proc_uint8_t *>(name.c_str()), static_cast<utf8proc_ssize_t>(name.size()),
                           buffer.data(), codePointCount, options) < 0) {
        return false;
    }
    const auto normalizedCount = utf8proc_normalize_utf32(buffer.data(), codePointCount, options);
    if (normalizedCount < 0) {
        return false;
    }

    foldedName.clear();
    foldedName.reserve(static_cast<size_t>(normalizedCount) * 3);
    for (utf8proc_ssize_t i = 0; i < normalizedCount; ++i) {
        std::array<utf8proc_uint8_t, 4> encodedBytes{};
        const auto byteCount = utf8proc_encode_char(buffer[static_cast<size_t>(i)], encodedBytes.data());
        if (byteCount < 0) {
            return false;
        }
        for (utf8proc_int32_t byteIndex = 0; byteIndex < byteCount; ++byteIndex) {
            foldedName.push_back(static_cast<char>(encodedBytes[static_cast<size_t>(byteIndex)]));
        }
    }
    return true;
}
#endif

SyncName CommonUtility::preferredPathSeparator() {
    return SyncName{std::filesystem::path::preferred_separator};
}

std::list<SyncName> CommonUtility::splitSyncPath(const SyncPath &path) {
    std::list<SyncName> itemNames;
    SyncPath pathTmp(path);

    while (pathTmp != pathTmp.root_path()) {
        (void) itemNames.emplace_front(pathTmp.filename().native());
        pathTmp = pathTmp.parent_path();
    }

    return itemNames;
}

template<typename T>
std::vector<T> CommonUtility::splitString(T name, const T &separator) {
    std::vector<T> tokens;
    size_t pos = 0;
    T token;

    while ((pos = name.find(separator)) != std::string::npos) {
        token = name.substr(0, pos);
        tokens.push_back(token);
        (void) name.erase(0, pos + separator.length());
    }
    tokens.push_back(name);

    return tokens;
}

std::vector<SyncName> CommonUtility::splitSyncName(SyncName name, const SyncName &separator) {
    return CommonUtility::splitString<SyncName>(name, separator);
}

std::vector<CommString> CommonUtility::splitCommString(CommString str, const CommString &separator) {
    return CommonUtility::splitString<CommString>(str, separator);
}

std::vector<SyncName> CommonUtility::splitPath(const SyncName &pathName) {
    SyncPath path{pathName};

    return splitSyncName(path.make_preferred().native(), preferredPathSeparator());
}

SyncNameSet CommonUtility::computeSyncNameNormalizations(const SyncName &name) {
    SyncNameSet result;
    (void) result.emplace(name);

    SyncName nfcNormalizedName;
    if (const bool nfcSuccess = CommonUtility::normalizedSyncName(name, nfcNormalizedName, UnicodeNormalization::NFC);
        nfcSuccess) {
        (void) result.emplace(nfcNormalizedName);
    }

    SyncName nfdNormalizedName;
    if (const bool nfdSuccess = CommonUtility::normalizedSyncName(name, nfdNormalizedName, UnicodeNormalization::NFD);
        nfdSuccess) {
        (void) result.emplace(nfdNormalizedName);
    }


    return result;
}

SyncNameSet CommonUtility::computePathNormalizations(const std::vector<SyncName> &pathSegments, const int64_t lastIndex) {
    if (lastIndex == -1 || pathSegments.empty()) return {};

    const auto lastSegmentNormalizations = computeSyncNameNormalizations(pathSegments[static_cast<size_t>(lastIndex)]);
    const auto headNormalizations = computePathNormalizations(pathSegments, lastIndex - 1);

    SyncNameSet result;
    for (const auto &lastSegmentNormalization: lastSegmentNormalizations) {
        for (const auto &headNormalization: headNormalizations)
            (void) result.emplace(headNormalization + CommonUtility::preferredPathSeparator() + lastSegmentNormalization);
        if (headNormalizations.empty()) (void) result.emplace(lastSegmentNormalization);
    }
    return result;
}

SyncNameSet CommonUtility::computePathNormalizations(const std::vector<SyncName> &pathSegments) {
    return computePathNormalizations(pathSegments, static_cast<int64_t>(pathSegments.size() - 1));
}

SyncNameSet CommonUtility::computePathNormalizations(const SyncName &path) {
    const auto pathSegments = CommonUtility::splitPath(path);

    return computePathNormalizations(pathSegments);
}


ReplicaSide CommonUtility::syncNodeTypeSide(SyncNodeType type) {
    switch (type) {
        case KDC::SyncNodeType::BlackList:
            // List of remote directories excluded from sync.
            return ReplicaSide::Remote;
        case KDC::SyncNodeType::TmpRemoteBlacklist:
            // List of remote items temporarily excluded from sync.
            return ReplicaSide::Remote;
        case KDC::SyncNodeType::TmpLocalBlacklist:
            // List of local items temporarily excluded from sync.
            return ReplicaSide::Local;
        default:
            return ReplicaSide::Unknown;
    }
}

std::shared_ptr<CommBLOB> CommonUtility::toCommBlob(const QImage &image) {
    std::shared_ptr<CommBLOB> blob;
    if (!image.isNull()) {
        QByteArray avatarQBA;
        QBuffer buffer(&avatarQBA);
        if (buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG")) {
            buffer.close();
            blob = std::make_shared<CommBLOB>(avatarQBA.begin(), avatarQBA.end());
        }
    }
    return blob;
}

QImage CommonUtility::toQImage(const std::shared_ptr<CommBLOB> blob) {
    QImage image;
    if (blob) {
        QByteArray avatarQBA;
        (void) std::copy(blob->begin(), blob->end(), std::back_inserter(avatarQBA));
        (void) image.loadFromData(avatarQBA);
    }
    return image;
}

bool CommonUtility::modificationTimesAreEqual(const SyncPath &path, const SyncTime time1, const SyncTime time2) {
    return modificationTimesAreEqualForFileSystem(fileSystemType(path), time1, time2);
}

bool CommonUtility::modificationTimesAreEqualForFileSystem(const std::string &type, const SyncTime time1, const SyncTime time2) {
    // FAT and Windows exFAT can store modification times with a 2-second resolution.
    bool hasCoarseModificationTime = type == fsType::FAT;
#if defined(KD_WINDOWS)
    // exFAT timestamp precision depends on the filesystem driver: 2-second rounding was observed on Windows,
    // while Linux drivers can retain 10 ms precision. Avoid masking one-second edits on other platforms without evidence.
    hasCoarseModificationTime = hasCoarseModificationTime || type == fsType::EXFAT;
#endif
    const uint16_t timeDifferenceThresholdForEdit = hasCoarseModificationTime ? 1 : 0;
    const auto diff = time1 > time2 ? time1 - time2 : time2 - time1;
    return diff <= timeDifferenceThresholdForEdit;
}

SyncTime CommonUtility::getCurrentSyncTime() {
    return getCurrentSyncTimeWithOffset(std::chrono::seconds(0));
}

SyncTime CommonUtility::getCurrentSyncTimeWithOffset(const std::chrono::seconds offset) {
    return std::chrono::duration_cast<std::chrono::seconds>((std::chrono::system_clock::now() + offset).time_since_epoch())
            .count();
}

void CommonUtility::convertFromBase64Str(const std::string &base64Str, std::string &value) {
    value.clear();
    std::istringstream istr(base64Str);
    Poco::Base64Decoder b64in(istr);
    b64in >> std::noskipws; // Does not stop decoding on space characters
    (void) std::copy(std::istream_iterator<char>(b64in), std::istream_iterator<char>(), std::back_inserter(value));
}

void CommonUtility::convertFromBase64Str(const std::string &base64Str, std::wstring &value) {
    value.clear();
    std::string strValue;
    convertFromBase64Str(base64Str, strValue);
    value = s2ws(strValue);
}

void CommonUtility::convertFromBase64Str(const std::string &base64Str, CommBLOB &value) {
    value.clear();
    std::istringstream istr(base64Str);
    Poco::Base64Decoder b64in(istr);
    b64in >> std::noskipws; // Does not stop decoding on space characters
    (void) std::copy(std::istream_iterator<char>(b64in), std::istream_iterator<char>(), std::back_inserter(value));
}

void CommonUtility::convertToBase64Str(const std::string &str, std::string &base64Str) {
    base64Str.clear();
    std::ostringstream ostr;
    Poco::Base64Encoder b64out(ostr);
    b64out.rdbuf()->setLineLength(0); // Does not insert line breaks
    b64out << str;
    (void) b64out.close();
    base64Str = ostr.str();
}

void CommonUtility::convertToBase64Str(const std::wstring &wstr, std::string &base64Str) {
    base64Str.clear();
    const std::string str = ws2s(wstr);
    convertToBase64Str(str, base64Str);
}

void CommonUtility::convertToBase64Str(const CommBLOB &blob, std::string &base64Str) {
    base64Str.clear();
    std::ostringstream ostr;
    Poco::Base64Encoder b64out(ostr);
    b64out.rdbuf()->setLineLength(0); // Does not insert line breaks
    (void) std::copy(blob.begin(), blob.end(), std::ostream_iterator<char>(b64out));
    (void) b64out.close();
    base64Str = ostr.str();
}

bool CommonUtility::isWindows() {
#if defined(KD_WINDOWS)
    return true;
#else
    return false;
#endif
}

bool CommonUtility::isMac() {
#if defined(KD_MACOS)
    return true;
#else
    return false;
#endif
}

bool CommonUtility::isLinux() {
#if defined(KD_LINUX)
    return true;
#else
    return false;
#endif
}

ExitInfo CommonUtility::tempDirectoryPath(SyncPath &directoryPath) noexcept {
    // Warning: never log anything in this method. If the logger is not set, the app will crash.
    directoryPath = SyncPath();

    std::error_code ec;
    if (const auto value = CommonUtility::envVarValue("KDRIVE_TMP_PATH"); !value.empty()) {
        directoryPath = SyncPath(value);

        (void) std::filesystem::create_directories(directoryPath, ec);
        if (ec.value()) return stdErrorToExitInfo(ec);
    } else {
#if defined(KD_MACOS) || defined(KD_WINDOWS)
        directoryPath = std::filesystem::temp_directory_path(ec);
        if (ec.value()) return stdErrorToExitInfo(ec);
#else
        if (const auto value = CommonUtility::envVarValue("XDG_RUNTIME_DIR"); !value.empty()) {
            directoryPath = SyncPath(value);
        } else {
            // Fallback (not user-private)
            // Docker containers etc.
            directoryPath = std::filesystem::temp_directory_path(ec);
            if (ec.value()) return stdErrorToExitInfo(ec);
        }
#endif
    }

    return ExitCode::Ok;
}

ExitInfo CommonUtility::downloadsDirectory(SyncPath &directoryPath) noexcept {
    directoryPath = getGenericDownloadsDir();
    if (directoryPath.empty()) {
        // Fallback to the default download directory of the default home directory when the system does not provide
        // the location preferred by the user.
        if (const auto exitInfo = homeDirectoryPath(directoryPath); !exitInfo) return exitInfo;
        directoryPath /= "Downloads";
    }

    if (std::error_code ec; !std::filesystem::exists(directoryPath, ec) && !ec) {
        // The download directory may not exist yet on a fresh system: create it, as a download into it would
        // otherwise fail.
        (void) std::filesystem::create_directories(directoryPath, ec);
        if (ec.value()) return stdErrorToExitInfo(ec.value());
    } else if (ec.value()) {
        return stdErrorToExitInfo(ec.value());
    }

    return ExitCode::Ok;
}

ExitInfo CommonUtility::stdErrorToExitInfo(const int64_t error) noexcept {
    switch (error) {
        case 0:
            return ExitCode::Ok;
        case static_cast<int64_t>(std::errc::file_exists):
            return {ExitCode::SystemError, ExitCause::FileExists};
        case static_cast<int64_t>(std::errc::filename_too_long):
            return {ExitCode::SystemError, ExitCause::InvalidName};
        case static_cast<int64_t>(std::errc::invalid_argument):
        case static_cast<int64_t>(std::errc::is_a_directory):
            return {ExitCode::SystemError, ExitCause::InvalidArgument};
        case static_cast<int64_t>(std::errc::no_such_file_or_directory):
        case static_cast<int64_t>(std::errc::not_a_directory): // Occurs in particular when converting a bundle into a single file
            return {ExitCode::SystemError, ExitCause::NotFound};
        case static_cast<int64_t>(std::errc::no_space_on_device):
            return {ExitCode::SystemError, ExitCause::NotEnoughDiskSpace};
        case static_cast<int64_t>(std::errc::permission_denied):
        case static_cast<int64_t>(std::errc::operation_not_permitted):
            return {ExitCode::SystemError, ExitCause::FileAccessError};
        case static_cast<int64_t>(std::errc::cross_device_link):
        default:
            return {ExitCode::SystemError, ExitCause::Unknown};
    }
}

ExitInfo CommonUtility::stdErrorToExitInfo(const std::error_code &ec) noexcept {
    if (!ec) {
        return stdErrorToExitInfo(0);
    }
    if (const std::error_condition defaultCondition = ec.default_error_condition(); defaultCondition) {
        return stdErrorToExitInfo(defaultCondition.value());
    }
    return stdErrorToExitInfo(ec.value());
}

} // namespace KDC
