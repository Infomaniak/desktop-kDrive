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

#include "app/mainwindow/activitiescontroller.h"
#include "app/desktop/filemanager.h"
#include "app/navigation/approuter.h"
#include "app/syncconfiguration/localpaths.h"

#include "libcommon/utility/types.h"
#include "libcommon/utility/utility.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QPointer>
#include <QUrl>

#include <algorithm>
#include <cstdint>

namespace KDC {

namespace {
Q_LOGGING_CATEGORY(lcActivitiesController, "gui.v4.activitiescontroller", QtInfoMsg)

enum class ActivitiesTitleState : uint8_t {
    Loading,
    Offline,
    InProgress,
    NoActivity,
    Idle,
    Paused,
};

ActivitiesTitleState resolveTitleState(const bool hasSync, const bool offline, const std::optional<SyncStatus> runtimeStatus,
                                       const bool hasActivities) {
    if (!hasSync || !runtimeStatus.has_value()) {
        return ActivitiesTitleState::Loading;
    }

    // Select the title by priority: runtime availability, synchronization state, list content, then stable runtime state.
    // This keeps a meaningful synchronization state visible even before the first activity is received.
    switch (*runtimeStatus) {
        case SyncStatus::Undefined:
        case SyncStatus::EnumEnd:
            return ActivitiesTitleState::Loading;
        case SyncStatus::Idle:
        case SyncStatus::Paused:
            if (offline) {
                return ActivitiesTitleState::Offline;
            }
            break;
        case SyncStatus::Starting:
        case SyncStatus::Running:
        case SyncStatus::PauseAsked:
        case SyncStatus::StopAsked:
            return ActivitiesTitleState::InProgress;
        case SyncStatus::Stopped:
        case SyncStatus::Error:
            break;
    }

    if (!hasActivities) {
        return ActivitiesTitleState::NoActivity;
    }
    return *runtimeStatus == SyncStatus::Idle ? ActivitiesTitleState::Idle : ActivitiesTitleState::Paused;
}

QString titleForState(const ActivitiesTitleState state) {
    switch (state) {
        case ActivitiesTitleState::Loading:
            return {};
        case ActivitiesTitleState::Offline:
            return qtTrId("activitiesTitleOffline");
        case ActivitiesTitleState::InProgress:
            return qtTrId("activitiesTitleInProgress");
        case ActivitiesTitleState::NoActivity:
            return qtTrId("activitiesTitleNoActivity");
        case ActivitiesTitleState::Idle:
            return qtTrId("activitiesTitleIdle");
        case ActivitiesTitleState::Paused:
            return qtTrId("activitiesTitlePause");
    }
    return {};
}

std::optional<SyncPath> safeRelativePath(const SyncPath &path) {
    if (path.has_root_path()) {
        return std::nullopt;
    }
    SyncPath normalizedPath = path.relative_path().lexically_normal();
    if (normalizedPath.empty() || normalizedPath == SyncPath{"."}) {
        return std::nullopt;
    }
    if (std::ranges::any_of(normalizedPath, [](const SyncPath &component) { return component == SyncPath{".."}; })) {
        return std::nullopt;
    }
    return normalizedPath;
}

} // namespace

ActivitiesController::ActivitiesController(const ActivityStore &activityStore, const AppCache &appCache,
                                           MainSelectionStore &selectionStore, const NetworkStatusObserver &networkStatusObserver,
                                           ActivityService &activityService, AppRouter &appRouter,
                                           SyncProgressState &syncProgress, QObject *const parent) :
    QObject(parent),
    _appCache(appCache),
    _selectionStore(selectionStore),
    _networkStatusObserver(networkStatusObserver),
    _activityService(activityService),
    _appRouter(appRouter),
    _syncProgress(syncProgress),
    _model(activityStore, appCache, selectionStore, this),
    _shareLink(appCache, selectionStore, activityService, this) {
    (void) connect(&_model, &ActivityListModel::filterChanged, this, &ActivitiesController::filterChanged);
    (void) connect(&_model, &ActivityListModel::projectionChanged, this, &ActivitiesController::refreshPageState);
    (void) connect(&_selectionStore, &MainSelectionStore::currentContextChanged, this, &ActivitiesController::refreshPageState);
    (void) connect(&_selectionStore, &MainSelectionStore::currentSyncRuntimeInfoChanged, this,
                   &ActivitiesController::refreshPageState);
    (void) connect(&_selectionStore, &MainSelectionStore::currentSyncStatusChanged, this,
                   &ActivitiesController::refreshPageState);
    (void) connect(&_networkStatusObserver, &NetworkStatusObserver::offlineChanged, this,
                   &ActivitiesController::refreshPageState);
    (void) connect(&_activityService, &ActivityService::actionFailed, this, [this](const GenericId activityLocalId) {
        emit actionFailed(ActivityListModel::activityRowId(activityLocalId));
    });
    refreshPageState();
}

void ActivitiesController::setFilter(const ActivityListModel::Filter filter) {
    _model.setFilter(filter);
}

void ActivitiesController::retranslate() {
    _model.retranslate();
    refreshPageState();
}

/**
 * Opens the folder represented by the activity target, or shows the file target selected in its folder.
 * @param rowId the stable model row identifier for the activity or error
 */
void ActivitiesController::openLocal(const QString &rowId) {
    openLocalPath(rowId, false);
}

/**
 * Opens the parent folder of the activity target.
 * @param rowId the stable model row identifier for the activity or error
 */
void ActivitiesController::openFolder(const QString &rowId) {
    openLocalPath(rowId, true);
}

/**
 * Opens either the activity target according to its node type, or the exact parent represented by the Folder column.
 * Both variants resolve and canonicalize the destination below the selected synchronization root before invoking the
 * desktop service. The Folder action deliberately does not require the activity target itself to still exist.
 */
void ActivitiesController::openLocalPath(const QString &rowId, const bool openDisplayedFolder) {
    const auto target = _model.actionTarget(rowId);
    if (!target.has_value()) {
        qCWarning(lcActivitiesController) << "Local activity action rejected for unknown row | rowId:" << rowId;
        emit actionFailed(rowId);
        return;
    }
    const auto context = actionSyncContext(*target, rowId);
    if (!context.has_value()) {
        emit actionFailed(rowId);
        return;
    }
    const auto relativePath = safeRelativePath(target->relativePath);
    if (!relativePath.has_value()) {
        qCWarning(lcActivitiesController) << "Local activity action rejected for invalid path"
                                          << "| rowId:" << rowId << "| path:" << Path2QStr(target->relativePath);
        emit actionFailed(rowId);
        return;
    }

    const SyncPath requestedRelativePath = openDisplayedFolder ? relativePath->parent_path() : *relativePath;
    const auto canonicalTargetPath = resolveExistingPathBelowSyncRoot(context->syncInfo.localPath(), requestedRelativePath);
    if (!canonicalTargetPath.has_value()) {
        qCWarning(lcActivitiesController) << "Local activity target is missing or outside the synchronization root"
                                          << "| rowId:" << rowId << "| path:" << Path2QStr(requestedRelativePath);
        emit actionFailed(rowId);
        return;
    }

    const bool targetIsDir = QFileInfo{Path2QStr(canonicalTargetPath.value())}.isDir();
    if (!openDisplayedFolder && !targetIsDir) {
        revealInFileManager(*canonicalTargetPath, this, [this, rowId] { emit actionFailed(rowId); });
        return;
    }

    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(Path2QStr(canonicalTargetPath.value())))) {
        qCWarning(lcActivitiesController) << "Desktop service failed to open local activity folder"
                                          << "| rowId:" << rowId << "| folder:" << Path2QStr(canonicalTargetPath.value());
        emit actionFailed(rowId);
    }
}

