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

#include "io/iohelper.h"
#include "libcommon/utility/utility.h"

#include "log/log.h"

#include <filesystem>
#include <string>
#include <iostream>
#include <system_error>

#include <windows.h>
#include <Shobjidl.h> //Required for IFileOperation Interface
#include <shellapi.h> //Required for Flags set in "SetOperationFlags"
#include <shlobj_core.h> // SHCreateItemFromIDList
#include <atlbase.h> // CComPtr
#include <objbase.h>
#include <objidl.h>
#include <shlguid.h>
#include <strsafe.h>
#include <AclAPI.h>
#include <Accctrl.h>
#define SECURITY_WIN32
#include "utility/logiffail.h"
#include "utility/utility_base.h"


#include <security.h>

#include <log4cplus/loggingmacros.h>

#include <sentry.h>
#include <WinSock2.h>

// IO_REPARSE_TAG_LX_SYMLINK (the tag of a WSL symbolic link) is missing from the user-mode SDK headers: it is only
// defined in the kernel-mode ntifs.h. The value is documented and stable, so the definition is safe.
#ifndef IO_REPARSE_TAG_LX_SYMLINK
#define IO_REPARSE_TAG_LX_SYMLINK (0xA000001DL)
#endif

constexpr int userNameBufLen = 4096;

namespace KDC {

bool Utility::isLikelyExecutableFileBySystem(const SyncPath &path, bool &isLikelyExecutable, IoError &ioError) noexcept {
    ioError = IoError::Success;
    isLikelyExecutable = false;

    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) {
        ioError = IoHelper::stdError2ioError(static_cast<int>(GetLastError()));

        return false;
    }

    if (attributes & FILE_ATTRIBUTE_DIRECTORY) return true; // The shell never executes a directory.

    // Cloud placeholders are never read: inspecting their content would trigger their hydration, possibly of a large
    // item, to decide how to open it. The shared extension list is the only signal for them.
    if (attributes & (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_RECALL_ON_OPEN)) return true;

    // A reparse point is resolved by the shell to its target: the target's type is not visible in the name of the
    // link, so a link named innocently could run anything. Only the file-system links are risky: the reparse points
    // of the sync placeholders carry a cloud-file tag and are handled above. Reading the tag does not trigger the
    // hydration of a placeholder.
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT) {
        WIN32_FIND_DATAW findData;
        const HANDLE findHandle = FindFirstFileW(path.c_str(), &findData);
        if (findHandle == INVALID_HANDLE_VALUE) {
            ioError = IoHelper::stdError2ioError(static_cast<int>(GetLastError()));

            return false;
        }

        (void) FindClose(findHandle);

        if (findData.dwReserved0 == IO_REPARSE_TAG_SYMLINK || findData.dwReserved0 == IO_REPARSE_TAG_LX_SYMLINK ||
            findData.dwReserved0 == IO_REPARSE_TAG_APPEXECLINK) {
            isLikelyExecutable = true;

            return true;
        }
    }

    // GetBinaryTypeW inspects the content of the item: a renamed binary is detected whatever its extension is. The
    // shell-interpreted scripts (e.g., .bat, .ps1) are not binaries and are handled through the shared extension list.
    if (DWORD binaryType = 0; GetBinaryTypeW(path.c_str(), &binaryType)) {
        isLikelyExecutable = true;

        return true;
    }

    const DWORD error = GetLastError();
    if (error != ERROR_BAD_EXE_FORMAT) {
        ioError = IoHelper::stdError2ioError(static_cast<int>(error));

        return false;
    }

    return true;
}

bool Utility::totalRamAvailable(uint64_t &ram, int &errorCode) {
    return true;
}

bool Utility::ramCurrentlyUsed(uint64_t &ram, int &errorCode) {
    return true;
}

bool Utility::ramCurrentlyUsedByProcess(uint64_t &ram, int &errorCode) {
    return true;
}

bool Utility::cpuUsage(uint64_t &previousTotalTicks, uint64_t &previousIdleTicks, double &percent) {
    return true;
}

bool Utility::cpuUsageByProcess(double &percent) {
    return true;
}

std::string Utility::userName() {
    DWORD len = userNameBufLen;
    wchar_t userName[userNameBufLen];
    GetUserName(userName, &len);
    return CommonUtility::ws2s(std::wstring(userName));
}

