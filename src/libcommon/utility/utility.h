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

#if defined(KD_MACOS)
#pragma clang diagnostic ignored "-Wnullability-completeness"
#endif

#include "libcommon.h"
#include "types.h"

#include <string>
#include <thread>
#include <random>

#if defined(KD_WINDOWS)
#include <strsafe.h>
#endif

#include <QByteArray>
#include <QCoreApplication>
#include <QDataStream>
#include <QIODevice>
#include <QThread>
#include <QImage>

#include <Poco/Dynamic/Struct.h>

#include <log4cplus/log4cplus.h>

namespace KDC {

namespace keychainConstant {
// this define constant used for the key chain in the gui and server
inline const std::string package("com.infomaniak.drive");
inline const std::string service("desktopclient");
} // namespace keychainConstant

namespace fsType {
static const std::string NTFS = "NTFS";
static const std::string APFS = "APFS";
static const std::string HFS = "HFS";
static const std::string FAT = "FAT32";
static const std::string EXFAT = "EXFAT";
static const std::string EXT234 = "EXT234";
} // namespace fsType

struct COMMON_EXPORT CommonUtility {
        enum IconType {
            MAIN_FOLDER_ICON,
            COMMON_DOCUMENT_ICON,
            DROP_BOX_ICON,
            NORMAL_FOLDER_ICON
        };

        enum UseCache {
            Yes = 0,
            No
        };

        static inline const QString linkStyle = QString("color:#0098FF; font-weight:450; text-decoration:none;");

        static const int logsPurgeRate; // Delay after which the logs are purged, expressed in days
        static const int logMaxSize;

        static std::string getIconPath(IconType iconType);
        static SyncPath _workingDirPath;

        static bool hasDarkSystray();
        static bool setFolderCustomIcon(const SyncPath &folderPath, IconType iconType);

        static std::string generateRandomStringAlphaNum(int length = 10);
        static std::string generateRandomStringPKCE(int length = 10);
        static int64_t generateRandomNumber(const int64_t minValue, const int64_t maxValue);
        static std::string generateUUID();

        // File system type
        //! Returns the type of the file system (FS) containing the given path.
        //! Optionally use a cache to optimize performances.
        //! For unmanaged FS (see isManagedFS), try to determine the actual underlying storage format
        /*!
          \param targetPath is the path the FS type of which is queried.
          \param fsType is the type of the FS.
          \param useCache if true, use a cache to optimize performances.
          \return the type of the FS or, if unmanaged, the type of the underlying FS.
        */
        static std::string fileSystemType(const SyncPath &targetPath, std::string &fsType,
                                          const UseCache useCache = UseCache::Yes);
        static std::string fileSystemType(const SyncPath &targetPath, const UseCache useCache = UseCache::Yes) {
            std::string fsType;
            return fileSystemType(targetPath, fsType, useCache);
        }

        static bool isManagedFS(const std::string &fsType);
        static bool isNTFS(const SyncPath &targetPath);
        static bool isAPFS(const SyncPath &targetPath);
        static bool isHFS(const SyncPath &targetPath); // HFS+
        static bool isFAT(const SyncPath &targetPath);
        static bool isEXFAT(const SyncPath &targetPath);
        static bool isEXT234(const SyncPath &targetPath);

        static bool isSyncCompatible(const SyncPath &targetPath);
        static bool isLiteSyncCompatible(const SyncPath &targetPath);

        static qint64 freeDiskSpace(const QString &path);
        static void crash();
        static QString platformName();
        static std::string osVersion();
#if defined(KD_LINUX)
        static std::string distributionName();
#endif
        static Platform platform();
        static QString platformArch();
        static const std::string &userAgentString();
        static const std::string &currentVersion();
        static const std::string &versionTag();
        static uint64_t versionBuild();

        static QByteArray toQByteArray(qint32 source);
        static int toInt(QByteArray source);
        static QString escape(const QString &in);
        static bool stringToAppStateValue(const std::string &value, AppStateValue &appStateValue);
        static bool appStateValueToString(const AppStateValue &appStateValue, std::string &value);