void ActivitiesController::openOnline(const QString &rowId) {
    const auto target = _model.actionTarget(rowId);
    if (!target.has_value() || target->remoteNodeId.empty()) {
        qCWarning(lcActivitiesController) << "Online activity action rejected for unavailable node | rowId:" << rowId;
        emit actionFailed(rowId);
        return;
    }
    const auto context = actionSyncContext(*target, rowId);
    if (!context.has_value()) {
        emit actionFailed(rowId);
        return;
    }
    _activityService.openOnline(target->activityLocalId, context->drive.dbId(), target->remoteNodeId);
}

void ActivitiesController::openShareDialog(const QString &rowId) {
    const auto target = _model.actionTarget(rowId);
    if (!target.has_value() || target->remoteNodeId.empty()) {
        qCWarning(lcActivitiesController) << "Share dialog rejected for unavailable node | rowId:" << rowId;
        emit actionFailed(rowId);
        return;
    }

    const auto context = actionSyncContext(*target, rowId);
    if (!context.has_value()) {
        emit actionFailed(rowId);
        return;
    }

    const bool isDirectory = target->nodeType == NodeType::Directory;
    // A folder icon comes from `isDirectory` alone: a file icon name would be loaded before the chip knows it is a folder.
    _shareLink.open({.driveDbId = context->drive.dbId(),
                     .remoteNodeId = target->remoteNodeId,
                     .name = target->name,
                     .iconName = isDirectory ? QString{} : target->fileIconName,
                     .isDirectory = isDirectory});
}

