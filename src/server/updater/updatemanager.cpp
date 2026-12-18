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

#include "updatemanager.h"

#if defined(KD_MACOS)
#include "sparkleupdater.h"
#elif defined(KD_WINDOWS)
#include "windowsupdater.h"
#else
#include "linuxupdater.h"
#endif

#include "libcommon/utility/utility.h"
#include "libcommonserver/log/log.h"
#include "requests/parameterscache.h"

namespace KDC {

UpdateManager::UpdateManager(QObject *parent) :
    QObject(parent) {
    initUpdater();

    (void) connect(&_updateCheckTimer, &QTimer::timeout, this, &UpdateManager::slotTimerFired);

    static constexpr auto checkInterval = std::chrono::hours(1);
    _updateCheckTimer.start(std::chrono::milliseconds(checkInterval).count());

    // Setup callback for update state change notification
    const std::function<void(UpdateState)> callback = std::bind_front(&UpdateManager::onUpdateStateChanged, this);
    _updater->setStateChangeCallback(callback);
    (void) connect(this, &UpdateManager::updateStateChanged, this, &UpdateManager::slotUpdateStateChanged, Qt::QueuedConnection);

    // At startup, do a check in any case and setup distribution channel.
    QTimer::singleShot(3000, this, [this]() {
        applyDistributionChannel(ParametersCache::instance()->parameters().distributionChannel(), UpdateCheckOrigin::Scheduled);
    });
}

void UpdateManager::setDistributionChannel(const DistributionChannel channel) {
    applyDistributionChannel(channel, UpdateCheckOrigin::ChannelChange);
}

void UpdateManager::applyDistributionChannel(const DistributionChannel channel, const UpdateCheckOrigin origin) {
    if (_currentChannel == channel) {
        return;
    }
    _currentChannel = channel;
    checkUpdateAvailable(origin);
    ParametersCache::instance()->parameters().setDistributionChannel(_currentChannel);
    ParametersCache::instance()->save();
    sentry::Handler::instance()->setDistributionChannel(_currentChannel);
}

void UpdateManager::checkUpdateAvailable(const UpdateCheckOrigin origin) {
    _lastCheckOrigin = origin;
    (void) _updater->checkUpdateAvailable(_currentChannel);
}

void UpdateManager::startInstaller() const {
    LOG_DEBUG(Log::instance()->getLogger(), "startInstaller called!");

    // Cleanup skipped version
    _updater->unskipVersion();

    _updater->startInstaller();
}

void UpdateManager::slotTimerFired() {
    checkUpdateAvailable(UpdateCheckOrigin::Scheduled);
}

void UpdateManager::slotUpdateStateChanged(const UpdateState newState) {
    LOG_DEBUG(Log::instance()->getLogger(), "New update state: " << newState);
    switch (newState) {
        case UpdateState::UpToDate:
        case UpdateState::Checking:
        case UpdateState::Downloading: {
            // Nothing to do
            break;
        }
        case UpdateState::ManualUpdateAvailable: {
#if !defined(KD_LINUX)
            // The Linux client notifies updates itself, with an action that opens its Settings.
            emit updateAnnouncement(tr("New update available."),
                                    tr("Version %1 is available for download.").arg(_updater->versionInfo().tag.c_str()));
#endif
            break;
        }
        case UpdateState::Available: {
            // A new version has been found
            if (_lastCheckOrigin == UpdateCheckOrigin::ChannelChange) {
                _updater->onUpdateFoundAfterChannelChange();
            } else {
                _updater->onUpdateFound();
            }
            break;
        }
        case UpdateState::Ready: {
            if (AbstractUpdater::isVersionSkipped(_updater->versionInfo().fullVersion())) break;
                // The new version is ready to be installed
#if defined(KD_WINDOWS)
            emit showUpdateDialog();
#endif
            break;
        }
        case UpdateState::Unknown:
        case UpdateState::DownloadError:
        case UpdateState::CheckError:
        case UpdateState::UpdateError:
        case UpdateState::NoUpdate: {
            // An error occurred
            break;
        }
        case UpdateState::EnumEnd: {
            assert(false && "Invalid enum value in switch statement.");
        }
    }
}

void UpdateManager::initUpdater() {
    _updater = createUpdater();
}

void UpdateManager::onUpdateStateChanged(const UpdateState newState) {
    // Emit signal in order to run `slotUpdateStateChanged` in main thread
    emit updateStateChanged(newState);
    if (_updater->appShouldBeBlocked()) emit requireUpdate();
}

} // namespace KDC
