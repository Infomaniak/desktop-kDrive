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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "homecontroller.h"

#include "app/appconstants.h"
#include "app/cache/appcache.h"
#include "app/cache/mainselectionstore.h"
#include "app/cache/syncerrorsprojection.h"
#include "app/mainwindow/homestateresolver.h"
#include "app/mainwindow/networkstatusobserver.h"
#include "app/navigation/approuter.h"
#include "app/services/commservice.h"
#include "app/services/syncservice.h"
#include "libcommon/utility/utility.h"

#include <QDesktopServices>
#include <QLoggingCategory>
#include <QMetaEnum>
#include <QPointer>
#include <QUrl>

#include <algorithm>
#include <vector>

namespace KDC {

using namespace Qt::StringLiterals;

namespace {
Q_LOGGING_CATEGORY(lcHomeController, "gui.v4.homecontroller", QtInfoMsg)

// QML is dynamically typed, so any integer can reach openDriveDestination: reject values that are not enumerators.
std::optional<AppConstants::WebDrive::Destination> toWebDriveDestination(const int32_t destination) {
    using AppConstants::WebDrive::Destination;
    if (destination < 0 || QMetaEnum::fromType<Destination>().valueToKey(static_cast<quint64>(destination)) == nullptr) {
        return std::nullopt;
    }
    return static_cast<Destination>(destination);
}

bool isDriveFullError(const ClassifiedSyncError &error) {
    return error.kind == SyncErrorKind::QuotaExceeded;
}

// A server error of the synchronization without a dedicated kind: the drive states (asleep, in maintenance, not
// renewed, access denied) have their own blocking screen.
bool isServerError(const ClassifiedSyncError &error) {
    return error.kind == SyncErrorKind::Unknown && error.error.level() == ErrorLevel::SyncPal &&
           error.error.exitCode() == ExitCode::BackError;
}

bool hasError(const std::vector<ClassifiedSyncError> &errors, bool (*const predicate)(const ClassifiedSyncError &)) {
    return std::ranges::any_of(errors, predicate);
}
} // namespace

HomeController::HomeController(AppCache &appCache, MainSelectionStore &mainSelectionStore,
                               const SyncErrorsProjection &syncErrorsProjection, SyncService &syncService, AppRouter &appRouter,
                               NetworkStatusObserver &networkStatusObserver, CommService &commService,
                               SyncProgressState &syncProgress, QObject *const parent) :
    QObject(parent),
    _appCache(appCache),
    _mainSelectionStore(mainSelectionStore),
    _syncErrorsProjection(syncErrorsProjection),
    _syncService(syncService),
    _appRouter(appRouter),
    _networkStatusObserver(networkStatusObserver),
    _commService(commService),
    _syncProgress(syncProgress) {
    (void) connect(&_mainSelectionStore, &MainSelectionStore::currentContextChanged, this, &HomeController::homeChanged);
    (void) connect(&_mainSelectionStore, &MainSelectionStore::currentSyncStatusChanged, this, &HomeController::homeChanged);
    (void) connect(&_appCache, &AppCache::usersChanged, this, &HomeController::homeChanged);
    (void) connect(&_appCache, &AppCache::syncsChanged, this, &HomeController::homeChanged);
    (void) connect(&_appCache, &AppCache::syncErrorsChanged, this, &HomeController::homeChanged);
    (void) connect(&_syncErrorsProjection, &SyncErrorsProjection::currentBlockingErrorChanged, this,
                   &HomeController::homeChanged);
    (void) connect(&_syncService, &SyncService::syncActionPendingChanged, this, [this](const qint64 syncDbId) {
        if (syncDbId == currentSyncDbId()) {
            emit homeChanged();
        }
    });
    (void) connect(&_networkStatusObserver, &NetworkStatusObserver::offlineChanged, this, &HomeController::homeChanged);

    (void) connect(this, &HomeController::homeChanged, this, &HomeController::bannerChanged);
    (void) connect(this, &HomeController::v4OnboardingChanged, this, &HomeController::bannerChanged);
    // The projection also refreshes at once when another synchronization is selected.
    (void) connect(&_syncErrorsProjection, &SyncErrorsProjection::currentErrorsChanged, this, [this]() {
        refreshDriveFullDismissal();
        emit bannerChanged();
    });
}

HomeController::HomeStatus HomeController::status() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    return resolveHomeStatus(context.has_value(), _networkStatusObserver.offline(), currentRuntimeStatus());
}