// TODO: Remove once the activity menu opens the "Share" dialog.
void ActivitiesController::copyShareLink(const QString &rowId) {
    const auto target = _model.actionTarget(rowId);
    if (!target.has_value() || target->remoteNodeId.empty()) {
        qCWarning(lcActivitiesController) << "Share-link activity action rejected for unavailable node | rowId:" << rowId;
        emit shareLinkCopyFailed(rowId);
        emit actionFailed(rowId);
        return;
    }

    const auto context = actionSyncContext(*target, rowId);
    if (!context.has_value()) {
        emit shareLinkCopyFailed(rowId);
        emit actionFailed(rowId);
        return;
    }

    emit shareLinkCopyStarted(rowId);
    const QPointer<ActivitiesController> guard{this};
    _activityService.copyLink(ActivityService::LinkKind::Public, context->drive.dbId(), target->remoteNodeId,
                              [guard, rowId](const ActivityService::LinkCopyResult result) {
                                  if (guard.isNull()) {
                                      return;
                                  }
                                  if (result == ActivityService::LinkCopyResult::Copied) {
                                      emit guard->shareLinkCopied(rowId);
                                  } else {
                                      emit guard->shareLinkCopyFailed(rowId);
                                  }
                              });
}

void ActivitiesController::requestFixErrors(const QString &rowId) {
    const auto target = _model.actionTarget(rowId);
    if (!target.has_value() || target->activeErrorDbIds.empty()) {
        qCInfo(lcActivitiesController) << "Activity error resolution ignored because the row has no active error"
                                       << "| rowId:" << rowId;
        return;
    }
    qCInfo(lcActivitiesController) << "Opening the errors page from an activity"
                                   << "| rowId:" << rowId << "| activeErrorCount:" << target->activeErrorDbIds.size();
    emit fixErrorsRequested(target->activeErrorDbIds);
    _appRouter.showErrors();
}

void ActivitiesController::requestFixAllErrors() {
    const auto context = _selectionStore.currentSyncContext();
    qCInfo(lcActivitiesController) << "Opening the errors page from the activities banner"
                                   << "| syncDbId:" << _selectionStore.currentSyncDbId()
                                   << "| activeErrorCount:" << (context.has_value() ? context->errors.size() : 0);
    _appRouter.showErrors();
}

void ActivitiesController::refreshPageState() {
    const bool nextHasActivities = _model.rowCount() > 0;
    const auto context = _selectionStore.currentSyncContext();
    const qint32 nextErrorCount = context.has_value() ? static_cast<qint32>(context->errors.size()) : 0;
    const auto runtimeInfo = _selectionStore.currentSyncRuntimeInfo();
    const auto runtimeStatus = runtimeInfo.has_value() ? std::make_optional(runtimeInfo->status) : std::nullopt;
    const auto titleState =
            resolveTitleState(context.has_value(), _networkStatusObserver.offline(), runtimeStatus, nextHasActivities);
    const bool nextLoading = titleState == ActivitiesTitleState::Loading;
    const QString nextTitle = titleForState(titleState);

    if (_hasActivities != nextHasActivities) {
        _hasActivities = nextHasActivities;
        emit hasActivitiesChanged();
    }
    if (_errorCount != nextErrorCount) {
        _errorCount = nextErrorCount;
        emit errorCountChanged();
    }
    if (_loading != nextLoading) {
        _loading = nextLoading;
        emit loadingChanged();
    }
    if (_title != nextTitle) {
        _title = nextTitle;
        emit titleChanged();
    }
}

std::optional<SyncContext> ActivitiesController::actionSyncContext(const ActivityListModel::ActionTarget &target,
                                                                   const QString &rowId) const {
    auto context = _appCache.syncContext(target.syncDbId);
    if (!context.has_value() || context->syncInfo.dbId() != target.syncDbId || context->drive.dbId() <= 0) {
        qCWarning(lcActivitiesController) << "Activity action rejected because its synchronization context disappeared"
                                          << "| rowId:" << rowId << "| syncDbId:" << target.syncDbId;
        return std::nullopt;
    }
    return context;
}

} // namespace KDC