namespace {

LONG getMapFromRegistry(const HKEY &key, const std::wstring &subKey, std::unordered_map<std::wstring, std::wstring> &map) {
    map.clear();

    // Open the registry key
    HKEY hKey;
    LONG result = RegOpenKeyExW(key, subKey.c_str(), 0, KEY_READ, &hKey);
    if (result != ERROR_SUCCESS) {
        std::wcerr << L"Failed to open registry key, error: " << result << std::endl;
        return result;
    }

    DWORD index = 0;
    const DWORD maxValueNameSize = 16383; // max value name length
    const DWORD maxValueDataSize = 16383; // max data size
    wchar_t valueName[maxValueNameSize];
    BYTE valueData[maxValueDataSize];
    DWORD valueNameSize;
    DWORD valueDataSize;
    DWORD valueType;
    LONG res = ERROR_SUCCESS;

    while (true) {
        valueNameSize = maxValueNameSize;
        valueDataSize = maxValueDataSize;
        result = RegEnumValueW(hKey, index, valueName, &valueNameSize, nullptr, &valueType, valueData, &valueDataSize);
        if (result == ERROR_NO_MORE_ITEMS) {
            break; // no more values
        } else if (result != ERROR_SUCCESS) {
            std::wcerr << L"Failed to enumerate registry values, error: " << result << std::endl;
            res = result;
            break;
        }

        if (valueType == REG_SZ || valueType == REG_EXPAND_SZ) {
            // Data is a null-terminated string
            std::wstring dataStr(reinterpret_cast<wchar_t *>(valueData), valueDataSize / sizeof(wchar_t));
            // Remove trailing null characters
            size_t nullPos = dataStr.find(L'\0');
            if (nullPos != std::wstring::npos) {
                dataStr.resize(nullPos);
            }
            map.emplace(valueName, dataStr);
        } else {
            std::wcout << L"Value data type: " << valueType << L" (not displayed)" << std::endl;
        }
        ++index;
    }
    RegCloseKey(hKey);

    return res;
}

LONG setRegistryStringValue(const HKEY &key, const std::wstring &subKey, const std::wstring &valueName,
                            const std::wstring &valueData) {
    // Open or create the key with write access
    HKEY hKey;

    if (LONG result = RegCreateKeyExW(key, subKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr);
        result != ERROR_SUCCESS) {
        return result;
    }

    // Set the value
    if (LONG result = RegSetValueExW(hKey, valueName.c_str(), 0, REG_SZ, reinterpret_cast<const BYTE *>(valueData.c_str()),
                                     static_cast<DWORD>((valueData.size() + 1) * sizeof(wchar_t)));
        result != ERROR_SUCCESS) {
        RegCloseKey(hKey);
        return result;
    }

    RegCloseKey(hKey);
    return ERROR_SUCCESS;
}

LONG setRegistryBinaryValue(const HKEY &key, const std::wstring &subKey, const std::wstring &valueName, const BYTE *valueData,
                            const uint length) {
    // Open or create the key with write access
    HKEY hKey = nullptr;
    if (const LONG result = RegCreateKeyExW(key, subKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr);
        result != ERROR_SUCCESS) {
        return result;
    }

    // Set the value
    if (const LONG result = RegSetValueExW(hKey, valueName.c_str(), 0, REG_BINARY, valueData, length); result != ERROR_SUCCESS) {
        RegCloseKey(hKey);
        return result;
    }

    (void) RegCloseKey(hKey);
    return ERROR_SUCCESS;
}

LONG deleteRegistryValue(const HKEY &key, const std::wstring &subKey, const std::wstring &valueName) {
    // Open the key with write access
    HKEY hKey;
    if (LONG result = RegOpenKeyExW(key, subKey.c_str(), 0, KEY_SET_VALUE, &hKey); result != ERROR_SUCCESS) {
        return result;
    }

    // Delete the value
    if (LONG result = RegDeleteValueW(hKey, valueName.c_str()); result != ERROR_SUCCESS) {
        RegCloseKey(hKey);
        return result;
    }

    RegCloseKey(hKey);
    return ERROR_SUCCESS;
}

} // namespace

