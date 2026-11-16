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

#include "io/cachedirectory.h"
#include "libcommonserver/commonserverlib.h"
#include "libcommonserver/db/dbdefs.h"
#include "libcommonserver/log/log.h"

#include "libcommon/utility/filename.h"
#include "libcommon/utility/types.h"

#include <xxhash.h>

#include <string>
#include <vector>
#include <filesystem>
#include <unordered_set>
#include <list>
#include <Poco/InflatingStream.h>

#include <Poco/DOM/Document.h>
#include <Poco/Net/HTTPResponse.h>
#include <log4cplus/logger.h>

#if defined(KD_WINDOWS)
#include <windows.h>
#include <Accctrl.h>
#endif

class QString;

namespace Poco {
class URI;
}

/* TODO : Replace with std::source_location when we will bump gcc version to 10 or higher
 *  static std::string errId(std::source_location location = std::source_location::current());
 */
#define ERR_ID Utility::_errId(__FILENAME__, __LINE__)

namespace KDC {
struct COMMONSERVER_EXPORT Utility {
        static void setLogger(const log4cplus::Logger &logger) { _logger = logger; }

        static bool init();
        static void free();
        // Returns free disk space in bytes for the given path, or -1 if an error occurs
        static int64_t getFreeDiskSpace(const SyncPath &path);
        // Returns the minimum free disk space in bytes that should be available to consider that there is enough space for a
        // download or an upload.
        static int64_t freeDiskSpaceLimit();
        static bool enoughSpace(const SyncPath &path);
        static bool findNodeValue(const Poco::XML::Document &doc, const std::string &nodeName, std::string *outValue);
        static bool isCreationDateValid(int64_t creationDate);
        static std::wstring v2ws(const dbtype &v);

        static std::string formatRequest(const Poco::URI &uri, const std::string &code, const std::string &description);

        static std::string formatGenericServerError(const std::string &replyBody, const Poco::Net::HTTPResponse &httpResponse);
        static void logGenericServerError(const log4cplus::Logger &logger, const std::string &errorTitle,
                                          const std::string &replyBody, const Poco::Net::HTTPResponse &httpResponse);

        /**
         * Check if two paths coincide up to case and encoding of file names.
         * @param a SyncPath value to be compared.
         * @param b Other SyncPath value to be compared.
         * @param isEqual true if a is equal to b up to case and NFC-normalization.
         * @return true if no normalization issue occurs when comparing.
         */
        static bool checkIfEqualUpToCaseAndEncoding(const SyncPath &a, const SyncPath &b, bool &isEqual);
        /**
         * Normalize the SyncName parameters before comparing them.
         * @param a SyncName value to be compared.
         * @param b Other SyncName value to be compared.
         * @param isEqual true if the normalized strings are equal.
         * @return true if no normalization issue.
         */
        static bool checkIfSameNormalization(const SyncName &a, const SyncName &b, bool &areSame);
        /**
         * Normalize the SyncPath parameters before comparing them.
         * @param a SyncPath value to be compared.
         * @param b Other SyncPath value to be compared.
         * @param isEqual true if the normalized strings are equal.
         * @return true if no normalization issue.
         */
        static bool checkIfSameNormalization(const SyncPath &a, const SyncPath &b, bool &areSame);

        /**
         * Determines whether opening the item through the system would run code on it: an application, a script, an
         * installer, a binary with the executable permission, or an item with an extension the system runs through an
         * association. The file opening flow reveals the parent folder of such items instead of opening them, and any
         * uncertainty (the item cannot be inspected) must be treated as risky by the caller.
         * @param path SyncPath of the item to inspect.
         * @param isLikelyExecutable true if the system would run code on the item.
         * @param ioError set if the item could not be inspected.
         * @return true if no unexpected error occurred (the item may still be undeterminable, e.g. unknown type),
         * false otherwise.
         */
        static bool isLikelyExecutableFile(const SyncPath &path, bool &isLikelyExecutable, IoError &ioError) noexcept;
        /**
         * The extensions the system runs through an association rather than through a file type or the executable
         * permission: the association runs them whatever their content and permissions are. Shared by every platform
         * implementation of isLikelyExecutableFile().
         */
        static bool hasRiskyExtension(const SyncPath &path);

#if defined(KD_MACOS)
        /**
         * The macOS part of isLikelyExecutableFile(): the executable permission (NSURLIsExecutableKey) and the content
         * type of the item (NSURLContentTypeKey), which decides for directories too (a bundle the system would
         * launch). Implemented in utility_mac.mm.
         */
        static bool isLikelyExecutableFileBySystem(const SyncPath &path, bool &isLikelyExecutable, IoError &ioError) noexcept;
#elif defined(KD_WINDOWS)
        /**
         * The Windows part of isLikelyExecutableFile(): GetBinaryTypeW inspects the content of the item, so a renamed
         * binary is detected whatever its extension is. Cloud placeholders are never read: inspecting their content
         * would trigger their hydration. Implemented in utility_win.cpp.
         */
        static bool isLikelyExecutableFileBySystem(const SyncPath &path, bool &isLikelyExecutable, IoError &ioError) noexcept;
#elif defined(KD_LINUX)
        /**
         * The POSIX part of isLikelyExecutableFile(): the executable permission, through which xdg-open runs any file
         * whatever its name and type. Implemented in utility_linux.cpp.
         */
        static bool isLikelyExecutableFileBySystem(const SyncPath &path, bool &isLikelyExecutable, IoError &ioError) noexcept;
#endif

#if defined(KD_MACOS)
        static bool preventSleeping(bool enable);
        static void restartFinderExtension();
        static void restartLoginItemAgent();
        static bool isLiteSyncExtRunning();
        static bool isLoginItemAgentRunning();
        static bool registerLoginItemAgent(bool enable);
#endif
        static bool isLiteSyncExtError(const ExitInfo &exitInfo);