HomeController::PrimaryAction HomeController::primaryAction() const {
    switch (status()) {
        case HomeStatus::UpToDate:
            if (errorCount() > 0) {
                return PrimaryAction::ShowActivities;
            }
            return PrimaryAction::None;
        case HomeStatus::Syncing:
            return PrimaryAction::ShowActivities;
        case HomeStatus::Paused:
            return syncControlState() == SyncControlState::Resume ? PrimaryAction::ResumeSync : PrimaryAction::None;
        case HomeStatus::SetupRequired:
            return hasConnectedUser() ? PrimaryAction::ConfigureSync : PrimaryAction::SignIn;
        case HomeStatus::Loading:
        case HomeStatus::Offline:
            return PrimaryAction::None;
    }
    return PrimaryAction::None;
}

HomeController::SyncControlState HomeController::syncControlState() const {
    // A blocked synchronization is restarted from the blocking error screen, as on macOS.
    if (!hasCurrentDrive() || _networkStatusObserver.offline() || _syncErrorsProjection.currentBlockingError().has_value()) {
        return SyncControlState::Disabled;
    }
    if (syncActionPending()) {
        return SyncControlState::Pending;
    }

    const auto runtimeStatus = currentRuntimeStatus();
    if (!runtimeStatus.has_value()) {
        return SyncControlState::Disabled;
    }

    switch (*runtimeStatus) {
        case SyncStatus::Running:
        case SyncStatus::Idle:
            return SyncControlState::Pause;
        case SyncStatus::Paused:
        case SyncStatus::Stopped:
        case SyncStatus::Error:
            return SyncControlState::Resume;
        case SyncStatus::Starting:
        case SyncStatus::PauseAsked:
        case SyncStatus::StopAsked:
            return SyncControlState::Pending;
        case SyncStatus::Undefined:
        case SyncStatus::EnumEnd:
            return SyncControlState::Disabled;
    }
    return SyncControlState::Disabled;
}

QString HomeController::firstName() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    return context.has_value() ? QString::fromStdString(context->userDisplayInfo.firstName()) : QString{};
}

QString HomeController::userName() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    return context.has_value() ? QString::fromStdString(context->userDisplayInfo.name()) : QString{};
}

QString HomeController::driveName() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    return context.has_value() ? QString::fromStdString(context->drive.name()) : QString{};
}

QString HomeController::avatarSource() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    return context.has_value() ? context->userDisplayInfo.avatarSource() : QString{};
}

QColor HomeController::driveColor() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    if (!context.has_value()) {
        return AppConstants::Drive::defaultColor();
    }

    const QColor color{QString::fromStdString(context->drive.color())};
    return color.isValid() ? color : AppConstants::Drive::defaultColor();
}

bool HomeController::advancedSync() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    return context.has_value() && !context->syncInfo.targetNodeId().empty();
}

int32_t HomeController::errorCount() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    return context.has_value() ? static_cast<int32_t>(context->errors.size()) : 0;
}

bool HomeController::hasCurrentDrive() const {
    return _mainSelectionStore.currentSyncContext().has_value();
}

bool HomeController::hasConnectedUser() const {
    const auto users = _appCache.users();
    return std::ranges::any_of(users, [](const User &user) { return user.connected(); });
}

bool HomeController::showV4Onboarding() const {
    return _showV4Onboarding;
}

HomeController::HomeBanner HomeController::banner() const {
    const auto &errors = _syncErrorsProjection.currentErrors();

    if (hasError(errors, isDriveFullError) && _driveFullDismissedSyncDbId != currentSyncDbId()) {
        return HomeBanner::DriveFull;
    }

    if (hasError(errors, isServerError)) {
        return HomeBanner::ServerError;
    }

    if (!errors.empty()) {
        return HomeBanner::SyncErrors;
    }

    const auto homeStatus = status();
    if (_showV4Onboarding && homeStatus != HomeStatus::SetupRequired && homeStatus != HomeStatus::Loading) {
        return HomeBanner::V4Onboarding;
    }

    return HomeBanner::None;
}

