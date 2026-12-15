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

#include "systraycontroller.h"

#include "app/cache/appcache.h"
#include "app/cache/syncerrorsprojection.h"
#include "app/desktop/systemcolorscheme.h"
#include "app/useractions/useractionlog.h"
#include "libcommon/utility/cstypes.h"

#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QLoggingCategory>
#include <QWindow>
#include <QTimer>

#include <algorithm>
#include <optional>

using namespace Qt::StringLiterals;

namespace KDC {

namespace {
Q_LOGGING_CATEGORY(lcSystemTrayController, "gui.v4.systray", QtInfoMsg)
} // namespace

namespace {
constexpr uint8_t trayAvailabilityRetryLimit = 60;
constexpr int32_t trayAvailabilityRetryIntervalMs = 1000;

// QSystemTrayIcon::ActivationReason has no meta-enum to read its names from.
QString activationReasonName(const QSystemTrayIcon::ActivationReason reason) {
    switch (reason) {
        case QSystemTrayIcon::Unknown:
            return u"unknown"_s;
        case QSystemTrayIcon::Context:
            return u"context"_s;
        case QSystemTrayIcon::DoubleClick:
            return u"doubleClick"_s;
        case QSystemTrayIcon::Trigger:
            return u"trigger"_s;
        case QSystemTrayIcon::MiddleClick:
            return u"middleClick"_s;
    }
    return u"unknown"_s;
}

#ifdef QT_DEBUG
bool forceNoTrayRequested() {
    return qEnvironmentVariableIsSet("KDRIVE_FORCE_NO_TRAY");
}
#endif

QString toQString(const TrayIconState state) {
    switch (state) {
        using enum TrayIconState;
        case Neutral:
            return "Neutral";
        case Error:
            return "Error";
        case Notification:
            return "Notification";
        case Pause:
            return "Pause";
        case Sync:
            return "Sync";
    }

    return "Unknown";
}

QString toQString(const TrayIconVariant variant) {
    switch (variant) {
        using enum TrayIconVariant;
        case White:
            return u"white"_s;
        case Black:
            return u"black"_s;
    }

    return u"white"_s;
}

QString trayIconName(const TrayIconState state) {
    switch (state) {
        using enum TrayIconState;
        case Neutral:
            return u"neutral"_s;
        case Error:
            return u"error"_s;
        case Notification:
            return u"notif"_s;
        case Pause:
            return u"pause"_s;
        case Sync:
            return u"sync"_s;
    }

    return u"error"_s;
}

QString trayIconPath(const TrayIconState state, const TrayIconVariant variant) {
    return u":/assets/tray/%1/%2.svg"_s.arg(toQString(variant), trayIconName(state));
}

// Reads the `KDRIVE_TRAY_ICONS` override (`white` or `black`) for panels the automatic choice gets wrong.
std::optional<TrayIconVariant> readTrayIconVariantOverride() {
    const QString value = qEnvironmentVariable("KDRIVE_TRAY_ICONS").trimmed().toLower();
    if (value.isEmpty()) {
        return std::nullopt;
    }

    if (value == u"white"_s) {
        return TrayIconVariant::White;
    }

    if (value == u"black"_s) {
        return TrayIconVariant::Black;
    }

    qCWarning(lcSystemTrayController) << "Ignoring invalid KDRIVE_TRAY_ICONS value | value:" << value
                                      << "| expected: white or black";
    return std::nullopt;
}

// Linux exposes no panel background color, so the choice relies on the desktop and the system color scheme.
TrayIconVariant resolveAutomaticTrayIconVariant(const SystemColorScheme &systemColorScheme, QString &source) {
    // The GNOME top bar stays dark whatever the color scheme.
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains(u"GNOME"_s, Qt::CaseInsensitive)) {
        source = u"GNOME top bar"_s;
        return TrayIconVariant::White;
    }

    switch (systemColorScheme.colorScheme()) {
        case Qt::ColorScheme::Light:
            source = u"system color scheme"_s;
            return TrayIconVariant::Black;
        case Qt::ColorScheme::Dark:
            source = u"system color scheme"_s;
            return TrayIconVariant::White;
        case Qt::ColorScheme::Unknown:
            break;
    }

    source = u"default"_s;
    return TrayIconVariant::White;
}

bool isPauseStatus(const SyncStatus status) {
    return status == SyncStatus::Paused || status == SyncStatus::Stopped;
}

bool isSyncStatus(const SyncStatus status) {
    return status == SyncStatus::Running;
}

} // namespace

