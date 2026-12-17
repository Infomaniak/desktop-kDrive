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

#include "appclientlinux.h"

#include "app/appconstants.h"
#include "app/applicationidentity.h"
#ifdef QT_DEBUG
#include "app/devtools/errorsimulator.h"
#endif
#include "app/mainwindow/upselloffer.h"
#include "app/navigation/mainwindowactivationdecision.h"
#include "app/onboarding/onboardingsyncconfigurationcontroller.h"
#include "app/svginfo.h"
#include "app/syncconfiguration/remotefolderorder.h"
#include "libcommon/utility/utility.h"
#include "app/logger.h"

#include <Poco/Dynamic/Struct.h>

#include <QCoreApplication>
#include <QDir>
#include <QLocale>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QScreen>
#include <QSysInfo>
#include <QTimer>
#include <QVariant>
#include <QWindow>

#include <chrono>
#include <thread>
#include <utility>
#include <unistd.h>

namespace KDC {

Q_LOGGING_CATEGORY(lcAppClientLinux, "gui.v4.app", QtInfoMsg)

namespace {

/** Name of a window for the logs: its QML type, without the suffix the QML engine adds. */
QString windowLogName(const QWindow *const window) {
    if (window == nullptr) {
        return QStringLiteral("none");
    }

    QString name = QString::fromLatin1(window->metaObject()->className());
    if (const qsizetype suffixPosition = name.indexOf(QStringLiteral("_QML")); suffixPosition > 0) {
        name.truncate(suffixPosition);
    }
    return name;
}

/** Logs every visibility change of the window, whether the app or the window manager makes it. */
void logWindowVisibility(const QWindow *const window) {
    (void) QObject::connect(window, &QWindow::visibilityChanged, window, [window](const QWindow::Visibility visibility) {
        qCInfo(lcAppClientLinux) << "Window visibility changed | window:" << windowLogName(window)
                                 << "/ visibility:" << visibility;
    });
}

} // namespace

AppClientLinux::AppClientLinux(int &argc, char **argv) :
    QApplication(argc, argv) {
    setupLogging();
    _translationService.initialize();
    _translationService.setEngine(&_qmlEngine);
    setQuitOnLastWindowClosed(false);
    QIcon appIcon;
    ApplicationIdentity::configureApplication(appIcon);

    qCInfo(lcAppClientLinux) << "Linux v4 GUI bootstrap started";
    setupSystemTray();
    setupSignalConnections();
    setupQmlEngine(appIcon);
    handleLaunchArguments();
    setupIpcConnection();
}

void AppClientLinux::setupSystemTray() {
    _systemTrayController.initialize();
    _systemTrayController.observe(_appCache, _syncErrorsProjection);
}

void AppClientLinux::setupQmlEngine(const QIcon &appIcon) {
    // First: a runtime qmlRegister* call on the module URI before its declarative types are registered makes them invalid,
    // and this call would then fail.
    if (!_qmlEngine.setExternalSingletonInstance(AppConstants::Qml::moduleUri, "UserActionLog", &_userActionLog)) {
        qCCritical(lcAppClientLinux) << "Cannot provide QML singleton UserActionLog";
        SentryService::reportFatalAndExit("QML singleton registration failed", "UserActionLog");
    }
    if (!_qmlEngine.setExternalSingletonInstance(AppConstants::Qml::moduleUri, "SystemColorScheme", &_systemColorScheme)) {
        qCCritical(lcAppClientLinux) << "Cannot provide QML singleton SystemColorScheme";
        SentryService::reportFatalAndExit("QML singleton registration failed", "SystemColorScheme");
    }
    _qmlEngine.rootContext()->setContextProperty(QStringLiteral("appCache"), &_appCache);
    _qmlEngine.rootContext()->setContextProperty(QStringLiteral("parametersStore"), &_parametersStore);
    _qmlEngine.rootContext()->setContextProperty(QStringLiteral("userService"), &_userService);
    _qmlEngine.rootContext()->setContextProperty(QStringLiteral("driveService"), &_driveService);
    _qmlEngine.rootContext()->setContextProperty(QStringLiteral("syncService"), &_syncService);
    _qmlEngine.rootContext()->setContextProperty(QStringLiteral("serviceEventBus"), &_serviceEventBus);
    _qmlEngine.rootContext()->setContextProperty(QStringLiteral("windowDecorationController"), &_windowDecorationController);
    (void) qmlRegisterUncreatableType<AppRouter>(AppConstants::Qml::moduleUri, 1, 0, "AppRouter",
                                                 "AppRouter is owned by AppClientLinux and exposed as appRouter.");
    (void) qmlRegisterUncreatableType<ActivitiesNavigation>(AppConstants::Qml::moduleUri, 1, 0, "ActivitiesNavigation",
                                                            "ActivitiesNavigation is owned by AppRouter.");
    (void) qmlRegisterUncreatableType<SyncSelectorModel>(AppConstants::Qml::moduleUri, 1, 0, "SyncSelectorModel",
                                                         "SyncSelectorModel is owned by MainSidebarController.");
    (void) qmlRegisterUncreatableType<MainSidebarController>(AppConstants::Qml::moduleUri, 1, 0, "MainSidebarController",
                                                             "MainSidebarController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<HomeController>(AppConstants::Qml::moduleUri, 1, 0, "HomeController",
                                                      "HomeController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<SyncControlController>(AppConstants::Qml::moduleUri, 1, 0, "SyncControlController",
                                                             "SyncControlController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableMetaObject(SyncControl::staticMetaObject, AppConstants::Qml::moduleUri, 1, 0, "SyncControl",
                                            QStringLiteral("SyncControl only exposes enums."));
    (void) qmlRegisterUncreatableType<BlockingErrorController>(AppConstants::Qml::moduleUri, 1, 0, "BlockingErrorController",
                                                               "BlockingErrorController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<SyncProgressState>(AppConstants::Qml::moduleUri, 1, 0, "SyncProgressState",
                                                         "SyncProgressState is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<ActivityListModel>(AppConstants::Qml::moduleUri, 1, 0, "ActivityListModel",
                                                         "ActivityListModel is owned by ActivitiesController.");
    (void) qmlRegisterUncreatableType<ErrorListModel>(AppConstants::Qml::moduleUri, 1, 0, "ErrorListModel",
                                                      "ErrorListModel is owned by ErrorsPageController.");
    (void) qmlRegisterUncreatableType<ErrorsPageController>(AppConstants::Qml::moduleUri, 1, 0, "ErrorsPageController",
                                                            "ErrorsPageController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<ConflictVersionController>(AppConstants::Qml::moduleUri, 1, 0, "ConflictVersionController",
                                                                 "ConflictVersionController is owned by ErrorsPageController.");
    (void) qmlRegisterUncreatableType<ShareLinkController>(AppConstants::Qml::moduleUri, 1, 0, "ShareLinkController",
                                                           "ShareLinkController is owned by ActivitiesController.");
    (void) qmlRegisterUncreatableType<ConflictsPageController>(AppConstants::Qml::moduleUri, 1, 0, "ConflictsPageController",
                                                               "ConflictsPageController is owned by ErrorsPageController.");
    (void) qmlRegisterUncreatableType<ConflictListModel>(AppConstants::Qml::moduleUri, 1, 0, "ConflictListModel",
                                                         "ConflictListModel is owned by ConflictsPageController.");
    (void) qmlRegisterUncreatableType<ActivitiesController>(AppConstants::Qml::moduleUri, 1, 0, "ActivitiesController",
                                                            "ActivitiesController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<ManyDeletesController>(AppConstants::Qml::moduleUri, 1, 0, "ManyDeletesController",
                                                             "ManyDeletesController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<StorageController>(AppConstants::Qml::moduleUri, 1, 0, "StorageController",
                                                         "StorageController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<SearchResultModel>(AppConstants::Qml::moduleUri, 1, 0, "SearchResultModel",
                                                         "SearchResultModel is owned by SearchController.");
    (void) qmlRegisterUncreatableType<SearchController>(AppConstants::Qml::moduleUri, 1, 0, "SearchController",
                                                        "SearchController is owned by AppClientLinux.");
    (void) qmlRegisterUncreatableType<OnboardingSyncConfigurationController>(
            AppConstants::Qml::moduleUri, 1, 0, "OnboardingSyncConfigurationController",
            "OnboardingSyncConfigurationController is owned by OnboardingSession.");
    (void) qmlRegisterUncreatableMetaObject(AppConstants::WebDrive::staticMetaObject, AppConstants::Qml::moduleUri, 1, 0,
                                            "WebDrive", QStringLiteral("WebDrive only exposes enums."));
    (void) qmlRegisterUncreatableMetaObject(BlockingErrors::staticMetaObject, AppConstants::Qml::moduleUri, 1, 0,
                                            "BlockingErrors", QStringLiteral("BlockingErrors only exposes enums."));
    (void) qmlRegisterUncreatableMetaObject(UpsellOffers::staticMetaObject, AppConstants::Qml::moduleUri, 1, 0, "UpsellOffers",
                                            QStringLiteral("UpsellOffers only exposes enums."));
    (void) qmlRegisterUncreatableMetaObject(SyncErrors::staticMetaObject, AppConstants::Qml::moduleUri, 1, 0, "SyncErrors",
                                            QStringLiteral("SyncErrors only exposes enums."));
    (void) qmlRegisterUncreatableMetaObject(RemoteFolders::staticMetaObject, AppConstants::Qml::moduleUri, 1, 0, "RemoteFolders",
                                            QStringLiteral("RemoteFolders only exposes enums."));
    // Registered by hand like the other types: a QML_ELEMENT registration is skipped once kDrive.UI already holds types.
    (void) qmlRegisterSingletonType<SvgInfo>(AppConstants::Qml::moduleUri, 1, 0, "SvgInfo",
                                             [](QQmlEngine *, QJSEngine *) -> QObject * { return new SvgInfo; });
    _qmlEngine.setOutputWarningsToStandardError(false);
    (void) connect(&_qmlEngine, &QQmlApplicationEngine::warnings, this, [](const QList<QQmlError> &warnings) {
        for (const auto &warning: warnings) {
            qCWarning(lcAppClientLinux) << "QML warning:" << warning.toString();
        }
    });
    _qmlEngine.setInitialProperties({
            {QStringLiteral("appRouter"), QVariant::fromValue<QObject *>(&_appRouter)},
            {QStringLiteral("settingsController"), QVariant::fromValue<QObject *>(&_settingsWindowController)},
            {QStringLiteral("mainSidebarController"), QVariant::fromValue<QObject *>(&_mainSidebarController)},
            {QStringLiteral("homeController"), QVariant::fromValue<QObject *>(&_homeController)},
            {QStringLiteral("syncControlController"), QVariant::fromValue<QObject *>(&_syncControlController)},
            {QStringLiteral("activitiesController"), QVariant::fromValue<QObject *>(&_activitiesController)},
            {QStringLiteral("blockingErrorController"), QVariant::fromValue<QObject *>(&_blockingErrorController)},
            {QStringLiteral("errorsPageController"), QVariant::fromValue<QObject *>(&_errorsPageController)},
            {QStringLiteral("manyDeletesController"), QVariant::fromValue<QObject *>(&_manyDeletesController)},
            {QStringLiteral("storageController"), QVariant::fromValue<QObject *>(&_storageController)},
            {QStringLiteral("searchController"), QVariant::fromValue<QObject *>(&_searchController)},
            {QStringLiteral("onboardingSessionManager"), QVariant::fromValue<QObject *>(&_onboardingSessionManager)},
            {QStringLiteral("systemTrayController"), QVariant::fromValue<QObject *>(&_systemTrayController)},
            {QStringLiteral("syncErrorsProjection"), QVariant::fromValue<QObject *>(&_syncErrorsProjection)},
    });
    _qmlEngine.loadFromModule(AppConstants::Qml::moduleUri, QStringLiteral("Main"));
    if (_qmlEngine.rootObjects().isEmpty()) {
        qCCritical(lcAppClientLinux) << "QML root object creation failed";
        SentryService::reportFatalAndExit("QML root object creation failed", "QQmlApplicationEngine returned no root object.");
    }
    auto *const mainWindow = qobject_cast<QWindow *>(_qmlEngine.rootObjects().constFirst());
    if (mainWindow == nullptr) {
        qCCritical(lcAppClientLinux) << "QML root object is not a window";
        SentryService::reportFatalAndExit("QML root object is not a window",
                                          "The first QML root object is not a QWindow instance.");
    }
    mainWindow->setIcon(appIcon);
    logWindowVisibility(mainWindow);
    // Covers every window, the onboarding and the dialogs included: on Wayland, a window raised without focus shows here.
    (void) connect(this, &QGuiApplication::focusWindowChanged, this, [](const QWindow *const focusWindow) {
        qCDebug(lcAppClientLinux) << "Focus window changed | window:" << windowLogName(focusWindow);
    });
    _systemTrayController.setMainWindow(mainWindow);
    _updateRestartCoordinator.watchWindow(mainWindow);
    (void) connect(mainWindow, &QWindow::visibleChanged, this, [this](const bool visible) {
        if (!visible && !_bootstrapCompleted && _mainWindowActivationPending) {
            _mainWindowActivationPending = false;
            _mainWindowDismissedDuringBootstrap = true;
            qCInfo(lcAppClientLinux) << "Waiting screen dismissed before bootstrap completion";
        }
    });

    qCDebug(lcAppClientLinux) << "IPC/cache/QML wiring initialized";
}

void AppClientLinux::setupSignalConnections() {
    (void) connect(&_settingsWindowController, &SettingsWindowController::openRequested, this,
                   &AppClientLinux::openSettingsWindow);
    (void) connect(&_settingsWindowController, &SettingsWindowController::accountConnectionRequested, this,
                   &AppClientLinux::openOnboardingLoginFromSettings);
    (void) connect(&_settingsWindowController, &SettingsWindowController::quitConfirmationRequested, &_systemTrayController,
                   &SystemTrayController::quitConfirmationRequested);
    (void) connect(&_systemTrayController, &SystemTrayController::openSettingsWindowRequested, this,
                   &AppClientLinux::openSettingsWindow);
    (void) connect(&_syncErrorsProjection, &SyncErrorsProjection::updateRequiredChanged, this,
                   &AppClientLinux::handleUpdateRequiredChanged);
    (void) connect(&_blockingErrorController, &BlockingErrorController::loginRequested, &_onboardingSessionManager,
                   &OnboardingSessionManager::startLoginSession);
    (void) connect(&_syncErrorActionHandler, &SyncErrorActionHandler::loginRequested, &_onboardingSessionManager,
                   &OnboardingSessionManager::startLoginSession);
    (void) connect(&_activitiesController, &ActivitiesController::fixErrorsRequested, &_errorsPageController,
                   &ErrorsPageController::reveal);
    (void) connect(&_storageController, &StorageController::manageSynchronizationRequested, &_settingsWindowController,
                   &SettingsWindowController::requestOpenSyncManagement);
    (void) connect(&_translationService, &TranslationService::languageChanged, this, &AppClientLinux::retranslatePresentation);
    (void) connect(&_ipcClient, &IpcClient::connected, this, &AppClientLinux::ipcConnected);
    (void) connect(&_ipcClient, &IpcClient::disconnected, this, &AppClientLinux::ipcDisconnected);
    (void) connect(&_ipcClient, &IpcClient::serverSignalReceived, &_signalDispatcher, &SignalDispatcher::dispatch);
    // A lost signal may have carried an entity change: the cache is reloaded from the server. Before the bootstrap, it is
    // ignored like any push signal, which CachePipeline drops until the cache is populated.
    (void) connect(&_ipcClient, &IpcClient::serverSignalsLost, this, [this] {
        if (_bootstrapCompleted) {
            _cachePopulator.reconcile();
        }
    });
    (void) connect(this, &AppClientLinux::ipcDisconnected, this, &AppClientLinux::handleIpcDisconnection);
    (void) connect(&_cachePopulator, &CachePopulator::bootstrapCompleted, &_cachePipeline, &CachePipeline::markPopulated);
    (void) connect(&_cachePopulator, &CachePopulator::bootstrapCompleted, &_systemTrayController,
                   [this] { _systemTrayController.setProductStateInitialized(true); });
    (void) connect(&_cachePopulator, &CachePopulator::bootstrapCompleted, &_sentryService,
                   &SentryService::updateAuthenticatedUser);
    (void) connect(&_cachePopulator, &CachePopulator::bootstrapCompleted, this, &AppClientLinux::handleBootstrapCompletion);
#ifdef QT_DEBUG
    installErrorSimulator(_cachePopulator, _signalDispatcher, _mainSelectionStore, this);
#endif
    (void) connect(this, &AppClientLinux::ipcConnected, this, [this] { _cachePopulator.bootstrap(); });
    (void) connect(this, &AppClientLinux::ipcConnected, &_sentryService, &SentryService::fetchAppUid);
    (void) connect(this, &AppClientLinux::ipcConnected, &_updateStatusService, &UpdateStatusService::refresh);
    (void) connect(this, &AppClientLinux::ipcConnected, &_homeController, &HomeController::loadV4Onboarding);
    (void) connect(this, &AppClientLinux::ipcConnected, _settingsWindowController.advancedController(),
                   &AdvancedSettingsController::restoreUploadStatus);
    (void) connect(this, &QCoreApplication::aboutToQuit, this, [] { qCInfo(lcAppClientLinux) << "Qt aboutToQuit emitted"; });
    (void) connect(&_updateStatusService, &UpdateStatusService::stateChanged, &_systemTrayController,
                   &SystemTrayController::handleUpdateStateChanged);
    (void) connect(&_serverCommService, &CommService::showSettings, this, &AppClientLinux::openSettingsWindow);
    (void) connect(&_serverCommService, &CommService::showSynthesis, this, &AppClientLinux::openMainWindow);
    // The server notifies synchronization activity, already filtered by the notification settings.
    (void) connect(&_serverCommService, &CommService::showNotification, this,
                   [this](const QString &title, const QString &message) {
                       _notificationService.show(title, message, NotificationService::Action::OpenActivities);
                   });
    (void) connect(&_notificationService, &NotificationService::actionRequested, this, &AppClientLinux::handleNotificationAction);
    (void) connect(&_serverCommService, &CommService::quit, this, [] { QCoreApplication::quit(); });
    (void) connect(&_manyDeletesController, &ManyDeletesController::presentationRequested, this,
                   &AppClientLinux::handleManyDeletesPresentationRequested);
    (void) connect(&_onboardingSessionManager, &OnboardingSessionManager::openOnboardingWindowRequested, &_systemTrayController,
                   &SystemTrayController::showMainWindow);
    (void) connect(&_onboardingSessionManager, &OnboardingSessionManager::closeOnboardingWindowRequested, &_systemTrayController,
                   &SystemTrayController::hideMainWindow);
    (void) connect(&_onboardingSessionManager, &OnboardingSessionManager::onboardingCompleted, this, [this] {
        _preferSetupHomeWhenUnconfigured = false;
        QTimer::singleShot(0, this, [this] {
            if (_restoreSettingsAfterOnboarding) {
                restoreSettingsAfterOnboarding();
            } else {
                openMainWindow();
            }
        });
    });
    (void) connect(&_onboardingSessionManager, &OnboardingSessionManager::onboardingCancelled, this, [this] {
        if (_restoreSettingsAfterOnboarding) {
            QTimer::singleShot(0, this, &AppClientLinux::restoreSettingsAfterOnboarding);
            return;
        }
        _preferSetupHomeWhenUnconfigured = true;
        qCInfo(lcAppClientLinux) << "Future unconfigured activation will open the Home after onboarding cancellation";
    });
    (void) connect(&_homeController, &HomeController::setupRequested, this, &AppClientLinux::openOnboardingFromHome);
    (void) connect(&_homeController, &HomeController::userSettingsRequested, &_settingsWindowController,
                   &SettingsWindowController::requestOpenUser);
    (void) connect(&_homeController, &HomeController::driveSettingsRequested, &_settingsWindowController,
                   &SettingsWindowController::requestOpenDrive);
    (void) connect(&_homeController, &HomeController::advancedSyncSettingsRequested, &_settingsWindowController,
                   &SettingsWindowController::requestOpenAdvancedSync);
    (void) connect(&_systemTrayController, &SystemTrayController::openMainWindowRequested, this, &AppClientLinux::openMainWindow);
    (void) connect(&_appCache, &AppCache::syncsChanged, this, &AppClientLinux::handleConfiguredSyncsChanged);
    (void) connect(&_appCache, &AppCache::usersChanged, &_sentryService, &SentryService::updateAuthenticatedUser);
    (void) connect(&_parametersStore, &ParametersStore::parametersChanged, this, &AppClientLinux::updateLoggerSettings);
    (void) connect(&_systemTrayController, &SystemTrayController::quitRequested, this, &AppClientLinux::requestQuit);
}

void AppClientLinux::setupIpcConnection() {
    if (const QStringList arguments = QCoreApplication::arguments(); arguments.size() > 1) {
        bool isValidPort = false;
        const quint16 port = arguments[1].toUShort(&isValidPort);
        if (!isValidPort || port == 0) {
            SentryService::reportFatalAndExit(QStringLiteral("Invalid server communication port argument"),
                                              QStringLiteral("Received command-line value: %1").arg(arguments[1]));
        }

        qCInfo(lcAppClientLinux) << "Starting initial IPC connection on configured port=" << port;
        _ipcClient.connectToServer(port);
    } else {
#ifdef QT_DEBUG
        qCInfo(lcAppClientLinux) << "Starting initial IPC connection using the debug .comm file";
        _ipcClient.connectToServer();
#else
        SentryService::reportFatalAndExit("Missing server communication port argument",
                                          "Release and RelWithDebInfo clients must be launched by the server with its TCP port.");
#endif
    }
}

// The server forwards --settings or --synthesis when a window is requested at launch.
void AppClientLinux::handleLaunchArguments() {
    const QStringList arguments = QCoreApplication::arguments();
    if (arguments.contains(QStringLiteral("--settings"))) {
        qCInfo(lcAppClientLinux) << "--settings argument detected, Settings window opened after bootstrap";
        _settingsActivationPending = true;
    } else if (arguments.contains(QStringLiteral("--synthesis"))) {
        qCInfo(lcAppClientLinux) << "--synthesis argument detected, opening the main window";
        openMainWindow();
    }
}

void AppClientLinux::handleIpcDisconnection() {
    if (_quitPending) {
        // The connection drops because the application is quitting. Resetting the UI and the caches at this point would
        // only make the closing application flicker.
        return;
    }

    // This cleanup therefore runs only when an established IPC connection is lost unexpectedly.
    _systemTrayController.setProductStateInitialized(false);
    _appRouter.hideMainWindow();
    _appCache.clearAll();
    _parametersStore.clear();
}

void AppClientLinux::handleBootstrapCompletion() {
    _bootstrapCompleted = true;
    _hadConfiguredSync = hasConfiguredSyncs();
    _onboardingSessionManager.completeBootstrap();

    // Settings are opened only once the cache is populated, so that they show the actual state.
    const bool openSettings = std::exchange(_settingsActivationPending, false);

    if (!_hadConfiguredSync) {
        const bool shouldOpenOnboarding = !_systemTrayController.trayModeActive() || !_mainWindowDismissedDuringBootstrap;
        _mainWindowActivationPending = false;
        if (shouldOpenOnboarding) {
            _onboardingSessionManager.openOnboardingWindow();
        } else {
            qCInfo(lcAppClientLinux) << "Onboarding route ready but kept hidden because the waiting screen was dismissed";
        }
        return;
    }

    if (openSettings) {
        openSettingsWindow();
    }

    if (_systemTrayController.trayModeActive() && !_mainWindowActivationPending) {
        return;
    }

    qCInfo(lcAppClientLinux) << "Opening main window after bootstrap" << "| activation pending:" << _mainWindowActivationPending
                             << "| tray fallback active:" << !_systemTrayController.trayModeActive();
    openMainWindow();
}

void AppClientLinux::updateLoggerSettings() {
    const auto parameters = _parametersStore.parameters();
    if (!parameters) {
        return;
    }

    auto *const logger = Logger::instance();
    // Expiration waits for the confirmed option: purging at startup could delete logs the user asked to keep.
    const bool purgeOldLogs = parameters->purgeOldLogs();
    const bool purgeOldLogsChanged = _appliedPurgeOldLogs != purgeOldLogs;
    if (purgeOldLogsChanged) {
        logger->setLogExpire(std::chrono::days(purgeOldLogs ? CommonUtility::logsPurgeRate : 0));
        _appliedPurgeOldLogs = purgeOldLogs;
    }

    if (parameters->useLog() && !logger->isLoggingToFile()) {
        logger->enableLog();
    } else if (!parameters->useLog() && logger->isLoggingToFile()) {
        logger->disableLog();
    }

    if (purgeOldLogsChanged && purgeOldLogs) {
        logger->purgeExpiredLogFiles();
    }

    if (logger->setMinLogLevel(parameters->logLevel())) {
        qCInfo(lcAppClientLinux) << "Logger minimum level updated from parameters | level:"
                                 << QString::fromStdString(toString(parameters->logLevel()));
    }

    if (logger->setExtendedLog(parameters->extendedLog())) {
        qCInfo(lcAppClientLinux) << "Extended logs updated from parameters | enabled:" << parameters->extendedLog();
    }
}

void AppClientLinux::requestQuit() {
    qCInfo(lcAppClientLinux) << "Processing application quit request";
    if (!_ipcClient.isConnected()) {
        qCWarning(lcAppClientLinux) << "IPC is not connected, quitting application directly";
        quit();
        return;
    }

    _serverCommService.requestQuit([this](const auto &exitInfo) {
        if (!exitInfo) {
            qCWarning(lcAppClientLinux) << "Server quit request failed, quitting application directly";
            quit();
            return;
        }

        // The server shuts down on its own once the request is acknowledged. Waiting for it to close the IPC connection
        // only delayed the quit: its TLS shutdown waited for this client in return.
        _quitPending = true;
        _ipcClient.expectDisconnection();
        qCInfo(lcAppClientLinux) << "Server acknowledged the quit request, quitting";
        quit();
    });
}

void AppClientLinux::openSettingsWindow() {
    // Covers every entry point: tray menu, toolbar, UTILITY_SHOW_SETTINGS and the return from an onboarding login.
    if (_syncErrorsProjection.isUpdateRequired()) {
        qCInfo(lcAppClientLinux) << "Settings window not opened: an update is required";
        return;
    }

    // A request for a window already displayed, such as a Home shortcut, only raises it: the updater state is refreshed
    // when the window is shown, then kept up to date by the server signals.
    const bool alreadyVisible = _settingsWindow && _settingsWindow->isVisible();

    if (!_settingsWindow) {
        QQmlComponent component(&_qmlEngine);
        component.loadFromModule(AppConstants::Qml::moduleUri, "SettingsWindow");
        auto *object = component.createWithInitialProperties(
                {{"controller", QVariant::fromValue<SettingsWindowController *>(&_settingsWindowController)},
                 {"users", QVariant::fromValue<SettingsUserService *>(&_settingsUserService)},
                 {"excludedFolders", QVariant::fromValue<ExcludedFoldersController *>(&_excludedFoldersController)},
                 {"advancedSyncs", QVariant::fromValue<AdvancedSyncsController *>(&_advancedSyncsController)}});
        auto *window = qobject_cast<QWindow *>(object);
        if (!window) {
            qCWarning(lcAppClientLinux) << "Cannot create Settings window:" << component.errors();
            if (object) {
                object->deleteLater();
            }
            emit _serviceEventBus.genericErrorOccurred();
            return;
        }

        object->setParent(&_qmlEngine);
        logWindowVisibility(window);
        _settingsWindow = window;
        _updateRestartCoordinator.watchWindow(window);
    }

    qCInfo(lcAppClientLinux) << "Showing settings window | alreadyVisible:" << alreadyVisible
                             << "/ visibility:" << _settingsWindow->visibility();
    if (_settingsWindow->visibility() == QWindow::Minimized) {
        _settingsWindow->showNormal();
    } else {
        _settingsWindow->show();
    }

    _settingsWindow->raise();
    _settingsWindow->requestActivate();

    if (_bootstrapCompleted && !alreadyVisible) {
        _settingsWindowController.refreshUpdates();
    }
}

void AppClientLinux::retranslatePresentation() {
    _systemTrayController.retranslate();
    _activitiesController.retranslate();
    _storageController.retranslate();
    _searchController.retranslate();
    _settingsSyncActivationController.retranslate();
    _excludedFoldersController.retranslate();

    if (auto *const session = _onboardingSessionManager.activeSession()) {
        emit session->flowController()->titleChanged();
        session->availableDrivesModel()->retranslate();
        session->syncConfigurationController()->retranslate();
    }
}

void AppClientLinux::handleManyDeletesPresentationRequested() {
    if (_onboardingSessionManager.activeSession() != nullptr) {
        qCInfo(lcAppClientLinux) << "Mass deletion dialog presentation deferred until onboarding is inactive";
        return;
    }

    openMainWindow();
}

void AppClientLinux::openMainWindow() {
    if (!_bootstrapCompleted) {
        _mainWindowDismissedDuringBootstrap = false;
        _mainWindowActivationPending = true;
        _systemTrayController.showMainWindow();
        qCInfo(lcAppClientLinux) << "Showing waiting screen until IPC and cache bootstrap complete";
        return;
    }

    _mainWindowActivationPending = false;
    switch (determineMainWindowActivationRoute(hasConfiguredSyncs(), _preferSetupHomeWhenUnconfigured)) {
        case MainWindowActivationRoute::Onboarding:
            _onboardingSessionManager.openOnboardingWindow();
            return;
        case MainWindowActivationRoute::SetupHome:
            _mainSelectionStore.clearSelection();
            _appRouter.showHome();
            _appRouter.activitiesNavigation()->reset();
            _appRouter.showMainWindow();
            _systemTrayController.showMainWindow();
            qCInfo(lcAppClientLinux) << "Unconfigured Home opened after onboarding dismissal or configuration removal";
            return;
        case MainWindowActivationRoute::ConfiguredHome:
            break;
    }

    _mainSelectionStore.ensureValidSelection();
    _appRouter.showMainWindow();
    _systemTrayController.showMainWindow();
    _serverCommService.requestActivateLoadInfo([](const ExitInfo &exitInfo) {
        if (!exitInfo) {
            qCWarning(lcAppClientLinux) << "Main window live info refresh failed | code:" << exitInfo.code()
                                        << "/ cause:" << exitInfo.cause();
        }
    });
    qCInfo(lcAppClientLinux) << "Main window opened" << "| size of configured drives:" << _appCache.driveContexts().size()
                             << "| size of configured syncs:" << _appCache.syncContexts().size()
                             << "| current sync DB ID:" << _mainSelectionStore.currentSyncDbId();
}

// A synchronization activity notification opens the activity list; an update notification opens Settings on its button.
void AppClientLinux::handleNotificationAction(const NotificationService::Action action) {
    switch (action) {
        case NotificationService::Action::OpenActivities:
            _userActionLog.recordAction(QStringLiteral("notification.openActivities"));
            openMainWindow();
            if (_bootstrapCompleted && hasConfiguredSyncs()) {
                _appRouter.activitiesNavigation()->reset();
                _appRouter.showActivities();
            }
            return;
        case NotificationService::Action::OpenUpdate:
            _userActionLog.recordAction(QStringLiteral("notification.openUpdate"));
            _settingsWindowController.requestOpenUpdate();
            return;
    }
}

void AppClientLinux::openOnboardingFromHome() {
    if (!_bootstrapCompleted || hasConfiguredSyncs()) {
        qCWarning(lcAppClientLinux) << "Home setup request ignored outside the unconfigured post-bootstrap state";
        return;
    }

    _preferSetupHomeWhenUnconfigured = false;
    _onboardingSessionManager.openOnboardingWindow();
}

void AppClientLinux::openOnboardingLoginFromSettings() {
    if (!_bootstrapCompleted) {
        qCWarning(lcAppClientLinux) << "Settings account connection ignored before cache bootstrap completion";
        emit _serviceEventBus.genericErrorOccurred();
        return;
    }

    _restoreSettingsAfterOnboarding = true;
    if (_settingsWindow) {
        _settingsWindow->hide();
    }
    _onboardingSessionManager.startLoginSession();
}

void AppClientLinux::restoreSettingsAfterOnboarding() {
    if (!_restoreSettingsAfterOnboarding) {
        return;
    }
    _restoreSettingsAfterOnboarding = false;
    openSettingsWindow();
}

void AppClientLinux::handleConfiguredSyncsChanged() {
    if (!_bootstrapCompleted) {
        return;
    }

    const bool hasConfiguredSync = hasConfiguredSyncs();
    if (_hadConfiguredSync && !hasConfiguredSync) {
        _preferSetupHomeWhenUnconfigured = true;
        _mainSelectionStore.clearSelection();
        _appRouter.showHome();
        _appRouter.activitiesNavigation()->reset();
        qCInfo(lcAppClientLinux) << "Configured synchronization set became empty; Home switched to setup state";
    }
    _hadConfiguredSync = hasConfiguredSync;
}

void AppClientLinux::handleUpdateRequiredChanged() {
    const bool updateRequired = _syncErrorsProjection.isUpdateRequired();
    _systemTrayController.setSettingsAvailable(!updateRequired);
    if (updateRequired && _settingsWindow && _settingsWindow->isVisible()) {
        qCInfo(lcAppClientLinux) << "Closing the Settings window: an update is required";
        (void) _settingsWindow->close();
    }
}

void AppClientLinux::setupLogging() {
    configureLogger();
    qCInfo(lcAppClientLinux) << "***** Application & System Informations *****";
    logApplicationInformation();
    logSystemInformation();
    logDisplayInformation();
    logQtInformation();
    logScreenInformation();
    qCInfo(lcAppClientLinux) << "********************";
}

void AppClientLinux::configureLogger() {
    Logger::instance()->enableLog();
}

void AppClientLinux::logApplicationInformation() {
    qCInfo(lcAppClientLinux) << "app version:" << CommonUtility::currentVersion();
    qCInfo(lcAppClientLinux) << "version tag:" << CommonUtility::versionTag();
    qCInfo(lcAppClientLinux) << "version build:" << CommonUtility::versionBuild();
    qCInfo(lcAppClientLinux) << "log directory:" << Logger::instance()->logDirectoryPath();
    qCInfo(lcAppClientLinux) << "executable path:" << QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    qCInfo(lcAppClientLinux) << "application dir:" << QDir::toNativeSeparators(QCoreApplication::applicationDirPath());
    qCInfo(lcAppClientLinux) << "working directory:" << QDir::toNativeSeparators(QDir::currentPath());
    qCInfo(lcAppClientLinux) << "client pid:" << QCoreApplication::applicationPid();
}

void AppClientLinux::logSystemInformation() {
    qCInfo(lcAppClientLinux) << "user:" << qEnvironmentVariable("USER") << "| logname:" << qEnvironmentVariable("LOGNAME");
    qCInfo(lcAppClientLinux) << "uid:" << getuid() << "| euid:" << geteuid();
    qCInfo(lcAppClientLinux) << "home directory:" << QDir::toNativeSeparators(QDir::homePath());
    qCInfo(lcAppClientLinux) << "os:" << CommonUtility::platformName();
    qCInfo(lcAppClientLinux) << "os version:" << CommonUtility::osVersion();
    qCInfo(lcAppClientLinux) << "kernel type/version:" << QSysInfo::kernelType() << QSysInfo::kernelVersion();
    qCInfo(lcAppClientLinux) << "cpu architecture:" << QSysInfo::currentCpuArchitecture();
    qCInfo(lcAppClientLinux) << "# of logical CPU cores:" << std::thread::hardware_concurrency();
    qCInfo(lcAppClientLinux) << "locale:" << QLocale::system().name();
}

void AppClientLinux::logDisplayInformation() {
    qCInfo(lcAppClientLinux) << "display server:" << qEnvironmentVariable("XDG_SESSION_TYPE");
    qCInfo(lcAppClientLinux) << "display (X11):" << qEnvironmentVariable("DISPLAY");
    qCInfo(lcAppClientLinux) << "display (Wayland):" << qEnvironmentVariable("WAYLAND_DISPLAY");
    qCInfo(lcAppClientLinux) << "desktop environment:" << qEnvironmentVariable("XDG_CURRENT_DESKTOP");
}

void AppClientLinux::logQtInformation() {
    qCInfo(lcAppClientLinux) << "Qt version:" << qVersion();
    qCInfo(lcAppClientLinux) << "Qt platform:" << QGuiApplication::platformName();
    if (qEnvironmentVariableIsSet("QT_SCALE_FACTOR")) {
        qCInfo(lcAppClientLinux) << "Qt scale factor:" << qEnvironmentVariable("QT_SCALE_FACTOR");
    }
    if (qEnvironmentVariableIsSet("QT_AUTO_SCREEN_SCALE_FACTOR")) {
        qCInfo(lcAppClientLinux) << "Qt auto screen scale:" << qEnvironmentVariable("QT_AUTO_SCREEN_SCALE_FACTOR");
    }
    if (qEnvironmentVariableIsSet("QT_FONT_DPI")) {
        qCInfo(lcAppClientLinux) << "Qt font DPI:" << qEnvironmentVariable("QT_FONT_DPI");
    }
}

void AppClientLinux::logScreenInformation() {
    const auto screens = QGuiApplication::screens();
    qCInfo(lcAppClientLinux) << "# of screens:" << screens.size();
    for (const auto *screen: screens) {
        qCInfo(lcAppClientLinux) << "  screen:" << screen->name();
        qCInfo(lcAppClientLinux) << "  - resolution:" << screen->size();
        qCInfo(lcAppClientLinux) << "  - physical DPI:" << screen->physicalDotsPerInch();
        qCInfo(lcAppClientLinux) << "  - logical DPI:" << screen->logicalDotsPerInch();
        qCInfo(lcAppClientLinux) << "  - scale factor:" << screen->devicePixelRatio();
    }
}

} // namespace KDC
