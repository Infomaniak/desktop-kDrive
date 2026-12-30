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

#include "app/mainwindow/syncerroractionhandler.h"

#include "app/appconstants.h"
#include "app/cache/syncerrorsprojection.h"
#include "app/desktop/filemanager.h"
#include "app/errors/syncerrorcatalog.h"
#include "app/navigation/approuter.h"
#include "app/services/syncerrorservice.h"
#include "app/services/syncservice.h"
#include "app/settings/settingswindowcontroller.h"
#include "app/syncconfiguration/localpaths.h"
#include "libcommon/utility/types.h"

#include <QDesktopServices>
#include <QLoggingCategory>
#include <QStorageInfo>
#include <QUrl>

#include <filesystem>
#include <system_error>

namespace KDC {

namespace {

Q_LOGGING_CATEGORY(lcSyncErrorActionHandler, "gui.v4.syncerroractions", QtInfoMsg)

void openUrl(const QUrl &url) {
    if (!QDesktopServices::openUrl(url)) {
        qCWarning(lcSyncErrorActionHandler) << "Cannot open URL | url:" << url;
    }
}

// Opens a folder of the synchronization in the file manager. `path` is relative to the root, or absolute (`FileRescuer`
// stores an absolute destination); the folder must still exist and stay below the root.
void openLocalFolder(const SyncContext &context, const SyncPath &path) {
    const auto folder = resolveExistingPathBelowSyncRoot(context.syncInfo.localPath(), path);
    if (!folder.has_value()) {
        qCWarning(lcSyncErrorActionHandler) << "Local folder unavailable | syncDbId:" << context.syncInfo.dbId();
        return;
    }
    openUrl(QUrl::fromLocalFile(Path2QStr(folder.value())));
}

// Opens a file of the synchronization in its default application, under the same conditions as `openLocalFolder`.
void openLocalFile(const SyncContext &context, const SyncPath &path) {
    // An empty path designates the root, which is not a file.
    const auto file = path.empty() ? std::nullopt : resolveExistingPathBelowSyncRoot(context.syncInfo.localPath(), path);
    if (!file.has_value()) {
        qCWarning(lcSyncErrorActionHandler) << "Local file unavailable | syncDbId:" << context.syncInfo.dbId();
        return;
    }
    openUrl(QUrl::fromLocalFile(Path2QStr(file.value())));
}

SyncPath parentFolder(const SyncPath &path) {
    return path.lexically_normal().parent_path();
}

// Shows an item of the synchronization selected in its folder. An item that is gone, or the root, opens the folder that
// contains it instead, under the same conditions as `openLocalFolder`.
void revealLocalItem(const SyncContext &context, const SyncPath &path) {
    const auto item = path.empty() ? std::nullopt : resolveExistingPathBelowSyncRoot(context.syncInfo.localPath(), path);
    if (!item.has_value()) {
        openLocalFolder(context, parentFolder(path));
        return;
    }

    revealInFileManager(item.value());
}

// Opens the item on kDrive web when the server knows it, otherwise shows it in its local folder: the user renames it there.
void openItem(const Error &error, const SyncContext &context) {
    if (!error.remoteNodeId().empty()) {
        openUrl(AppConstants::WebDrive::itemRedirectUri(context.drive.driveId(), error.remoteNodeId()));
        return;
    }
    revealLocalItem(context, error.path());
}

// Opens the folder that contains the synchronization root, which may itself be gone (moved, deleted or on an unplugged
// disk). It is above the root, so it is not resolved below it.
void openSyncParentFolder(const SyncContext &context) {
    auto syncRoot = context.syncInfo.localPath().lexically_normal();
    if (!syncRoot.has_filename()) {
        syncRoot = syncRoot.parent_path(); // Trailing separator
    }
    const auto folder = syncRoot.parent_path();
    if (std::error_code errorCode; folder.empty() || !std::filesystem::is_directory(folder, errorCode)) {
        qCWarning(lcSyncErrorActionHandler) << "Synchronization parent folder unavailable | syncDbId:" << context.syncInfo.dbId();
        return;
    }
    openUrl(QUrl::fromLocalFile(Path2QStr(folder)));
}

} // namespace

SyncErrorActionHandler::SyncErrorActionHandler(SyncService &syncService, SyncErrorService &syncErrorService,
                                               SettingsWindowController &settingsWindowController, QObject *const parent) :
    QObject(parent),
    _syncService(syncService),
    _syncErrorService(syncErrorService),
    _settingsWindowController(settingsWindowController) {}

void SyncErrorActionHandler::trigger(const ClassifiedSyncError &classified, const SyncContext &context) {
    run(describeSyncError(classified.kind, context.drive.admin()).action, classified, context);
}

void SyncErrorActionHandler::run(const SyncErrorAction action, const ClassifiedSyncError &classified,
                                 const SyncContext &context) {
    const auto &error = classified.error;
    const auto syncDbId = context.syncInfo.dbId();
    qCInfo(lcSyncErrorActionHandler) << "Sync error action requested | kind:" << classified.kind << "| action:" << action
                                     << "| errorDbId:" << error.dbId() << "| syncDbId:" << syncDbId;

    switch (action) {
        case SyncErrorAction::Rename:
            openItem(error, context);
            break;
        case SyncErrorAction::OpenOnline:
            // The errors page shows this button only for an item the server knows.
            if (error.remoteNodeId().empty()) {
                qCWarning(lcSyncErrorActionHandler) << "Remote item unknown | errorDbId:" << error.dbId();
                break;
            }
            openUrl(AppConstants::WebDrive::itemRedirectUri(context.drive.driveId(), error.remoteNodeId()));
            break;
        case SyncErrorAction::OpenParentFolder:
            revealLocalItem(context, error.path());
            break;
        case SyncErrorAction::OpenRescueFolder:
            revealLocalItem(context, error.destinationPath());
            break;
        case SyncErrorAction::ManageDiskSpace:
            // No disk usage tool is common to every desktop environment: open the volume of the synchronization.
            openUrl(QUrl::fromLocalFile(QStorageInfo(Path2QStr(context.syncInfo.localPath())).rootPath()));
            break;
        case SyncErrorAction::ManageStorage:
        case SyncErrorAction::RenewSubscription:
            openUrl(AppConstants::Drive::upsellUri(context.drive));
            break;
        case SyncErrorAction::WakeUp:
            // Opening the drive on the web wakes it up.
            openUrl(AppConstants::WebDrive::destinationUri(context.drive.driveId(),
                                                           AppConstants::WebDrive::Destination::OnlineDrive));
            break;
        case SyncErrorAction::OpenSyncParentFolder:
            openSyncParentFolder(context);
            break;
        case SyncErrorAction::OpenExclusions:
            _settingsWindowController.requestOpenFileExclusions();
            break;
        case SyncErrorAction::CreateNewSync:
            _settingsWindowController.requestOpenAccounts();
            break;
        case SyncErrorAction::Explain:
            emit explanationRequested(error.dbId());
            break;
        case SyncErrorAction::RestartSync:
            _syncService.startSync(syncDbId);
            break;
        case SyncErrorAction::RefreshErrors:
            _syncErrorService.refreshErrors(syncDbId);
            break;
        case SyncErrorAction::Reconnect:
            emit loginRequested();
            break;
        case SyncErrorAction::ContactSupport:
            AppRouter::openSupport();
            break;
        case SyncErrorAction::ChooseVersion:
            emit versionSelectionRequested(error.dbId());
            break;
        case SyncErrorAction::None:
        case SyncErrorAction::EnumEnd:
            // These rows have no button.
            qCWarning(lcSyncErrorActionHandler)
                    << "Sync error action not available | action:" << action << "| errorDbId:" << error.dbId();
            break;
    }
}

void SyncErrorActionHandler::openConflictVersion(const ClassifiedSyncError &classified, const SyncContext &context,
                                                 const ReplicaSide side) {
    const auto &error = classified.error;
    qCInfo(lcSyncErrorActionHandler) << "Conflict version opening requested | side:" << side << "| errorDbId:" << error.dbId();
    // The server renamed the local version into a conflict copy and put the remote version at the original path.
    if (side == ReplicaSide::Local) {
        openLocalFile(context, error.destinationPath());
    } else if (!error.remoteNodeId().empty()) {
        openUrl(AppConstants::WebDrive::itemRedirectUri(context.drive.driveId(), error.remoteNodeId()));
    } else {
        openLocalFile(context, error.path());
    }
}

} // namespace KDC