        static bool compressFile(const std::wstring &originalName, const std::wstring &targetName,
                                 const std::function<bool(int)> &progressCallback = nullptr);
        static bool compressFile(const std::string &originalName, const std::string &targetName,
                                 const std::function<bool(int)> &progressCallback = nullptr);
        static bool compressFile(const QString &originalName, const QString &targetName,
                                 const std::function<bool(int)> &progressCallback = nullptr);

        static QTranslator *_translator;
        static QTranslator *_qtTranslator;
        static const QString englishCode;
        static const QString frenchCode;
        static const QString germanCode;
        static const QString spanishCode;
        static const QString italianCode;
        static const QString dutchCode;
        static const QString swedishCode;
        static const QString portugueseCode;
        static const QString polishCode;
        static const QString norwegianCode;
        static const QString finnishCode;
        static const QString danishCode;
        static const QString greekCode;
        static Language strToLanguage(const QString &lang);
        static QString languageCode(Language language);
        static QStringList languageCodeList(Language enforcedLocale);
        static void setupTranslations(QCoreApplication *app, Language enforcedLocale);
        static bool languageCodeIsEnglish(const QString &languageCode);
        static bool isSupportedLanguage(const QString &languageCode);

        // Color threshold check
        static bool colorThresholdCheck(int red, int green, int blue);

        static SyncPath relativePath(const SyncPath &rootPath, const SyncPath &path);

        static SyncPath getAppDir();
        static SyncPath getAppSupportDir();
        static SyncPath getAppWorkingDir();
        static QString applicationDirPath();
#if defined(KD_MACOS)
        static SyncPath getExtensionPath();
#endif

        static QString getFileIconPathFromFileName(const QString &fileName, NodeType type);

        static QString getRelativePathFromHome(const QString &dirPath);

        static bool isFileSizeMismatchDetectionEnabled();
        static size_t maxPathLength();

        static bool isSubDir(const SyncPath &path1, const SyncPath &path2);
        /**
         * @brief Determines if the given path is the root folder of a disk and optionally suggests a corrected path.
         * @param absolutePath The absolute path to check for being a disk root folder.
         * @param suggestedPath Reference to a path variable where a suggested corrected path may be stored if the input is not a
         * disk root.
         * @return True if the given path is a disk root folder; otherwise, false.
         */
        static bool isDiskRootFolder(const SyncPath &absolutePath);
        static bool isDiskRootFolder(const SyncPath &absolutePath, SyncPath &suggestedPath);
        static const std::string dbVersionNumber(const std::string &dbVersion);
        /**
         * @brief Compare versions.
         * @param currentVersion
         * @param targetVersion
         * @return return true if currentVersion < targetVersion.
         */
        static bool isVersionLower(const std::string &currentVersion, const std::string &targetVersion);

#if defined(KD_MACOS)
        static const std::string loginItemAgentId();
        static const std::string liteSyncExtBundleId();
        static bool isLiteSyncExtEnabled();
        static bool isLiteSyncExtFullDiskAccessAuthOk(std::string &errorDescr);
        /**
         * @brief Check whether the calling process has been granted the Full Disk Access authorization.
         * @return True if the process has Full Disk Access; otherwise, false.
         */
        static bool isFullDiskAccessAuthOk();
#endif
        static std::string envVarValue(const std::string &name);
        static std::string envVarValue(const std::string &name, bool &isSet);
        static int setenv(const char *const name, const char *const value, const int overwrite);

        static bool logToConsoleEnabled();

#if defined(KD_LINUX)
        // Sets the working directory path and configures GIO_MODULE_DIR to prevent loading incompatible system GIO modules.
        static void initAppImageEnvironment();
#endif

        static void handleSignals(void (*sigHandler)(int));
        static SyncPath signalFilePath(AppType appType, SignalCategory signalCategory);
        static void writeSignalFile(AppType appType, SignalType signalType) noexcept;
        static void clearSignalFile(AppType appType, SignalCategory signalCategory, SignalType &signalType) noexcept;


#if defined(KD_WINDOWS)
        // Converts a std::wstring to std::string assuming that it contains only mono byte chars
        static std::string toUnsafeStr(const SyncName &name);
#endif

