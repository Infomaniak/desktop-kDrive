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

#include "appserver.h"
#include "config.h"
#include "version.h"
#include "libcommon/utility/types.h"
#include "libcommon/utility/utility.h"
#include "libcommon/log/sentry/handler.h"
#include "libcommon/log/sentry/ptraces.h"
#include "libcommonserver/log/log.h"

#include <QtGlobal>
#include <QTimer>
#include <QFileInfo>
#include <QDir>
#include <QFile>

#include <signal.h>
#include <iostream>
#include <fstream>

#ifdef Q_OS_UNIX
#include <sys/time.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

#include <log4cplus/loggingmacros.h>

#define APP_RLIMIT_NOFILE 0x100000

#if defined(Q_OS_WIN)
// For Windows, stack size is defined at link time (see CMakeLists)
#elif defined(Q_OS_MAC)
#define APP_RLIMIT_STACK 0x3FF0000
#else
#define APP_RLIMIT_STACK 0x4000000
#endif

#if defined(KD_WINDOWS)
extern "C" {
#include <openssl/applink.c>
}
#endif

// Secondary processes (help, version, request forwarded to the running server) never initialize logging.
static void logWarning(const std::string &message) {
    if (KDC::Log::isSet()) {
        LOG_WARN(KDC::Log::instance()->getLogger(), message);
    } else {
        std::cerr << message << std::endl;
    }
}

void signalHandler(int signum) {
    KDC::SignalType signalType = KDC::fromInt<KDC::SignalType>(signum);
    std::cerr << "Server stopped with signal " << signalType << std::endl;

    KDC::CommonUtility::writeSignalFile(KDC::AppType::Server, signalType);

    exit(signum);
}

std::int32_t init(int &argc, char **argv, std::unique_ptr<KDC::AppServer> &appPtr) {
    // KDC::CommonUtility::handleSignals(signalHandler); // !!! The signal handler interferes with Sentry !!!

    std::cout << "kDrive server starting" << std::endl;

    // Working dir;
    KDC::CommonUtility::_workingDirPath = KDC::SyncPath(argv[0]).parent_path();
    std::cout << "Working dir=" << KDC::SyncPath(argv[0]).parent_path() << std::endl;
#if defined(KD_LINUX)
    const KDC::SyncPath appimage = KDC::SyncPath(KDC::CommonUtility::envVarValue("APPIMAGE"));
    std::cout << "APPIMAGE=" << appimage.native() << std::endl;
    const KDC::SyncPath appdir = KDC::SyncPath(KDC::CommonUtility::envVarValue("APPDIR"));
    std::cout << "APPDIR=" << appdir.native() << std::endl;
    if (!KDC::CommonUtility::envVarValue("APPIMAGE").empty()) {
        KDC::CommonUtility::_workingDirPath = appdir / "usr/bin";
    }
#else
    KDC::CommonUtility::_workingDirPath = KDC::SyncPath(argv[0]).parent_path();
#endif

    KDC::sentry::Handler::init(KDC::AppType::Server);
    KDC::sentry::Handler::instance()->setGlobalConfidentialityLevel(KDC::sentry::ConfidentialityLevel::Authenticated);
    KDC::sentry::pTraces::basic::AppStart().start();

    Q_INIT_RESOURCE(client);

    try {
        appPtr = std::make_unique<KDC::AppServer>(argc, argv);
        appPtr->init();
    } catch (const std::exception &e) {
        std::cerr << "kDrive server initialization error: " << e.what() << std::endl;
        return -1;
    }

    return 0;
}

#ifdef Q_OS_UNIX
void increaseFileSystemCapacity() {
    // Increase the size limit of core dumps
    struct rlimit coreLimit;
    coreLimit.rlim_cur = RLIM_INFINITY;
    coreLimit.rlim_max = RLIM_INFINITY;
    if (setrlimit(RLIMIT_CORE, &coreLimit) < 0) {
        std::cout << "Unable to set RLIMIT_CORE" << std::endl;
    }

    // Increase the limit of simultaneously open files
    struct rlimit numFiles;
    if (getrlimit(RLIMIT_NOFILE, &numFiles) == 0 && numFiles.rlim_cur < APP_RLIMIT_NOFILE) {
        numFiles.rlim_cur = qMin(rlim_t(APP_RLIMIT_NOFILE), numFiles.rlim_max);
        if (setrlimit(RLIMIT_NOFILE, &numFiles) < 0) {
            std::cout << "Unable to set RLIMIT_NOFILE - err =" << errno << std::endl;
        }
    } else {
        std::cout << "Unable to set RLIMIT_NOFILE - err =" << errno << std::endl;
    }

    // Increase the limit of stack size
    struct rlimit stackSize;
    if (getrlimit(RLIMIT_STACK, &stackSize) == 0 && numFiles.rlim_cur < APP_RLIMIT_STACK) {
        stackSize.rlim_cur = qMin(rlim_t(APP_RLIMIT_STACK), numFiles.rlim_max);
        if (setrlimit(RLIMIT_STACK, &stackSize) < 0) {
            std::cout << "Unable to set RLIMIT_STACK - err =" << errno << std::endl;
        }
    } else {
        std::cout << "Unable to get RLIMIT_STACK - err=" << errno << std::endl;
    }
}
#endif

