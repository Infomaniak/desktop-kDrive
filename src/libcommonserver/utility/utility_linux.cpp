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
#include <QProcess>
#include <array>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <regex>
#include <span>
#include <sstream>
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

// Names of the applications menu entry actions, in every language of the application. A desktop entry holds all its
// translations at once, so they cannot come from the translation catalog of the running language. Keep them in sync with
// the client's `statusBarOpenApp`, `buttonOpenInKDrive` and `statusBarSettings` translations and with kdrive.desktop.in.
struct LocalizedName {
        const char *locale;
        const char *name;
};

constexpr std::array openActionNames{
        LocalizedName{"da", "Åbn kDrive"},    LocalizedName{"de", "KDrive öffnen"},  LocalizedName{"el", "Άνοιγμα kDrive"},
        LocalizedName{"es", "Abrir kDrive"},  LocalizedName{"fi", "Avaa kDrive"},    LocalizedName{"fr", "Ouvrir kDrive"},
        LocalizedName{"it", "Apri kDrive"},   LocalizedName{"nb", "Åpne kDrive"},    LocalizedName{"nl", "kDrive openen"},
        LocalizedName{"pl", "Otwórz kDrive"}, LocalizedName{"pt", "Abrir o kDrive"}, LocalizedName{"sv", "Öppna kDrive"},
};

constexpr std::string_view kDriveWebUrl = "https://kdrive.infomaniak.com/";

constexpr std::array webActionNames{
        LocalizedName{"da", "Åbn i kDrive Web"},       LocalizedName{"de", "In kDrive Web öffnen"},
        LocalizedName{"el", "Άνοιγμα στο kDrive Web"}, LocalizedName{"es", "Abrir en kDrive Web"},
        LocalizedName{"fi", "Avaa kDrive Web:ssä"},    LocalizedName{"fr", "Ouvrir dans kDrive Web"},
        LocalizedName{"it", "Apri in kDrive Web"},     LocalizedName{"nb", "Åpne i kDrive Web"},
        LocalizedName{"nl", "Openen in kDrive Web"},   LocalizedName{"pl", "Otwórz w kDrive Web"},
        LocalizedName{"pt", "Abrir no kDrive Web"},    LocalizedName{"sv", "Öppna i kDrive Web"},
};

constexpr std::array settingsActionNames{
        LocalizedName{"da", "Indstillinger"}, LocalizedName{"de", "Einstellungen"}, LocalizedName{"el", "Ρυθμίσεις"},
        LocalizedName{"es", "Ajustes"},       LocalizedName{"fi", "Asetukset"},     LocalizedName{"fr", "Paramètres"},
        LocalizedName{"it", "Impostazioni"},  LocalizedName{"nb", "Innstillinger"}, LocalizedName{"nl", "Instellingen"},
        LocalizedName{"pl", "Ustawienia"},    LocalizedName{"pt", "Definições"},    LocalizedName{"sv", "Inställningar"},
};