        static QString truncateLongLogMessage(const QString &message);

        static SyncPath applicationFilePath();

        static void resetTranslations();

        // String manipulation
        static bool startsWith(const std::string &str, const std::string &prefix);
        static bool startsWithInsensitive(const std::string &str, const std::string &prefix);
        static bool endsWith(const std::string &str, const std::string &suffix);
        static bool endsWithInsensitive(const std::string &str, const std::string &suffix);
        static bool contains(const std::string &str, const std::string &substr);
        static bool containsInsensitive(const std::string &str, const std::string &substr);
#if defined(KD_WINDOWS)
        static bool startsWithInsensitive(const SyncName &str, const SyncName &prefix);
        static bool startsWith(const SyncName &str, const SyncName &prefix);
        static bool endsWith(const SyncName &str, const SyncName &suffix);
        static bool endsWithInsensitive(const SyncName &str, const SyncName &suffix);
        static bool contains(const SyncName &str, const SyncName &substr);
        static bool containsInsensitive(const SyncName &str, const SyncName &substr);
#endif

        static std::string toUpper(const std::string &str);
        static std::string toLower(const std::string &str);
        static std::wstring s2ws(const std::string &str);
        static std::string ws2s(const std::wstring &wstr);
        static std::string ltrim(const std::string &s);
        static std::string rtrim(const std::string &s);
        static std::string trim(const std::string &s);
#if defined(KD_WINDOWS)
        static SyncName ltrim(const SyncName &s);
        static SyncName rtrim(const SyncName &s);
        static SyncName trim(const SyncName &s);
#endif

        /*!
         * @brief Trims the trailing separator from the specified path, e.g. "/sync_root/".
         * @param path is the file system path to trim.
         * @return The path without the trailing separator.
         */
        static SyncPath trimTrailingSeparator(const SyncPath &path);

        static bool isDescendantOrEqual(const SyncPath &potentialDescendant, const SyncPath &path);
        static bool isStrictDescendant(const SyncPath &potentialDescendant, const SyncPath &path);

        /**
         * @brief Check that a single item name can be safely appended to a directory path.
         * Native APIs truncate paths at the first NUL character, so a name such as "..\0x" would resolve to the parent directory.
         * @return false if the name is empty, "." or "..", or contains a NUL character or a path separator.
         */
        static bool isSafeItemName(const SyncName &name);
        /**
         * @brief Check whether a character must not appear in an item name: NUL, '/', and on Windows '\' and ':'.
         */
        static bool isUnsafeChar(SyncChar c);
        /**
         * @brief Escape the unsafe characters of a single item name (see `isUnsafeChar`) with their hexadecimal value.
         */
        static void fixUnsafeName(SyncName &name);
        // Applies `fixUnsafeName` to each component of a '/'-separated remote path. The '/' separators are kept as is,
        // including on Windows, where a '\' is part of a name and is escaped.
        static void fixUnsafeNameFromPath(SyncName &path);

        static bool normalizedSyncName(const SyncName &name, SyncName &normalizedName,
                                       UnicodeNormalization normalization = UnicodeNormalization::NFC) noexcept;

        /**
         * @brief Fold the case of a name the way the file system holding it compares the item names.
         *
         * The fold must be Unicode-aware: the per-character `std::tolower` of the standard library folds only the
         * ASCII letters, so a name identity built with it would consider `École.txt` and `école.txt` as two distinct
         * names, although the case-insensitive volumes of Windows and macOS treat them as one name — and two
         * concurrent downloads reserving both spellings would then overwrite the result of the first one at its
         * final placement. The fold is therefore implemented per platform, as the file systems compare the names
         * differently:
         *
         * On Windows, the fold mirrors the uppercasing table the file systems use to compare the item names. On
         * macOS and Linux, the fold is a full Unicode case folding followed by a canonical composition, so that two
         * names that a case-insensitive and normalization-insensitive volume considers as one name fold to the same
         * result. On the case-sensitive file systems of Linux, the fold only makes the result more restrictive: two
         * distinct names may fold to the same result, but two names of a same folder never fold to distinct results
         * if the file system considers them as one name.
         *
         * @param name The name to fold.
         * @param foldedName The folded name. Unmodified if the folding failed.
         * @return True on success. The caller can fall back to the unfolded name on failure, which only makes the
         * derived identity key more restrictive.
         */
        static bool caseFoldedSyncName(const SyncName &name, SyncName &foldedName) noexcept;

