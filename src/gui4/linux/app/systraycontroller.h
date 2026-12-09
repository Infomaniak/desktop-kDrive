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

#include "libcommon/utility/types.h"

#include <QMenu>
#include <QObject>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QTimer>

class QAction;
class QWindow;

namespace KDC {

class AppCache;
class SyncErrorsProjection;
class SystemColorScheme;
class UserActionLog;
enum class UpdateState;

enum class TrayIconState {
    Neutral,
    Error,
    Notification,
    Pause,
    Sync,
};

/** Tray icon set, named after the glyph color: white for dark panels, black for light panels. */
enum class TrayIconVariant {
    White,
    Black,
};

/**
 * Owns the Linux v4 system tray entry and window visibility actions.
 *
 * The controller keeps the application alive in the background while the main QML window is hidden, and provides both direct
 * tray-click activation and a tray menu action for desktop environments such as GNOME.
 */
class SystemTrayController final : public QObject {
        Q_OBJECT
        Q_PROPERTY(bool trayModeActive READ trayModeActive NOTIFY trayModeActiveChanged)

    public:
        explicit SystemTrayController(UserActionLog &userActionLog, const SystemColorScheme &systemColorScheme,
                                      QObject *const parent = nullptr);

        void initialize();
        void observe(AppCache &appCache, const SyncErrorsProjection &syncErrorsProjection);
        void setMainWindow(QWindow *const window);
        void setProductStateInitialized(bool initialized);
        void handleUpdateStateChanged(UpdateState state);
        void setNotificationActive(bool active);
        void setIconState(TrayIconState state);
        /** Enables the Settings menu entry; the entry stays disabled while an update is required. */
        void setSettingsAvailable(bool available);
        [[nodiscard]] bool trayModeActive() const { return _isTrayModeActive; }

        Q_INVOKABLE void showMainWindow() const;
        Q_INVOKABLE void showSettingsWindow();
        void retranslate() const;
        Q_INVOKABLE void hideMainWindow();

        /** Requests a complete application shutdown at most once. */
        Q_INVOKABLE void requestApplicationQuit();

    signals:
        /** Requests confirmation before quitting because the main window cannot be hidden without a system tray. */
        void quitConfirmationRequested();
        void quitRequested();
        void openMainWindowRequested();
        void openSettingsWindowRequested();
        void trayModeActiveChanged(bool active);

    private:
        void startTrayAvailabilityRetry();
        void stopTrayAvailabilityRetry();
        void attemptTrayActivation();
        void activateTrayMode();
        void refreshIconState();
        void initializeIconVariant();
        void updateAutomaticIconVariant();
        void onTrayActivated(QSystemTrayIcon::ActivationReason reason);

        UserActionLog &_userActionLog;
        const SystemColorScheme &_systemColorScheme;
        AppCache *_appCache = nullptr;
        const SyncErrorsProjection *_syncErrorsProjection = nullptr;
        QPointer<QWindow> _mainWindow;
        QSystemTrayIcon _trayIcon;
        QMenu _trayMenu;
        QAction *_openAction = nullptr;
        QAction *_settingsAction = nullptr;
        QAction *_quitAction = nullptr;
        TrayIconState _iconState = TrayIconState::Neutral;
        TrayIconVariant _iconVariant = TrayIconVariant::White;
        QTimer _trayAvailabilityRetryTimer;
        uint8_t _trayAvailabilityRetryCount = 0;
        bool _isProductStateInitialized = false;
        bool _isNotificationActive = false;
        bool _isTrayAvailable = false;
        bool _isTrayModeActive = false;
        bool _isInitialized = false;
        bool _isSettingsAvailable = true;
        bool _quitRequestIssued = false;
};

} // namespace KDC
