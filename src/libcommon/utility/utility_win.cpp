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

#include <shlobj.h>
#include <winbase.h>
#include <windows.h>
#include <winerror.h>
#include <shlguid.h>
#include <string>
#include <stdio.h>
#include <rpcdce.h>
#include <iostream>

#include <QLibrary>
#include <QFile>
#include <QDir>
#include <QSettings>
#include <QVariant>
#include <QCoreApplication>
#include <config.h>
#include <sentry.h>

static const char systemRunPathC[] = "HKEY_LOCAL_MACHINE\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const char runPathC[] = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const char themePathC[] = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
static const char lightThemeKeyC[] = "SystemUsesLightTheme";

namespace KDC {

std::string CommonUtility::generateUUID() {
    UUID uuid;
    unsigned char *uuidStr;

    RPC_STATUS status = UuidCreate(&uuid);
    if (status != RPC_S_OK) {
        return {};
    }

    status = UuidToStringA(&uuid, &uuidStr);
    if (status != RPC_S_OK) {
        return {};
    }

    std::string output = reinterpret_cast<const char *>(uuidStr);

    (void) RpcStringFreeA(&uuidStr);

    return output;
}

SyncPath CommonUtility::getGenericAppSupportDir() {
    if (PWSTR path = nullptr; SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_NO_ALIAS, nullptr, &path))) {
        SyncPath appDataPath = path;
        CoTaskMemFree(path);
        return appDataPath;
    }
    sentry::Handler::captureMessage(sentry::Level::Warning, "Utility_win::getGenericAppSupportDir",
                                    "Fail to get AppSupportDir through SHGetKnownFolderPath, using fallback method");

    std::error_code ec;
    const auto tempDirPath = std::filesystem::temp_directory_path(ec);
    if (ec.value()) return {};

    return tempDirPath.parent_path().parent_path().native();
}

SyncPath CommonUtility::getGenericDownloadsDir() {
    if (PWSTR path = nullptr; SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, KF_FLAG_NO_ALIAS, nullptr, &path))) {
        SyncPath downloadsPath = path;
        CoTaskMemFree(path);
        return downloadsPath;
    }

    return {};
}

SyncPath CommonUtility::getAppDir() {
    return "";
}

bool CommonUtility::hasDarkSystray() {
    const QString themePath = QLatin1String(themePathC);
    const QSettings settings(themePath, QSettings::NativeFormat);

    return !settings.value(QLatin1String(lightThemeKeyC), true).toBool();
}

// Be careful, some characters have 2 different encodings in Unicode
// For example 'é' can be coded as 0x65 + 0xcc + 0x81  or 0xc3 + 0xa9
bool CommonUtility::normalizedSyncName(const SyncName &name, SyncName &normalizedName,
                                       const UnicodeNormalization normalization) noexcept {
    if (name.empty()) {
        normalizedName = name;
        return true;
    }

    static const uint32_t maxIterations = 10;
    LPWSTR strResult = nullptr;
    const HANDLE hHeap = GetProcessHeap();

    int64_t iSizeEstimated = static_cast<int64_t>(name.length() + 1) * 2;
    for (uint32_t i = 0; i < maxIterations; ++i) {
        if (strResult) {
            (void) HeapFree(hHeap, 0, strResult);
        }
        strResult = (LPWSTR) HeapAlloc(hHeap, 0, iSizeEstimated * sizeof(WCHAR));
        iSizeEstimated = NormalizeString(normalization == UnicodeNormalization::NFD ? NormalizationD : NormalizationC,
                                         name.c_str(), -1, strResult, iSizeEstimated);

        if (iSizeEstimated > 0) {
            break; // success
        }

        if (iSizeEstimated <= 0) {
            if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
                // Real error, not buffer error
                return false;
            }

            // New guess is negative of the return value.
            iSizeEstimated = -iSizeEstimated;
        }
    }

    if (iSizeEstimated <= 0) {
        return false;
    }

    (void) normalizedName.assign(strResult, iSizeEstimated - 1);
    (void) HeapFree(hHeap, 0, strResult);
    return true;
}