        /**
         * Split the input path into a vector of file and directory names.
         * @param path the path to split.
         * @return A vector of the file and directory names composing the path, sorted
         * in reverse order.
         * Example: the return value associated to path = SyncPath("A / B / c.txt") is the vector
         * ["c.txt", "B", "A"]
         */
        static std::list<SyncName> splitSyncPath(const SyncPath &path);

        /**
         * Split the input string wrt `separator` into a vector of strings.
         * @param name the string to split.
         * @return A vector of strings, sorted in the natural order.
         * Example: the return value associated to Str("A / B / c.txt") is the vector
         * ["A", "B", "c.txt"]
         */
        template<typename T>
        static std::vector<T> splitString(T name, const T &separator);
        static std::vector<SyncName> splitSyncName(SyncName name, const SyncName &delimiter);
        static std::vector<CommString> splitCommString(CommString str, const CommString &separator);

        /**
         * Split the input path string into a vector of file and directory names.
         * @param name the path to split. This path can be a regular expression, e.g., 'A/file_*.txt'.
         * @param separator string used as delimiter for the splitting, e.g. "/".
         * @return A vector of the file and directory names composing the path, sorted
         * in their natural order.
         * Example: the return value associated to path = SyncName("A / B / c.txt") is the vector
         * ["A", "B", "c.txt"]. The splitting is done wrt to the native filename separator.
         * The output of splitPath(pathName) can be significantly different from
         * splitPath(SyncPath{pathName}), see unit tests.
         */
        static std::vector<SyncName> splitPath(const SyncName &pathName);

        /**
         * Returns the preferred path separator.
         * @return SyncName("/") on Unix-like systems and SyncName("\\") on Windows.
         */
        static SyncName preferredPathSeparator();


        //! Computes and returns the NFC and NFD normalizations of `name`.
        /*!
          \param name is the string the normalizations of which are queried.
          \return a set of SyncNames containing the NFC and NFD normalizations of name, when those are successful.
          The returned set contains additionally the SyncName name in any case.
        */
        static SyncNameSet computeSyncNameNormalizations(const SyncName &name);
        //! Computes and returns all possible NFC and NFD normalizations of `path` segments
        //! interpreted as a file system path.
        /*!
          \param templateString is the path string the normalizations of which are queried.
          \return a set of SyncNames containing the NFC and NFD normalizations of path, when those are successful.
          The returned set additionally contains the string path in any case.
        */
        static SyncNameSet computePathNormalizations(const SyncName &path);

        static ReplicaSide syncNodeTypeSide(SyncNodeType type);

        // CommString conversion functions
        static CommString syncPath2CommString(const SyncPath &s) { return s.native(); }
        static SyncPath commString2SyncPath(const CommString &s) { return SyncPath(s); }

#if defined(KD_WINDOWS)
        static CommString str2CommString(const std::string &s) { return KDC::CommonUtility::s2ws(s); }
        static std::string commString2Str(const CommString &s) { return KDC::CommonUtility::ws2s(s); }
        static std::wstring commString2WStr(const CommString &s) { return s; }
        static CommString qStr2CommString(const QString &s) { return s.toStdWString(); }
        static QString commString2QStr(const CommString &s) { return QString::fromStdWString(s); }
        //! Returns the length of a string
        /*!
          \param s is a null-terminated string.
          \return the length of the string or 0 if s is a nullptr.
        */
        static size_t strLen(const CommChar *const s) { return s ? wcslen(s) : 0; }
#else
        static CommString str2CommString(const std::string &s) { return s; }
        static std::string commString2Str(const CommString &s) { return s; }
        static std::wstring commString2WStr(const CommString &s) { return KDC::CommonUtility::s2ws(s); }
        static CommString qStr2CommString(const QString &s) { return s.toStdString(); }
        static QString commString2QStr(const CommString &s) { return QString::fromStdString(s); }