SystemTrayController::SystemTrayController(UserActionLog &userActionLog, const SystemColorScheme &systemColorScheme,
                                           QObject *const parent) :
    QObject(parent),
    _userActionLog(userActionLog),
    _systemColorScheme(systemColorScheme) {
    _trayAvailabilityRetryTimer.setSingleShot(true);
    _trayAvailabilityRetryTimer.setInterval(trayAvailabilityRetryIntervalMs);
    (void) connect(&_trayAvailabilityRetryTimer, &QTimer::timeout, this, &SystemTrayController::attemptTrayActivation);
}

void SystemTrayController::initialize() {
    if (_isInitialized) {
        qCWarning(lcSystemTrayController) << "System tray controller already initialized";
        return;
    }

#ifdef QT_DEBUG
    if (forceNoTrayRequested()) {
        qCWarning(lcSystemTrayController) << "Debug override active: forcing system tray to be unavailable";
        _isTrayAvailable = false;
    } else {
        _isTrayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
    }
#else
    _isTrayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
#endif
    qCInfo(lcSystemTrayController) << "Initializing system tray | available:" << _isTrayAvailable
                                   << "| state:" << toQString(_iconState);

    initializeIconVariant();
    _trayIcon.setIcon(QIcon(trayIconPath(_iconState, _iconVariant)));
    _trayIcon.setToolTip(QStringLiteral("kDrive"));

    _openAction = _trayMenu.addAction(qtTrId("statusBarOpenApp"));
    _settingsAction = _trayMenu.addAction(qtTrId("statusBarSettings"));
    _settingsAction->setEnabled(_isSettingsAvailable);
    (void) _trayMenu.addSeparator();
    _quitAction = _trayMenu.addAction(qtTrId("statusBarQuitApp"));
    _trayIcon.setContextMenu(&_trayMenu);

    (void) connect(_openAction, &QAction::triggered, this, [this] {
        _userActionLog.recordAction(u"tray.menu.open"_s);
        emit openMainWindowRequested();
    });
    (void) connect(_settingsAction, &QAction::triggered, this, [this] {
        _userActionLog.recordAction(u"tray.menu.settings"_s);
        showSettingsWindow();
    });
    (void) connect(_quitAction, &QAction::triggered, this, [this] {
        _userActionLog.recordAction(u"tray.menu.quit"_s);
        requestApplicationQuit();
    });
    (void) connect(&_trayIcon, &QSystemTrayIcon::activated, this, &SystemTrayController::onTrayActivated);

    if (_isTrayAvailable) {
        activateTrayMode();
    } else {
        qCWarning(lcSystemTrayController) << "System tray is not available at startup, using fallback window mode";
        startTrayAvailabilityRetry();
    }

    _isInitialized = true;
}

void SystemTrayController::observe(AppCache &appCache, const SyncErrorsProjection &syncErrorsProjection) {
    _appCache = &appCache;
    _syncErrorsProjection = &syncErrorsProjection;

    (void) connect(&appCache, &AppCache::syncsChanged, this, [this] {
        qCDebug(lcSystemTrayController) << "Sync cache changed, refreshing tray icon state";
        refreshIconState();
    });
    (void) connect(&appCache, &AppCache::syncStatusChanged, this, [this](const SyncDbId) { refreshIconState(); });
    // Only the error kinds relevant to the tray turn the icon to its error state.
    (void) connect(&syncErrorsProjection, &SyncErrorsProjection::trayRelevanceChanged, this, [this] {
        qCDebug(lcSystemTrayController) << "Tray-relevant sync errors changed, refreshing tray icon state";
        refreshIconState();
    });

    refreshIconState();
}

void SystemTrayController::setMainWindow(QWindow *const window) {
    _mainWindow = window;
    qCInfo(lcSystemTrayController) << "Main window registered | valid:" << !_mainWindow.isNull()
                                   << "| visible:" << (_mainWindow ? _mainWindow->isVisible() : false);

    if (!_isTrayModeActive && _mainWindow) {
        qCWarning(lcSystemTrayController) << "Showing main window because tray mode is not active";
        showMainWindow();
    }
}

void SystemTrayController::setProductStateInitialized(const bool initialized) {
    if (_isProductStateInitialized == initialized) {
        return;
    }

    qCInfo(lcSystemTrayController) << "System tray product state initialization changed | initialized:" << initialized;
    _isProductStateInitialized = initialized;
    refreshIconState();
}