static const wchar_t systemRunPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool Utility::hasSystemLaunchOnStartup(const std::string &appName) {
    std::unordered_map<std::wstring, std::wstring> map;
    if (const auto result = getMapFromRegistry(HKEY_LOCAL_MACHINE, systemRunPath, map); result != ERROR_SUCCESS) {
        LOGW_WARN(logger(), L"Failed to retrieve registry values for: " << systemRunPath << L", error: " << result);
        return false;
    }

    return map.contains(CommonUtility::s2ws(appName));
}

static const wchar_t runPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static const wchar_t startupApprovedPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

bool Utility::hasLaunchOnStartup(const std::string &appName) {
    std::unordered_map<std::wstring, std::wstring> map;
    if (const auto result = getMapFromRegistry(HKEY_CURRENT_USER, runPath, map); result != ERROR_SUCCESS) {
        LOGW_WARN(logger(), L"Failed to retrieve registry values for: " << runPath << L", error: " << result);
        return false;
    }

    return map.contains(CommonUtility::s2ws(appName));
}

bool Utility::setLaunchOnStartup(const std::string &appName, const std::string &guiName, bool enable) {
    if (enable) {
        SyncPath serverFilePath = KDC::CommonUtility::getAppWorkingDir() / (appName + ".exe");
        if (const auto result = setRegistryStringValue(HKEY_CURRENT_USER, runPath, CommonUtility::s2ws(appName),
                                                       serverFilePath.make_preferred().native());
            result != ERROR_SUCCESS) {
            LOGW_WARN(logger(), L"Failed to set registry value for: " << runPath << L", error: " << result);
            return false;
        }
        const uint16_t binaryValueLength = 12;
        BYTE binaryValue[binaryValueLength] = {0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
                                               0x00, 0x00, 0x00, 0x00, 0x00, 0x00}; // Auto start approved
        if (const auto result = setRegistryBinaryValue(HKEY_CURRENT_USER, startupApprovedPath, CommonUtility::s2ws(appName),
                                                       binaryValue, binaryValueLength);
            result != ERROR_SUCCESS) {
            LOGW_WARN(logger(), L"Failed to set registry value for: " << startupApprovedPath << L", error: " << result);
            return false;
        }
    } else {
        if (const auto result = deleteRegistryValue(HKEY_CURRENT_USER, runPath, CommonUtility::s2ws(appName));
            result != ERROR_SUCCESS) {
            LOGW_WARN(logger(), L"Failed to remove registry value for: " << runPath << L", error: " << result);
            return false;
        }
        if (const auto result = deleteRegistryValue(HKEY_CURRENT_USER, startupApprovedPath, CommonUtility::s2ws(appName));
            result != ERROR_SUCCESS) {
            LOGW_WARN(logger(), L"Failed to remove registry value for: " << startupApprovedPath << L", error: " << result);
            return false;
        }
    }
    return true;
}

void Utility::setFolderPinState(const std::wstring &clsid, bool show) {
    std::wstring clsidPath = L"Software\\Classes\\CLSID\\" + clsid;
    std::wstring clsidPathWow64 = L"Software\\Classes\\Wow6432Node\\CLSID\\" + clsid;

    std::wstring error;
    if (Utility::registryExistKeyTree(HKEY_CURRENT_USER, clsidPath)) {
        Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath, L"System.IsPinnedToNameSpaceTree", REG_DWORD, show, error);
    }

    if (Utility::registryExistKeyTree(HKEY_CURRENT_USER, clsidPathWow64)) {
        Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64, L"System.IsPinnedToNameSpaceTree", REG_DWORD, show,
                                     error);
    }
}