        //! Returns the length of a string
        /*!
          \param s is a null-terminated string.
          \return the length of the string or 0 if s is a nullptr.
        */
        static size_t strLen(const CommChar *const s) { return s ? strlen(s) : 0; }
#endif

        static std::shared_ptr<CommBLOB> toCommBlob(const QImage &image);
        static QImage toQImage(const std::shared_ptr<CommBLOB> blob);

        static bool modificationTimesAreEqual(const SyncPath &path, SyncTime time1, SyncTime time2);
        inline static SyncTime now() { return std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()); };

        static SyncTime getCurrentSyncTime();
        static SyncTime getCurrentSyncTimeWithOffset(std::chrono::seconds offset);

        class InvalidEnumerationValue : public std::runtime_error {
            public:
                InvalidEnumerationValue() :
                    std::runtime_error("Invalid enumeration value") {}
        };
        //! Read an input built-in/std::string/std::wstring/CommBLOB parameter from a Poco::DynamicStruct.
        /*!
          \param parms is a Poco::DynamicStruct.
          \param key is the key of the JSON pair.
          \param value is the value of the JSON pair.
          \exception
                throws a Poco::RangeException if the value does not fit into the result variable.
                throws a Poco::NotImplementedException if conversion is not available for the given type.
                throws an Poco::InvalidAccessException if the key is not found.
                throws a std::runtime_error if T is an enum and the value is not in [T::Unknown + 1, T::EnumEnd]
        */
        template<typename T>
        static void readValueFromStruct(const Poco::DynamicStruct &dstruct, const std::string &key, T &value) {
            if constexpr (std::is_same_v<T, bool>) {
                value = dstruct[key].convert<bool>();
            } else if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, std::wstring> ||
                                 std::is_same_v<T, CommBLOB>) {
                const auto base64Str = dstruct[key].convert<std::string>();
                convertFromBase64Str(base64Str, value);
            } else if constexpr (std::is_enum_v<T>) {
                int intValue = dstruct[key].convert<int>();
                if (intValue >= 0 && intValue < static_cast<int>(T::EnumEnd)) {
                    value = static_cast<T>(intValue);
                } else {
                    throw InvalidEnumerationValue{};
                }
            } else {
                value = dstruct[key].convert<T>();
            }
        }

        template<typename T>
        static void readValueFromStruct(const Poco::DynamicStruct &dstruct, const std::string &key, T &value,
                                        std::function<T(const Poco::Dynamic::Var &)> dynamicVar2T) {
            assert(dstruct[key].isStruct());
            auto varValue = dstruct[key].extract<Poco::DynamicStruct>();
            value = dynamicVar2T(varValue);
        }

        //! Read an input std container parameter from a Poco::DynamicStruct.
        /*!
          \param parms is a Poco::DynamicStruct.
          \param key is the key of the JSON pair.
          \param value is the value of the JSON pair.
          \exception
                throws a Poco::RangeException if the value does not fit into the result variable.
                throws a Poco::NotImplementedException if conversion is not available for the given type.
                throws an Poco::InvalidAccessException if the key is not found.
                throws a std::runtime_error if T is an enum and the value is not in [T::Unknown + 1, T::EnumEnd]
        */
        template<template<typename, typename> class C, typename T, typename A = std::allocator<T>>
        static void readValuesFromStruct(const Poco::DynamicStruct &dstruct, const std::string &key, C<T, A> &values,
                                         std::function<T(const Poco::Dynamic::Var &)> dynamicVar2T) {
            assert(dstruct[key].isArray());
            auto varValues = dstruct[key].extract<Poco::Dynamic::Array>();
            (void) std::transform(varValues.begin(), varValues.end(), std::back_inserter(values), dynamicVar2T);
        }

        template<template<typename, typename> class C, typename T, typename A = std::allocator<T>>
        static void readValuesFromStruct(const Poco::DynamicStruct &dstruct, const std::string &key, C<T, A> &values) {
            std::function<T(const Poco::Dynamic::Var &)> dynamicVar2T = [](const Poco::Dynamic::Var &value) {
                if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, std::wstring> || std::is_same_v<T, CommBLOB>) {
                    const auto base64Str = value.convert<std::string>();
                    T str;
                    convertFromBase64Str(base64Str, str);
                    return str;
                } else {
                    return value.convert<T>();
                }
            };
            readValuesFromStruct(dstruct, key, values, dynamicVar2T);
        }

        //! Write an output built-in/std::string/std::wstring/CommBLOB parameter to a Poco::DynamicStruct.
        /*!
          \param parms is a Poco::DynamicStruct.
          \param key is the key of the JSON pair.
          \param value is the value of the JSON pair.
        */
        template<typename T>
        static void writeValueToStruct(Poco::DynamicStruct &dstruct, const std::string &key, const T &value) {
            if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, std::wstring> || std::is_same_v<T, CommBLOB>) {
                std::string base64Str;
                convertToBase64Str(value, base64Str);
                (void) dstruct.insert(key, base64Str);
            } else if constexpr (std::is_enum_v<T>) {
                (void) dstruct.insert(key, static_cast<int>(value));
            } else {
                (void) dstruct.insert(key, value);
            }
        }

        template<typename T>
        static void writeValueToStruct(Poco::DynamicStruct &str, const std::string &key, const T &value,
                                       std::function<Poco::Dynamic::Var(const T &)> t2DynamicVar) {
            auto varValue = t2DynamicVar(value);
            (void) str.insert(key, varValue);
        }

        template<size_t n>
        static void writeValueToStruct(Poco::DynamicStruct &dstruct, const std::string &key, const char (&value)[n]) {
            writeValueToStruct(dstruct, key, std::string(value));
        }

        template<size_t n>
        static void writeValueToStruct(Poco::DynamicStruct &dstruct, const std::string &key, const wchar_t (&value)[n]) {
            writeValueToStruct(dstruct, key, std::wstring(value));
        }

        //! Write an output std container parameter to a a Poco::DynamicStruct.
        /*!
          \param parms is a Poco::DynamicStruct.
          \param key is the key of the JSON pair.
          \param value is the value of the JSON pair.
        */
        template<template<typename, typename> class C, typename T, typename A = std::allocator<T>>
        static void writeValuesToStruct(Poco::DynamicStruct &dstruct, const std::string &key, const C<T, A> &values,
                                        std::function<Poco::Dynamic::Var(const T &)> t2DynamicVar) {
            Poco::Dynamic::Array arrValues;
            (void) std::transform(values.begin(), values.end(), std::back_inserter(arrValues), t2DynamicVar);
            (void) dstruct.insert(key, arrValues);
        }

        //! Write an output std::unordered_map values to a a Poco::DynamicStruct.
        template<typename T, typename H, typename A = std::allocator<T>>
        static void writeValuesToStruct(Poco::DynamicStruct &dstruct, const std::string &key,
                                        const std::unordered_map<std::string, T, H, std::equal_to<>, A> &table) {
            Poco::DynamicStruct tableValues;
            for (const auto &[keyStr, value]: table) {
                writeValueToStruct(tableValues, keyStr, value);
            }

            (void) dstruct.insert(key, tableValues);
        }

        template<template<typename, typename> class C, typename T, typename A = std::allocator<T>>
        static void writeValuesToStruct(Poco::DynamicStruct &dstruct, const std::string &key, const C<T, A> &values) {
            std::function<Poco::Dynamic::Var(const T &)> t2DynamicVar = [](const T &value) {
                if constexpr (std::is_same_v<T, std::string> || std::is_same_v<T, std::wstring> || std::is_same_v<T, CommBLOB>) {
                    std::string base64Str;
                    convertToBase64Str(value, base64Str);
                    return Poco::Dynamic::Var(base64Str);
                } else {
                    return Poco::Dynamic::Var(value);
                }
            };
            CommonUtility::writeValuesToStruct(dstruct, key, values, t2DynamicVar);
        }

        // Base64 conversion
        static void convertFromBase64Str(const std::string &base64Str, std::string &value);
        static void convertFromBase64Str(const std::string &base64Str, std::wstring &value);
        static void convertFromBase64Str(const std::string &base64Str, CommBLOB &value);