void SystemTrayController::handleUpdateStateChanged(const UpdateState state) {
    switch (state) {
        case UpdateState::ManualUpdateAvailable:
        // Without automatic updates, an update stays available until the user installs it.
        case UpdateState::Available:
        case UpdateState::DownloadError:
        case UpdateState::UpdateError:
            setNotificationActive(true);
            return;
        case UpdateState::UpToDate:
        case UpdateState::NoUpdate:
            setNotificationActive(false);
            return;
        // Once installed, the update restarts the application without user action: there is nothing to announce.
        case UpdateState::Ready:
        case UpdateState::Downloading:
        case UpdateState::Checking:
        case UpdateState::CheckError:
        case UpdateState::Unknown:
            qCDebug(lcSystemTrayController) << "Updater state preserves system tray notification | state:" << state;
            return;
        case UpdateState::EnumEnd:
            qCWarning(lcSystemTrayController) << "Invalid updater state received";
            return;
    }
}

void SystemTrayController::setNotificationActive(const bool active) {
    if (_isNotificationActive == active) {
        return;
    }

    qCInfo(lcSystemTrayController) << "System tray notification state changed | active:" << active;
    _isNotificationActive = active;
    refreshIconState();
}

void SystemTrayController::setIconState(const TrayIconState state) {
    if (_iconState == state) {
        return;
    }

    qCInfo(lcSystemTrayController) << "System tray icon state changed | from:" << toQString(_iconState)
                                   << "| to:" << toQString(state) << "| icon:" << trayIconPath(state, _iconVariant);
    _iconState = state;

    if (!_isInitialized) {
        return;
    }

    _trayIcon.setIcon(QIcon(trayIconPath(_iconState, _iconVariant)));
}

// The environment override wins; otherwise the variant follows the system color scheme changes.
void SystemTrayController::initializeIconVariant() {
    if (const auto variantOverride = readTrayIconVariantOverride(); variantOverride.has_value()) {
        _iconVariant = variantOverride.value();
        qCInfo(lcSystemTrayController) << "System tray icon variant selected | variant:" << toQString(_iconVariant)
                                       << "| source: KDRIVE_TRAY_ICONS";
        return;
    }

    QString source;
    _iconVariant = resolveAutomaticTrayIconVariant(_systemColorScheme, source);
    qCInfo(lcSystemTrayController) << "System tray icon variant selected | variant:" << toQString(_iconVariant)
                                   << "| source:" << source;

    (void) connect(&_systemColorScheme, &SystemColorScheme::colorSchemeChanged, this,
                   &SystemTrayController::updateAutomaticIconVariant);
}

void SystemTrayController::updateAutomaticIconVariant() {
    QString source;
    const TrayIconVariant variant = resolveAutomaticTrayIconVariant(_systemColorScheme, source);
    if (variant == _iconVariant) {
        return;
    }

    qCInfo(lcSystemTrayController) << "System tray icon variant changed | from:" << toQString(_iconVariant)
                                   << "| to:" << toQString(variant) << "| source:" << source;
    _iconVariant = variant;
    _trayIcon.setIcon(QIcon(trayIconPath(_iconState, _iconVariant)));
}

void SystemTrayController::showMainWindow() const {
    if (_mainWindow == nullptr) {
        qCWarning(lcSystemTrayController) << "Cannot show main window: no window registered";
        return;
    }

    qCInfo(lcSystemTrayController) << "Showing main window | visibility:" << _mainWindow->visibility()
                                   << "/ active:" << _mainWindow->isActive();
    if (_mainWindow->windowState() == Qt::WindowMinimized) {
        _mainWindow->showNormal();
    } else {
        _mainWindow->show();
    }
    _mainWindow->raise();
    _mainWindow->requestActivate();
}

void SystemTrayController::retranslate() const {
    if (_openAction) {
        _openAction->setText(qtTrId("statusBarOpenApp"));
    }

    if (_settingsAction) {
        _settingsAction->setText(qtTrId("statusBarSettings"));
    }

    if (_quitAction) {
        _quitAction->setText(qtTrId("statusBarQuitApp"));
    }
}

void SystemTrayController::setSettingsAvailable(const bool available) {
    if (_isSettingsAvailable == available) {
        return;
    }

    _isSettingsAvailable = available;
    qCInfo(lcSystemTrayController) << "Settings menu entry availability changed | available:" << available;
    if (_settingsAction) {
        _settingsAction->setEnabled(available);
    }
}

void SystemTrayController::showSettingsWindow() {
    emit openSettingsWindowRequested();
}

void SystemTrayController::hideMainWindow() {
    if (_mainWindow == nullptr) {
        qCWarning(lcSystemTrayController) << "Cannot hide main window: no window registered";
        return;
    }

    if (!_isTrayModeActive) {
        qCWarning(lcSystemTrayController)
                << "Cannot hide main window in fallback mode, requesting application quit confirmation instead";
        emit quitConfirmationRequested();
        return;
    }

    qCInfo(lcSystemTrayController) << "Hiding main window instead of quitting";
    _mainWindow->hide();
}

