if (NOT CMAKE_SYSTEM_NAME STREQUAL "Linux") # This project should only be loaded on Linux
    message(FATAL_ERROR "CMake panic - Trying to load the Linux-specific GUI project on a non-Linux system. ")
endif ()

project(${APPLICATION_CLIENTV4_EXECUTABLE} LANGUAGES C CXX)


find_package(Qt6 6.12 REQUIRED COMPONENTS
        Core Concurrent DBus Gui Network Qml Quick Sql Widgets QuickControls2 QuickEffects LinguistTools)
# The Linux client runs on X11 and Wayland: without one of them, its window integration would silently drop.
foreach (qt_feature IN ITEMS xcb wayland)
    if (NOT QT_FEATURE_${qt_feature})
        message(FATAL_ERROR "The Linux v4 client requires a Qt build with the '${qt_feature}' feature.")
    endif ()
endforeach ()
# Private Wayland window interface (custom shadow margins, see ui/chrome/windowdecorationcontroller.cpp). Qt is always
# bundled with the application, so the private ABI is the one the client was built against.
# The private API warning does not apply: the client never runs with another Qt.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.12 REQUIRED COMPONENTS GuiPrivate)
find_package(X11 REQUIRED COMPONENTS Xext xcb)
find_package(keychain REQUIRED) # TLS certificate read by communicationlayer/tlscerthelper.cpp
find_package(OpenSSL 3.6.2 REQUIRED COMPONENTS Crypto) # OAuth secure random values in app/onboarding/oauthloginservice.cpp

# Matomo tracking SDK (git submodule), built as a static library (BUILD_SHARED_LIBS is FALSE) and only when linked.
add_subdirectory(${CMAKE_SOURCE_DIR}/src/3rdparty/matomo-sdk-qt ${CMAKE_BINARY_DIR}/3rdparty/matomo-sdk-qt EXCLUDE_FROM_ALL)

qt_standard_project_setup(REQUIRES 6.12)

set(QT_QML_GENERATE_QMLLS_INI ON)


