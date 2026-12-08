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

#pragma once

#include "app/mainwindow/synccontrolstate.h"
#include "app/mainwindow/syncprogressstate.h"
#include "libcommon/utility/cstypes.h"
#include "libcommon/utility/types.h"

#include <QColor>
#include <QObject>
#include <QString>

#include <cstdint>
#include <optional>
#include <unordered_map>

namespace KDC {

class AppCache;
class AppRouter;
class CommService;
class MainSelectionStore;
class NetworkStatusObserver;
class SyncErrorsProjection;
class SyncService;

/**
 * Cache-backed QML adapter for the Linux v4 Home and its toolbar controls.
 *
 * The controller centralizes presentation-state resolution and user actions. QML remains a modular rendering layer and never
 * constructs product URLs or calls backend services directly.
 */
class HomeController final : public QObject {
        Q_OBJECT
        Q_PROPERTY(HomeStatus status READ status NOTIFY homeChanged)
        Q_PROPERTY(PrimaryAction primaryAction READ primaryAction NOTIFY homeChanged)
        Q_PROPERTY(QString firstName READ firstName NOTIFY homeChanged)
        Q_PROPERTY(QString userName READ userName NOTIFY homeChanged)
        Q_PROPERTY(QString driveName READ driveName NOTIFY homeChanged)
        Q_PROPERTY(QString avatarSource READ avatarSource NOTIFY homeChanged)
        Q_PROPERTY(QColor driveColor READ driveColor NOTIFY homeChanged)
        Q_PROPERTY(bool advancedSync READ advancedSync NOTIFY homeChanged)
        Q_PROPERTY(int32_t errorCount READ errorCount NOTIFY homeChanged)
        Q_PROPERTY(bool hasCurrentDrive READ hasCurrentDrive NOTIFY homeChanged)
        Q_PROPERTY(bool hasConnectedUser READ hasConnectedUser NOTIFY homeChanged)
        Q_PROPERTY(bool showV4Onboarding READ showV4Onboarding NOTIFY v4OnboardingChanged)
        Q_PROPERTY(SyncProgressState *syncProgress READ syncProgress CONSTANT)
        Q_PROPERTY(HomeBanner banner READ banner NOTIFY bannerChanged)
        Q_PROPERTY(bool driveAdmin READ driveAdmin NOTIFY homeChanged)

    public:
        enum class HomeStatus : uint8_t {
            Loading = 0,
            UpToDate,
            Syncing,
            Paused,
            Offline,
            SetupRequired,
        };
        Q_ENUM(HomeStatus)

        enum class PrimaryAction : uint8_t {
            None = 0,
            ShowActivities,
            ResumeSync,
            SignIn,
            ConfigureSync,
        };
        Q_ENUM(PrimaryAction)

        /** Banner shown above the Home panels, the most urgent first: Home shows one banner at a time. */
        enum class HomeBanner : uint8_t {
            None = 0,
            DriveFull,
            ServerError,
            SyncErrors,
            V4Onboarding,
        };
        Q_ENUM(HomeBanner)

        explicit HomeController(AppCache &appCache, MainSelectionStore &mainSelectionStore,
                                const SyncErrorsProjection &syncErrorsProjection, SyncService &syncService, AppRouter &appRouter,
                                NetworkStatusObserver &networkStatusObserver, CommService &commService,
                                SyncProgressState &syncProgress, QObject *parent = nullptr);

        [[nodiscard]] HomeStatus status() const;
        [[nodiscard]] PrimaryAction primaryAction() const;
        [[nodiscard]] QString firstName() const;
        [[nodiscard]] QString userName() const;
        [[nodiscard]] QString driveName() const;
        [[nodiscard]] QString avatarSource() const;
        [[nodiscard]] QColor driveColor() const;
        [[nodiscard]] bool advancedSync() const;
        [[nodiscard]] int32_t errorCount() const;
        [[nodiscard]] bool hasCurrentDrive() const;
        [[nodiscard]] bool hasConnectedUser() const;
        [[nodiscard]] SyncProgressState *syncProgress() { return &_syncProgress; }

        /** Whether the "new kDrive app" banner is shown: the server sets it once, when the app comes from a version before 4. */
        [[nodiscard]] bool showV4Onboarding() const;

        [[nodiscard]] HomeBanner banner() const;

        /** Whether the user administrates the selected drive, the only one allowed to add storage. */
        [[nodiscard]] bool driveAdmin() const;

        /** Reads `AppStateKey::ShowV4Onboarding` from the server. Called once the IPC connection is established. */
        void loadV4Onboarding();

        Q_INVOKABLE void triggerPrimaryAction();
        Q_INVOKABLE static void openSupport();
        Q_INVOKABLE void openDriveDestination(int32_t destination) const;
        Q_INVOKABLE void showErrors() const;
        Q_INVOKABLE void openUserSettings();
        Q_INVOKABLE void openSyncSettings();
        Q_INVOKABLE static void openV4OnboardingFaq();

        /** Hides the "new kDrive app" banner and asks the server to never show it again. */
        Q_INVOKABLE void dismissV4Onboarding();

        /** Opens the shop page offering more storage for the selected drive. Admins only. */
        Q_INVOKABLE void openDriveUpsell() const;

        /** Hides the "kDrive is full" banner until the selected synchronization has no quota error left. */
        Q_INVOKABLE void dismissDriveFull();

        /** Restarts the selected synchronization, from the server error banner. */
        Q_INVOKABLE void retrySync();

    signals:
        void homeChanged();
        void v4OnboardingChanged();
        void bannerChanged();
        void setupRequested();
        void userSettingsRequested(UserDbId userDbId);
        void driveSettingsRequested(DriveDbId driveDbId);
        void advancedSyncSettingsRequested(DriveDbId driveDbId, SyncDbId syncDbId);

    private:
        [[nodiscard]] SyncControlState syncControlState() const;
        [[nodiscard]] std::optional<SyncStatus> currentRuntimeStatus() const;
        [[nodiscard]] qint64 currentSyncDbId() const;
        [[nodiscard]] bool syncActionPending() const;
        [[nodiscard]] std::optional<SyncTime> latestDriveFullErrorTime() const;
        [[nodiscard]] bool driveFullBannerShown() const;

        AppCache &_appCache;
        MainSelectionStore &_mainSelectionStore;
        const SyncErrorsProjection &_syncErrorsProjection;
        SyncService &_syncService;
        AppRouter &_appRouter;
        NetworkStatusObserver &_networkStatusObserver;
        CommService &_commService;
        SyncProgressState &_syncProgress;
        bool _showV4Onboarding{false};
        // Per drive, time of the latest quota error when the drive full banner was closed. Kept for the session only.
        std::unordered_map<DriveDbId, SyncTime> _driveFullDismissedErrorTimes;
};

} // namespace KDC