        static void str2hexstr(const std::string &str, std::string &hexstr, bool capital = false);
        static void strhex2str(const std::string &hexstr, std::string &str);
        static std::vector<std::string> splitStr(const std::string &str, char sep);
        static std::string joinStr(const std::vector<std::string> &strList, char sep = 0);

        static std::string nodeSet2str(const NodeSet &set);

        static std::string computeMd5Hash(const std::string &in);
        static std::string computeMd5Hash(const char *in, std::size_t length);
        static std::string computeXxHash(const std::string &in);
        static std::string computeXxHash(const char *in, std::size_t length);
        static std::string xxHashToStr(XXH64_hash_t hash);

        // Returns an error if the content is not valid gzip or is truncated. `outputStream` then holds the content decompressed
        // so far. Data after the first gzip member is ignored.
        [[nodiscard]] static ExitInfo unzipStream(
                std::istream &inputStream, std::stringstream &outputStream,
                const Poco::InflatingStreamBuf::StreamType type = Poco::InflatingStreamBuf::STREAM_GZIP) noexcept;

#if defined(KD_MACOS)
        static SyncPath getExcludedAppFilePath(bool test = false);
#endif
        static SyncPath getExcludedTemplateFilePath(bool test = false);
        static SyncPath binRelativePath();
        static SyncPath resourcesRelativePath();
        static SyncName logFileName();
        static SyncName logFileNameWithTime();

        /* TODO : Replace with std::source_location when we will bump gcc version to 10 or higher
         *  static std::string errId(std::source_location location = std::source_location::current());
         */
        static std::string _errId(const char *file, int line);

        static bool normalizedSyncName(const SyncName &name, SyncName &normalizedName,
                                       UnicodeNormalization normalization = UnicodeNormalization::NFC) noexcept;
        static bool normalizedSyncPath(const SyncPath &path, SyncPath &normalizedPath,
                                       UnicodeNormalization normalization = UnicodeNormalization::NFC) noexcept;

        static SyncPath getSyncFolderRulesFilePath(bool test = false);

#if defined(KD_WINDOWS)
        static bool longPath(const SyncPath &shortPathIn, SyncPath &longPathOut, bool &notFound);
        static bool runDetachedProcess(std::wstring cmd);
#endif
#if defined(KD_MACOS) || defined(KD_LINUX)
        static std::string escapePath(const SyncPath &path);
        static bool runCommand(const std::string &launchPath, const std::vector<std::string> &arguments = {});
#endif

        static bool checkIfDirEntryIsManaged(const DirectoryEntry &dirEntry, bool &isManaged, IoError &ioError,
                                             const ItemType &itemType = ItemType());
        /* Resource analyzer */
        static bool totalRamAvailable(uint64_t &ram, int &errorCode);
        static bool ramCurrentlyUsed(uint64_t &ram, int &errorCode);
        static bool ramCurrentlyUsedByProcess(uint64_t &ram, int &errorCode);
        static bool cpuUsage(uint64_t &lastTotalUser, uint64_t &lastTotalUserLow, uint64_t &lastTotalSys, uint64_t &lastTotalIdle,
                             double &percent);
        static bool cpuUsage(uint64_t &previousTotalTicks, uint64_t &_previousIdleTicks, double &percent);
        static bool cpuUsageByProcess(double &percent);