set(GUI_SOURCE_FILES # C++ files for the GUI application
        main.cpp
        appclientlinux.cpp
        appclientlinux.h
        app/appconstants.h
        app/applicationidentity.cpp
        app/logger.cpp
        app/applicationidentity.h
        app/logger.h
        app/clientsettings.cpp
        app/clientsettings.h
        app/fileformat.cpp
        app/fileformat.h
        app/fileiconresolver.cpp
        app/fileiconresolver.h
        app/svginfo.cpp
        app/svginfo.h
        app/cache/activitystore.cpp
        app/cache/activitystore.h
        app/cache/appcache.cpp
        app/cache/appcache.h
        app/cache/appcachegraph.cpp
        app/cache/appcachequeries.cpp
        app/cache/cachepipeline.cpp
        app/cache/cachepipeline.h
        app/cache/cachetypes.h
        app/cache/mainselectionstore.cpp
        app/cache/mainselectionstore.h
        app/cache/onboardingstate.cpp
        app/cache/onboardingstate.h
        app/cache/parametersstore.cpp
        app/cache/parametersstore.h
        app/cache/syncerrorsprojection.cpp
        app/cache/syncerrorsprojection.h
        app/desktop/filemanager.cpp
        app/desktop/filemanager.h
        app/desktop/notificationservice.cpp
        app/desktop/notificationservice.h
        app/desktop/systemcolorscheme.cpp
        app/desktop/systemcolorscheme.h
        app/dialogs/manydeletescontroller.cpp
        app/dialogs/manydeletescontroller.h
        app/errors/blockingerrorresolver.cpp
        app/errors/blockingerrorresolver.h
        app/errors/inotifywatchlimit.cpp
        app/errors/inotifywatchlimit.h
        app/errors/syncerrorcatalog.cpp
        app/errors/syncerrorcatalog.h
        app/errors/syncerrorclassifier.cpp
        app/errors/syncerrorclassifier.h
        app/errors/syncerrorkind.h
        app/mainwindow/mainsidebarcontroller.cpp
        app/mainwindow/mainsidebarcontroller.h
        app/mainwindow/upselloffer.cpp
        app/mainwindow/upselloffer.h
        app/mainwindow/activitiescontroller.cpp
        app/mainwindow/activitiescontroller.h
        app/mainwindow/activitylistmodel.cpp
        app/mainwindow/activitylistmodel.h
        app/mainwindow/blockingerrorcontroller.cpp
        app/mainwindow/blockingerrorcontroller.h
        app/mainwindow/conflictlistmodel.cpp
        app/mainwindow/conflictlistmodel.h
        app/mainwindow/conflictspagecontroller.cpp
        app/mainwindow/conflictspagecontroller.h
        app/mainwindow/conflictversioncontroller.cpp
        app/mainwindow/conflictversioncontroller.h
        app/mainwindow/errorlistmodel.cpp
        app/mainwindow/errorlistmodel.h
        app/mainwindow/errorspagecontroller.cpp
        app/mainwindow/errorspagecontroller.h
        app/mainwindow/homecontroller.cpp
        app/mainwindow/homecontroller.h
        app/mainwindow/homestateresolver.cpp
        app/mainwindow/homestateresolver.h
        app/mainwindow/networkstatusobserver.cpp
        app/mainwindow/networkstatusobserver.h
        app/mainwindow/searchcontroller.cpp
        app/mainwindow/searchcontroller.h
        app/mainwindow/searchresultmodel.cpp
        app/mainwindow/searchresultmodel.h
        app/mainwindow/sharelinkcontroller.cpp
        app/mainwindow/sharelinkcontroller.h
        app/mainwindow/storage/storagecontroller.cpp
        app/mainwindow/storage/storagecontroller.h
        app/mainwindow/storage/storagemeasurecache.cpp
        app/mainwindow/storage/storagemeasurecache.h
        app/mainwindow/storage/storagescanner.cpp
        app/mainwindow/storage/storagescanner.h
        app/mainwindow/synccontrolcontroller.cpp
        app/mainwindow/synccontrolcontroller.h
        app/mainwindow/synccontrolstate.h
        app/mainwindow/syncerroractionhandler.cpp
        app/mainwindow/syncerroractionhandler.h
        app/mainwindow/syncerrorexplanationcontroller.cpp
        app/mainwindow/syncerrorexplanationcontroller.h
        app/mainwindow/syncprogressstate.cpp
        app/mainwindow/syncprogressstate.h
        app/mainwindow/syncselectormodel.cpp
        app/mainwindow/syncselectormodel.h
        app/navigation/activitiesnavigation.cpp
        app/navigation/activitiesnavigation.h
        app/navigation/approuter.cpp
        app/navigation/approuter.h
        app/navigation/mainwindowactivationdecision.cpp
        app/navigation/mainwindowactivationdecision.h
        app/onboarding/availabledrivesmodel.cpp
        app/onboarding/availabledrivesmodel.h
        app/onboarding/driveselectioncontroller.cpp
        app/onboarding/driveselectioncontroller.h
        app/onboarding/onboardingentrydecision.cpp
        app/onboarding/onboardingentrydecision.h
        app/onboarding/onboardingdefaultpathresolver.cpp
        app/onboarding/onboardingdefaultpathresolver.h
        app/onboarding/onboardingflowcontroller.cpp
        app/onboarding/onboardingflowcontroller.h
        app/onboarding/onboardinglogincoordinator.cpp
        app/onboarding/onboardinglogincoordinator.h
        app/onboarding/onboardingsyncconfigurationcontroller.cpp
        app/onboarding/onboardingsyncconfigurationcontroller.h
        app/onboarding/onboardingsession.cpp
        app/onboarding/onboardingsession.h
        app/onboarding/onboardingsessionmanager.cpp
        app/onboarding/onboardingsessionmanager.h
        app/onboarding/onboardingsynccreationcoordinator.cpp
        app/onboarding/onboardingsynccreationcoordinator.h
        app/onboarding/selectedsyncconfigurationsmodel.cpp
        app/onboarding/selectedsyncconfigurationsmodel.h
        app/onboarding/oauthloginservice.cpp
        app/onboarding/oauthloginservice.h
        app/syncconfiguration/localpaths.cpp
        app/syncconfiguration/localpaths.h
        app/syncconfiguration/remotefoldertreemodel.cpp
        app/syncconfiguration/remotefoldertreemodel.h
        app/syncconfiguration/remotefolderpickermodel.cpp
        app/syncconfiguration/remotefolderpickermodel.h
        app/syncconfiguration/remotefolderprovider.cpp
        app/syncconfiguration/remotefolderprovider.h
        app/syncconfiguration/remotefolderorder.cpp
        app/syncconfiguration/remotefolderorder.h
        communicationlayer/ipcclient.cpp
        communicationlayer/ipcclient.h
        communicationlayer/serversignalsequencer.cpp
        communicationlayer/serversignalsequencer.h
        communicationlayer/signaldispatcher.cpp
        communicationlayer/signaldispatcher.h
        communicationlayer/tlscerthelper.cpp
        communicationlayer/tlscerthelper.h
        app/services/commservice.cpp
        app/services/commservice.h
        app/services/activityservice.cpp
        app/services/activityservice.h
        app/services/cachepopulator.cpp
        app/services/cachepopulator.h
        app/services/settingsuserservice.cpp
        app/services/settingsuserservice.h
        app/services/driveservice.cpp
        app/services/driveservice.h
        app/services/exclusiontemplateservice.cpp
        app/services/exclusiontemplateservice.h
        app/services/settingsservicebindings.cpp
        app/services/parametersservice.cpp
        app/services/parametersservice.h
        app/services/serviceactiontracker.cpp
        app/services/serviceactiontracker.h
        app/services/serviceeventbus.cpp
        app/services/serviceeventbus.h
        app/services/matomoservice.cpp
        app/services/matomoservice.h
        app/services/releasenotesservice.cpp
        app/services/releasenotesservice.h
        app/services/sentryservice.cpp
        app/services/sentryservice.h
        app/services/syncerrorservice.cpp
        app/services/syncerrorservice.h
        app/services/syncservice.cpp
        app/services/syncservice.h
        app/services/translationservice.cpp
        app/services/translationservice.h
        app/services/updatenotifier.cpp
        app/services/updatenotifier.h
        app/services/updaterestartcoordinator.cpp
        app/services/updaterestartcoordinator.h
        app/services/updatestatusservice.cpp
        app/services/updatestatusservice.h
        app/services/userservice.cpp
        app/services/userservice.h
        app/settings/generalsettingscontroller.cpp
        app/settings/generalsettingscontroller.h
        app/settings/settingsusersmodel.cpp
        app/settings/settingsusersmodel.h
        app/settings/userdrivesmodel.cpp
        app/settings/userdrivesmodel.h
        app/settings/advancedsettingscontroller.cpp
        app/settings/advancedsettingscontroller.h
        app/settings/exclusionrulemodel.cpp
        app/settings/exclusionrulemodel.h
        app/settings/fileexclusioncontroller.cpp
        app/settings/fileexclusioncontroller.h
        app/settings/networksettingscontroller.cpp
        app/settings/networksettingscontroller.h
        app/settings/settingswindowcontroller.cpp
        app/settings/settingswindowcontroller.h
        app/settings/settingssyncactivationcontroller.cpp
        app/settings/settingssyncactivationcontroller.h
        app/settings/advancedsynccreationcontroller.cpp
        app/settings/advancedsynccreationcontroller.h
        app/settings/advancedsynclistmodel.cpp
        app/settings/advancedsynclistmodel.h
        app/settings/advancedsyncscontroller.cpp
        app/settings/advancedsyncscontroller.h
        app/settings/drivemanagementcontroller.cpp
        app/settings/drivemanagementcontroller.h
        app/settings/excludedfolderscontroller.cpp
        app/settings/excludedfolderscontroller.h
        app/systraycontroller.cpp
        app/systraycontroller.h
        app/useractions/analyticscatalog.cpp
        app/useractions/analyticscatalog.h
        app/useractions/useractionlog.cpp
        app/useractions/useractionlog.h
        ui/chrome/windowdecorationcontroller.cpp
        ui/chrome/windowdecorationcontroller.h
)

