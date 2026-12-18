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

#include "onboardingsyncconfigurationcontroller.h"

#include "app/appconstants.h"
#include "app/cache/appcache.h"
#include "app/cache/onboardingstate.h"
#include "app/onboarding/onboardingflowcontroller.h"
#include "app/services/commservice.h"
#include "app/syncconfiguration/localpaths.h"
#include "libcommon/utility/utility.h"

#include <QDir>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QPointer>

#include <algorithm>
#include <unordered_map>

using namespace Qt::StringLiterals;

namespace KDC {

namespace {
Q_LOGGING_CATEGORY(lcOnboardingSyncConfiguration, "gui.v4.onboarding.syncconfiguration", QtInfoMsg)
} // namespace

OnboardingSyncConfigurationController::OnboardingSyncConfigurationController(AppCache &appCache, OnboardingState &onboardingState,
                                                                             OnboardingFlowController &flowController,
                                                                             CommService &commService, QObject *const parent) :
    QObject(parent),
    _appCache(appCache),
    _onboardingState(onboardingState),
    _flowController(flowController),
    _commService(commService),
    _selectedDrivesModel(this),
    _folderProvider(commService),
    _folderTreeModel(_folderProvider, this) {
    (void) connect(&_flowController, &OnboardingFlowController::advancedSettingsRequested, this,
                   &OnboardingSyncConfigurationController::open);
    (void) connect(&_folderTreeModel, &RemoteFolderTreeModel::stateChanged, this,
                   &OnboardingSyncConfigurationController::presentationChanged);
}

bool OnboardingSyncConfigurationController::canValidate() const {
    if (_busy) return false;
    if (_page == FolderSelection) return !_folderTreeModel.loading() && !_folderTreeModel.loadFailed();
    if (_page == DriveConfiguration) return currentDraft() && !currentDraft()->config.localPath.isEmpty();
    return !_drafts.empty() && std::ranges::all_of(_drafts, [](const Draft &draft) { return !draft.config.localPath.isEmpty(); });
}

void OnboardingSyncConfigurationController::retranslate() {
    _folderTreeModel.retranslate();
    emit presentationChanged();
}

QString OnboardingSyncConfigurationController::currentDriveName() const {
    return currentDraft() ? currentDraft()->driveName : QString{};
}

QColor OnboardingSyncConfigurationController::currentDriveColor() const {
    return currentDraft() ? currentDraft()->driveColor : AppConstants::Drive::defaultColor();
}

QString OnboardingSyncConfigurationController::currentLocalPath() const {
    return currentDraft() ? displayLocalPath(currentDraft()->config.localPath) : QString{};
}

bool OnboardingSyncConfigurationController::currentUsesDefaultFolder() const {
    return currentDraft() && currentDraft()->config.usesDefaultLocalPath;
}

bool OnboardingSyncConfigurationController::currentHasCustomSelection() const {
    return currentDraft() && !currentDraft()->config.blackList.empty();
}

void OnboardingSyncConfigurationController::open() {
    if (_visible) return;
    buildDrafts();
    if (_drafts.empty()) {
        qCWarning(lcOnboardingSyncConfiguration) << "Sync configuration not opened: no selected drive is available";
        return;
    }

    qCInfo(lcOnboardingSyncConfiguration) << "Sync configuration opened | drives:" << _drafts.size();
    ++_requestGeneration;
    _visible = true;
    _busy = false;
    _localFolderErrorId.clear();
    _currentRow = -1;
    setPage(Summary);
    emit visibleChanged();
    showInitialPage();
}

void OnboardingSyncConfigurationController::configureDrive(const int32_t row) {
    if (_busy || row < 0 || static_cast<std::size_t>(row) >= _drafts.size()) return;
    openDrive(row);
}

void OnboardingSyncConfigurationController::cancelCurrentPage() {
    // Leaving the page drops the path validation it started: its result would land on a page the user has left.
    abortPendingRequest();
    clearLocalFolderError();
    if (_page == FolderSelection) {
        setPage(DriveConfiguration);
        emit presentationChanged();
        return;
    }
    if (_page == DriveConfiguration) {
        if (_driveSnapshot && currentDraft()) currentDraft()->config = *_driveSnapshot;
        refreshSummaryModel();
        if (_drafts.size() == 1) {
            closeWithoutCommit();
        } else {
            _currentRow = -1;
            setPage(Summary);
            emit presentationChanged();
        }
        return;
    }
    closeWithoutCommit();
}

void OnboardingSyncConfigurationController::validateCurrentPage() {
    clearLocalFolderError();
    if (!canValidate()) return;
    if (_page == FolderSelection) {
        if (Draft *const draft = currentDraft()) {
            draft->config.blackList = _folderTreeModel.blackList();
            qCInfo(lcOnboardingSyncConfiguration) << "Remote folder selection validated | driveId:" << draft->key.driveId
                                                  << "/ excluded folders:" << draft->config.blackList.size();
        }
        setPage(DriveConfiguration);
        refreshSummaryModel();
        emit presentationChanged();
        return;
    }
    if (_page == DriveConfiguration) {
        refreshSummaryModel();
        if (_drafts.size() == 1) {
            commitAndClose();
        } else {
            _currentRow = -1;
            setPage(Summary);
            emit presentationChanged();
        }
        return;
    }
    commitAndClose();
}

void OnboardingSyncConfigurationController::requestCustomFolder() {
    if (_busy || !currentDraft()) return;
    const QFileInfo currentLocation(currentDraft()->config.localPath);
    emit customFolderRequested(
            QUrl::fromLocalFile(currentLocation.exists() ? currentLocation.absoluteFilePath() : currentLocation.absolutePath()));
}

void OnboardingSyncConfigurationController::notifyCustomFolderDialogClosed() {
    emit customFolderDialogClosed();
}

void OnboardingSyncConfigurationController::applyCustomFolder(const QUrl &folderUrl) {
    if (_busy) return;
    const Draft *const draft = currentDraft();
    const QString path = QDir::cleanPath(folderUrl.toLocalFile());
    if (!draft || path.isEmpty()) return;
    if (conflictsWithAnotherDraft(path, _currentRow)) {
        qCInfo(lcOnboardingSyncConfiguration)
                << "Custom local folder rejected: it overlaps another drive's folder | path:" << path;
        setLocalFolderErrorId(u"teachingTipInvalidFolderContent"_s);
        return;
    }

    setBusy(true);
    clearLocalFolderError();
    const uint64_t generation = ++_requestGeneration;
    const QPointer self(this);
    _commService.requestIsPathValidForNewSync(
            QStr2Path(path), SyncConfiguration::Classic, [self, generation, path](const ExitInfo &exitInfo, const bool valid) {
                if (!self || generation != self->_requestGeneration) return;
                self->setBusy(false);
                if (!exitInfo || !valid || !self->currentDraft()) {
                    qCWarning(lcOnboardingSyncConfiguration)
                            << "Custom local folder rejected | path:" << path << "/ exitInfo:" << exitInfo << "/ valid:" << valid;
                    self->setLocalFolderErrorId(u"teachingTipInvalidFolderContent"_s);
                    return;
                }
                qCInfo(lcOnboardingSyncConfiguration) << "Custom local folder chosen | path:" << path;
                self->currentDraft()->config.localPath = path;
                self->currentDraft()->config.usesDefaultLocalPath =
                        QDir::cleanPath(self->currentDraft()->config.defaultLocalPath) == path;
                self->refreshSummaryModel();
                emit self->presentationChanged();
            });
}

void OnboardingSyncConfigurationController::returnToDefaultFolder() {
    if (_busy) return;
    const Draft *const draft = currentDraft();
    if (!draft) return;

    const auto availableDrive = _appCache.availableDrive(draft->key);
    if (!availableDrive) {
        setLocalFolderErrorId(u"teachingTipInvalidFolderContent"_s);
        return;
    }

    setBusy(true);
    clearLocalFolderError();
    const AvailableDriveKey key = draft->key;
    const uint64_t generation = ++_requestGeneration;
    const QPointer self(this);
    _commService.requestFindGoodPathForNewSync(CommonUtility::str2CommString(availableDrive->name()),
                                               [self, key, generation](const ExitInfo &exitInfo, const GoodPathResult &result) {
                                                   if (!self || generation != self->_requestGeneration) return;
                                                   self->handleDefaultFolderProposal(key, generation, exitInfo, result);
                                               });
}

void OnboardingSyncConfigurationController::selectFolders() {
    const Draft *const draft = currentDraft();
    if (!draft || _busy) return;
    _folderTreeModel.configure(draft->key.userDbId, draft->key.driveId, QStr2Str(draft->config.targetNodeId),
                               draft->config.blackList);
    clearLocalFolderError();
    setPage(FolderSelection);
    emit presentationChanged();
}

OnboardingSyncConfigurationController::Draft *OnboardingSyncConfigurationController::currentDraft() {
    return _currentRow >= 0 && static_cast<std::size_t>(_currentRow) < _drafts.size()
                   ? &_drafts[static_cast<std::size_t>(_currentRow)]
                   : nullptr;
}

const OnboardingSyncConfigurationController::Draft *OnboardingSyncConfigurationController::currentDraft() const {
    return _currentRow >= 0 && static_cast<std::size_t>(_currentRow) < _drafts.size()
                   ? &_drafts[static_cast<std::size_t>(_currentRow)]
                   : nullptr;
}

bool OnboardingSyncConfigurationController::conflictsWithAnotherDraft(const QString &path, const int32_t excludedRow) const {
    for (int32_t row = 0; static_cast<std::size_t>(row) < _drafts.size(); ++row) {
        if (row == excludedRow || _drafts[static_cast<std::size_t>(row)].config.localPath.isEmpty()) continue;
        if (localPathsOverlap(path, _drafts[static_cast<std::size_t>(row)].config.localPath)) return true;
    }
    return false;
}

// Resolves collisions with the other selected drives. A client-derived candidate is checked by the server because the
// fresh proposal only vouches for the exact path returned by `UTILITY_FINDGOODPATHFORNEWSYNC`.
void OnboardingSyncConfigurationController::handleDefaultFolderProposal(const AvailableDriveKey &key, const uint64_t generation,
                                                                        const ExitInfo &exitInfo, const GoodPathResult &result) {
    if (generation != _requestGeneration) return;
    if (!exitInfo) {
        qCWarning(lcOnboardingSyncConfiguration)
                << "Default local folder request failed | driveId:" << key.driveId << "/ exitInfo:" << exitInfo;
        finishDefaultFolderRequest(key, generation, {});
        return;
    }

    const QString serverPath = QDir::cleanPath(Path2QStr(result.goodPath));
    const QString defaultPath = makeUniqueLocalPath(
            serverPath, [this](const QString &candidate) { return conflictsWithAnotherDraft(candidate, _currentRow); });
    qCDebug(lcOnboardingSyncConfiguration) << "Default local folder proposed | driveId:" << key.driveId
                                           << "/ server path:" << serverPath << "/ default path:" << defaultPath;
    if (defaultPath.isEmpty() || defaultPath == serverPath) {
        finishDefaultFolderRequest(key, generation, defaultPath);
        return;
    }

    const QPointer self(this);
    _commService.requestIsPathValidForNewSync(QStr2Path(defaultPath), SyncConfiguration::Classic,
                                              [self, key, generation, defaultPath](const ExitInfo &checkInfo, const bool valid) {
                                                  if (!self || generation != self->_requestGeneration) return;
                                                  self->finishDefaultFolderRequest(key, generation,
                                                                                   checkInfo && valid ? defaultPath : QString{});
                                              });
}

// Commits the refreshed default atomically. Failures leave the user's current custom folder and the previous default
// untouched, so retrying does not destroy a valid draft.
void OnboardingSyncConfigurationController::finishDefaultFolderRequest(const AvailableDriveKey &key, const uint64_t generation,
                                                                       const QString &defaultPath) {
    if (generation != _requestGeneration) return;

    Draft *const draft = currentDraft();
    if (!draft || draft->key != key) {
        setBusy(false);
        return;
    }

    setBusy(false);
    if (defaultPath.isEmpty()) {
        qCWarning(lcOnboardingSyncConfiguration) << "No valid default local folder found | driveId:" << key.driveId;
        setLocalFolderErrorId(u"teachingTipInvalidFolderContent"_s);
        return;
    }

    qCInfo(lcOnboardingSyncConfiguration) << "Default local folder restored | driveId:" << key.driveId
                                          << "/ path:" << defaultPath;
    draft->config.defaultLocalPath = defaultPath;
    draft->config.localPath = defaultPath;
    draft->config.usesDefaultLocalPath = true;
    clearLocalFolderError();
    refreshSummaryModel();
    emit presentationChanged();
}

void OnboardingSyncConfigurationController::buildDrafts() {
    // Reconciles the drafts with the selection instead of reloading them: a rejected commit rebuilds them with the
    // modal still open, and what the user has just configured has to survive that retry.
    std::unordered_map<AvailableDriveKey, PendingSyncConfig> editedConfigs;
    editedConfigs.reserve(_drafts.size());
    for (const auto &draft: _drafts) (void) editedConfigs.try_emplace(draft.key, draft.config);

    _drafts.clear();
    for (const auto &key: _onboardingState.selectedAvailableDriveKeys()) {
        const auto availableDrive = _appCache.availableDrive(key);
        if (!availableDrive) continue;
        const auto editedConfig = editedConfigs.find(key);
        PendingSyncConfig config = editedConfig != editedConfigs.cend()
                                           ? editedConfig->second
                                           : _onboardingState.pendingSyncConfig(key).value_or(PendingSyncConfig{});
        if (!config.localPath.isEmpty() && config.defaultLocalPath.isEmpty()) config.defaultLocalPath = config.localPath;
        _drafts.push_back({.key = key,
                           .driveName = QString::fromStdString(availableDrive->name()),
                           .driveColor = QColor(QString::fromStdString(availableDrive->color())),
                           .config = config});
    }
    (void) std::ranges::sort(_drafts, [](const Draft &lhs, const Draft &rhs) {
        if (const int nameComparison = QString::compare(lhs.driveName, rhs.driveName, Qt::CaseInsensitive); nameComparison != 0) {
            return nameComparison < 0;
        }
        if (lhs.key.accountId != rhs.key.accountId) {
            return lhs.key.accountId < rhs.key.accountId;
        }
        return lhs.key.driveId < rhs.key.driveId;
    });
    refreshSummaryModel();
}

void OnboardingSyncConfigurationController::showInitialPage() {
    if (_drafts.size() == 1) {
        openDrive(0);
    } else {
        _currentRow = -1;
        setPage(Summary);
        emit presentationChanged();
    }
}

void OnboardingSyncConfigurationController::openDrive(const int32_t row) {
    _currentRow = row;
    _driveSnapshot = _drafts[static_cast<std::size_t>(row)].config;
    qCDebug(lcOnboardingSyncConfiguration) << "Drive configuration opened | driveId:"
                                           << _drafts[static_cast<std::size_t>(row)].key.driveId
                                           << "/ local path:" << _driveSnapshot->localPath
                                           << "/ uses default folder:" << _driveSnapshot->usesDefaultLocalPath;
    clearLocalFolderError();
    setPage(DriveConfiguration);
    emit presentationChanged();
}

void OnboardingSyncConfigurationController::setPage(const Page page) {
    if (_page == page) return;
    qCDebug(lcOnboardingSyncConfiguration) << "Sync configuration page changed |" << _page << "=>" << page;
    _page = page;
    emit pageChanged();
}

void OnboardingSyncConfigurationController::refreshSummaryModel() {
    std::vector<SelectedSyncConfigurationRow> rows;
    rows.reserve(_drafts.size());
    for (const auto &draft: _drafts) {
        rows.push_back({.driveName = draft.driveName,
                        .driveColor = draft.driveColor.isValid() ? draft.driveColor : AppConstants::Drive::defaultColor(),
                        .localPath = displayLocalPath(draft.config.localPath),
                        .customFolder = !draft.config.usesDefaultLocalPath,
                        .customSelection = !draft.config.blackList.empty()});
    }
    _selectedDrivesModel.setRows(std::move(rows));
}

void OnboardingSyncConfigurationController::setBusy(const bool busy) {
    if (_busy == busy) return;
    _busy = busy;
    emit presentationChanged();
}

void OnboardingSyncConfigurationController::abortPendingRequest() {
    ++_requestGeneration;
    setBusy(false);
}

void OnboardingSyncConfigurationController::clearLocalFolderError() {
    setLocalFolderErrorId({});
}

QString OnboardingSyncConfigurationController::localFolderErrorText() const {
    return _localFolderErrorId.isEmpty() ? QString{} : qtTrId(qPrintable(_localFolderErrorId));
}

void OnboardingSyncConfigurationController::setLocalFolderErrorId(const QString &text) {
    if (_localFolderErrorId == text) return;
    _localFolderErrorId = text;
    emit presentationChanged();
}

void OnboardingSyncConfigurationController::closeWithoutCommit() {
    if (!_visible) return;
    qCInfo(lcOnboardingSyncConfiguration) << "Sync configuration closed";
    ++_requestGeneration;
    _visible = false;
    _busy = false;
    _drafts.clear();
    _driveSnapshot.reset();
    _currentRow = -1;
    _localFolderErrorId.clear();
    // Page and presentation stay unnotified so the modal fades out unchanged; open() resets and notifies them.
    emit visibleChanged();
}

void OnboardingSyncConfigurationController::commitAndClose() {
    std::unordered_map<AvailableDriveKey, PendingSyncConfig> configs;
    configs.reserve(_drafts.size());
    for (const auto &draft: _drafts) (void) configs.try_emplace(draft.key, draft.config);
    if (!_onboardingState.replacePendingSyncConfigs(configs)) {
        // The selected drives changed under the modal, so the drafts no longer describe them. Closing here would
        // silently drop everything the user configured.
        qCWarning(lcOnboardingSyncConfiguration) << "Sync configuration not saved: the selected drives changed";
        buildDrafts();
        if (_drafts.empty()) {
            closeWithoutCommit();
            return;
        }
        _currentRow = -1;
        setPage(Summary);
        emit presentationChanged();
        return;
    }
    qCInfo(lcOnboardingSyncConfiguration) << "Sync configuration saved | drives:" << configs.size();
    closeWithoutCommit();
}

} // namespace KDC