#if defined(KD_MACOS)
        static void convertFromBase64Str(NSString *const _Nonnull base64Str, NSString **_Nullable str);
#endif

        static void convertToBase64Str(const std::string &str, std::string &base64Str);
        static void convertToBase64Str(const std::wstring &wstr, std::string &base64Str);
        static void convertToBase64Str(const CommBLOB &blob, std::string &base64Str);
#if defined(KD_MACOS)
        static void convertToBase64Str(NSString *const _Nonnull str, NSString **_Nullable base64Str);
#endif

        // Convenience OS detection methods
        static bool isWindows();
        static bool isMac();
        static bool isLinux();

        //! Returns a directory location suitable for temporary files, preferring a user-private directory when available.
        /*!
         \param directoryPath is a path to a directory suitable for temporary files. Empty if there is an error.
         \return An ExitInfo representing the return value of the underlying OS API call.
         */
        static ExitInfo tempDirectoryPath(SyncPath &directoryPath) noexcept;

        //! Returns the download directory of the user, e.g. "~/Downloads" on macOS. The location is the one preferred
        //! by the user when the system allows to move it, and the default one otherwise.
        /*!
         \param directoryPath is set with the path to the download directory of the user. Empty if there is an error.
         \return An ExitInfo representing the return value of the underlying OS API call.
         */
        static ExitInfo downloadsDirectory(SyncPath &directoryPath) noexcept;

        //! Returns the download directory of the user as reported by the system. Defined for each platform.
        static SyncPath getGenericDownloadsDir();

        //! Returns the log directory path of the application.
        /*!
         \param directoryPath is set with the path to the log directory of the application. Empty if there is an error.
         \return An ExitInfo representing the return value of the underlying OS API call.
         */
        static ExitInfo logDirectoryPath(SyncPath &directoryPath) noexcept;

        //! Returns the user's home directory path.
        /*!
         \param directoryPath is set with the path to the user's home directory. Empty if there is an error.
         \return An ExitInfo representing the return value of the underlying OS API call.
         */
        static ExitInfo homeDirectoryPath(SyncPath &directoryPath) noexcept;

