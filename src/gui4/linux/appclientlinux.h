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

#include "app/cache/appcache.h"
#include "app/cache/activitystore.h"
#include "app/cache/cachepipeline.h"
#include "app/cache/mainselectionstore.h"
#include "app/cache/syncerrorsprojection.h"
#include "app/cache/parametersstore.h"
#include "app/desktop/notificationservice.h"
#include "app/desktop/systemcolorscheme.h"
#include "app/dialogs/manydeletescontroller.h"
#include "app/mainwindow/activitiescontroller.h"
#include "app/mainwindow/blockingerrorcontroller.h"
#include "app/mainwindow/errorspagecontroller.h"
#include "app/mainwindow/homecontroller.h"
#include "app/mainwindow/mainsidebarcontroller.h"
#include "app/mainwindow/networkstatusobserver.h"
#include "app/mainwindow/searchcontroller.h"
#include "app/mainwindow/storage/storagecontroller.h"
#include "app/mainwindow/synccontrolcontroller.h"
#include "app/mainwindow/syncerroractionhandler.h"
#include "app/mainwindow/syncprogressstate.h"
#include "app/navigation/approuter.h"
#include "app/onboarding/onboardingsessionmanager.h"
#include "app/services/cachepopulator.h"
#include "app/services/commservice.h"
#include "app/services/activityservice.h"
#include "app/services/driveservice.h"
#include "app/services/exclusiontemplateservice.h"
#include "app/services/matomoservice.h"
#include "app/services/parametersservice.h"
#include "app/services/sentryservice.h"
#include "app/services/settingsuserservice.h"
#include "app/services/serviceactiontracker.h"
#include "app/services/serviceeventbus.h"
#include "app/services/syncerrorservice.h"
#include "app/services/syncservice.h"
#include "app/services/translationservice.h"
#include "app/services/updatenotifier.h"
#include "app/services/updaterestartcoordinator.h"
#include "app/services/updatestatusservice.h"
#include "app/services/userservice.h"
#include "app/settings/advancedsyncscontroller.h"
#include "app/settings/drivemanagementcontroller.h"
#include "app/settings/excludedfolderscontroller.h"
#include "app/settings/settingswindowcontroller.h"
#include "app/settings/settingssyncactivationcontroller.h"
#include "app/systraycontroller.h"
#include "app/useractions/useractionlog.h"
#include "communicationlayer/ipcclient.h"
#include "communicationlayer/signaldispatcher.h"
#include "ui/chrome/windowdecorationcontroller.h"

#include <QApplication>
#include <QIcon>
#include <QLoggingCategory>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QWindow>

#include <optional>

namespace KDC {

Q_DECLARE_LOGGING_CATEGORY(lcAppClientLinux)

/**
 * @brief Composition root for the Linux GUI client.
 *
 * Owns and wires the process-long application layers:
 * - IPC transport, server-signal dispatch, and the typed communication facade.
 * - AppCache, ActivityStore, ParametersStore, their live push pipeline, and the two-branch bootstrap population.
 * - Application services, action tracking, transient service events, and Sentry coordination.
 * - Main selection, navigation, sidebar, Home, Activities, Storage, global dialogs, and the ephemeral onboarding-session manager.
 * - Linux system tray, network observation, frameless-window integration, translations, and the QML runtime.
 *
 * Construction configures logging, translations, application identity, the system tray, signal connections, and the QML
 * engine before initiating the IPC connection to the server.
 */
class AppClientLinux : public QApplication {
        Q_OBJECT

    public:
        explicit AppClientLinux(int &argc, char **argv);