set(GUI_QML_SINGLETON_FILES # QML singletons (tokens, theme, etc.)
        ui/ThemeMode.qml
        ui/tokens/IKColors.qml
        ui/tokens/IKSpacing.qml
        ui/tokens/IKRadius.qml
        ui/tokens/IKShadows.qml
        ui/tokens/IKWindow.qml
        ui/tokens/IKFonts.qml
        ui/tokens/IKIconSizes.qml
        ui/tokens/IKActivities.qml
        ui/tokens/IKCheckBoxTokens.qml
        ui/tokens/IKLinkTokens.qml
        ui/tokens/IKOnboarding.qml
        ui/tokens/IKMainWindow.qml
        ui/tokens/IKModalTokens.qml
        ui/tokens/IKSettings.qml
        ui/tokens/IKSearch.qml
        ui/tokens/IKStorage.qml
        ui/tokens/IKSyncConfiguration.qml
        ui/tokens/IKBlockingStateTokens.qml
        ui/tokens/IKWaiting.qml
        ui/windows/main/errors/ErrorTexts.qml
)

set_source_files_properties(${GUI_QML_SINGLETON_FILES} PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

set(GUI_GENERATED_QML_FILES
        ui/windows/main/home/animations/HomeIdleAnimation.qml
        ui/windows/main/home/animations/HomeOfflineAnimation.qml
        ui/windows/main/home/animations/HomePausedAnimation.qml
        ui/windows/main/home/animations/HomeSyncingAnimation.qml
        ui/windows/onboarding/animations/LoaderStrokeAnimation.qml
        ui/windows/onboarding/animations/SyncFileDarkAnimation.qml
        ui/windows/onboarding/animations/SyncFileLightAnimation.qml
)

set_source_files_properties(${GUI_GENERATED_QML_FILES} PROPERTIES QT_QML_SKIP_QMLLINT TRUE)

set(GUI_QML_FILES # .qml files for the app
        ui/Main.qml
        ui/components/IKComboBox.qml
        ui/components/IKSwitch.qml
        ui/windows/settings/AddExclusionRuleDialog.qml
        ui/windows/settings/AddAdvancedSyncDialog.qml
        ui/windows/settings/AdvancedSyncCard.qml
        ui/windows/settings/AdvancedSyncsView.qml
        ui/windows/settings/DeleteSyncDialog.qml
        ui/windows/settings/DisconnectAccountDialog.qml
        ui/windows/settings/DriveManagementView.qml
        ui/windows/settings/UserCard.qml
        ui/windows/settings/UserDriveRow.qml
        ui/windows/settings/UsersSettingsView.qml
        ui/windows/settings/AdvancedSettingsView.qml
        ui/windows/settings/DataManagementView.qml
        ui/windows/settings/DebugSettingsView.qml
        ui/windows/settings/ExclusionRuleRow.qml
        ui/windows/settings/FileExclusionsView.qml
        ui/windows/settings/GeneralSettingsView.qml
        ui/windows/settings/NetworkSettingsView.qml
        ui/windows/settings/ProxyConnectionFailureDialog.qml
        ui/windows/settings/SettingsGroup.qml
        ui/windows/settings/SettingsInfoButton.qml
        ui/windows/settings/SettingsInformationDialog.qml
        ui/windows/settings/SettingsNavigationHeader.qml
        ui/windows/settings/SettingsNavigationPane.qml
        ui/windows/settings/SettingsNavigationRow.qml
        ui/windows/settings/SettingsRow.qml
        ui/windows/settings/SettingsSupportIcon.qml
        ui/windows/settings/SettingsWindow.qml
        ui/windows/settings/ExcludedFoldersView.qml
        ui/windows/settings/ExcludedFoldersDeletionDialog.qml
        ui/windows/settings/SyncSelectionRow.qml
        ui/windows/settings/SendDebugLogsDialog.qml
        ui/windows/settings/BetaProgramDialog.qml
        ui/windows/settings/TrackingConsentView.qml
        ui/chrome/IKShadowedWindow.qml
        ui/chrome/IKWindowControlButton.qml
        ui/chrome/IKWindowHeader.qml
        ui/chrome/IKWindowMenuHandler.qml
        ui/chrome/IKWindowResizeHandles.qml
        ui/components/IKBadge.qml
        ui/components/IKBlockingState.qml
        ui/components/IKAvatar.qml
        ui/components/IKCheckBox.qml
        ui/components/IKCheckMark.qml
        ui/components/IKConfirmationDialog.qml
        ui/components/IKDriveIcon.qml
        ui/components/IKFocusFollower.qml
        ui/components/IKLinkButton.qml
        ui/components/IKLoadingSpinner.qml
        ui/components/IKModal.qml
        ui/components/IKModalButton.qml
        ui/components/IKSearchField.qml
        ui/components/IKSidebarItem.qml
        ui/components/IKDriveSyncSelectorItem.qml
        ui/components/IKSyncIcon.qml
        ui/components/IKToolTip.qml
        ui/components/IKTintedIcon.qml
        ui/components/IKErrorBanner.qml
        ui/components/IKInformationBlock.qml
        ui/components/IKUpsellBackground.qml
        ui/components/IKUpsellButton.qml
        ui/components/IKUpsellLogo.qml
        ui/features/syncconfiguration/RemoteFolderTree.qml
        ui/features/syncconfiguration/RemoteFolderPicker.qml
        ui/features/syncconfiguration/RemoteFolderIcon.qml
        ui/features/syncconfiguration/SyncConfigurationDialog.qml
        ui/features/syncconfiguration/SyncConfigurationDrivePage.qml
        ui/features/syncconfiguration/SyncConfigurationErrorBlock.qml
        ui/features/syncconfiguration/SyncConfigurationFolderPage.qml
        ui/features/syncconfiguration/SyncConfigurationSummaryPage.qml
        ui/dialogs/GlobalModalHost.qml
        ui/dialogs/ManyDeletesDialog.qml
        ui/dialogs/ManyDeletesFileList.qml
        ui/windows/main/MainToolbar.qml
        ui/windows/main/MainWindowView.qml
        ui/windows/main/SyncControlMenu.qml
        ui/windows/main/SyncProgressText.qml
        ui/windows/main/storage/StorageErrorState.qml
        ui/windows/main/storage/StorageLegendEntry.qml
        ui/windows/main/storage/StorageSegment.qml
        ui/windows/main/storage/StorageSyncCard.qml
        ui/windows/main/storage/StorageSyncChip.qml
        ui/windows/main/storage/StorageUsageCard.qml
        ui/windows/main/storage/StorageView.qml
        ui/windows/main/activities/ActivitiesEmptyState.qml
        ui/windows/main/activities/ActivitiesFilterMenu.qml
        ui/windows/main/activities/ActivitiesHeader.qml
        ui/windows/main/activities/ActivitiesListPage.qml
        ui/windows/main/activities/ActivitiesTable.qml
        ui/windows/main/activities/ActivitiesTableHeader.qml
        ui/windows/main/activities/ActivitiesView.qml
        ui/windows/main/activities/ActivityFileIcon.qml
        ui/windows/main/activities/ActivityOptionsMenu.qml
        ui/windows/main/activities/ActivityProgressRing.qml
        ui/windows/main/activities/ActivityRow.qml
        ui/windows/main/activities/ActivitySourceIcon.qml
        ui/windows/main/activities/ActivityStatusIcon.qml
        ui/windows/main/activities/ShareLinkDialog.qml
        ui/windows/main/activities/ShareLinkNotice.qml
        ui/windows/main/activities/ShareLinkRow.qml
        ui/windows/main/activities/ShareLinkUpsellBanner.qml
        ui/windows/main/blockingerror/BlockingErrorDriveLabel.qml
        ui/windows/main/blockingerror/BlockingErrorView.qml
        ui/windows/main/errors/ConflictListRow.qml
        ui/windows/main/errors/ConflictStrategyCard.qml
        ui/windows/main/errors/ConflictVersionCard.qml
        ui/windows/main/errors/ConflictVersionDialog.qml
        ui/windows/main/errors/ConflictsListPage.qml
        ui/windows/main/errors/ConflictsQuickPage.qml
        ui/windows/main/errors/ErrorCopyButton.qml
        ui/windows/main/errors/ErrorCopyLinkButton.qml
        ui/windows/main/errors/ErrorCopyablePath.qml
        ui/windows/main/errors/ErrorExplanationDialog.qml
        ui/windows/main/errors/ErrorItemChip.qml
        ui/windows/main/errors/ErrorLinkText.qml
        ui/windows/main/errors/ErrorRow.qml
        ui/windows/main/errors/ErrorsPage.qml
        ui/windows/main/home/HomeGreeting.qml
        ui/windows/main/home/HomeStatusPanel.qml
        ui/windows/main/home/HomeView.qml
        ui/windows/main/home/shortcuts/DriveWebShortcutsView.qml
        ui/windows/main/home/shortcuts/HomeAccountAvatar.qml
        ui/windows/main/home/shortcuts/HomeWebShortcutButton.qml
        ui/windows/main/home/states/HomeLoadingState.qml
        ui/windows/main/home/states/HomeOfflineState.qml
        ui/windows/main/home/states/HomePausedState.qml
        ui/windows/main/home/states/HomeSetupRequiredState.qml
        ui/windows/main/home/states/HomeStateContent.qml
        ui/windows/main/home/states/HomeStatusVisual.qml
        ui/windows/main/home/states/HomeSyncingState.qml
        ui/windows/main/home/states/HomeUpToDateState.qml
        ui/windows/main/search/SearchDialog.qml
        ui/windows/main/search/SearchField.qml
        ui/windows/main/search/SearchPlaceholderRows.qml
        ui/windows/main/search/SearchResultRow.qml
        ui/windows/main/search/SearchStateView.qml
        ui/windows/main/sidebar/SidebarHeaderView.qml
        ui/windows/main/sidebar/SidebarUpsellCard.qml
        ui/windows/main/sidebar/SidebarView.qml
        ui/windows/main/sidebar/SyncSelectorView.qml
        ${GUI_GENERATED_QML_FILES}
        ui/windows/onboarding/DriveCellView.qml
        ui/windows/onboarding/DriveIconView.qml
        ui/windows/onboarding/DriveSelectionView.qml
        ui/windows/onboarding/DrivesListView.qml
        ui/windows/onboarding/LabeledAvatarView.qml
        ui/windows/onboarding/LoginView.qml
        ui/windows/onboarding/NoDriveAvailableView.qml
        ui/windows/onboarding/OnboardingAnimationsView.qml
        ui/windows/onboarding/OnboardingWindow.qml
        ui/windows/onboarding/ReadyView.qml
        ui/windows/onboarding/SynchronizationView.qml
        ui/windows/updaterequired/UpdateRequiredView.qml
        ui/windows/waiting/WaitingView.qml
        ${GUI_QML_SINGLETON_FILES}
)

set(GUI_QML_RESOURCE_FILES # Resources for the QML files (e.g. qmldir, js files, etc.)
        # TODO ui/Theme.js / ui/qmldir
)

set(GUI_ASSETS # Assets for the app (e.g. svg, png, lottie.json, etc.)
        ui/assets/settings/advanced.svg
        ui/assets/settings/folder-circle-plus.svg
        ui/assets/settings/chevron-left.svg
        ui/assets/settings/chevron-right.svg
        ui/assets/settings/general.svg
        ui/assets/settings/information.svg
        ui/assets/settings/matomo-logo.svg
        ui/assets/settings/matomo-logo-dark.svg
        ui/assets/settings/sentry-logo.svg
        ui/assets/settings/sentry-logo-dark.svg
        ui/assets/settings/single-user.svg
        ui/assets/settings/user-sync.svg
        ui/assets/main/activities.svg
        ui/assets/main/activities/empty.svg
        ui/assets/main/activities/empty-dark.svg
        ui/assets/main/activities/file-3d.svg
        ui/assets/main/activities/file-3d-dark.svg
        ui/assets/main/activities/file.svg
        ui/assets/main/activities/file-dark.svg
        ui/assets/main/activities/file-audio.svg
        ui/assets/main/activities/file-audio-dark.svg
        ui/assets/main/activities/file-chart.svg
        ui/assets/main/activities/file-chart-dark.svg
        ui/assets/main/activities/file-code.svg
        ui/assets/main/activities/file-code-dark.svg
        ui/assets/main/activities/file-diagram.svg
        ui/assets/main/activities/file-diagram-dark.svg
        ui/assets/main/activities/file-font.svg
        ui/assets/main/activities/file-font-dark.svg
        ui/assets/main/activities/file-grid.svg
        ui/assets/main/activities/file-grid-dark.svg
        ui/assets/main/activities/file-image.svg
        ui/assets/main/activities/file-image-dark.svg
        ui/assets/main/activities/file-pdf.svg
        ui/assets/main/activities/file-pdf-dark.svg
        ui/assets/main/activities/file-text.svg
        ui/assets/main/activities/file-text-dark.svg
        ui/assets/main/activities/file-video.svg
        ui/assets/main/activities/file-video-dark.svg
        ui/assets/main/activities/file-zip.svg
        ui/assets/main/activities/file-zip-dark.svg
        ui/assets/main/activities/filter-all-activities.svg
        ui/assets/main/activities/filter-this-computer.svg
        ui/assets/main/activities/dots-vertical.svg
        ui/assets/main/activities/fix-errors.svg
        ui/assets/main/activities/open-local.svg
        ui/assets/main/activities/open-online.svg
        ui/assets/main/activities/share.svg
        ui/assets/main/activities/share/globe.svg
        ui/assets/main/activities/share/lock.svg
        ui/assets/main/activities/share/stop-hand.svg
        ui/assets/main/activities/source-computer.svg
        ui/assets/main/activities/source-web.svg
        ui/assets/main/activities/status-error.svg
        ui/assets/main/activities/status-synchronized-outline.svg
        ui/assets/main/arrow-right.svg
        ui/assets/main/blockingerror/door-arrow-right.svg
        ui/assets/main/blockingerror/moon-sleep.svg
        ui/assets/main/blockingerror/sun.svg
        ui/assets/main/blockingerror/warning.svg
        ui/assets/main/blockingerror/wrench.svg
        ui/assets/main/chevron-down.svg
        ui/assets/main/copy.svg
        ui/assets/main/errors/circle-check.svg
        ui/assets/main/errors/clock.svg
        ui/assets/main/errors/cloud.svg
        ui/assets/main/errors/computer.svg
        ui/assets/main/errors/eye.svg
        ui/assets/main/folder.svg
        ui/assets/main/folder-shared.svg
        ui/assets/main/folder-users.svg
        ui/assets/main/house.svg
        ui/assets/main/home/cog.svg
        ui/assets/main/home/circle-cross.svg
        ui/assets/main/home/folder-share.svg
        ui/assets/main/home/hard-drive.svg
        ui/assets/main/home/headphones.svg
        ui/assets/main/home/kdrive-folders-stacked.svg
        ui/assets/main/home/kdrive-outline.svg
        ui/assets/main/home/kdrive-product.svg
        ui/assets/main/home/pause.svg
        ui/assets/main/home/play.svg
        ui/assets/main/home/search.svg
        ui/assets/main/home/star.svg
        ui/assets/main/home/status-setup-drawer.svg
        ui/assets/main/home/trash.svg
        ui/assets/main/search/empty.svg
        ui/assets/main/search/empty-dark.svg
        ui/assets/main/storage.svg
        ui/assets/main/storage/cart-add.svg
        ui/assets/main/storage/subscription-kdrive.svg
        ui/assets/main/storage/subscription-kdrive-dark.svg
        ui/assets/main/storage/subscription-ksuite-pro.svg
        ui/assets/main/storage/subscription-ksuite-pro-dark.svg
        ui/assets/main/storage/subscription-myksuite.svg
        ui/assets/main/storage/subscription-myksuite-dark.svg
        ui/assets/main/storage/subscription-myksuite-plus.svg
        ui/assets/main/storage/subscription-myksuite-plus-dark.svg
        ui/assets/main/storage/unavailable.svg
        ui/assets/main/triangle-alert.svg
        ui/assets/main/upsell/ksuite-plus-logo.svg
        ui/assets/main/upsell/ksuite-plus-logo-dark.svg
        ui/assets/main/upsell/ksuite-pro-logo.svg
        ui/assets/main/upsell/upsell-gradient.svg
        ui/assets/onboarding/drive-icon-glyph.svg
        ui/assets/taskbar/logo_kdrive.svg
        ui/assets/tray/black/error.svg
        ui/assets/tray/black/neutral.svg
        ui/assets/tray/black/notif.svg
        ui/assets/tray/black/pause.svg
        ui/assets/tray/black/sync.svg
        ui/assets/tray/white/error.svg
        ui/assets/tray/white/neutral.svg
        ui/assets/tray/white/notif.svg
        ui/assets/tray/white/pause.svg
        ui/assets/tray/white/sync.svg
        ui/assets/updaterequired/folders-stack-arrows-counterclockwise.svg
        ui/assets/updaterequired/folders-stack-arrows-counterclockwise-dark.svg
)


qt_add_executable(${APPLICATION_CLIENTV4_EXECUTABLE}
        ${GUI_SOURCE_FILES}
)

# Debug-only error simulator, enabled with KDRIVE_SIMULATE_ERRORS.
target_sources(${APPLICATION_CLIENTV4_EXECUTABLE} PRIVATE
        $<$<CONFIG:Debug>:${CMAKE_CURRENT_SOURCE_DIR}/app/devtools/errorsimulator.cpp>
        $<$<CONFIG:Debug>:${CMAKE_CURRENT_SOURCE_DIR}/app/devtools/errorsimulator.h>
)

set_target_properties(${APPLICATION_CLIENTV4_EXECUTABLE} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${BIN_OUTPUT_DIRECTORY}
)

# Single source of truth for the QML module URI: the C++ side reads it through
# KDRIVE_QML_MODULE_URI (see AppConstants::Qml::moduleUri in app/appconstants.h).
set(KDRIVE_QML_MODULE_URI kDrive.UI)

qt_add_qml_module(${APPLICATION_CLIENTV4_EXECUTABLE}
        URI ${KDRIVE_QML_MODULE_URI}
        VERSION 1.0
        QML_FILES
        ${GUI_QML_FILES}
        RESOURCES
        ${GUI_QML_RESOURCE_FILES}
)

option(NO_MSG_HANDLER "Keep the default Qt message handler in the Linux client" OFF)
target_compile_definitions(${APPLICATION_CLIENTV4_EXECUTABLE} PRIVATE
        $<$<BOOL:${NO_MSG_HANDLER}>:NO_MSG_HANDLER=1>
        KDRIVE_QML_MODULE_URI="${KDRIVE_QML_MODULE_URI}"
)

# Compile the .ts catalogs to .qm and embed them under :/i18n (loaded in setupTranslations()).
# The .ts files are owned by Loco: update them by running `import_loco`
# (https://github.com/Infomaniak/importloco) from src/gui4/linux, not the generated
# `update_translations` (lupdate) target.
file(GLOB CLIENT_TS_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/translations/client_*.ts")
qt_add_translations(${APPLICATION_CLIENTV4_EXECUTABLE}
        TS_FILES ${CLIENT_TS_FILES}
        RESOURCE_PREFIX "/i18n"
)

qt_add_resources(${APPLICATION_CLIENTV4_EXECUTABLE} "linux_gui_assets"
        PREFIX
        "/assets"
        BASE
        "ui/assets"
        FILES
        ${GUI_ASSETS}
)

target_link_libraries(${APPLICATION_CLIENTV4_EXECUTABLE} PRIVATE
        Qt6::Core
        Qt6::Concurrent
        Qt6::DBus
        Qt6::Gui
        Qt6::Network
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::QuickEffects
        Qt6::Sql     # Added because libcommon depends on it; Qt will warn if it's not linked.
        Qt6::Widgets
        ${libcommon_NAME}
        keychain::keychain
        MatomoQt::Core
        OpenSSL::Crypto
)

target_link_libraries(${APPLICATION_CLIENTV4_EXECUTABLE} PRIVATE
        Qt6::GuiPrivate
        X11::X11
        X11::Xext
        X11::xcb
)

target_include_directories(${APPLICATION_CLIENTV4_EXECUTABLE} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_SOURCE_DIR}/src # libcommon header files
)

# The generated QML type registration includes QML_ELEMENT headers by file name only:
# their directories must be on the include path. Keep this list in sync when declaring
# a QML type in a new directory, and keep including them by repo-relative path elsewhere.
target_include_directories(${APPLICATION_CLIENTV4_EXECUTABLE} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/app/desktop
        ${CMAKE_CURRENT_SOURCE_DIR}/app/useractions
)

install(TARGETS ${APPLICATION_CLIENTV4_EXECUTABLE}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# Named after QGuiApplication::desktopFileName() ("kDrive"), see app/applicationidentity.cpp.
set(APPLICATION_ICON_NAME "kdrive")
file(READ "${CMAKE_SOURCE_DIR}/kdrive.desktop.in" kdrive_desktop_template)
string(CONFIGURE "${kdrive_desktop_template}" kdrive_desktop @ONLY)
string(REPLACE "Type=Application\n" "Type=Application\nStartupWMClass=${APPLICATION_CLIENTV4_EXECUTABLE}\n"
        kdrive_desktop "${kdrive_desktop}")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/${APPLICATION_EXECUTABLE}.desktop" "${kdrive_desktop}")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${APPLICATION_EXECUTABLE}.desktop" DESTINATION ${DATADIR}/applications)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/taskbar/logo_kdrive.png"
        RENAME "${APPLICATION_ICON_NAME}.png"
        DESTINATION ${DATADIR}/icons/hicolor/256x256/apps
)