// The uppercasing with the invariant locale mirrors the table the file systems of Windows use to compare the item
// names: two names that the file system considers as one name fold to the same result, and two names it considers
// as distinct names (e.g. names differing only by their normalization form) fold to distinct results. The fold is
// only used to build identity keys, so its case (upper or lower) is irrelevant as long as it is used consistently.
bool CommonUtility::caseFoldedSyncName(const SyncName &name, SyncName &foldedName) noexcept {
    if (name.empty()) {
        foldedName = name;
        return true;
    }

    // A first call with a null destination returns the required size of the folded name, terminating null
    // included. The uppercasing can change the length of the name (e.g. the lowercase letter 'ß' has no single
    // uppercase counterpart in the invariant table), so the size cannot be derived from the length of the input.
    const int32_t requiredSize = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, name.c_str(),
                                               static_cast<int32_t>(name.length()), nullptr, 0, nullptr, nullptr, 0);
    if (requiredSize <= 0) {
        return false;
    }

    std::wstring folded(static_cast<size_t>(requiredSize), L'\0');
    const int32_t writtenSize =
            LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, name.c_str(), static_cast<int32_t>(name.length()),
                          folded.data(), requiredSize, nullptr, nullptr, 0);
    if (writtenSize <= 0) {
        return false;
    }

    // The size of a successful writing call excludes the terminating null.
    (void) foldedName.assign(folded.data(), static_cast<size_t>(writtenSize));
    return true;
}

std::string CommonUtility::toUnsafeStr(const SyncName &name) {
    std::string unsafeName(name.begin(), name.end());
    return unsafeName;
}

std::string extractOsVersion() {
    // Use RtlGetVersion to get the real Windows version (works on Windows 10/11)
    typedef LONG(WINAPI * RtlGetVersionPtr)(PRTL_OSVERSIONINFOW);

    HMODULE hMod = GetModuleHandleW(L"ntdll.dll");
    if (!hMod) return {};

    auto rtlGetVersion = (RtlGetVersionPtr) GetProcAddress(hMod, "RtlGetVersion");
    if (!rtlGetVersion) return {};

    RTL_OSVERSIONINFOW osInfo;
    osInfo.dwOSVersionInfoSize = sizeof(osInfo);
    if (rtlGetVersion(&osInfo) != 0) return {};

    char versionStr[32];
    (void) snprintf(versionStr, sizeof(versionStr), "%lu.%lu.%lu", osInfo.dwMajorVersion, osInfo.dwMinorVersion,
                    osInfo.dwBuildNumber);
    return std::string(versionStr);
}

std::string CommonUtility::osVersion() {
    static const std::string osVersion = extractOsVersion();
    return osVersion;
}

bool CommonUtility::fileSystemInfo(const SyncPath &targetPath, std::string &fsType, SyncPath &mountPoint) {
    fsType.clear();
    mountPoint.clear();

    // FS type & mount point
    TCHAR szFileSystemName[MAX_PATH + 1] = {0};
    DWORD dwMaxFileNameLength = 0;
    DWORD dwFileSystemFlags = 0;

    if (GetVolumeInformation(targetPath.root_path().native().c_str(), NULL, 0, NULL, &dwMaxFileNameLength, &dwFileSystemFlags,
                             szFileSystemName, ARRAYSIZE(szFileSystemName)) == 0) {
        // This usually happens when the path is invalid (external drive/network not connected).
        DWORD dwError = GetLastError();
        std::wstringstream message;
        message << L"Error in GetVolumeInformation for " << Path2WStr(targetPath.root_path()) << L" ("
                << utility_base::getErrorMessage(dwError) << L")";
        sentry::Handler::captureMessage(sentry::Level::Warning, "CommonUtility::fileSystemName", ws2s(message.str()));
        return false;
    }

    fsType = ws2s(szFileSystemName);
    mountPoint = targetPath.root_path();

    return true;
}

ExitInfo CommonUtility::logDirectoryPath(SyncPath &directoryPath) noexcept {
    // Generate directory path
    if (const auto exitInfo = tempDirectoryPath(directoryPath); !exitInfo) {
        return exitInfo;
    }

    static const std::string LOGDIR_SUFFIX = "-logdir/";
    const SyncName logDirName = SyncName(Str2SyncName(APPLICATION_NAME)) + SyncName(Str2SyncName(LOGDIR_SUFFIX));
    directoryPath /= logDirName;

    return ExitCode::Ok;
}

ExitInfo CommonUtility::homeDirectoryPath(SyncPath &directoryPath) noexcept {
    PWSTR path = nullptr;
    if (const HRESULT hr = SHGetKnownFolderPath(FOLDERID_Profile, KF_FLAG_NO_ALIAS, nullptr, &path); SUCCEEDED(hr) && path) {
        directoryPath = path;
        CoTaskMemFree(path);
        return ExitCode::Ok;
    }
    if (path) {
        CoTaskMemFree(path);
    }

    return {ExitCode::SystemError, ExitCause::Unknown};
}

} // namespace KDC