// Quotes an argument of an Exec key, only when it must be written differently.
// https://specifications.freedesktop.org/desktop-entry/latest/exec-variables.html
std::string quoteExecArgument(const std::string &argument) {
    // The reserved characters of the specification, plus `%`, which is written as `%%`.
    if (constexpr std::string_view charactersToQuote = " \t\n\r\"'\\><~|&;$*?#()`%";
        !argument.empty() && argument.find_first_of(charactersToQuote) == std::string::npos) {
        return argument;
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

// Writes a [Desktop Action] group. `exec` must already be escaped for the Exec key.
void writeDesktopAction(std::ostringstream &entry, const std::string_view id, const std::string_view name,
                        const std::span<const LocalizedName> localizedNames, const std::string &exec) {
    entry << '\n';
    entry << "[Desktop Action " << id << "]" << '\n';
    entry << "Name=" << name << '\n';
    for (const auto &[locale, localizedName]: localizedNames) {
        entry << "Name[" << locale << "]=" << localizedName << '\n';
    }
    entry << "Exec=" << exec << '\n';
}

// Returns whether the login URL scheme already opens the desktop entry `desktopFileName`. Unlike `xdg-mime default`, which
// rewrites mimeapps.list and, under KDE, rebuilds the whole application cache, `xdg-mime query` only reads.
bool isUrlSchemeRegistered(const std::string &desktopFileName) {
    using namespace Qt::StringLiterals;

    QProcess process;
    process.start("xdg-mime"_L1, {"query"_L1, "default"_L1, QLatin1StringView(mimeType)});
    if (!process.waitForFinished() || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        LOG_WARN(Log::instance()->getLogger(), "Could not query the handler of " << mimeType << " with xdg-mime");
        return false;
    }

    return process.readAllStandardOutput().trimmed().toStdString() == desktopFileName;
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

    QFile sourceIcon(QString::fromLatin1(icon.resourcePath));
    if (!sourceIcon.open(QIODevice::ReadOnly)) {
        LOG_WARN(utilityLogger, "Could not read bundled application icon resource: " << icon.resourcePath);
        return false;
    }

    bool changed = false;
    if (!Utility::writeFileIfChanged(destinationIconPath, sourceIcon.readAll().toStdString(), changed)) {
        LOGW_WARN(utilityLogger, L"Could not install application icon: " << Utility::formatSyncPath(destinationIconPath));
        return false;
    }
    if (changed) {
        LOGW_INFO(utilityLogger, L"Installed application icon: " << Utility::formatSyncPath(destinationIconPath));
    }

    return true;
}
} // namespace

// The content is written to a temporary file that then replaces `path` in one rename, so the file is never missing or
// partly written: desktop environments reload it as soon as it changes.
// Calls are serialized: the updater and a parameters change can write the same entry, and would share its temporary file.
bool Utility::writeFileIfChanged(const SyncPath &path, const std::string &content, bool &changed) {
    static std::mutex writeMutex;
    const std::scoped_lock lock(writeMutex);

    const auto utilityLogger = logger();
    changed = false;

    if (std::ifstream currentFile{path, std::ios::binary}; currentFile.is_open()) {
        const std::string currentContent{std::istreambuf_iterator<char>(currentFile), std::istreambuf_iterator<char>()};
        if (currentContent == content) return true;
    }

    // Hidden, and without the extension of the target file, so that nothing loads it as a desktop entry or an icon.
    const SyncPath temporaryPath = path.parent_path() / ("." + path.filename().string() + ".tmp");
    std::ofstream temporaryFile{temporaryPath, std::ios::binary | std::ios::trunc};
    if (!temporaryFile.is_open()) {
        LOGW_WARN(utilityLogger, L"Could not create temporary file: " << Utility::formatSyncPath(temporaryPath));
        return false;
    }
    temporaryFile << content;
    temporaryFile.close();

    std::error_code ec;
    if (!temporaryFile) {
        LOGW_WARN(utilityLogger, L"Could not write temporary file: " << Utility::formatSyncPath(temporaryPath));
        (void) std::filesystem::remove(temporaryPath, ec);
        return false;
    }

    // Not using IoHelper::renameItem, ~/.local/share can be a symlink.
    std::filesystem::rename(temporaryPath, path, ec);
    if (ec) {
        LOGW_WARN(utilityLogger, L"Could not replace file: " << Utility::formatStdError(path, ec));
        (void) std::filesystem::remove(temporaryPath, ec);
        return false;
    }

    changed = true;
    return true;
}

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

    std::ostringstream autoStartEntry;
    autoStartEntry << "[Desktop Entry]" << '\n';
    autoStartEntry << "Name=" << appName << '\n';
    autoStartEntry << "GenericName=File Synchronizer" << '\n';
    autoStartEntry << "Exec=" << desktopExecPath(appImagePath) << '\n';
    autoStartEntry << "Terminal=false" << '\n';
    autoStartEntry << "Icon=" << applicationIconName << '\n';
    autoStartEntry << "Categories=Network" << '\n';
    autoStartEntry << "Type=Application" << '\n';
    autoStartEntry << "StartupNotify=false" << '\n';
    // Read by Cinnamon, ignored by gnome-session, Plasma and the systemd autostart generator.
    autoStartEntry << "X-GNOME-Autostart-Delay=10" << '\n';

    bool changed = false;
    if (!writeFileIfChanged(userAutoStartFilePath, autoStartEntry.str(), changed)) {
        LOGW_WARN(logger(), L"Could not write autostart desktop file: " << Utility::formatSyncPath(userAutoStartFilePath));
        return false;
    }
    if (changed) {
        LOGW_DEBUG(logger(), L"Wrote the autostart entry for " << Utility::formatSyncPath(appImagePath));
    }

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

    // The icons come first: the desktop entry names one of them, and a desktop that reloads the entry must find it.
    for (const auto &icon: applicationIcons) {
        (void) installApplicationIcon(SyncPath(homePathEnv), icon);
    }

    LOGW_INFO(logger(), L"Registering login URL scheme in " << Utility::formatSyncPath(urlSchemeFilePath) << L" with executable "
                                                            << Utility::formatSyncPath(execPath));
    std::ostringstream desktopEntry;
    desktopEntry << "[Desktop Entry]" << '\n';
    desktopEntry << "Name=" << APPLICATION_EXECUTABLE << '\n';
    desktopEntry << "Icon=" << applicationIconName << '\n';
    // A launch from the applications menu opens the Synthesis window, unlike the autostart entry. The URL comes first:
    // the server stops parsing options at the first one it recognizes.
    desktopEntry << "Exec=" << desktopExecPath(execPath) << " %u --synthesis" << '\n';
    desktopEntry << "Type=Application" << '\n';
    desktopEntry << "Terminal=false" << '\n';
    desktopEntry << "StartupWMClass=" << APPLICATION_CLIENTV4_EXECUTABLE << '\n';
    desktopEntry << "MimeType=" << mimeType << ";" << '\n';
    // Hides the "New Window" item that GNOME adds to the application menu.
    desktopEntry << "SingleMainWindow=true" << '\n';
    // When only Settings is open, clicking the icon raises it: Open is then the way back to the main window.
    desktopEntry << "Actions=open;web;settings;" << '\n';
    writeDesktopAction(desktopEntry, "open", "Open kDrive", openActionNames, desktopExecPath(execPath) + " --synthesis");
    writeDesktopAction(desktopEntry, "web", "Open in kDrive Web", webActionNames, "xdg-open " + std::string(kDriveWebUrl));
    writeDesktopAction(desktopEntry, "settings", "Settings", settingsActionNames, desktopExecPath(execPath) + " --settings");

    bool desktopEntryChanged = false;
    if (!writeFileIfChanged(urlSchemeFilePath, desktopEntry.str(), desktopEntryChanged)) {
        LOGW_WARN(logger(), L"Could register login redirection: " << Utility::formatSyncPath(urlSchemeFilePath));
        return false;
    }

    // Update database, only for a new entry: the command rewrites the cache in the applications folder, which makes the
    // desktop reload every entry.
    bool res = true;
    const std::string applicationsDir = std::string(homePathEnv) + "/.local/share/applications/";
    if (!desktopEntryChanged) {
        LOG_INFO(logger(), "Desktop entry unchanged, the desktop database is left as is");
    } else if (!runCommand("update-desktop-database", {applicationsDir})) {
        LOGW_WARN(logger(), L"Failed to update desktop database for: " << CommonUtility::s2ws(applicationsDir));
        res = false; // Do not return yet, try to register scheme anyway.
    }

    // Register scheme, unless it already opens this entry: `xdg-mime default` rewrites mimeapps.list on every call, which
    // desktops reload. It is still checked when the entry is unchanged, to take the scheme back from another application.
    const std::string desktopFileName = std::string(APPLICATION_EXECUTABLE) + ".desktop";
    if (!desktopEntryChanged && isUrlSchemeRegistered(desktopFileName)) {
        LOG_INFO(logger(), "URL scheme " << mimeType << " already registered");
    } else if (!runCommand("xdg-mime", std::vector<std::string>{"default", desktopFileName, mimeType})) {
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