// Add legacy sync root keys
void Utility::addLegacySyncRootKeys(const std::wstring &clsid, const SyncPath &folderPath, bool show) {
    const std::wstring clsidPath = L"Software\\Classes\\CLSID\\" + clsid;
    const std::wstring clsidPathWow64 = L"Software\\Classes\\Wow6432Node\\CLSID\\" + clsid;
    const std::wstring namespacePath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\" + clsid;

    SyncName title = folderPath.filename().native();
    std::wstring iconPath = CommonUtility::applicationFilePath().native();
    std::wstring targetFolderPath = SyncPath(folderPath).make_preferred().native();

    //  Steps taken from: https://msdn.microsoft.com/en-us/library/windows/desktop/dn889934%28v=vs.85%29.aspx
    //  Step 1: Add your CLSID and name your extension
    std::wstring error;
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath, {}, REG_SZ, title, error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64, {}, REG_SZ, title, error);
    // Step 2: Set the image for your icon
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath + L"\\DefaultIcon", {}, REG_SZ, iconPath, error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64 + L"\\DefaultIcon", {}, REG_SZ, iconPath, error);
    // Step 3: Add your extension to the Navigation Pane and make it visible
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath, L"System.IsPinnedToNameSpaceTree", REG_DWORD, show, error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64, L"System.IsPinnedToNameSpaceTree", REG_DWORD, show,
                                        error);
    // Step 4: Set the location for your extension in the Navigation Pane
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath, L"SortOrderIndex", REG_DWORD, 0x41, error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64, L"SortOrderIndex", REG_DWORD, 0x41, error);
    // Step 5: Provide the dll that hosts your extension.
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath + L"\\InProcServer32", {}, REG_EXPAND_SZ,
                                        L"%systemroot%\\system32\\shell32.dll", error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64 + L"\\InProcServer32", {}, REG_EXPAND_SZ,
                                        L"%systemroot%\\system32\\shell32.dll", error);
    // Step 6: Define the instance object
    // Indicate that your namespace extension should function like other file folder structures in File Explorer.
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath + L"\\Instance", L"CLSID", REG_SZ,
                                        L"{0E5AAE11-A475-4c5b-AB00-C66DE400274E}", error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64 + L"\\Instance", L"CLSID", REG_SZ,
                                        L"{0E5AAE11-A475-4c5b-AB00-C66DE400274E}", error);
    // Step 7: Provide the file system attributes of the target folder
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath + L"\\Instance\\InitPropertyBag", L"Attributes", REG_DWORD,
                                        0x11, error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64 + L"\\Instance\\InitPropertyBag", L"Attributes",
                                        REG_DWORD, 0x11, error);
    // Step 8: Set the path for the sync root
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath + L"\\Instance\\InitPropertyBag", L"TargetFolderPath",
                                        REG_SZ, targetFolderPath, error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64 + L"\\Instance\\InitPropertyBag", L"TargetFolderPath",
                                        REG_SZ, targetFolderPath, error);
    // Step 9: Set appropriate shell flags
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath + L"\\ShellFolder", L"FolderValueFlags", REG_DWORD, 0x28,
                                        error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64 + L"\\ShellFolder", L"FolderValueFlags", REG_DWORD,
                                        0x28, error);
    // Step 10: Set the appropriate flags to control your shell behavior
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath + L"\\ShellFolder", L"Attributes", REG_DWORD,
                                        static_cast<int>(0xF080004DU), error);
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPathWow64 + L"\\ShellFolder", L"Attributes", REG_DWORD,
                                        static_cast<int>(0xF080004DU), error);
    // Step 11: Register your extension in the namespace root
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, namespacePath, {}, REG_SZ, title, error);
    // Step 12: Hide your extension from the Desktop
    (void) Utility::registrySetKeyValue(
            HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel", clsid,
            REG_DWORD, 0x1, error);

    // For us, to later be able to iterate and find our own namespace entries and associated CLSID.
    // Use the macro instead of the theme to make sure it matches with the uninstaller.
    (void) Utility::registrySetKeyValue(HKEY_CURRENT_USER, namespacePath, L"ApplicationName", REG_SZ,
                                        CommonUtility::s2ws(APPLICATION_NAME), error);
}

// Remove legacy sync root keys
void Utility::removeLegacySyncRootKeys(const std::wstring &clsid) {
    const std::wstring clsidPath = L"Software\\Classes\\CLSID\\" + clsid;
    const std::wstring clsidPathWow64 = L"Software\\Classes\\Wow6432Node\\CLSID\\" + clsid;
    const std::wstring namespacePath = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Desktop\\NameSpace\\" + clsid;
    const std::wstring newstartpanelPath =
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\HideDesktopIcons\\NewStartPanel";

    if (Utility::registryExistKeyTree(HKEY_CURRENT_USER, clsidPath)) {
        Utility::registryDeleteKeyTree(HKEY_CURRENT_USER, clsidPath);
    }
    if (Utility::registryExistKeyTree(HKEY_CURRENT_USER, clsidPathWow64)) {
        Utility::registryDeleteKeyTree(HKEY_CURRENT_USER, clsidPathWow64);
    }
    if (Utility::registryExistKeyTree(HKEY_CURRENT_USER, namespacePath)) {
        Utility::registryDeleteKeyTree(HKEY_CURRENT_USER, namespacePath);
    }
    if (Utility::registryExistKeyValue(HKEY_CURRENT_USER, newstartpanelPath, clsid)) {
        Utility::registryDeleteKeyValue(HKEY_CURRENT_USER, newstartpanelPath, clsid);
    }
}