if(KDRIVE_DEPLOY_QT_RUNTIME)
    set_target_properties(${APPLICATION_CLIENTV4_EXECUTABLE} PROPERTIES
            INSTALL_RPATH "$ORIGIN/../lib"
    )

    # Qt has no catalogs for el, nb, and pt.
    # qlottievectorimage loads Lottie files at runtime: the animations are pre-generated QML, so the plugin is unused.
    qt_generate_deploy_script(
            TARGET ${APPLICATION_CLIENTV4_EXECUTABLE}
            NAME kdrive_linux_runtime
            OUTPUT_SCRIPT kdrive_deploy_script
            CONTENT "
if(QT_DEPLOY_PREFIX STREQUAL CMAKE_INSTALL_PREFIX
        AND CMAKE_INSTALL_PREFIX MATCHES \"^/(usr(/local)?)?/?$\")
    message(FATAL_ERROR \"Refusing to deploy the Qt runtime into /usr without DESTDIR\")
endif()
qt_deploy_qml_imports(TARGET ${APPLICATION_CLIENTV4_EXECUTABLE} PLUGINS_FOUND plugins_found)
qt_deploy_runtime_dependencies(
    EXECUTABLE \"$<TARGET_FILE:${APPLICATION_CLIENTV4_EXECUTABLE}>\"
    ADDITIONAL_EXECUTABLES \"$<TARGET_FILE:${APPLICATION_EXECUTABLE}>\"
    ADDITIONAL_MODULES \${plugins_found}
    GENERATE_QT_CONF
    NO_TRANSLATIONS
    INCLUDE_PLUGINS
        composeplatforminputcontextplugin
        ibusplatforminputcontextplugin
        qnetworkmanager
        qopensslbackend
        qsvg
        qsvgicon
        qwayland
        qt-plugin-wayland-egl
        qxcb
        qxcb-glx-integration
        qxdgdesktopportal
        xdg-shell
    EXCLUDE_PLUGINS qgtk3 qlottievectorimage
    EXCLUDE_PLUGIN_TYPES qmltooling egldeviceintegrations sqldrivers)
qt_deploy_translations(CATALOGS qtbase qtdeclarative LOCALES da de en es fi fr it nl pl pt_BR sv)
")
    install(SCRIPT "${kdrive_deploy_script}")
endif()