        /**
         * Provides access to the signal dispatcher for registering server signal handlers.
         * Call registerHandler() on the returned dispatcher before the IPC connection is established.
         */
        SignalDispatcher &signalDispatcher() { return _signalDispatcher; }
        CommService &serverCommService() { return _serverCommService; }
        AppCache &appCache() { return _appCache; }
        MainSelectionStore &mainSelectionStore() { return _mainSelectionStore; }
        ParametersStore &parametersStore() { return _parametersStore; }
        ParametersService &parametersService() { return _parametersService; }
        AppRouter &appRouter() { return _appRouter; }
        ServiceActionTracker &serviceActionTracker() { return _serviceActionTracker; }
        ServiceEventBus &serviceEventBus() { return _serviceEventBus; }

    signals:
        /** Emitted once the first IPC connection to the server has been successfully established. */
        void ipcConnected();
        /** Emitted when the IPC connection is lost after having been established. Considered fatal. */
        void ipcDisconnected();

    private:
        static void setupLogging();
        static void configureLogger();
        static void logApplicationInformation();
        static void logSystemInformation();
        static void logDisplayInformation();
        static void logQtInformation();
        static void logScreenInformation();
        void setupSystemTray();
        void setupSignalConnections();
        void setupQmlEngine(const QIcon &appIcon);
        void setupIpcConnection();
        void handleLaunchArguments();
        void handleIpcDisconnection();
        void handleBootstrapCompletion();
        void openSettingsWindow();
        void retranslatePresentation();
        void updateLoggerSettings();
        void requestQuit();
        void handleManyDeletesPresentationRequested();
        void handleNotificationAction(NotificationService::Action action);
        void openMainWindow();
        void openOnboardingFromHome();
        void openOnboardingLoginFromSettings();
        void restoreSettingsAfterOnboarding();
        void handleConfiguredSyncsChanged();
        void handleUpdateRequiredChanged();
        [[nodiscard]] bool hasConfiguredSyncs() const { return !_appCache.syncContexts().empty(); }

