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

#include "analyticscatalog.h"

#include <QHash>

#include <initializer_list>
#include <utility>

using namespace Qt::StringLiterals;

namespace KDC::AnalyticsCatalog {

namespace {

// Pairs of an id suffix and its Matomo name: the event name, or the category of a page view.
using NamesBySuffix = std::initializer_list<std::pair<QString, QString>>;

// Detail of the switches whose new state becomes the event value.
constexpr auto switchValueDetail = "value"_L1;

/**
 * Registers the events `<prefix>.<suffix>` of one Matomo category. `valueDetail`, when set, names the detail read as the
 * event value.
 */
void addEvents(QHash<QString, Event> &events, const QString &prefix, const QString &category, const NamesBySuffix names,
               const QString &valueDetail = {}) {
    for (const auto &[suffix, name]: names) {
        (void) events.insert(prefix + u'.' + suffix, {category, name, valueDetail});
    }
}

void addPageViews(QHash<QString, QString> &pageViews, const QString &prefix, const NamesBySuffix categories) {
    for (const auto &[suffix, category]: categories) {
        (void) pageViews.insert(suffix.isEmpty() ? prefix : prefix + u'.' + suffix, category);
    }
}

void addMainWindowEvents(QHash<QString, Event> &events) {
    addEvents(events, u"main.sidebar"_s, u"navBar"_s,
              {{u"home"_s, u"openHome"_s},
               {u"activities"_s, u"openActivity"_s},
               {u"storage"_s, u"openStorage"_s},
               {u"openSyncFolder"_s, u"openSyncDir"_s}});
    addEvents(events, u"main.toolbar"_s, u"navBar"_s, {{u"settings"_s, u"openSettings"_s}, {u"support"_s, u"openSupportWeb"_s}});
    addEvents(events, u"main.toolbar"_s, u"startPauseButton"_s,
              {{u"pauseSync"_s, u"pauseSync"_s}, {u"resumeSync"_s, u"startSync"_s}});
    addEvents(events, u"main.toolbar.syncMenu"_s, u"startPauseButton"_s,
              {{u"pauseSync"_s, u"pauseSync"_s},
               {u"resumeSync"_s, u"startSync"_s},
               {u"pauseAll"_s, u"pauseAllSyncs"_s},
               {u"resumeAll"_s, u"startAllSyncs"_s}});
    addEvents(events, u"main.sidebar.upsell"_s, u"upsell"_s,
              {{u"myKsuitePlus"_s, u"myKsuitePlus"_s}, {u"kSuitePro"_s, u"kSuitePro"_s}});
    addEvents(events, u"main.sidebar.syncSelector"_s, u"syncSelector"_s, {{u"select"_s, u"syncSelected"_s}});

    addEvents(events, u"main.home"_s, u"homePage"_s,
              {{u"shortcuts.favorites"_s, u"openFavoritesWeb"_s},
               {u"shortcuts.shared"_s, u"openSharedWeb"_s},
               {u"shortcuts.onlineDrive"_s, u"openKDriveWeb"_s},
               {u"shortcuts.trash"_s, u"openTrashWeb"_s},
               {u"errorBanner.showErrors"_s, u"openErrors"_s},
               {u"driveFullBanner.addStorage"_s, u"openStorage"_s},
               {u"serverErrorBanner.retry"_s, u"retrySync"_s},
               {u"primaryAction.showActivities"_s, u"openActivity"_s},
               {u"primaryAction.resumeSync"_s, u"startSync"_s},
               {u"primaryAction.signIn"_s, u"openSignInWeb"_s},
               {u"primaryAction.configureSync"_s, u"configureSync"_s},
               {u"avatar.userSettings"_s, u"openUserSettings"_s},
               {u"avatar.syncSettings"_s, u"openSyncSettings"_s}});

    addEvents(events, u"main.activities"_s, u"activityPage"_s,
              {{u"filterMenu.allActivities"_s, u"showAllActivities"_s},
               {u"filterMenu.thisComputer"_s, u"showMyActivities"_s},
               {u"errorBanner.fixAll"_s, u"openErrors"_s},
               {u"row.openFolder"_s, u"openItemFolder"_s},
               {u"options.openLocal"_s, u"openItem"_s},
               {u"options.openOnline"_s, u"openItemWeb"_s},
               {u"options.share"_s, u"openShareDialog"_s},
               {u"options.fixErrors"_s, u"openItemError"_s},
               {u"shareDialog.copyRestricted"_s, u"copyItemPrivateLink"_s},
               {u"shareDialog.copyPublic"_s, u"copyItemWebLink"_s}});
    addEvents(events, u"main.activities.shareDialog"_s, u"upsell"_s, {{u"upgrade"_s, u"shareLinkLimit"_s}});
    addEvents(events, u"main.activities.shareDialog"_s, u"shareLinkDialog"_s,
              {{u"close"_s, u"close"_s}, {u"escape"_s, u"closeWithEscape"_s}});

    addEvents(events, u"main.search"_s, u"search"_s, {{u"openLocal"_s, u"openItem"_s}, {u"openOnline"_s, u"openItemWeb"_s}});

    // Linux-only controls of the main window.
    addEvents(events, u"main"_s, u"navBar"_s,
              {{u"toolbar.search"_s, u"openSearch"_s}, {u"toolbar.back"_s, u"back"_s}, {u"mouseBack"_s, u"mouseBack"_s}});
    addEvents(events, u"main.toolbar"_s, u"startPauseButton"_s, {{u"syncMenu"_s, u"openMenu"_s}});
    addEvents(events, u"main.sidebar"_s, u"syncSelector"_s, {{u"syncSelector"_s, u"openSelector"_s}});
    addEvents(events, u"main.home"_s, u"homePage"_s,
              {{u"driveFullBanner.addStorage.dismiss"_s, u"closeStorageBanner"_s},
               {u"v4OnboardingBanner.faq"_s, u"openFaqWeb"_s},
               {u"v4OnboardingBanner.faq.dismiss"_s, u"closeOnboardingBanner"_s}});
    addEvents(events, u"main.activities"_s, u"activityPage"_s,
              {{u"filterMenu"_s, u"openFilterMenu"_s},
               {u"row.options"_s, u"openItemOptions"_s},
               {u"table.resizeColumn"_s, u"resizeColumn"_s},
               {u"table.resetColumn"_s, u"resetColumn"_s}});
    addEvents(events, u"main.search"_s, u"searchDialog"_s,
              {{u"escape"_s, u"closeWithEscape"_s},
               {u"field.clear"_s, u"clearSearch"_s},
               {u"retry"_s, u"retry"_s},
               {u"retryNextPage"_s, u"retryNextPage"_s}});
    addEvents(events, u"main.storage"_s, u"storagePage"_s,
              {{u"manageSync"_s, u"openSyncSettings"_s},
               {u"retry"_s, u"retry"_s},
               {u"upgradeSubscription"_s, u"openUpgradeWeb"_s}});
}

// The errors page, one `errors` event per error kind managed from its row, and the version conflicts pages.
void addErrorsEvents(QHash<QString, Event> &events) {
    addEvents(events, u"main.errors"_s, u"errorPage"_s,
              {{u"refresh"_s, u"refreshErrors"_s}, {u"showActivities"_s, u"openActivity"_s}});
    addEvents(events, u"main.errors.row"_s, u"errors"_s,
              {{u"conflicts"_s, u"manageMultipleConflicts"_s},
               {u"conflict"_s, u"manageSingleConflict"_s},
               {u"localAccess"_s, u"manageFileAccessError"_s},
               {u"notEnoughDiskSpace"_s, u"manageNotEnoughDiskSpace"_s},
               {u"systemNotEnoughDiskSpace"_s, u"manageNotEnoughDiskSpace"_s},
               {u"forbiddenChar"_s, u"manageUnsupportedChar"_s},
               {u"forbiddenCharEndWithSpace"_s, u"manageEndsWithSpace"_s},
               {u"forbiddenCharOnlySpaces"_s, u"manageSpaceOnly"_s},
               {u"nameLength"_s, u"manageFileNameTooLong"_s},
               {u"pathLength"_s, u"managePathTooLong"_s},
               {u"excludedByTemplate"_s, u"manageExcludedFile"_s},
               {u"fileRescued"_s, u"manageRescuedFile"_s},
               {u"quotaExceeded"_s, u"manageQuotaExceeded"_s},
               {u"invalidSyncDirAccess"_s, u"manageSyncDirAccessError"_s},
               {u"systemSyncDirAccess"_s, u"manageSyncDirAccessError"_s},
               {u"systemSyncDirDiskMissing"_s, u"manageSyncDirDiskMissing"_s},
               {u"dataSyncDirChanged"_s, u"manageSyncDirChanged"_s},
               {u"backErrorDriveAccess"_s, u"manageDriveAccessDenied"_s},
               {u"backErrorDriveAsleep"_s, u"manageDriveAsleep"_s},
               {u"backErrorDriveMaintenance"_s, u"manageDriveInMaintenance"_s},
               {u"backErrorDriveNotRenew"_s, u"manageDriveNotRenew"_s},
               {u"invalidToken"_s, u"manageInvalidToken"_s},
               {u"notEnoughINotifyWatches"_s, u"manageNotEnoughINotifyWatches"_s},
               {u"unknown"_s, u"manageUnexpectedError"_s}});

    addEvents(events, u"main.conflicts.quick"_s, u"batchConflictResolutionPage"_s,
              {{u"apply"_s, u"apply"_s}, {u"manageIndividually"_s, u"openIndividualResolution"_s}});
    addEvents(events, u"main.conflicts.list"_s, u"individualConflictResolutionPage"_s,
              {{u"startChoices"_s, u"startChoices"_s}, {u"chooseVersion"_s, u"manageSingleConflict"_s}});
    addEvents(events, u"main.conflicts.versionDialog"_s, u"errors"_s,
              {{u"open"_s, u"showConflictVersion"_s}, {u"validate"_s, u"validateConflictResolution"_s}});

    // Waking up the drive opens it on the web.
    addEvents(events, u"main.blockingError"_s, u"asleepErrorPage"_s, {{u"asleep.wakeUp"_s, u"openRenewWeb"_s}});
    addEvents(events, u"main.blockingError"_s, u"driveAccessDeniedPage"_s, {{u"accessDenied.restartSync"_s, u"startSync"_s}});
    addEvents(events, u"main.blockingError"_s, u"maintenanceErrorPage"_s, {{u"maintenance.restartSync"_s, u"startSync"_s}});
    addEvents(events, u"main.blockingError.notRenew"_s, u"notRenewErrorPage"_s,
              {{u"restartSync"_s, u"startSync"_s}, {u"renewSubscription"_s, u"openRenewWeb"_s}});
    addEvents(events, u"main.blockingError"_s, u"loginErrorPage"_s, {{u"loggedOut.signIn"_s, u"openSignInWeb"_s}});
    addEvents(events, u"main.blockingError"_s, u"unknownErrorPage"_s, {{u"unknown.restartSync"_s, u"startSync"_s}});

    // Linux-only controls of the errors pages and their dialogs.
    addEvents(events, u"main.errors.row"_s, u"errors"_s,
              {{u"copyPath"_s, u"copyPath"_s},
               {u"technicalDetails"_s, u"showTechnicalDetails"_s},
               {u"copyTechnicalDetails"_s, u"copyTechnicalDetails"_s}});
    addEvents(events, u"main.errors.explanationDialog"_s, u"errorExplanationDialog"_s,
              {{u"close"_s, u"close"_s},
               {u"escape"_s, u"closeWithEscape"_s},
               {u"link"_s, u"openLink"_s},
               {u"copyPath"_s, u"copyPath"_s},
               {u"copyCommand"_s, u"copyCommand"_s}});
    addEvents(events, u"main.conflicts.list"_s, u"individualConflictResolutionPage"_s, {{u"search.clear"_s, u"clearSearch"_s}});
    addEvents(events, u"main.conflicts.versionDialog"_s, u"conflictVersionDialog"_s,
              {{u"close"_s, u"close"_s}, {u"escape"_s, u"closeWithEscape"_s}});
}

// Surfaces outside the windows: keyboard shortcuts, window controls, system tray, notifications and the blocking update
// screen.
void addSystemEvents(QHash<QString, Event> &events) {
    addEvents(events, u"shortcut"_s, u"keyboardShortcut"_s,
              {{u"search"_s, u"openSearch"_s},
               {u"quit"_s, u"quitApp"_s},
               {u"settings"_s, u"openSettings"_s},
               {u"settingsGeneral"_s, u"openGeneralSettings"_s},
               {u"settingsAccounts"_s, u"openAccountsSettings"_s},
               {u"settingsAdvanced"_s, u"openAdvancedSettings"_s},
               {u"openSyncFolder"_s, u"openSyncDir"_s},
               {u"home"_s, u"openHome"_s},
               {u"activities"_s, u"openActivity"_s},
               {u"storage"_s, u"openStorage"_s},
               {u"refreshStorage"_s, u"refreshStorage"_s},
               {u"nextTab"_s, u"nextTab"_s},
               {u"previousTab"_s, u"previousTab"_s},
               {u"back"_s, u"back"_s},
               {u"close"_s, u"closeWindow"_s}});
    addEvents(events, u"window"_s, u"window"_s,
              {{u"close"_s, u"close"_s},
               {u"minimize"_s, u"minimize"_s},
               {u"maximize"_s, u"maximize"_s},
               {u"restore"_s, u"restore"_s},
               {u"menu"_s, u"openMenu"_s}});
    addEvents(events, u"tray"_s, u"systray"_s,
              {{u"icon"_s, u"clickIcon"_s},
               {u"menu.open"_s, u"openApp"_s},
               {u"menu.settings"_s, u"openSettings"_s},
               {u"menu.quit"_s, u"quitApp"_s}});
    addEvents(events, u"notification"_s, u"notification"_s,
              {{u"openActivities"_s, u"openActivity"_s}, {u"openUpdate"_s, u"openUpdateDetails"_s}});
    addEvents(events, u"updateRequired"_s, u"updateRequiredPage"_s,
              {{u"download"_s, u"startUpdate"_s}, {u"quit"_s, u"quitApp"_s}});
}

// App-global dialogs.
void addGlobalDialogEvents(QHash<QString, Event> &events) {
    addEvents(events, u"dialog.manyDeletes"_s, u"manyDeletesDialog"_s,
              {{u"close"_s, u"close"_s},
               {u"escape"_s, u"closeWithEscape"_s},
               {u"deleteOnline"_s, u"deleteOnline"_s},
               {u"restore"_s, u"restore"_s},
               {u"openTrash"_s, u"openTrash"_s}});
    addEvents(events, u"dialog.manyDeletes"_s, u"manyDeletesDialog"_s, {{u"doNotShowAgain"_s, u"changeDoNotShowAgain"_s}},
              switchValueDetail);
    addEvents(events, u"dialog.quitConfirmation"_s, u"quitConfirmationDialog"_s,
              {{u"cancel"_s, u"cancel"_s}, {u"confirm"_s, u"confirm"_s}, {u"escape"_s, u"closeWithEscape"_s}});
}

// A remote folder tree whose checkboxes choose the synchronized folders (`toggleFolder` is a variant).
void addFolderTreeEvents(QHash<QString, Event> &events, const QString &treePrefix) {
    addEvents(events, treePrefix, u"exclusionSelector"_s,
              {{u"toggleAll"_s, u"toggleAllDirs"_s},
               {u"expand"_s, u"expandDir"_s},
               {u"collapse"_s, u"collapseDir"_s},
               {u"retryRoot"_s, u"retry"_s},
               {u"retryChildren"_s, u"retry"_s}});
}

// Both drive setup dialogs: the advanced settings of onboarding and the drive activation from Settings.
void addDriveSetupDialogEvents(QHash<QString, Event> &events, const QString &dialogId) {
    addEvents(events, dialogId, u"driveSetupDialog"_s,
              {{u"cancel"_s, u"cancel"_s},
               {u"validate"_s, u"confirm"_s},
               {u"summary.configureDrive"_s, u"configureSync"_s},
               {u"drive.changeFolder"_s, u"changeSyncLocalLocation"_s},
               {u"drive.selectFolders"_s, u"changeSyncExclusions"_s},
               {u"escape"_s, u"closeWithEscape"_s},
               {u"drive.defaultFolder"_s, u"resetSyncLocalLocation"_s},
               {u"drive.folderDialog.accept"_s, u"confirmSyncLocalLocation"_s},
               {u"drive.folderDialog.reject"_s, u"cancelSyncLocalLocation"_s}});
    addFolderTreeEvents(events, dialogId + u".folders"_s);
}

void addOnboardingEvents(QHash<QString, Event> &events) {
    addEvents(events, u"onboarding.login"_s, u"onboardingWelcomePage"_s,
              {{u"signIn"_s, u"openSignInWeb"_s}, {u"createAccount"_s, u"openSignUpWeb"_s}});
    addEvents(events, u"onboarding.login"_s, u"onboardingConnectionFailedPage"_s, {{u"retrySignIn"_s, u"reOpenLoginWeb"_s}});
    addEvents(events, u"onboarding"_s, u"onboardingSyncConfigurationPage"_s,
              {{u"driveSelection.selectDrive"_s, u"selectDrive"_s},
               {u"driveSelection.unselectDrive"_s, u"unselectDrive"_s},
               {u"driveSelection.advancedSettings"_s, u"openAdvancedSettings"_s},
               {u"driveSelection.continue"_s, u"confirm"_s},
               {u"noDrive.showOffers"_s, u"openOffersWeb"_s},
               {u"noDrive.startForFree"_s, u"openStartFreeWeb"_s},
               {u"driveSelection.retry"_s, u"retry"_s}});
    addEvents(events, u"onboarding.ready"_s, u"onboardingFinalPage"_s, {{u"open"_s, u"openApp"_s}});
    addDriveSetupDialogEvents(events, u"syncConfig"_s);
}

// Linux-only controls of the Settings window, its sub-pages and its dialogs.
void addLinuxSettingsEvents(QHash<QString, Event> &events) {
    addEvents(events, u"settings"_s, u"settingsPage"_s,
              {{u"sidebar.general"_s, u"openGeneralSettings"_s},
               {u"sidebar.accounts"_s, u"openAccountsSettings"_s},
               {u"sidebar.advanced"_s, u"openAdvancedSettings"_s},
               {u"navigation.back"_s, u"back"_s}});

    addEvents(events, u"settings.general"_s, u"generalSettingsPage"_s,
              {{u"releaseInfo"_s, u"openReleaseInfo"_s},
               {u"betaProgram"_s, u"openBetaProgram"_s},
               {u"trashHelp"_s, u"openTrashHelp"_s},
               {u"about"_s, u"openAbout"_s}});
    addEvents(events, u"settings.general.releaseInfoDialog"_s, u"releaseInfoDialog"_s,
              {{u"close"_s, u"close"_s}, {u"escape"_s, u"closeWithEscape"_s}});
    addEvents(events, u"settings.general.betaProgramDialog"_s, u"betaProgramDialog"_s,
              {{u"channel"_s, u"selectChannel"_s}, {u"close"_s, u"close"_s}, {u"escape"_s, u"closeWithEscape"_s}});
    addEvents(events, u"settings.general.aboutDialog"_s, u"aboutDialog"_s,
              {{u"license"_s, u"openLicense"_s},
               {u"sources"_s, u"openSourceCodeWeb"_s},
               {u"close"_s, u"close"_s},
               {u"escape"_s, u"closeWithEscape"_s}});

    addEvents(events, u"settings.accounts"_s, u"accountsSettingsPage"_s,
              {{u"drive.enable"_s, u"enableDriveSync"_s},
               {u"user.expand"_s, u"expandUser"_s},
               {u"user.collapse"_s, u"collapseUser"_s},
               {u"user.retryDrives"_s, u"retry"_s}});
    addEvents(events, u"settings.accounts.disconnectDialog"_s, u"disconnectDialog"_s, {{u"escape"_s, u"closeWithEscape"_s}});
    addEvents(events, u"settings.accounts.driveManagement"_s, u"driveManagementPage"_s, {{u"retrySelection"_s, u"retry"_s}});
    addEvents(events, u"settings.accounts.driveManagement.deleteSyncDialog"_s, u"deleteSyncDialog"_s,
              {{u"cancel"_s, u"cancel"_s}, {u"confirm"_s, u"confirm"_s}, {u"escape"_s, u"closeWithEscape"_s}});
    addEvents(events, u"settings.accounts.advancedSyncs"_s, u"driveAdvancedSyncsPage"_s,
              {{u"card.expand"_s, u"expandSync"_s},
               {u"card.collapse"_s, u"collapseSync"_s},
               {u"card.retrySelection"_s, u"retry"_s}});
    addEvents(events, u"settings.accounts.advancedSyncs.deleteSyncDialog"_s, u"deleteAdvancedSyncDialog"_s,
              {{u"cancel"_s, u"cancel"_s}, {u"confirm"_s, u"confirm"_s}, {u"escape"_s, u"closeWithEscape"_s}});
    addEvents(events, u"settings.accounts.advancedSyncs.addDialog"_s, u"addAdvancedSyncDialog"_s,
              {{u"chooseLocalFolder"_s, u"chooseLocalFolder"_s},
               {u"folderDialog.accept"_s, u"confirmLocalFolder"_s},
               {u"folderDialog.reject"_s, u"cancelLocalFolder"_s},
               {u"chooseRemoteFolder"_s, u"chooseRemoteFolder"_s},
               {u"picker.select"_s, u"selectRemoteFolder"_s},
               {u"picker.expand"_s, u"expandDir"_s},
               {u"picker.collapse"_s, u"collapseDir"_s},
               {u"picker.retryRoot"_s, u"retry"_s},
               {u"picker.retryChildren"_s, u"retry"_s},
               {u"picker.createFolder"_s, u"startFolderCreation"_s},
               {u"picker.createFolder.commit"_s, u"createFolder"_s},
               {u"picker.createFolder.cancel"_s, u"cancelFolderCreation"_s},
               {u"picker.confirm"_s, u"confirmRemoteFolder"_s},
               {u"submit"_s, u"confirm"_s},
               {u"cancel"_s, u"cancel"_s},
               {u"escape"_s, u"closeWithEscape"_s}});
    addEvents(events, u"settings.accounts.excludedFolders"_s, u"exclusionSelector"_s, {{u"retry"_s, u"retry"_s}});
    addFolderTreeEvents(events, u"settings.accounts.excludedFolders.tree"_s);

    addEvents(events, u"settings.advanced"_s, u"advancedSettingsPage"_s,
              {{u"dataManagement"_s, u"openDataManagement"_s},
               {u"dataManagement.matomo"_s, u"openMatomoSettings"_s},
               {u"dataManagement.sentry"_s, u"openSentrySettings"_s},
               {u"network"_s, u"openNetworkSettings"_s},
               {u"debug"_s, u"openDebugSettings"_s},
               {u"debug.extendedLogInfo"_s, u"openExtendedLogInfo"_s},
               {u"debug.lastUploadInfo"_s, u"openLastUploadInfo"_s},
               {u"debug.sendLogs"_s, u"openSendLogs"_s}});
    addEvents(events, u"settings.advanced"_s, u"advancedSettingsPage"_s,
              {{u"debug.extendedLog"_s, u"changeExtendedLog"_s}, {u"network.needsAuth"_s, u"changeProxyAuth"_s}},
              switchValueDetail);
    addEvents(events, u"settings.advanced.debug.sendLogsDialog"_s, u"sendLogsDialog"_s,
              {{u"lastSessionOnly"_s, u"toggleLastSessionOnly"_s},
               {u"cancel"_s, u"cancel"_s},
               {u"close"_s, u"close"_s},
               {u"escape"_s, u"closeWithEscape"_s}});
    addEvents(events, u"settings.advanced.network.connectionFailureDialog"_s, u"proxyConnectionFailureDialog"_s,
              {{u"cancel"_s, u"cancel"_s}, {u"confirm"_s, u"confirm"_s}, {u"escape"_s, u"closeWithEscape"_s}});
    addEvents(events, u"settings.advanced.fileExclusions"_s, u"exclusionRulesPage"_s,
              {{u"addRule"_s, u"openAddRule"_s},
               {u"selectAll"_s, u"selectAllRules"_s},
               {u"clearSelection"_s, u"clearSelection"_s},
               {u"removeSelected"_s, u"deleteRules"_s},
               {u"retry"_s, u"retry"_s},
               {u"rule.select"_s, u"toggleRuleSelection"_s}});
    addEvents(events, u"settings.advanced.fileExclusions"_s, u"exclusionRulesPage"_s,
              {{u"rule.notify"_s, u"changeRuleNotification"_s}}, switchValueDetail);
    addEvents(events, u"settings.advanced.fileExclusions.addRuleDialog"_s, u"addExclusionRuleDialog"_s,
              {{u"notify"_s, u"toggleNotification"_s},
               {u"submit"_s, u"confirm"_s},
               {u"cancel"_s, u"cancel"_s},
               {u"escape"_s, u"closeWithEscape"_s}});
}

void addSettingsEvents(QHash<QString, Event> &events) {
    addEvents(events, u"settings.general"_s, u"generalSettingsPage"_s,
              {{u"autoStart"_s, u"changeAutoStart"_s},
               {u"autoUpdates"_s, u"changeAutoUpdate"_s},
               {u"notifications"_s, u"changeNotifications"_s},
               {u"moveToTrash"_s, u"changeMoveToTrash"_s}},
              switchValueDetail);
    addEvents(events, u"settings.general"_s, u"generalSettingsPage"_s,
              {{u"language"_s, u"changeLanguage"_s},
               {u"downloadUpdate"_s, u"startUpdate"_s},
               {u"releaseInfoDialog.download"_s, u"startUpdate"_s},
               {u"betaProgramDialog.validate"_s, u"changeReleaseChannel"_s},
               {u"support"_s, u"openSupportWeb"_s},
               {u"feedback"_s, u"openFeedbackWeb"_s}});

    addEvents(events, u"settings.general.aboutDialog"_s, u"generalSettingsPage"_s,
              {{u"thirdPartyLicenses"_s, u"openThirdPartyLicenses"_s}});
    addEvents(events, u"settings.accounts"_s, u"accountsSettingsPage"_s,
              {{u"connectAccount"_s, u"openOnboarding"_s},
               {u"user.disconnect"_s, u"disconnect"_s},
               {u"disconnectDialog.keepAccount"_s, u"cancelDisconnect"_s},
               {u"disconnectDialog.logOut"_s, u"confirmDisconnect"_s},
               {u"drive.manage"_s, u"openDriveSettings"_s}});
    addEvents(events, u"settings.accounts.driveManagement"_s, u"driveManagementPage"_s,
              {{u"openLocalFolder"_s, u"openSyncDir"_s},
               {u"manageSelection"_s, u"showItemExclusion"_s},
               {u"enableSync"_s, u"create"_s},
               {u"deleteSync"_s, u"delete"_s},
               {u"advancedSyncs"_s, u"manageAdvancedSync"_s}});
    addEvents(events, u"settings.accounts.advancedSyncs"_s, u"driveAdvancedSyncsPage"_s,
              {{u"add"_s, u"create"_s},
               {u"card.deleteSync"_s, u"delete"_s},
               {u"card.openLocalFolder"_s, u"openSyncDir"_s},
               {u"card.openRemoteFolder"_s, u"openRemoteSyncDir"_s},
               {u"card.manageSelection"_s, u"showItemExclusion"_s}});
    addEvents(events, u"settings.accounts.excludedFolders"_s, u"exclusionSelector"_s,
              {{u"cancel"_s, u"cancel"_s}, {u"save"_s, u"confirm"_s}});
    addDriveSetupDialogEvents(events, u"settings.syncActivation"_s);

    addEvents(events, u"settings.advanced"_s, u"advancedSettingsPage"_s,
              {{u"dataManagement.matomo.allowTracking"_s, u"changeMatomoSettings"_s},
               {u"dataManagement.sentry.allowTracking"_s, u"changeSentrySettings"_s},
               {u"debug.useLog"_s, u"changeLogIsOn"_s},
               {u"debug.purgeOldLogs"_s, u"changeLogPurge"_s}},
              switchValueDetail);
    addEvents(events, u"settings.advanced"_s, u"advancedSettingsPage"_s,
              {{u"fileExclusions"_s, u"openExclusionRules"_s},
               {u"dataManagement.sources"_s, u"openSourceCodeWeb"_s},
               {u"network.proxyType"_s, u"changeProxyMode"_s},
               {u"network.save"_s, u"changeProxySettings"_s},
               {u"debug.logLevel"_s, u"changeLogVerbosity"_s},
               {u"debug.openFolder"_s, u"openLogFolder"_s},
               {u"debug.sendLogsDialog.send"_s, u"sendLogToSupport"_s},
               {u"debug.sendLogsDialog.cancelUpload"_s, u"cancelLogToSupport"_s}});
    addLinuxSettingsEvents(events);
}

struct ActionVariants {
        QString detail;
        QHash<QString, Event> events;
};

// These controls keep one stable log ID. Only the technical detail selects the Matomo event.
std::optional<Event> eventForActionVariant(const QString &actionId, const ActionDetails &details) {
    static const QHash<QString, ActionVariants> variants{
            {u"main.conflicts.quick.strategy"_s,
             {u"strategy"_s,
              {{u"mostRecent"_s, {u"batchConflictResolutionPage"_s, u"keepMostRecent"_s, {}}},
               {u"local"_s, {u"batchConflictResolutionPage"_s, u"keepLocal"_s, {}}},
               {u"online"_s, {u"batchConflictResolutionPage"_s, u"keepRemote"_s, {}}}}}},
            {u"main.errors.explanationDialog.mainAction"_s,
             {u"kind"_s,
              {{u"localAccess"_s, {u"errors"_s, u"fileAccessErrorOpenFolder"_s, {}}},
               {u"syncDirNotFound"_s, {u"errors"_s, u"syncDirAccessErrorOpenFolder"_s, {}}},
               {u"syncDirDiskMissing"_s, {u"errors"_s, u"syncDirDiskMissingRestartSync"_s, {}}},
               {u"iNotifyWatches"_s, {u"errors"_s, u"notEnoughINotifyWatchesRestartSync"_s, {}}},
               {u"syncDirChangedLocally"_s, {u"errors"_s, u"syncDirChangedRecreate"_s, {}}},
               {u"syncDirChangedRemotely"_s, {u"errors"_s, u"syncDirChangedRecreate"_s, {}}}}}},
            {u"main.toolbar.back"_s,
             {u"page"_s,
              {{u"errors"_s, {u"errorPage"_s, u"activityBreadcrumb"_s, {}}},
               {u"conflictsQuick"_s, {u"batchConflictResolutionPage"_s, u"errorBreadcrumb"_s, {}}},
               {u"conflictsList"_s, {u"individualConflictResolutionPage"_s, u"batchConflictResolutionBreadcrumb"_s, {}}}}}},
            {u"settings.navigation.back"_s,
             {u"from"_s,
              {{u"settings.accounts.driveManagement"_s, {u"driveManagementPage"_s, u"settingsBreadcrumbs"_s, {}}},
               {u"settings.accounts.advancedSyncs"_s, {u"driveAdvancedSyncsPage"_s, u"driveManagementBreadcrumbs"_s, {}}}}}},
            {u"settings.accounts.excludedFolders.tree.toggleFolder"_s,
             {u"selection"_s,
              {{u"include"_s, {u"exclusionSelector"_s, u"selectDir"_s, {}}},
               {u"exclude"_s, {u"exclusionSelector"_s, u"unselectDir"_s, {}}}}}},
            {u"syncConfig.folders.toggleFolder"_s,
             {u"selection"_s,
              {{u"include"_s, {u"exclusionSelector"_s, u"selectDir"_s, {}}},
               {u"exclude"_s, {u"exclusionSelector"_s, u"unselectDir"_s, {}}}}}},
            {u"settings.syncActivation.folders.toggleFolder"_s,
             {u"selection"_s,
              {{u"include"_s, {u"exclusionSelector"_s, u"selectDir"_s, {}}},
               {u"exclude"_s, {u"exclusionSelector"_s, u"unselectDir"_s, {}}}}}},
            {u"main.conflicts.versionDialog.select"_s,
             {u"version"_s,
              {{u"local"_s, {u"conflictVersionDialog"_s, u"selectLocalVersion"_s, {}}},
               {u"online"_s, {u"conflictVersionDialog"_s, u"selectOnlineVersion"_s, {}}}}}},
    };

    const auto action = variants.constFind(actionId);
    if (action == variants.cend()) return std::nullopt;

    for (const auto &[name, value]: details) {
        if (name != action->detail) continue;
        if (const auto event = action->events.constFind(value.toString()); event != action->events.cend()) return *event;
        break;
    }
    return std::nullopt;
}

QHash<QString, Event> buildEvents() {
    QHash<QString, Event> events;
    addMainWindowEvents(events);
    addErrorsEvents(events);
    addOnboardingEvents(events);
    addSettingsEvents(events);
    addSystemEvents(events);
    addGlobalDialogEvents(events);
    return events;
}

QHash<QString, QString> buildPageViews() {
    QHash<QString, QString> pageViews;
    addPageViews(pageViews, u"main"_s,
                 {{u"home"_s, u"homePage"_s},
                  {u"activities"_s, u"activityPage"_s},
                  {u"activities.errors"_s, u"errorPage"_s},
                  {u"activities.conflictsQuick"_s, u"batchConflictResolutionPage"_s},
                  {u"activities.conflictsList"_s, u"individualConflictResolutionPage"_s},
                  {u"storage"_s, u"storagePage"_s}});
    addPageViews(pageViews, u"main.blockingError"_s,
                 {{u"asleep"_s, u"asleepErrorPage"_s},
                  {u"accessDenied"_s, u"driveAccessDeniedPage"_s},
                  {u"loggedOut"_s, u"loginErrorPage"_s},
                  {u"maintenance"_s, u"maintenanceErrorPage"_s},
                  {u"notRenew"_s, u"notRenewErrorPage"_s}});
    addPageViews(pageViews, u"onboarding"_s,
                 {{u"login"_s, u"onboardingWelcomePage"_s},
                  {u"loginFailed"_s, u"onboardingConnectionFailedPage"_s},
                  {u"driveSelection"_s, u"onboardingSyncConfigurationPage"_s},
                  {u"ready"_s, u"onboardingFinalPage"_s}});
    addPageViews(pageViews, u"syncConfig"_s, {{QString(), u"driveSetupDialog"_s}});
    addPageViews(pageViews, u"settings"_s,
                 {{u"syncActivation"_s, u"driveSetupDialog"_s},
                  {u"general"_s, u"generalSettingsPage"_s},
                  {u"accounts"_s, u"accountsSettingsPage"_s},
                  {u"advanced"_s, u"advancedSettingsPage"_s},
                  {u"accounts.driveManagement"_s, u"driveManagementPage"_s},
                  {u"accounts.advancedSyncs"_s, u"driveAdvancedSyncsPage"_s},
                  {u"accounts.excludedFolders"_s, u"exclusionSelector"_s},
                  {u"advanced.fileExclusions"_s, u"exclusionRulesPage"_s},
                  {u"advanced.dataManagement"_s, u"dataManagementPage"_s},
                  {u"advanced.dataManagement.matomo"_s, u"matomoSettingsPage"_s},
                  {u"advanced.dataManagement.sentry"_s, u"sentrySettingsPage"_s},
                  {u"advanced.network"_s, u"networkSettingsPage"_s},
                  {u"advanced.debug"_s, u"debugSettingsPage"_s}});

    // Linux-only screens: waiting and blocking states, drive setup steps and the add advanced sync pages.
    addPageViews(pageViews, u"main"_s,
                 {{u"waiting"_s, u"waitingPage"_s},
                  {u"blockingError.wakingUp"_s, u"wakingUpPage"_s},
                  {u"blockingError.unknown"_s, u"unknownErrorPage"_s}});
    addPageViews(pageViews, u"updateRequired"_s, {{QString(), u"updateRequiredPage"_s}});
    addPageViews(pageViews, u"onboarding"_s, {{u"synchronization"_s, u"onboardingSynchronizationPage"_s}});
    for (const auto &dialogId: {u"syncConfig"_s, u"settings.syncActivation"_s}) {
        addPageViews(pageViews, dialogId,
                     {{u"drive"_s, u"driveSetupDrivePage"_s},
                      {u"folders"_s, u"driveSetupFoldersPage"_s},
                      {u"summary"_s, u"driveSetupSummaryPage"_s}});
    }
    addPageViews(pageViews, u"settings.accounts.advancedSyncs.addDialog"_s,
                 {{u"folders"_s, u"addAdvancedSyncFoldersPage"_s}, {u"picker"_s, u"addAdvancedSyncPickerPage"_s}});

    // Dialogs: a page view when they open.
    addPageViews(pageViews, u"main"_s,
                 {{u"search"_s, u"searchDialog"_s},
                  {u"activities.shareDialog"_s, u"shareLinkDialog"_s},
                  {u"conflicts.versionDialog"_s, u"conflictVersionDialog"_s},
                  {u"errors.explanationDialog"_s, u"errorExplanationDialog"_s}});
    addPageViews(pageViews, u"dialog"_s,
                 {{u"manyDeletes"_s, u"manyDeletesDialog"_s}, {u"quitConfirmation"_s, u"quitConfirmationDialog"_s}});
    addPageViews(pageViews, u"settings"_s,
                 {{u"general.releaseInfoDialog"_s, u"releaseInfoDialog"_s},
                  {u"general.betaProgramDialog"_s, u"betaProgramDialog"_s},
                  {u"general.aboutDialog"_s, u"aboutDialog"_s},
                  {u"accounts.disconnectDialog"_s, u"disconnectDialog"_s},
                  {u"accounts.driveManagement.deleteSyncDialog"_s, u"deleteSyncDialog"_s},
                  {u"accounts.advancedSyncs.deleteSyncDialog"_s, u"deleteAdvancedSyncDialog"_s},
                  {u"accounts.advancedSyncs.addDialog"_s, u"addAdvancedSyncDialog"_s},
                  {u"advanced.debug.sendLogsDialog"_s, u"sendLogsDialog"_s},
                  {u"advanced.fileExclusions.addRuleDialog"_s, u"addExclusionRuleDialog"_s},
                  {u"advanced.network.connectionFailureDialog"_s, u"proxyConnectionFailureDialog"_s}});
    return pageViews;
}

} // namespace

std::optional<Event> eventForAction(const QString &actionId, const ActionDetails &details) {
    // A variant matching the details wins; the plain event, when registered, is the default of the other details.
    if (const auto event = eventForActionVariant(actionId, details); event.has_value()) {
        return event;
    }

    static const QHash<QString, Event> events = buildEvents();
    if (const auto it = events.constFind(actionId); it != events.cend()) {
        return *it;
    }

    return std::nullopt;
}

std::optional<QString> pageViewForScreen(const QString &screenId) {
    static const QHash<QString, QString> pageViews = buildPageViews();
    if (const auto it = pageViews.constFind(screenId); it != pageViews.cend()) {
        return *it;
    }

    return std::nullopt;
}

} // namespace KDC::AnalyticsCatalog