#if defined(KD_MACOS)
        //! Read a password from the keychain.
        /*!
         \param serviceName is the name of the service.
         \param keychainKey is the key of the keychain entry.
         \param password is set with the password read from the keychain. Empty if there is an error.
         \return true if no error occurred, false otherwise.
         */
        static bool readPasswordFromKeychain(const std::string &serviceName, const std::string &keychainKey,
                                             std::string &password);
#endif

        static ExitInfo stdErrorToExitInfo(int64_t error) noexcept;
        static ExitInfo stdErrorToExitInfo(const std::error_code &ec) noexcept;

        inline static int pathDepth(const SyncPath &path) { return static_cast<int>(std::distance(path.begin(), path.end())); }

    private:
        static std::mutex _generateRandomStringMutex;

        static bool modificationTimesAreEqualForFileSystem(const std::string &type, SyncTime time1, SyncTime time2);

        static std::string generateRandomString(const char *charArray, std::uniform_int_distribution<int> &distrib,
                                                const int length = 10);

        static void extractIntFromStrVersion(const std::string &version, std::vector<uint32_t> &tabVersion);

        //! Computes recursively and returns all possible NFC and NFD normalizations of `pathSegments` segments
        //! interpreted as a file system path.
        /*!
          \param pathSegments is the split path string the normalizations of which are queried.
          \param lastIndex is the index of the las segment that should be considered.
          \return a set of SyncNames containing the NFC and NFD normalizations of the elements of pathSegments
          from index 0 to lastIndex, when those are successful.
          The returned set contains additionally the concatenated elements of pathSegments, from index 0 to index lastIndex,
          in any case.
        */
        static SyncNameSet computePathNormalizations(const std::vector<SyncName> &pathSegments, const int64_t lastIndex);

        //! Computes recursively and returns all possible NFC and NFD normalizations of `pathSegments` segments
        //! interpreted as a file system path.
        /*!
          \param pathSegments is the split path strings the normalizations of which are queried.
          \return a set of SyncNames containing the NFC and NFD normalizations of pathSegments, when those are successful.
          The returned set contains additionally the concatenated pathSegments in any case.
        */
        static SyncNameSet computePathNormalizations(const std::vector<SyncName> &pathSegments);

        static SyncPath getGenericAppSupportDir();

        static std::string fallbackFileSystemType();

        //! Try to determine the actual underlying storage format by creating temporary directories with invalid file names
        /*!
          \param targetPath is the path the FS type of which is queried.
          \return the type of the FS.
        */
        static std::string underlyingFileSystemType(const SyncPath &targetPath);

        static bool fileSystemInfo(const SyncPath &targetPath, std::string &fsType, SyncPath &mountPoint);

        friend class TestUtility;
};