        static SyncName commonDocumentsFolderName();
        static SyncPath commonDocumentsFolderPath();
        static SyncName sharedFolderName();
        static SyncPath sharedFolderPath();
        static std::string userName();

        static bool hasSystemLaunchOnStartup(const std::string &appName);
        static bool hasLaunchOnStartup(const std::string &appName);
        static bool setLaunchOnStartup(const std::string &appName, const std::string &guiName, bool enable);
#if defined(KD_LINUX)
        /** Writes the autostart entry for an explicit AppImage, such as the one installed by the updater. */
        static bool setLaunchOnStartup(const std::string &appName, const std::string &guiName, const SyncPath &appImagePath);
#endif

#if defined(KD_WINDOWS)
        using kdVariant = std::variant<int, std::wstring>;

        static void setFolderPinState(const std::wstring &clsid, bool show);

        static bool registryExistKeyTree(HKEY hRootKey, const std::wstring &subKey);
        static bool registryExistKeyValue(HKEY hRootKey, const std::wstring &subKey, const std::wstring &valueName);
        static kdVariant registryGetKeyValue(HKEY hRootKey, const std::wstring &subKey, const std::wstring &valueName);
        static bool registrySetKeyValue(HKEY hRootKey, const std::wstring &subKey, const std::wstring &valueName, DWORD type,
                                        const kdVariant &value, std::wstring &error);
        static bool registryDeleteKeyTree(HKEY hRootKey, const std::wstring &subKey);
        static bool registryDeleteKeyValue(HKEY hRootKey, const std::wstring &subKey, const std::wstring &valueName);
        static bool registryWalkSubKeys(HKEY hRootKey, const std::wstring &subKey,
                                        const std::function<void(HKEY, const std::wstring &)> &callback);

        // Add/remove legacy sync root keys
        static void addLegacySyncRootKeys(const std::wstring &clsid, const SyncPath &folderPath, bool show);
        static void removeLegacySyncRootKeys(const std::wstring &clsid);

        // Possibly refactor to share code with UnixTimevalToFileTime in c_time.c
        static void unixTimeToFiletime(time_t t, FILETIME *filetime);
#endif

        /**
         * @brief Check if a directory can be created in the temp directory.
         * @param name the name of the directory to create.
         * @return ExitInfo
         */
        static ExitInfo tryCreateTmpDir(std::shared_ptr<CacheDirectory> cacheDirectory, const SyncName &name = Str("testDir"));
        /**
         * @brief Check if a file can be created in the temp directory.
         * @param name the name of the file to create.
         * @return ExitInfo
         */
        static ExitInfo tryCreateTmpFile(std::shared_ptr<CacheDirectory> cacheDirectory, const SyncName &name = Str("testFile"));

        static ExitInfo checkIfFileNamesCanEndWithSpace([[maybe_unused]] std::shared_ptr<CacheDirectory> cacheDirectory,
                                                        bool &canEndWithSpace);

        static void msleep(int64_t msec);

        static bool getLinuxDesktopType(std::string &currentDesktop);
        static SyncPath getTrashPath();

        static bool registerLoginRedirection();
#if defined(KD_LINUX)
        /** Registers the login URL scheme for an explicit executable, such as the AppImage installed by the updater. */
        static bool registerLoginRedirection(const SyncPath &executablePath);
#endif

        // Format utility functions
        static std::wstring formatStdError(const std::error_code &ec);
        static std::wstring formatStdError(const SyncPath &path, const std::error_code &ec);
        static std::wstring formatIoError(IoError ioError);
        static std::wstring formatIoError(const SyncPath &path, IoError ioError);
        static std::wstring formatIoError(const QString &path, IoError ioError);
        static std::wstring formatErrno(const SyncPath &path, long cError);
        static std::wstring formatErrno(const QString &path, long cError);
        static std::wstring quotedSyncName(const SyncName &name);
        static std::wstring formatSyncName(const SyncName &name);
        static std::wstring formatSyncPath(const SyncPath &path);
        static std::wstring formatExitInfo(const SyncPath &path, const ExitInfo &exitInfo);
        static std::wstring formatPath(const QString &path);
        static std::wstring formatSystemError(const std::system_error &exception);

        static ExitCause exitCauseFromInaccessibleSyncDirectory(const SyncPath &syncDir,
                                                                std::source_location srcLoc = std::source_location::current());


    private:
        static log4cplus::Logger _logger;

        inline static log4cplus::Logger logger() { return Log::isSet() ? Log::instance()->getLogger() : _logger; }
};

} // namespace KDC