void SystemTrayController::requestApplicationQuit() {
    if (_quitRequestIssued) {
        qCDebug(lcSystemTrayController) << "Ignoring duplicate application quit request";
        return;
    }

    _quitRequestIssued = true;
    qCInfo(lcSystemTrayController) << "Application quit requested";
    emit quitRequested();
}

void SystemTrayController::startTrayAvailabilityRetry() {
    if (_trayAvailabilityRetryTimer.isActive()) {
        return;
    }

#ifdef QT_DEBUG
    if (forceNoTrayRequested()) {
        qCInfo(lcSystemTrayController) << "Debug override keeps system tray unavailable";
    }
#endif
    _trayAvailabilityRetryCount = 0;
    qCInfo(lcSystemTrayController) << "Starting system tray availability retry loop | intervalMs:"
                                   << trayAvailabilityRetryIntervalMs << "| limit:" << trayAvailabilityRetryLimit;
    _trayAvailabilityRetryTimer.start();
}

void SystemTrayController::stopTrayAvailabilityRetry() {
    if (_trayAvailabilityRetryTimer.isActive()) {
        qCInfo(lcSystemTrayController) << "Stopping system tray availability retry loop";
        _trayAvailabilityRetryTimer.stop();
    }
    _trayAvailabilityRetryCount = 0;
}

void SystemTrayController::attemptTrayActivation() {
    if (_isTrayModeActive) {
        stopTrayAvailabilityRetry();
        return;
    }

#ifdef QT_DEBUG
    _isTrayAvailable = !forceNoTrayRequested() && QSystemTrayIcon::isSystemTrayAvailable();
#else
    _isTrayAvailable = QSystemTrayIcon::isSystemTrayAvailable();
#endif
    if (_isTrayAvailable) {
        qCInfo(lcSystemTrayController) << "System tray became available, activating tray mode";
        activateTrayMode();
        return;
    }

    ++_trayAvailabilityRetryCount;
    qCInfo(lcSystemTrayController) << "System tray still unavailable | retry:" << _trayAvailabilityRetryCount << "/"
                                   << trayAvailabilityRetryLimit;

    if (_trayAvailabilityRetryCount >= trayAvailabilityRetryLimit) {
        qCWarning(lcSystemTrayController) << "System tray unavailable after retry limit, staying in fallback window mode";
        stopTrayAvailabilityRetry();
        return;
    }

    _trayAvailabilityRetryTimer.start();
}

void SystemTrayController::activateTrayMode() {
    if (_isTrayModeActive) {
        return;
    }

    _isTrayAvailable = true;
    _isTrayModeActive = true;
    stopTrayAvailabilityRetry();
    _trayIcon.show();
    qCInfo(lcSystemTrayController) << "System tray mode activated | visible:" << _trayIcon.isVisible();
    emit trayModeActiveChanged(true);
}

void SystemTrayController::refreshIconState() {
    if (!_isProductStateInitialized || (_appCache == nullptr)) {
        setIconState(TrayIconState::Neutral);
        return;
    }

    const auto syncs = _appCache->syncs();
    if (std::ranges::any_of(syncs, [this](const BaseSync &sync) {
            const auto runtimeInfo = _appCache->syncRuntimeInfo(sync.dbId());
            return runtimeInfo.has_value() && isSyncStatus(runtimeInfo->status);
        })) {
        setIconState(TrayIconState::Sync);
        return;
    }

    if (_syncErrorsProjection && _syncErrorsProjection->hasTrayRelevantError()) {
        setIconState(TrayIconState::Error);
        return;
    }

    if (_isNotificationActive) {
        setIconState(TrayIconState::Notification);
        return;
    }

    if (!syncs.empty() && std::ranges::all_of(syncs, [this](const BaseSync &sync) {
            const auto runtimeInfo = _appCache->syncRuntimeInfo(sync.dbId());
            return runtimeInfo.has_value() && isPauseStatus(runtimeInfo->status);
        })) {
        setIconState(TrayIconState::Pause);
        return;
    }

    setIconState(TrayIconState::Neutral);
}

void SystemTrayController::onTrayActivated(const QSystemTrayIcon::ActivationReason reason) {
    _userActionLog.recordAction(u"tray.icon"_s, {{u"reason"_s, activationReasonName(reason)}});
    qCInfo(lcSystemTrayController) << "System tray activated | reason:" << reason;

    if (!_isTrayModeActive) {
        qCWarning(lcSystemTrayController) << "Tray activation ignored because tray mode is not active";
        return;
    }

    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick || reason == QSystemTrayIcon::MiddleClick) {
        emit openMainWindowRequested();
    }
}

} // namespace KDC