bool HomeController::driveAdmin() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    return context.has_value() && context->drive.admin();
}

void HomeController::loadV4Onboarding() {
    _commService.requestGetAppState(
            AppStateKey::ShowV4Onboarding, [self = QPointer(this)](const ExitInfo &result, const QString &value) {
                if (!self) {
                    return;
                }

                if (!result) {
                    qCWarning(lcHomeController)
                            << "Cannot read the new app banner state | code:" << result.code() << "/ cause:" << result.cause();
                    return;
                }

                const bool show = value == u"1"_s;
                if (show == self->_showV4Onboarding) {
                    return;
                }

                qCInfo(lcHomeController) << "New app banner state loaded | shown:" << show;
                self->_showV4Onboarding = show;
                emit self->v4OnboardingChanged();
            });
}

void HomeController::triggerPrimaryAction() {
    switch (primaryAction()) {
        case PrimaryAction::ShowActivities:
            _appRouter.showActivities();
            return;
        case PrimaryAction::ResumeSync:
            _syncService.startSync(currentSyncDbId());
            return;
        case PrimaryAction::SignIn:
        case PrimaryAction::ConfigureSync:
            emit setupRequested();
            return;
        case PrimaryAction::None:
            return;
    }
}

void HomeController::toggleSync() {
    const auto syncDbId = currentSyncDbId();
    if (syncDbId == 0) {
        qCWarning(lcHomeController) << "Sync control ignored: no synchronization is selected";
        return;
    }

    switch (syncControlState()) {
        case SyncControlState::Pause:
            _syncService.stopSync(syncDbId);
            return;
        case SyncControlState::Resume:
            _syncService.startSync(syncDbId);
            return;
        case SyncControlState::Disabled:
        case SyncControlState::Pending:
            qCDebug(lcHomeController) << "Sync control ignored in current presentation state | syncDbId:" << syncDbId;
            return;
    }
}

void HomeController::openSupport() {
    AppRouter::openSupport();
}

void HomeController::openDriveDestination(const int32_t destination) const {
    const auto context = _mainSelectionStore.currentSyncContext();
    if (!context.has_value() || context->drive.driveId() == 0) {
        qCWarning(lcHomeController) << "Drive web destination ignored: no valid current drive";
        return;
    }
    const auto webDestination = toWebDriveDestination(destination);
    if (!webDestination.has_value()) {
        qCWarning(lcHomeController) << "Drive web destination ignored: invalid destination" << destination;
        return;
    }

    // kDrive online opens the remote folder of an advanced synchronization, and the drive root otherwise.
    const auto &targetNodeId = context->syncInfo.targetNodeId();
    const auto url = *webDestination == AppConstants::WebDrive::Destination::OnlineDrive && !targetNodeId.empty()
                             ? AppConstants::WebDrive::itemRedirectUri(context->drive.driveId(), targetNodeId)
                             : AppConstants::WebDrive::destinationUri(context->drive.driveId(), *webDestination);
    qCInfo(lcHomeController) << "Opening current drive web destination:" << url;
    if (!QDesktopServices::openUrl(url)) {
        qCWarning(lcHomeController) << "Failed to open current drive web destination:" << url;
    }
}

void HomeController::showErrors() const {
    qCInfo(lcHomeController) << "Opening the errors page from the home banner | syncDbId:" << currentSyncDbId();
    _appRouter.showErrors();
}

void HomeController::openUserSettings() {
    const auto context = _mainSelectionStore.currentSyncContext();
    if (!context.has_value()) {
        qCWarning(lcHomeController) << "User settings ignored: no synchronization is selected";
        return;
    }

    qCInfo(lcHomeController) << "Opening user settings from the Home | userDbId:" << context->userDisplayInfo.dbId();
    emit userSettingsRequested(context->userDisplayInfo.dbId());
}

void HomeController::openSyncSettings() {
    const auto context = _mainSelectionStore.currentSyncContext();
    if (!context.has_value()) {
        qCWarning(lcHomeController) << "Sync settings ignored: no synchronization is selected";
        return;
    }

    qCInfo(lcHomeController) << "Opening sync settings from the Home | driveDbId:" << context->drive.dbId()
                             << "/ syncDbId:" << context->syncInfo.dbId();
    // Settings lists every synchronization of the drive but the main one on its advanced page, extra classic ones included.
    const auto mainSync = _appCache.mainSync(context->drive.dbId());
    if (mainSync.has_value() && mainSync->dbId() == context->syncInfo.dbId()) {
        emit driveSettingsRequested(context->drive.dbId());
    } else {
        emit advancedSyncSettingsRequested(context->drive.dbId(), context->syncInfo.dbId());
    }
}