bool Utility::registerLoginRedirection() {
    std::wstring clsidPath = QStr2WStr(QString("Software\\Classes\\%1").arg(APPLICATION_EXECUTABLE));
    std::wstring error;
    if (!Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath, {}, REG_SZ, L"URL:kDrive protocol", error)) return false;
    if (!Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath, L"URL Protocol", REG_SZ, L"", error)) return false;

    clsidPath = QStr2WStr(QString("Software\\Classes\\%1\\DefaultIcon").arg(APPLICATION_EXECUTABLE));
    QString pathToExecutable = QCoreApplication::applicationDirPath() + QString("/%1.exe").arg(APPLICATION_EXECUTABLE);
    pathToExecutable = QDir::toNativeSeparators(pathToExecutable);
    if (!Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath, {}, REG_SZ, pathToExecutable.toStdWString() + L",1", error))
        return false;

    clsidPath = QStr2WStr(QString("Software\\Classes\\%1\\shell\\open\\command").arg(APPLICATION_EXECUTABLE));
    QString value = QString("\"%1\"").arg(pathToExecutable);
    value += " \"%1\"";
    if (!Utility::registrySetKeyValue(HKEY_CURRENT_USER, clsidPath, {}, REG_SZ, value.toStdWString(), error)) return false;

    return true;
}

bool Utility::registryExistKeyTree(HKEY hRootKey, const std::wstring &subKey) {
    HKEY hKey;

    REGSAM sam = KEY_READ | KEY_WOW64_64KEY;
    LONG result = RegOpenKeyEx(hRootKey, subKey.c_str(), 0, sam, &hKey);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND)
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND) return false;

    RegCloseKey(hKey);

    return result == ERROR_SUCCESS;
}

bool Utility::registryExistKeyValue(HKEY hRootKey, const std::wstring &subKey, const std::wstring &valueName) {
    HKEY hKey;

    REGSAM sam = KEY_READ | KEY_WOW64_64KEY;
    LONG result = RegOpenKeyEx(hRootKey, subKey.c_str(), 0, sam, &hKey);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND)
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND) return false;

    DWORD type = 0, sizeInBytes = 0;
    result = RegQueryValueEx(hKey, valueName.c_str(), 0, &type, nullptr, &sizeInBytes);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND)
    if (result != ERROR_SUCCESS && result != ERROR_FILE_NOT_FOUND) return false;

    RegCloseKey(hKey);

    return result == ERROR_SUCCESS;
}

Utility::kdVariant Utility::registryGetKeyValue(const HKEY hRootKey, const std::wstring &subKey, const std::wstring &valueName) {
    kdVariant value;

    HKEY hKey = nullptr;

    const REGSAM sam = KEY_READ | KEY_WOW64_64KEY;
    LONG result = RegOpenKeyEx(hRootKey, subKey.c_str(), 0, sam, &hKey);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND)
    if (result != ERROR_SUCCESS) return value;

    DWORD type = 0;
    DWORD sizeInBytes = 0;
    result = RegQueryValueEx(hKey, valueName.c_str(), 0, &type, nullptr, &sizeInBytes);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND)
    if (result != ERROR_SUCCESS) {
        (void) RegCloseKey(hKey);
        return value;
    }

    switch (type) {
        case REG_DWORD: {
            DWORD dword = 0;
            Q_ASSERT(sizeInBytes == sizeof(dword));
            if (RegQueryValueEx(hKey, valueName.c_str(), 0, &type, reinterpret_cast<LPBYTE>(&dword), &sizeInBytes) ==
                ERROR_SUCCESS) {
                value = int(dword);
            }
            break;
        }
        case REG_EXPAND_SZ:
        case REG_SZ: {
            std::wstring string;
            string.resize(sizeInBytes / sizeof(QChar));
            result = RegQueryValueEx(hKey, valueName.c_str(), 0, &type, reinterpret_cast<LPBYTE>(string.data()), &sizeInBytes);

            if (result == ERROR_SUCCESS) {
                const int newCharSize = sizeInBytes / sizeof(QChar);
                // From the doc:
                // If the data has the REG_SZ, REG_MULTI_SZ or REG_EXPAND_SZ type, the string may not have been stored with
                // the proper terminating null characters. Therefore, even if the function returns ERROR_SUCCESS,
                // the application should ensure that the string is properly terminated before using it; otherwise, it may
                // overwrite a buffer.
                if (string.at(newCharSize - 1) == QChar('\0')) string.resize(newCharSize - 1);
                value = string;
            }
            break;
        }
        default:
            Q_UNREACHABLE();
    }
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND)

    RegCloseKey(hKey);
    return value;
}