std::int32_t exec(std::unique_ptr<KDC::AppServer> &appPtr) {
    if (appPtr->helpAsked()) {
        appPtr->showHelp();
        return 0;
    }

    if (appPtr->versionAsked()) {
        appPtr->showVersion();
        return 0;
    }

    // Maintenance options write to the databases: they must not run under a running server.
    if ((appPtr->clearSyncNodesAsked() || appPtr->clearKeychainKeysAsked()) &&
        (appPtr->isRunning() || appPtr->runningServerPid() != -1)) {
        std::cerr << "kDrive is running: quit it before using this option." << std::endl;
        return 1;
    }

    if (appPtr->clearSyncNodesAsked()) {
        appPtr->clearSyncNodes();
        return 0;
    }

    if (appPtr->clearKeychainKeysAsked()) {
        appPtr->clearKeychainKeys();
        return 0;
    }

#if defined(Q_OS_MAC) && defined(NDEBUG)
    KDC::SyncPath uninstallerPath = "/Applications/kDrive/kDrive.app/Contents/Frameworks/kDrive Uninstaller.app";
    KDC::SyncPath destPath = "/Applications/kDrive/kDrive Uninstaller.app";
    std::error_code ec;
    std::filesystem::copy(uninstallerPath, destPath,
                          std::filesystem::copy_options::overwrite_existing | std::filesystem::copy_options::recursive, ec);
    if (ec.value()) {
        logWarning("Failed to copy uninstaller: " + std::to_string(ec.value()));
    }
#endif

#ifdef Q_OS_UNIX
    increaseFileSystemCapacity();
#endif

    // If the application is already running, notify it.
    if (const qint64 runningServerPid = appPtr->runningServerPid(); appPtr->isRunning() || runningServerPid != -1) {
        std::cout << "Server already running" << std::endl;

        if (appPtr->isSessionRestored()) {
            // This call is mirrored with the one in Application::slotParseMessage
            std::cout << "Session was restored, don't notify app!" << std::endl;
            return -1;
        }

        if (appPtr->settingsAsked()) {
            appPtr->sendShowSettingsMsg(runningServerPid);
            appPtr->clearSettingsAsked();
            return 0;
        }

        if (appPtr->synthesisAsked()) {
            appPtr->sendShowSynthesisMsg(runningServerPid);
            appPtr->clearSynthesisAsked();
            return 0;
        }

        if (appPtr->authorizationCodeReceived()) {
            appPtr->sendAuthorizationCode(runningServerPid);
            return 0;
        }

        if (appPtr->openFileUrlAsked()) {
            appPtr->sendOpenFileUrlMsg(runningServerPid);
            return 0;
        }

        std::cout << "Asking the running server to start a newClient." << std::endl;
        appPtr->sendRestartClientMsg(runningServerPid);
        return 0;
    }

    // AppServer::init() stops before full server initialization for orphan OAuth callbacks; do not enter the event loop
    // afterwards with that partially initialized process.
    if (appPtr->authorizationCodeReceived()) {
        std::cout << "No running server found for authorization callback" << std::endl;
        return 0;
    }

    return appPtr->exec();
}

int main(int argc, char **argv) {
    std::unique_ptr<KDC::AppServer> appPtr = nullptr;
    std::int32_t result = init(argc, argv, appPtr);

    if (result == 0) {
        try {
            result = exec(appPtr);
        } catch (const std::bad_alloc &badAllocationException) {
            logWarning(std::string("A bad allocation caused the interruption of the server application: ") +
                       badAllocationException.what());
            result = -1;
        } catch (const std::exception &standardException) {
            logWarning(std::string("A standard exception caused the interruption of the server application: ") +
                       standardException.what());
            result = -1;
        } catch (...) {
            logWarning("An exception of unknown type caused the interruption of the server application.");
            result = -1;
        }
    }

    // Destroy the application and its workers before stopping Sentry. Leaving sentry_close() to Handler's static destruction
    // can race with its curl transport while OpenSSL is already being torn down.
    appPtr.reset();
    KDC::sentry::Handler::shutdown();
    return result;
}