void HomeController::openV4OnboardingFaq() {
    const auto url = AppConstants::Support::v4OnboardingFaqUri();
    qCInfo(lcHomeController) << "Opening the new app FAQ:" << url;
    if (!QDesktopServices::openUrl(url)) {
        qCWarning(lcHomeController) << "Failed to open the new app FAQ:" << url;
    }
}

void HomeController::dismissV4Onboarding() {
    if (!_showV4Onboarding) {
        return;
    }

    std::string value;
    if (!CommonUtility::appStateValueToString(AppStateValue{std::in_place_type<bool>, false}, value)) {
        qCWarning(lcHomeController) << "Failed to serialize the new app banner state";
        return;
    }

    // The banner is hidden at once. If the server cannot save it, it comes back on the next launch.
    qCInfo(lcHomeController) << "New app banner dismissed";
    _showV4Onboarding = false;
    emit v4OnboardingChanged();

    _commService.requestSetAppState(AppStateKey::ShowV4Onboarding, QString::fromStdString(value), [](const ExitInfo &result) {
        if (result) {
            return;
        }

        qCWarning(lcHomeController) << "Failed to save the dismissed new app banner | code:" << result.code()
                                    << "/ cause:" << result.cause();
    });
}

void HomeController::openDriveUpsell() const {
    const auto context = _mainSelectionStore.currentSyncContext();
    if (!context.has_value() || !context->drive.admin()) {
        qCWarning(lcHomeController) << "Drive upsell ignored: no selected drive administrated by the user";
        return;
    }

    const auto url = AppConstants::Drive::upsellUri(context->drive);
    qCInfo(lcHomeController) << "Opening the drive upsell page | driveDbId:" << context->drive.dbId() << "| url:" << url;
    if (!QDesktopServices::openUrl(url)) {
        qCWarning(lcHomeController) << "Failed to open the drive upsell page | url:" << url;
    }
}

void HomeController::dismissDriveFull() {
    const auto syncDbId = currentSyncDbId();
    if (syncDbId == 0 || _driveFullDismissedSyncDbId == syncDbId) {
        return;
    }

    qCInfo(lcHomeController) << "Drive full banner dismissed | syncDbId:" << syncDbId;
    _driveFullDismissedSyncDbId = syncDbId;
    emit bannerChanged();
}

void HomeController::retrySync() {
    const auto syncDbId = currentSyncDbId();
    if (syncDbId == 0) {
        qCWarning(lcHomeController) << "Sync retry ignored: no synchronization is selected";
        return;
    }

    qCInfo(lcHomeController) << "Restarting the synchronization from the Home banner | syncDbId:" << syncDbId;
    _syncService.startSync(syncDbId);
}

// The dismissal lasts while the same synchronization stays selected with a quota error: another selection, or the
// error clearing, brings the banner back on the next quota error.
void HomeController::refreshDriveFullDismissal() {
    if (_driveFullDismissedSyncDbId == 0) {
        return;
    }

    if (_driveFullDismissedSyncDbId == currentSyncDbId() && hasError(_syncErrorsProjection.currentErrors(), isDriveFullError)) {
        return;
    }

    _driveFullDismissedSyncDbId = 0;
}

std::optional<SyncStatus> HomeController::currentRuntimeStatus() const {
    const auto runtimeInfo = _mainSelectionStore.currentSyncRuntimeInfo();
    return runtimeInfo.has_value() ? std::make_optional(runtimeInfo->status) : std::nullopt;
}

qint64 HomeController::currentSyncDbId() const {
    return _mainSelectionStore.currentSyncDbId();
}

bool HomeController::syncActionPending() const {
    const auto syncDbId = currentSyncDbId();
    return syncDbId != 0 && (_syncService.isStartSyncPending(syncDbId) || _syncService.isStopSyncPending(syncDbId));
}

} // namespace KDC