bool Utility::registrySetKeyValue(HKEY hRootKey, const std::wstring &subKey, const std::wstring &valueName, DWORD type,
                                  const kdVariant &value, std::wstring &error) {
    HKEY hKey;
    // KEY_WOW64_64KEY is necessary because CLSIDs are "Redirected and reflected only for CLSIDs that do not specify
    // InprocServer32 or InprocHandler32."
    // https://msdn.microsoft.com/en-us/library/windows/desktop/aa384253%28v=vs.85%29.aspx#redirected__shared__and_reflected_keys_under_wow64
    // This shouldn't be an issue in our case since we use shell32.dll as InprocServer32, so we could write those registry keys
    // for both 32 and 64bit.
    REGSAM sam = KEY_WRITE | KEY_WOW64_64KEY;
    LONG result = RegCreateKeyEx(hRootKey, subKey.c_str(), 0, nullptr, 0, sam, nullptr, &hKey, nullptr);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS)
    if (result != ERROR_SUCCESS) {
        LPTSTR errorText = nullptr;
        if (!FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                           result, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                           (LPTSTR) &errorText, // output
                           0, nullptr)) {
            error = L"Format message failed";
        } else {
            error = errorText;
        }

        return false;
    }

    result = -1;
    switch (type) {
        case REG_DWORD: {
            DWORD dword = std::get<int>(value);
            result = RegSetValueEx(hKey, valueName.c_str(), 0, type, reinterpret_cast<const BYTE *>(&dword), sizeof(dword));
            break;
        }
        case REG_EXPAND_SZ:
        case REG_SZ: {
            std::wstring string = std::get<std::wstring>(value);
            result = RegSetValueEx(hKey, valueName.c_str(), 0, type, reinterpret_cast<const BYTE *>(string.c_str()),
                                   ((DWORD) string.size() + 1) * sizeof(QChar));
            break;
        }
        default:
            Q_UNREACHABLE();
    }
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS)
    if (result != ERROR_SUCCESS) {
        LPTSTR errorText = nullptr;
        if (!FormatMessage(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                           result, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
                           (LPTSTR) &errorText, // output
                           0, nullptr)) {
            error = L"Format message failed";
        } else {
            error = *errorText;
        }

        return false;
    }

    RegCloseKey(hKey);
    return result == ERROR_SUCCESS;
}

bool Utility::registryDeleteKeyTree(HKEY hRootKey, const std::wstring &subKey) {
    HKEY hKey;
    REGSAM sam = DELETE | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY;
    LONG result = RegOpenKeyEx(hRootKey, subKey.c_str(), 0, sam, &hKey);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS)
    if (result != ERROR_SUCCESS) return false;

    result = RegDeleteTree(hKey, nullptr);
    RegCloseKey(hKey);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS)

    result |= RegDeleteKeyEx(hRootKey, subKey.c_str(), sam, 0);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS)

    return result == ERROR_SUCCESS;
}

bool Utility::registryDeleteKeyValue(HKEY hRootKey, const std::wstring &subKey, const std::wstring &valueName) {
    HKEY hKey;
    REGSAM sam = KEY_WRITE | KEY_WOW64_64KEY;
    LONG result = RegOpenKeyEx(hRootKey, subKey.c_str(), 0, sam, &hKey);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS)
    if (result != ERROR_SUCCESS) return false;

    result = RegDeleteValue(hKey, valueName.c_str());
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND)

    RegCloseKey(hKey);
    return result == ERROR_SUCCESS;
}

