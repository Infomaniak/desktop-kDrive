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

#include "log/log.h"
#include "libcommon/utility/utility.h"

#include <config.h>
#include <cerrno>
#include <QFile>
#include <array>
#include <filesystem>
#include <regex>
#include <string>
#include <string_view>
#include <pwd.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <log4cplus/loggingmacros.h>

#include <Poco/Timestamp.h>
#include <Poco/File.h>
#include <Poco/Exception.h>

namespace KDC {

static const auto mimeType = "x-scheme-handler/kdrive";

namespace {
constexpr auto applicationIconName = "logo_kdrive";

// An icon of the server resources, with its path in the user's hicolor icon theme.
struct ApplicationIcon {
        const char *resourcePath;
        const char *themePath;
};

constexpr std::array applicationIcons{
        ApplicationIcon{":/assets/taskbar/logo_kdrive.svg", "scalable/apps/logo_kdrive.svg"},
        // Monochrome variant of the same icon: desktops look for it by the "-symbolic" suffix and recolor it.
        ApplicationIcon{":/assets/tray/black/neutral.svg", "symbolic/apps/logo_kdrive-symbolic.svg"},
};

// Quotes an argument of an Exec key, only when it contains a reserved character.
// https://specifications.freedesktop.org/desktop-entry/latest/exec-variables.html
std::string quoteExecArgument(const std::string &argument) {
    constexpr std::string_view reservedCharacters = " \t\n\r\"'\\><~|&;$*?#()`";
    if (!argument.empty() && argument.find_first_of(reservedCharacters) == std::string::npos) {
        std::string unquoted;
        for (const char character: argument) {
            unquoted += character;
            if (character == '%') {
                unquoted += '%';
            }
        }
        return unquoted;
    }

    std::string quoted = "\"";
    for (const char character: argument) {
        switch (character) {
            case '"':
            case '`':
            case '$':
            case '\\':
                quoted += '\\';
                quoted += character;
                break;
            case '%':
                quoted += "%%";
                break;
            default:
                quoted += character;
                break;
        }
    }
    return quoted + '"';
}

// Escapes a desktop entry string value.
// https://specifications.freedesktop.org/desktop-entry/latest/value-types.html
std::string escapeDesktopEntryString(const std::string &value) {
    std::string escaped;
    escaped.reserve(value.size());
    for (const char character: value) {
        switch (character) {
            case '\\':
                escaped += R"(\\)";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                escaped += character;
                break;
        }
    }
    return escaped;
}

// Writes a path as the program of an Exec key. xdg-mime >= 1.3.0 checks the program of the desktop file given to
// `xdg-mime default` from the first word of Exec, without unquoting or unescaping it (xdg-utils issue #253). A path that
// must be quoted or escaped is therefore started through /usr/bin/env, which xdg-mime finds.
std::string desktopExecPath(const SyncPath &path) {
    const std::string written = escapeDesktopEntryString(quoteExecArgument(path.string()));
    return written == path.string() ? written : "/usr/bin/env " + written;
}

bool installApplicationIcon(const SyncPath &homePath, const ApplicationIcon &icon) {
    const auto utilityLogger = Log::instance()->getLogger();
    const SyncPath destinationIconPath = homePath / ".local/share/icons/hicolor" / icon.themePath;
    const SyncPath iconDir = destinationIconPath.parent_path();

    IoError ioError = IoError::Unknown;
    bool exists = false;
    if (!IoHelper::checkIfPathExists(iconDir, exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(utilityLogger, L"Error in IoHelper::checkIfPathExists: " << Utility::formatIoError(iconDir, ioError));
        return false;
    }
    if (!exists && !IoHelper::createDirectory(iconDir, true, ioError)) {
        LOGW_WARN(utilityLogger, L"Could not create application icon folder: " << Utility::formatIoError(iconDir, ioError));
        return false;
    }

    const QString sourceIconPath = QString::fromLatin1(icon.resourcePath);
    const QString destinationIconQPath = QFile::decodeName(destinationIconPath.c_str());

    if (!QFile::exists(sourceIconPath)) {
        LOG_WARN(utilityLogger, "Could not find bundled application icon resource: " << icon.resourcePath);
        return false;
    }
    if (QFile::exists(destinationIconQPath) && !QFile::remove(destinationIconQPath)) {
        LOGW_WARN(utilityLogger, L"Could not replace application icon: " << Utility::formatSyncPath(destinationIconPath));
        return false;
    }
    if (!QFile::copy(sourceIconPath, destinationIconQPath)) {
        LOGW_WARN(utilityLogger, L"Could not install application icon: " << Utility::formatSyncPath(destinationIconPath));
        return false;
    }

    return true;
}
} // namespace

bool Utility::isLikelyExecutableFileBySystem(const SyncPath &path, bool &isLikelyExecutable, IoError &ioError) noexcept {
    ioError = IoError::Success;
    isLikelyExecutable = false;

    ItemType itemType;
    if (!IoHelper::getItemType(path, itemType) || itemType.ioError != IoError::Success) {
        ioError = itemType.ioError;

        return false;
    }
    if (itemType.nodeType == NodeType::Directory) return true; // xdg-open never executes a directory.

    // The executable permission: xdg-open runs any file with it, whatever its name and type. The permission denied
    // error is the normal "not executable" answer; any other error is reported.
    if (access(path.native().c_str(), X_OK) == 0) {
        isLikelyExecutable = true;
    } else if (const int error = errno; error != EACCES) {
        ioError = IoHelper::stdError2ioError(error);

        return false;
    }

    return true;
}

std::string Utility::userName() {
    bool isSet = false;
    return CommonUtility::envVarValue("USER", isSet);
}

namespace {
// Returns the autostart directory the linux way
// and respects the XDG_CONFIG_HOME env variable
SyncPath getUserAutostartDir() {
    auto configPath = CommonUtility::getAppSupportDir().parent_path();
    configPath /= "autostart";

    return configPath;
}
} // namespace

bool Utility::hasLaunchOnStartup(const std::string &appName) {
    const auto desktopFileLocation = getUserAutostartDir() / (appName + ".desktop");
    std::error_code ec;
    return std::filesystem::exists(desktopFileLocation, ec);
}

bool Utility::setLaunchOnStartup(const std::string &appName, bool enable) {
    if (enable) {
        // Outside an AppImage (development build, extracted AppImage) there is no file to launch: an entry with an empty
        // Exec would replace a valid one written by an installed AppImage.
        const auto appImagePath = CommonUtility::appImagePath();
        if (appImagePath.empty()) {
            LOG_INFO(logger(), "Not running from an AppImage, the autostart entry is left unchanged");
            return false;
        }

        return setLaunchOnStartup(appName, appImagePath);
    }

    const auto userAutoStartFilePath = getUserAutostartDir() / (appName + ".desktop");
    IoError ioError = IoError::Unknown;
    if (!IoHelper::deleteItem(userAutoStartFilePath, ioError)) {
        LOGW_WARN(logger(),
                  L"Could not remove autostart desktop file: " << Utility::formatIoError(userAutoStartFilePath, ioError));
        return false;
    }

    return true;
}

bool Utility::setLaunchOnStartup(const std::string &appName, const SyncPath &appImagePath) {
    const auto userAutoStartDirPath = getUserAutostartDir();
    const auto userAutoStartFilePath = userAutoStartDirPath / (appName + ".desktop");
    std::error_code ec;
    if (auto ioError = IoError::Unknown;
        !std::filesystem::exists(userAutoStartDirPath, ec) && !IoHelper::createDirectory(userAutoStartDirPath, false, ioError)) {
        LOGW_WARN(logger(), L"Could not create autostart folder: " << Utility::formatIoError(userAutoStartDirPath, ioError));
        return false;
    }

    std::ofstream autoStartFile{userAutoStartFilePath};
    if (!autoStartFile.is_open()) {
        LOGW_WARN(logger(), L"Could not create autostart desktop file: " << Utility::formatSyncPath(userAutoStartFilePath));
        return false;
    }
    LOGW_DEBUG(logger(), L"Writing the autostart entry for " << Utility::formatSyncPath(appImagePath));
    autoStartFile << "[Desktop Entry]" << std::endl;
    autoStartFile << "Name=" << appName << std::endl;
    autoStartFile << "GenericName=File Synchronizer" << std::endl;
    autoStartFile << "Exec=" << desktopExecPath(appImagePath) << std::endl;
    autoStartFile << "Terminal=false" << std::endl;
    autoStartFile << "Icon=" << applicationIconName << std::endl;
    autoStartFile << "Categories=Network" << std::endl;
    autoStartFile << "Type=Application" << std::endl;
    autoStartFile << "StartupNotify=false" << std::endl;
    autoStartFile << "X-GNOME-Autostart-enabled=true" << std::endl;
    autoStartFile << "X-GNOME-Autostart-Delay=10" << std::endl;
    autoStartFile.close();

    return true;
}

bool Utility::hasSystemLaunchOnStartup(const std::string &) {
    return false;
}

SyncPath Utility::getTrashPath() {
    const char *homePathEnv = std::getenv("HOME");
    if (!homePathEnv) {
        LOG_WARN(Log::instance()->getLogger(), "Path to HOME not found");
        return {};
    }

    if (const char *xdgDataHomeEnv = std::getenv("XDG_DATA_HOME"); xdgDataHomeEnv) {
        return std::string(xdgDataHomeEnv) + "/Trash/files/";
    }

    return std::string(homePathEnv) + "/.local/share/Trash/files/";
}

bool Utility::registerLoginRedirection() {
    SyncPath execPath = CommonUtility::appImagePath();
    if (execPath.empty()) {
        execPath = CommonUtility::applicationFilePath();
    }

    return registerLoginRedirection(execPath);
}

bool Utility::registerLoginRedirection(const SyncPath &execPath) {
    // Create file .desktop
    const char *homePathEnv = std::getenv("HOME");
    if (!homePathEnv) {
        LOG_WARN(Log::instance()->getLogger(), "Path to HOME not found");
        return false;
    }

    const auto urlSchemeDirPath = SyncPath(std::string(homePathEnv) + "/.local/share/applications");
    const auto urlSchemeFilePath = urlSchemeDirPath / (std::string(APPLICATION_EXECUTABLE) + ".desktop");

    IoError ioError = IoError::Unknown;
    bool exists = false;
    if (!IoHelper::checkIfPathExists(urlSchemeDirPath, exists, ioError, IoHelper::PathCheckOption::Insensitive)) {
        LOGW_WARN(logger(), L"Error in IoHelper::checkIfPathExists:" << Utility::formatIoError(urlSchemeDirPath, ioError));
        return false;
    }
    if (!exists && !IoHelper::createDirectory(urlSchemeDirPath, false, ioError)) {
        LOGW_WARN(logger(), L"Could register login redirection: " << Utility::formatIoError(urlSchemeDirPath, ioError));
        return false;
    }

    std::ofstream urlSchemeFile{urlSchemeFilePath};
    if (!urlSchemeFile.is_open()) {
        LOGW_WARN(logger(), L"Could register login redirection: " << Utility::formatSyncPath(urlSchemeFilePath));
        return false;
    }

    LOGW_INFO(logger(), L"Registering login URL scheme in " << Utility::formatSyncPath(urlSchemeFilePath) << L" with executable "
                                                            << Utility::formatSyncPath(execPath));
    urlSchemeFile << "[Desktop Entry]" << '\n';
    urlSchemeFile << "Name=" << APPLICATION_EXECUTABLE << '\n';
    urlSchemeFile << "Icon=" << applicationIconName << '\n';
    // A launch from the applications menu opens the Synthesis window, unlike the autostart entry. The URL comes first:
    // the server stops parsing options at the first one it recognizes.
    urlSchemeFile << "Exec=" << desktopExecPath(execPath) << " %u --synthesis" << '\n';
    urlSchemeFile << "Type=Application" << '\n';
    urlSchemeFile << "Terminal=false" << '\n';
    urlSchemeFile << "StartupWMClass=" << APPLICATION_CLIENTV4_EXECUTABLE << '\n';
    urlSchemeFile << "MimeType=" << mimeType << ";" << '\n';
    urlSchemeFile.close();

    for (const auto &icon: applicationIcons) {
        (void) installApplicationIcon(SyncPath(homePathEnv), icon);
    }

    // Update database
    bool res = true;
    const std::string applicationsDir = std::string(homePathEnv) + "/.local/share/applications/";
    if (!runCommand("update-desktop-database", {applicationsDir})) {
        LOGW_WARN(logger(), L"Failed to update desktop database for: " << CommonUtility::s2ws(applicationsDir));
        res = false; // Do not return yet, try to register scheme anyway.
    }

    // Register scheme
    if (!runCommand("xdg-mime",
                    std::vector<std::string>{"default", (std::string(APPLICATION_EXECUTABLE) + ".desktop"), mimeType})) {
        LOGW_WARN(logger(), L"Failed to register URL scheme with xdg-mime");
        res = false;
    } else {
        LOG_INFO(logger(), "Registered URL scheme " << mimeType << " with xdg-mime");
    }

    return res;
}

bool Utility::runCommand(const std::string &launchPath, const std::vector<std::string> &arguments) {
    // Build mutable copies of the strings so argv holds non-const char* as required by posix_spawnp,
    // without resorting to const_cast.
    std::vector<std::string> argCopies;
    argCopies.reserve(arguments.size() + 1);
    argCopies.push_back(launchPath);
    for (const auto &arg: arguments) {
        argCopies.push_back(arg);
    }

    std::vector<char *> argv;
    argv.reserve(argCopies.size() + 1);
    for (auto &arg: argCopies) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);

    pid_t pid = 0;
    auto spawnStatus = posix_spawnp(&pid, launchPath.c_str(), nullptr, nullptr, argv.data(), environ);
    if (spawnStatus != 0) {
        LOG_ERROR(logger(), "Failed to spawn process " << launchPath << ": " << strerror(spawnStatus));
        return false;
    }

    auto waitStatus = 0;
    if (waitpid(pid, &waitStatus, 0) == -1) {
        LOG_ERROR(logger(), "Failed to wait for process " << launchPath << ": " << strerror(errno));
        return false;
    }

    if (WIFEXITED(waitStatus)) {
        const auto exitStatus = WEXITSTATUS(waitStatus);
        if (exitStatus != 0) {
            LOG_WARN(logger(), "Command " << launchPath << " exited with status " << exitStatus);
        }
        return exitStatus == 0;
    }

    LOG_WARN(logger(), "Command " << launchPath << " terminated abnormally");
    return false;
}


} // namespace KDC