struct COMMON_EXPORT StdLoggingThread : public std::thread {
        template<class... Args>
        explicit StdLoggingThread(void (*runFct)(Args...), Args &&...args) :
            std::thread(
                    [=]() {
                        runFct(args...);
                        log4cplus::threadCleanup();
                    },
                    args...) {}

        template<class... Args>
        explicit StdLoggingThread(std::function<void(Args...)> runFct, Args &&...args) :
            std::thread(
                    [=]() {
                        runFct(args...);
                        log4cplus::threadCleanup();
                    },
                    args...) {}
};

struct COMMON_EXPORT QtLoggingThread : public QThread {
        void run() override {
            QThread::run();
            log4cplus::threadCleanup();
        }
};

struct ArgsReader {
        template<class... Args>
        explicit ArgsReader(Args... args) :
            stream(&params, QIODevice::WriteOnly) {
            read(args...);
        }

        template<class T>
        void read(const T p) {
            stream << p;
        }

        template<class T, class... Args>
        void read(const T p, Args... args) {
            stream << p;
            read(args...);
        }

        explicit operator QByteArray() const { return params; }
        QByteArray params;
        QDataStream stream;
};

struct ArgsWriter {
        explicit ArgsWriter(const QByteArray &results) :
            stream{QDataStream(results)} {};

        template<class T>
        void write(T &r) {
            stream >> r;
        }

        template<class T, class... Args>
        void write(T &r, Args &...args) {
            stream >> r;
            write(args...);
        }

        QDataStream stream;
};

template<class C>
static const std::function<Poco::Dynamic::Var(const C &)> info2DynamicVar = [](const C &value) {
    Poco::DynamicStruct structValue;
    value.toDynamicStruct(structValue);
    return structValue;
};

template<class C>
static const std::function<C(const Poco::Dynamic::Var &)> dynamicVar2Struct = [](const Poco::Dynamic::Var &value) {
    assert(value.isStruct());
    const auto &structValue = value.extract<Poco::DynamicStruct>();
    C c;
    c.fromDynamicStruct(structValue);
    return c;
};

class CmpPath {
    public:
        enum SortByDepth {
            Growing = 0,
            Decreasing
        };

        explicit CmpPath(const SortByDepth sort) :
            _sort(sort) {}

        bool operator()(const SyncPath &path1, const SyncPath &path2) const {
            const auto pathDepth1 = CommonUtility::pathDepth(path1);
            const auto pathDepth2 = CommonUtility::pathDepth(path2);
            if (pathDepth1 < pathDepth2)
                return (_sort == Growing);
            else if (pathDepth1 > pathDepth2)
                return (_sort == Decreasing);
            else if (path1 < path2)
                return (_sort == Growing);
            else if (path1 > path2)
                return (_sort == Decreasing);
            else
                return false;
        }

    private:
        SortByDepth _sort = Growing;
};

} // namespace KDC