        IpcClient _ipcClient{this};
        SignalDispatcher _signalDispatcher{this};
        CommService _serverCommService{_ipcClient, _signalDispatcher, this};
        AppCache _appCache{this};
        ActivityStore _activityStore{this};
        ParametersStore _parametersStore{this};
        CachePipeline _cachePipeline{_serverCommService, _appCache, _activityStore, this};
        MainSelectionStore _mainSelectionStore{_appCache, this};
        SyncErrorsProjection _syncErrorsProjection{_appCache, _mainSelectionStore, this};
        MainSidebarController _mainSidebarController{_appCache, _mainSelectionStore, this};
        ParametersService _parametersService{_serverCommService, _parametersStore, this};
        ManyDeletesController _manyDeletesController{_serverCommService, _appCache, this};
        AppRouter _appRouter{this};
        ServiceActionTracker _serviceActionTracker{this};
        ServiceEventBus _serviceEventBus{this};
        ExclusionTemplateService _exclusionTemplateService{_serverCommService, _serviceEventBus, this};
        ActivityService _activityService{_serverCommService, _serviceActionTracker, _serviceEventBus, this};
        SentryService _sentryService{_parametersService, _appCache, _parametersStore, _serverCommService, this};
        MatomoService _matomoService{_parametersStore, this};
        UserActionLog _userActionLog{_matomoService, this};
        CachePopulator _cachePopulator{_serverCommService, _appCache, _parametersStore, this};
        UserService _userService{_serverCommService, _appCache, _serviceActionTracker, _serviceEventBus, this};
        SyncService _syncService{_serverCommService, _appCache, _cachePopulator, _serviceActionTracker, _serviceEventBus, this};
        SyncErrorService _syncErrorService{_serverCommService, _serviceActionTracker, _serviceEventBus, this};
        SettingsUserService _settingsUserService{_appCache, _userService, this};
        OnboardingSessionManager _onboardingSessionManager{
                _cachePopulator, _appCache, _serverCommService, _userService, _syncService, _serviceEventBus, this};
        DriveService _driveService{_serverCommService, _serviceActionTracker, _serviceEventBus, this};
        WindowDecorationController _windowDecorationController{this};
        SystemColorScheme _systemColorScheme{this};
        SystemTrayController _systemTrayController{_userActionLog, _systemColorScheme, this};
        NetworkStatusObserver _networkStatusObserver{this};
        SyncProgressState _syncProgressState{_mainSelectionStore, this};
        HomeController _homeController{_appCache,          _mainSelectionStore, _syncErrorsProjection,
                                       _syncService,       _appRouter,          _networkStatusObserver,
                                       _serverCommService, _syncProgressState,  this};
        SyncControlController _syncControlController{_appCache, _mainSelectionStore, _syncService, _networkStatusObserver, this};
        BlockingErrorController _blockingErrorController{_syncErrorsProjection, _mainSelectionStore, _syncService, _appRouter,
                                                         this};
        ActivitiesController _activitiesController{_activityStore,   _appCache,  _mainSelectionStore, _networkStatusObserver,
                                                   _activityService, _appRouter, _syncProgressState,  this};
        StorageController _storageController{_appCache, _mainSelectionStore, _serverCommService, this};
        SearchController _searchController{_serverCommService, _mainSelectionStore, this};
        TranslationService _translationService{_parametersStore, this};
        UpdateStatusService _updateStatusService{_serverCommService, _parametersStore, this};
        UpdateRestartCoordinator _updateRestartCoordinator{_updateStatusService, this};
        NotificationService _notificationService{this};
        UpdateNotifier _updateNotifier{_updateStatusService, _parametersStore, _notificationService, this};
        GeneralSettingsController _generalSettingsController{_parametersStore,     _parametersService, _translationService,
                                                             _updateStatusService, _appCache,          this};
        AdvancedSettingsController _advancedSettingsController{_parametersStore,   _parametersService,  _sentryService,
                                                               _serverCommService, _translationService, this};
        FileExclusionController _fileExclusionController{_exclusionTemplateService, this};
        NetworkSettingsController _networkSettingsController{_parametersStore, _parametersService, _translationService, this};
        SettingsSyncActivationController _settingsSyncActivationController{_appCache,       _serverCommService, _syncService,
                                                                           _cachePopulator, _serviceEventBus,   this};
        // Declared before DriveManagementController, which preloads it.
        ExcludedFoldersController _excludedFoldersController{_appCache, _serverCommService, this};
        DriveManagementController _driveManagementController{_appCache, _serverCommService, _syncService,
                                                             _excludedFoldersController, this};
        AdvancedSyncsController _advancedSyncsController{_appCache, _serverCommService, _syncService, this};
        SettingsWindowController _settingsWindowController{_generalSettingsController,
                                                           _advancedSettingsController,
                                                           _fileExclusionController,
                                                           _networkSettingsController,
                                                           _settingsSyncActivationController,
                                                           _driveManagementController,
                                                           this};
        // Declared after SettingsWindowController, which opens the file exclusions, and after SyncErrorsProjection, which
        // must apply a change of synchronization before the error list reads it.
        SyncErrorActionHandler _syncErrorActionHandler{_syncService, _syncErrorService, _settingsWindowController, this};
        ErrorsPageController _errorsPageController{_syncErrorsProjection,
                                                   _mainSelectionStore,
                                                   _syncService,
                                                   _syncErrorService,
                                                   _syncErrorActionHandler,
                                                   *_appRouter.activitiesNavigation(),
                                                   this};
        QPointer<QWindow> _settingsWindow;
        QQmlApplicationEngine _qmlEngine;
        bool _bootstrapCompleted{false};
        bool _mainWindowActivationPending{false};
        bool _mainWindowDismissedDuringBootstrap{false};
        bool _preferSetupHomeWhenUnconfigured{false};
        bool _hadConfiguredSync{false};
        bool _quitPending{false};
        bool _restoreSettingsAfterOnboarding{false};
        bool _settingsActivationPending{false};
        std::optional<bool> _appliedPurgeOldLogs;
};

} // namespace KDC