bool Utility::registryWalkSubKeys(HKEY hRootKey, const std::wstring &subKey,
                                  const std::function<void(HKEY, const std::wstring &)> &callback) {
    HKEY hKey;
    REGSAM sam = KEY_READ | KEY_WOW64_64KEY;
    LONG result = RegOpenKeyEx(hRootKey, subKey.c_str(), 0, sam, &hKey);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS)
    if (result != ERROR_SUCCESS) return false;

    DWORD maxSubKeyNameSize;
    // Get the largest keyname size once instead of relying each call on ERROR_MORE_DATA.
    result = RegQueryInfoKey(hKey, nullptr, nullptr, nullptr, nullptr, &maxSubKeyNameSize, nullptr, nullptr, nullptr, nullptr,
                             nullptr, nullptr);
    LOG_IF_FAIL(logger(), result == ERROR_SUCCESS)
    if (result != ERROR_SUCCESS) {
        RegCloseKey(hKey);
        return false;
    }

    std::wstring subKeyName;
    subKeyName.reserve(maxSubKeyNameSize + 1);

    DWORD retCode = ERROR_SUCCESS;
    for (DWORD i = 0; retCode == ERROR_SUCCESS; ++i) {
        Q_ASSERT(unsigned(subKeyName.capacity()) > maxSubKeyNameSize);
        // Make the previously reserved capacity official again.
        subKeyName.resize(subKeyName.capacity());
        DWORD subKeyNameSize = subKeyName.size();
        retCode = RegEnumKeyEx(hKey, i, reinterpret_cast<LPWSTR>(subKeyName.data()), &subKeyNameSize, nullptr, nullptr, nullptr,
                               nullptr);

        LOG_IF_FAIL(logger(), result == ERROR_SUCCESS || retCode == ERROR_NO_MORE_ITEMS)
        if (retCode == ERROR_SUCCESS) {
            // subKeyNameSize excludes the trailing \0
            subKeyName.resize(subKeyNameSize);
            // Pass only the sub keyname, not the full path.
            callback(hKey, subKeyName);
        }
    }

    RegCloseKey(hKey);
    return retCode != ERROR_NO_MORE_ITEMS;
}

void Utility::unixTimeToFiletime(time_t t, FILETIME *filetime) {
    LONGLONG ll = Int32x32To64(t, 10000000) + 116444736000000000;
    filetime->dwLowDateTime = (DWORD) ll;
    filetime->dwHighDateTime = ll >> 32;
}

bool Utility::longPath(const SyncPath &shortPathIn, SyncPath &longPathOut, bool &notFound) {
    auto length = GetLongPathNameW(shortPathIn.native().c_str(), nullptr, 0);
    if (!length) {
        if (const auto exists = !utility_base::isLikeFileNotFoundError(GetLastError()); !exists) {
            notFound = true;
        }
        return false;
    }

    auto *buffer = new SyncChar[length + 1];
    if (!buffer) {
        return false;
    }

    length = GetLongPathNameW(shortPathIn.native().c_str(), buffer, length);
    if (!length) {
        if (const auto exists = !utility_base::isLikeFileNotFoundError(GetLastError()); !exists) {
            notFound = true;
        }
        delete[] buffer;
        return false;
    }

    buffer[length] = 0;
    longPathOut = SyncPath(buffer);
    delete[] buffer;

    return true;
}

bool Utility::runDetachedProcess(std::wstring cmd) {
    PROCESS_INFORMATION pinfo;
    STARTUPINFOW startupInfo = {sizeof(STARTUPINFO),
                                nullptr,
                                nullptr,
                                nullptr,
                                static_cast<ulong>(CW_USEDEFAULT),
                                static_cast<ulong>(CW_USEDEFAULT),
                                static_cast<ulong>(CW_USEDEFAULT),
                                static_cast<ulong>(CW_USEDEFAULT),
                                0,
                                0,
                                0,
                                0,
                                0,
                                0,
                                nullptr,
                                nullptr,
                                nullptr,
                                nullptr};

    const auto success = CreateProcess(0, cmd.data(), 0, 0, FALSE, CREATE_UNICODE_ENVIRONMENT | CREATE_NEW_CONSOLE, 0, 0,
                                       &startupInfo, &pinfo);
    if (success) {
        (void) CloseHandle(pinfo.hThread);
        (void) CloseHandle(pinfo.hProcess);
    }
    return success;
}

} // namespace KDC
