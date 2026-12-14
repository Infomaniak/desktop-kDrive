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

#include "qtsingleapplication.h"

#include <QFileOpenEvent>
#include <QUrl>
#include <QUrlQuery>
#if defined(KD_WINDOWS)
#include "navigationpanehelper.h"
#endif
#include "config.h"
#include "version.h"
#include "fileopeninghandler.h"
#include "requests/serverrequests.h"
#include "comm/oldcommserver.h"
#include "comm/commmanager.h"
#include "syncpal/syncpal.h"
#include "libcommon/data/user.h"
#include "libcommon/data/account.h"
#include "libcommon/data/sync.h"
#include "libcommon/data/syncfileitem.h"
#include "libcommonserver/vfs/vfs.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QPointer>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <QProcess>
#include <QQueue>
#include <QTimer>

namespace KDC {
class UpdateManager;

class Theme;
/**
 * @brief The AppServer class
 * @ingroup gui
 */

class UrlSchemeEventFilter : public QObject {
        // On macOS, kdrive:// URLs (OAuth authorization code, file opening request) are retrieved by catching the
        // `QEvent::FileOpen` and extracting its URL.
        Q_OBJECT

    signals:
        void authorizationCodeReceived(const QString &code, const QString &state);
        void openFileUrlReceived(const QString &url);

    private:
        bool eventFilter(QObject *obj, QEvent *event) override {
            if (event->type() == QEvent::FileOpen) {
                const auto *openEvent = static_cast<const QFileOpenEvent *>(event);
                const auto url = openEvent->url();

                if (url.scheme() == "kdrive" && url.host() == "auth-desktop") {
                    const QUrlQuery query(url);
                    const auto code = query.queryItemValue("code");
                    const auto state = query.queryItemValue("state");

                    if (!code.isEmpty() && !state.isEmpty()) {
                        // We cannot log errors here. We forward the authorization code to the client only if values are
                        // non-empty.
                        emit authorizationCodeReceived(code, state);
                    }
                    return true;
                }

                const auto urlStr = url.toString().toStdString();

                if (FileOpeningHandler::isFileOpeningDeeplink(urlStr)) {
                    emit openFileUrlReceived(QString::fromStdString(urlStr));
                    return true;
                }
            }
            return QObject::eventFilter(obj, event);
        }
};

class FileOpeningHandler;
class DownloadJob;

//! Progress notification state of a download triggered from the failure window of a file opening request: the client
//! interface is informed of the progress when the percentage changes, at most once every 500 ms.
struct FileOpeningDownloadThrottleState {
        std::chrono::steady_clock::time_point lastNotify;
        int8_t lastPercent{-1};
};

class AppServer : public SharedTools::QtSingleApplication {
        Q_OBJECT

    public:
        SyncPalMap syncPalMap;
        std::recursive_mutex syncPalMapMutex;

        VfsMap vfsMap;
        std::recursive_mutex vfsMapMutex;

        struct SyncCache {
                SyncStatus _status;
                SyncStep _step;
                SyncProgress _progress;
                uint64_t _nbItems{0};

                bool operator==(const SyncCache &other) const {
                    return _status == other._status && _step == other._step && _progress == other._progress &&
                           _nbItems == other._nbItems;
                }
                bool operator!=(const SyncCache &other) const { return !(*this == other); }
        };

        struct Notification {
                SyncDbId _syncDbId{0};
                QString _filename;
                QString _renameTarget;
                SyncFileInstruction _status{SyncFileInstruction::None};
        };

        explicit AppServer(int &argc, char **argv);
        ~AppServer();

        void init();
        virtual void cleanup();
        static void reset();
        static void quitLater(int32_t delayMs = 0);

        inline bool helpAsked() { return _helpAsked; }
        inline bool versionAsked() { return _versionAsked; }
        inline bool clearSyncNodesAsked() { return _clearSyncNodesAsked; }
        inline bool settingsAsked() { return _settingsAsked; }
        inline void clearSettingsAsked() { _settingsAsked = false; }
        inline bool synthesisAsked() { return _synthesisAsked; }
        inline void clearSynthesisAsked() { _synthesisAsked = false; }
        inline bool authorizationCodeReceived() { return !_authorizationCodeStr.isEmpty(); }
        inline bool openFileUrlAsked() { return !_openFileUrlStr.isEmpty(); }
        inline bool clearKeychainKeysAsked() { return _clearKeychainKeysAsked; }
        inline qint64 runningServerPid() const { return _runningServerPid; }

        void showHelp();
        void showVersion();
        void clearSyncNodes();
        void sendShowSettingsMsg(qint64 pid = -1);
        void sendShowSynthesisMsg(qint64 pid = -1);
        void sendRestartClientMsg(qint64 pid = -1);
        void sendAuthorizationCode(qint64 pid = -1);
        void sendOpenFileUrlMsg(qint64 pid = -1);
        void handleClientDisconnection() { onClientDisconnectedReceived(); }

        void clearKeychainKeys();

        void showHint(std::string errorHint);

        void stopAllSyncPals();
        void stopAllVfs();

        ExitInfo stopAllSyncsTask(const std::vector<SyncDbId> &syncDbIdList,
                                  const SyncPal::DbBehaviorAfterStop behavior = SyncPal::DbBehaviorAfterStop::Keep);

        void addError(const Error &error) const;
        void manageError(const Error &error, std::vector<Error> &errorList, bool errorAlreadyExists) const;
        void manageDriveAccessError(Drive &drive) const;
        void checkTokenAfterDriveAccessError(const User &user) const;
        void manageInvalidTokenError(User &user) const;
        void manageInvalidTokenError(UserDbId userDbId) const;
        void manageSocketsDefunctedError() const;
        void manageFileAccessErrorError(const std::vector<Error> &errorList) const;
        void manageUpdateRequiredErrorError() const;

        void resolveItemErrors(SyncDbId syncDbId, const SyncFileItem &item) const;
        void resolveSyncErrorsByExitCause(SyncDbId syncDbId, ExitCause cause) const;

        void updateSentryUser();
        ExitInfo deleteDrive(DriveDbId driveDbId);
        ExitInfo deleteSync(SyncDbId syncDbId);
        void deleteSyncAsBackgroundTask(SyncDbId syncDbId);
        ExitCode clearErrors(SyncDbId syncDbId, bool autoResolved = false);
        // Check if the synchronization `sync` is registered in the sync database and
        // if the `sync` folder does not contain any other sync subfolder.
        [[nodiscard]] ExitInfo checkIfSyncIsValid(const BaseSync &sync);
        //! Create and try to start the VFS plugin
        /*!
          \param sync is the sync whose VFS plugin must be initialized.
          \param postponed is true is the VFS plugin has not been initialized.
          \return ExitCode::Ok if no unexpected error occurred.
        */
        [[nodiscard]] ExitInfo tryCreateAndStartVfs(const Sync &sync, bool &startPostponed) noexcept;
        [[nodiscard]] ExitInfo getVfs(SyncDbId syncDbId, std::shared_ptr<Vfs> &vfs);
        [[nodiscard]] ExitInfo initSyncPal(const Sync &sync, const NodeSet &blackList = {}, bool start = true,
                                           const std::chrono::seconds &startDelay = std::chrono::seconds(0),
                                           bool resumedByUser = false, bool firstInit = false);
        [[nodiscard]] ExitInfo stopSyncPal(SyncDbId syncDbId, SyncPal::PauseCaller caller = SyncPal::PauseCaller::Sync,
                                           SyncPal::DbBehaviorAfterStop behavior = SyncPal::DbBehaviorAfterStop::Keep);
        void clearSyncCacheMap() { _syncCacheMap.clear(); }
        void triggerSyncProgressUpdate() { clearSyncCacheMap(); }

        void loadUsersInfo() { onLoadInfo(); }

        [[nodiscard]] ExitInfo stopVfs(SyncDbId syncDbId, bool unregister);
        [[nodiscard]] ExitInfo startSyncs(User &user);
        [[nodiscard]] ExitInfo startSyncs(User &user, std::unordered_set<SyncDbId> toIgnoreSyncDbIds,
                                          std::unordered_set<SyncDbId> &startedSyncDbIds);
        [[nodiscard]] ExitInfo stopSyncTask(SyncDbId syncDbId,
                                            const SyncPal::DbBehaviorAfterStop behavior = SyncPal::DbBehaviorAfterStop::Keep);
        [[nodiscard]] ExitInfo setSupportsVirtualFilesAsync(SyncDbId syncDbId, bool value);
        [[nodiscard]] ExitInfo setSupportsVirtualFiles(SyncDbId syncDbId, bool value);
        void setDistributionChannel(DistributionChannel versionChannel);
        VersionInfo getVersionInfo() const;
        UpdateState getUpdateState() const;
        void refreshUpdateState();
        void startInstaller();
        [[nodiscard]] ExitInfo getNodePath(SyncDbId syncDbId, const NodeId &nodeId, CommString &path);

        void logExtendedLogActivationMessage(bool isExtendedLogEnabled) noexcept;

        [[nodiscard]] ExitInfo updateParametersAndPropagateChanges(const Parameters &newParameters);
        [[nodiscard]] ExitInfo sendAppStartTrace();

        // Ask the Finder/File explorer Extension to register the folder
        void registerSync(std::shared_ptr<SyncPal> syncPal);

        // Ask the Finder/File explorer Extension to unregister the folder
        void unregisterSync(std::shared_ptr<SyncPal> syncPal);

        void uploadLog(bool includeArchivedLogs);


#if defined(KD_MACOS) || defined(KD_WINDOWS)
        ExitCode getThumbnail(const DriveDbId driveDbId, const NodeId &nodeId, int width, std::string &thumbnail) {
            return ServerRequests::getThumbnail(driveDbId, nodeId, width, thumbnail);
        }
        ExitCode getPublicLinkUrl(const DriveDbId driveDbId, const NodeId &nodeId, std::string &linkUrl) {
            return ServerRequests::getPublicLinkUrl(driveDbId, nodeId, linkUrl);
        }
#endif

        static std::shared_ptr<CommManager> commManager() { return _commManager; }

        static bool useOldCommServer() {
#if defined(KD_WINDOWS) || defined(KD_MACOS)
            return KDRIVE_VERSION_MAJOR < 4;
#else
            return true;
#endif
        }

        static bool useCommManager([[maybe_unused]] bool checkIfInitialized = true) {
#if defined(KD_WINDOWS) || defined(KD_MACOS)
            if (checkIfInitialized)
                return _commManager != nullptr;
            else
                return true;
#else
            return false;
#endif
        }

        [[nodiscard]] ExitInfo acknowledgeManyDeletes(SyncDbId syncDbId, TooManyDeletesUserChoice userChoice);
        //! Cancels the file opening job identified by `jobId`, upon user request in the client interface.
        [[nodiscard]] ExitInfo cancelFileOpeningJob(UniqueId jobId);
        //! Prepares the download of the item of a failed file opening request into a local folder, e.g. the download
        //! folder of the user: the identity of the item is resolved from the file information API, and the name of
        //! the downloaded file is shifted until it does not collide with an existing item of the destination folder,
        //! nor with the destination of another download in flight, which is reserved until the download job is
        //! destroyed.
        //! The download job is not started: the caller starts it with `startFileOpeningItemDownload` once the reply
        //! carrying the download id has been sent to the client interface, so that no download state signal reported
        //! through `sendFileOpeningDownloadState` can reach the client interface before it has registered the
        //! download id by processing the reply.
        //! \param driveDbId is the local database id of the drive the item belongs to.
        //! \param remoteNodeId is the remote node id of the item to download.
        //! \param destinationFolderPath is the folder into which the item is downloaded, empty to download it into
        //!        the download folder of the user.
        //! \param downloadJob is set with the prepared download job, to be started with `startFileOpeningItemDownload`.
        //! \param downloadId is set with the id of the prepared download, to be matched with the state signals.
        //! \param finalPath is set with the path into which the item is downloaded.
        virtual ExitInfo prepareFileOpeningItemDownload(DriveDbId driveDbId, const CommString &remoteNodeId,
                                                        const CommString &destinationFolderPath,
                                                        std::shared_ptr<DownloadJob> &downloadJob, UniqueId &downloadId,
                                                        CommString &finalPath);
        //! Starts a download prepared by `prepareFileOpeningItemDownload`: the download job is queued on the job
        //! manager of the engine and reports its progress and its completion through `sendFileOpeningDownloadState`.
        virtual void startFileOpeningItemDownload(const std::shared_ptr<DownloadJob> &downloadJob);
        //! Reports the state of the download of the item of a failed file opening request to the client interface.
        virtual void sendFileOpeningDownloadState(UniqueId downloadId, FileOpeningDownloadState state, int8_t percent,
                                                  int64_t receivedBytes, int64_t totalBytes, const CommString &finalPath) const;
        //! Returns in `result` the path of an item of `folder`, derived from `itemPath`, that does not collide with
        //! any existing item of `folder`, nor with any of the reserved destinations: the file name is shifted with
        //! an occurrence counter, like a web browser would do. Fails after a bounded number of shifts.
        static ExitInfo nonExistingItemPath(const SyncPath &folder, const SyncPath &itemPath, SyncPath &result,
                                            const std::set<SyncName, std::less<>> &reservedDestinations = {});
        //! Returns the case-insensitive key of a destination path: its native representation lowercased, like the
        //! file systems of Windows and macOS compare the names of the items of a same folder.
        static SyncName destinationReservationKey(const SyncPath &path);

#if defined(KD_MACOS)
        //! Install the Vfs Mac extension.
        /*!
          \return The exit code of the operation.
        */
        [[nodiscard]] ExitInfo installVfs();
#endif

    protected:
        // ServerRequests methods are accessible through std::function pointers in order to be mocked in tests
        std::function<ExitInfo(User &user, bool &updated)> _loadUserInfo =
                static_cast<ExitInfo (*)(User &user, bool &updated)>(&ServerRequests::loadUserInfo);
        std::function<ExitInfo(Account &account, bool &updated)> _loadAccountInfo =
                static_cast<ExitInfo (*)(Account &account, bool &updated)>(&ServerRequests::loadAccountInfo);
        std::function<ExitInfo(Drive &drive, const AccountId previousAccountId, AccountId &newAccountId, bool &updated,
                               bool &quotaUpdated)>
                _loadDriveInfo =
                        static_cast<ExitInfo (*)(Drive &drive, const AccountId previousAccountId, AccountId &newAccountId,
                                                 bool &updated, bool &quotaUpdated)>(&ServerRequests::loadDriveInfo);

    private:
        UrlSchemeEventFilter _eventFilter;

        QStringList _arguments;
        log4cplus::Logger _logger;
        static std::vector<Notification> _notifications;
        static std::shared_ptr<CommManager> _commManager;
        bool _appRestartRequired{false};
        Theme *_theme{nullptr};
        bool _helpAsked{false};
        bool _versionAsked{false};
        bool _clearSyncNodesAsked{false};
        bool _settingsAsked{false};
        bool _synthesisAsked{false};
        QString _authorizationCodeStr;
        QString _openFileUrlStr;
        qint64 _runningServerPid{-1};
        bool _clearKeychainKeysAsked{false};
        bool _vfsInstallationDone{false};
        bool _vfsActivationDone{false};
        bool _vfsConnectionDone{false};
        bool _crashRecovered{false};
        bool _noUpdate{false};
        bool _appStartPTraceStopped{false};
        bool _clientManuallyRestarted{false};
#if defined(KD_LINUX)
        std::unique_ptr<SharedTools::QtLocalPeer> _fallbackLocalPeer;
#endif
        QElapsedTimer _startedAt;
        QTimer _loadSyncsProgressTimer;
        QTimer _sendFilesNotificationsTimer;
        QTimer _restartSyncsTimer;
        std::unordered_map<SyncDbId, SyncCache> _syncCacheMap;
        std::unordered_map<int, NodeSet> _undecidedListCacheMap;
        QProcess *_clientProcess = nullptr;
        mutable std::mutex _fileOpeningJobsMutex;
        std::unordered_map<UniqueId, std::shared_ptr<FileOpeningHandler>> _fileOpeningJobs;

        //! Invoked by the download job of a file opening item on the sync job manager worker threads when its
        //! progress has changed: throttles the updates, then forwards them to the client interface.
        void onFileOpeningDownloadProgress(const CommString &finalPath,
                                           const std::shared_ptr<FileOpeningDownloadThrottleState> &throttleState,
                                           UniqueId downloadId, int64_t receivedBytes, int64_t totalBytes);
        //! Invoked by the download job of a file opening item once it has completed: reports the outcome, along with
        //! the path of the downloaded item, to the client interface.
        void onFileOpeningDownloadJobFinished(const std::weak_ptr<DownloadJob> &job, const CommString &finalPath,
                                              UniqueId downloadId);

        static std::unique_ptr<UpdateManager> _updateManager;

        // Users whose token is being checked asynchronously after a DriveAccessError
        mutable std::mutex _tokenCheckMutex;
        mutable std::unordered_set<UserDbId> _tokenCheckInProgress;

        virtual std::filesystem::path makeDbName();
        virtual std::shared_ptr<ParmsDb> initParmsDB(const std::filesystem::path &dbPath, const std::string &version);
        virtual bool startClient();

        void parseOptions(const QStringList &options);
        bool initLogging() noexcept;
        void logUsefulInformation();
        void handleCrashRecovery(bool &shouldQuit); // Sets `shouldQuit` with true if the crash recovery is successful, false if
                                                    // the application should exit.
        bool serverCrashedRecently(int seconds = 60 /*Allow one server self restart per minute (default)*/);
        bool clientCrashedRecently(int second = 60 /*Allow one client self restart per minute (default)*/);
        void processInterruptedLogsUpload();

        ExitCode migrateConfiguration(bool &proxyNotSupported);
        enum class UpdateFollowUpAction {
            None,
            CleanUserDbEntry
        };
        ExitInfo updateAllUsersInfo(UpdateFollowUpAction action = UpdateFollowUpAction::None);
        ExitInfo updateUserInfo(User &user);
        ExitInfo updateUser(User &user);
        ExitInfo createAccount(Account &newAccount);
        ExitInfo updateAccount(Account &account);
        ExitInfo updateDrive(const User &user, const Account &account, Drive &drive);
        ExitInfo handleDriveAccessDenied(const Drive &drive);
        ExitInfo manageDriveMovedToAnotherAccount(const User &user, const Account &oldAccount, const AccountId newAccountId,
                                                  Drive &drive, bool &driveUpdated);
        void resolveErrors(std::vector<Error> errorList) const;


        [[nodiscard]] ExitInfo initSyncPal(const Sync &sync, const QSet<QString> &blackList, bool start = true,
                                           const std::chrono::seconds &startDelay = std::chrono::seconds(0),
                                           bool resumedByUser = false, bool firstInit = false);

        [[nodiscard]] ExitInfo createAndStartVfs(const Sync &sync) noexcept;
        [[nodiscard]] ExitInfo setSupportsVirtualFiles(SyncDbId syncDbId, bool value, bool asyncResponse);

        void startSyncsAndRetryOnError(const std::unordered_set<SyncDbId> &toIgnoreSyncDbIds = {});
        [[nodiscard]] ExitInfo startSyncs();
        [[nodiscard]] ExitInfo startSyncs(const std::unordered_set<SyncDbId> &toIgnoreSyncDbIds,
                                          std::unordered_set<SyncDbId> &startedSyncDbIds);
        [[nodiscard]] ExitInfo processMigratedSyncOnceConnected(UserDbId userDbId, DriveId driveId, Sync &sync,
                                                                QSet<QString> &blackList, bool &syncUpdated);

        virtual void sendUserAdded(const User &userInfo) const;
        virtual void sendUserUpdated(const User &userInfo) const;
        virtual void sendUserStatusChanged(UserDbId userDbId, bool connected, const QString &connexionError) const;
        virtual void sendUserRemoved(UserDbId userDbId) const;
        virtual void sendAccountAdded(const Account &accountInfo) const;
        virtual void sendAccountUpdated(const Account &accountInfo) const;
        virtual void sendAccountRemoved(AccountDbId accountDbId) const;
        virtual void sendDriveAdded(const Drive &drive) const;
        virtual void sendDriveUpdated(const Drive &drive) const;
        virtual void sendDriveQuotaUpdated(DriveDbId driveDbId, qint64 total, qint64 used) const;
        virtual void sendDriveRemoved(DriveDbId driveDbId) const;
        virtual void sendDriveDeletionFailed(DriveDbId driveDbId) const;
        virtual void sendSyncProgressInfo(SyncDbId syncDbId, SyncStatus status, SyncStep step, const SyncProgress &progress,
                                          uint64_t nbItems) const;
        virtual void sendSyncAdded(const Sync &sync) const;
        virtual void sendSyncUpdated(const Sync &sync) const;
        virtual void sendSyncRemoved(SyncDbId syncDbId) const;
        virtual void sendSyncDeletionFailed(SyncDbId syncDbId) const;
        virtual void sendManyDeletesNotification(SyncDbId syncDbId, TooManyDeletesNotificationType notificationType,
                                                 const Count nbDeletes, const std::vector<SyncPath> &filesPaths) const;
        virtual void sendGetFolderSizeCompleted(const QString &nodeId, qint64 size) const;
        virtual void sendErrorsCleared(SyncDbId syncDbId) const;
        virtual void sendQuit() const; // Ask client to quit
        virtual void sendLogUploadStatusUpdated(LogUploadState status, int percent) const;
        virtual void sendNodeFixConflictedFilesCompleted(SyncDbId syncDbId, qint64 nbErrors) const;

        ExitInfo deleteAccount(AccountDbId accountDbId);
        void sendErrorAdded(const Error &error) const;
        void sendErrorRemoved(int64_t dbId) const;
        void addCompletedItem(SyncDbId syncDbId, const SyncFileItem &item, bool notify);
        void sendGuiSignal(std::shared_ptr<AbstractGuiJob> signal) const;

        void syncFileStatus(SyncDbId syncDbId, const KDC::SyncPath &path, KDC::SyncFileStatus &status);
        void syncFileSyncing(SyncDbId syncDbId, const KDC::SyncPath &path, bool &syncing);
        void setSyncFileSyncing(SyncDbId syncDbId, const KDC::SyncPath &path, bool syncing);
#if defined(KD_MACOS)
        void exclusionAppList(QString &appList);
#endif
        void sendSyncCompletedItem(SyncDbId syncDbId, const SyncFileItem &item) const;
        void sendVfsConversionCompleted(SyncDbId syncDbId) const;
        ExitCode sendShowFileNotification(SyncDbId syncDbId, const QString &filename, const QString &renameTarget,
                                          SyncFileInstruction status, int count) const;
        void sendShowNotification(const QString &title, const QString &message) const;
        //! Reports the state of a file opening request, along with the name of the item being opened, the path of its
        //! parent folder, and the download progress in bytes, to the client interface.
        virtual void sendFileOpeningStatus(UniqueId jobId, FileOpeningPhase phase, int8_t percent, const CommString &itemName,
                                           const CommString &itemPath, int64_t receivedBytes, int64_t totalBytes) const;
        //! Reports the failure of a file opening request to the client interface. The failure phase (Failed or
        //! NotFound) drives the content of the failure window. The drive database id and the remote node id of the
        //! item are reported as well, so that the failure window can trigger the download of the item into the
        //! download folder of the user.
        virtual void sendFileOpeningFailure(UniqueId jobId, FileOpeningPhase failurePhase, DriveDbId driveDbId,
                                            const CommString &remoteNodeId) const;
        //! Sends a file opening signal to the client interface, retrying for a bounded time while no client is
        //! connected (see sendFileOpeningStatus): a flow started by a cold launch is processed while the client is
        //! still connecting, and the signals emitted in that window must be buffered instead of dropped. The signal
        //! is created by `signalFactory` at each attempt, since a queued signal job is owned by the job manager.
        void sendFileOpeningSignalWithRetry(const std::function<std::shared_ptr<AbstractGuiJob>()> &signalFactory,
                                            int32_t remainingAttempts) const;
        void registerFileOpeningJob(UniqueId jobId, std::shared_ptr<FileOpeningHandler> handler);
        void unregisterFileOpeningJob(UniqueId jobId);
        //! Returns the number of file-opening flows currently active: their job is queued or running and their
        //! outcome has not been reported yet.
        [[nodiscard]] Count fileOpeningJobCount() const;
        //! Hands a state reported by a file opening job over to the application thread, where the handler forwards it
        //! to the client interface. Invoked on a job manager worker thread; the call is discarded if the flow has
        //! already been processed and its handler destroyed.
        void dispatchFileOpeningStatus(const std::shared_ptr<FileOpeningHandler> &handler, FileOpeningPhase phase, int8_t percent,
                                       const CommString &itemName, const CommString &itemPath, int64_t receivedBytes,
                                       int64_t totalBytes);
        //! Hands the outcome of a file opening job over to the application thread, where the handler opens the item or
        //! notifies the user of the failure. Invoked on a job manager worker thread; the handler stays alive while it
        //! processes the outcome — during which it unregisters itself from the registry — and is destroyed right
        //! after, on the application thread.
        void dispatchFileOpeningOutcome(const std::shared_ptr<FileOpeningHandler> &handler, const OpenFileJob::Outcome outcome,
                                        const SyncPath &localPath, const SyncDbId syncDbId);

        void showSettings();
        void showSynthesis();

        bool clientHasCrashed() const;
        void handleClientCrash(bool &quit);

#if defined(KD_MACOS)
        bool noMacVfsSync();
        bool areMacVfsAuthsOk() const;
#endif

        std::string appUID() const;

        // For testing purpose
        void crash() const;


        friend class FileOpeningHandler;
        friend class TestAppServer;

    private slots:
        void onLoadInfo();
        void onUpdateSyncsProgress();
        void onSendFilesNotifications();
        void onRestartSyncs();
        void onScheduleAppRestart();
        void onShowWindowsUpdateDialog();
        void onUpdateRequired();
        void onUpdateStateChanged(UpdateState state);
        void onCleanup();
        void onRequestReceived(int id, RequestNum num, const QByteArray &params);
        void onClientDisconnectedReceived();
        void onMessageReceivedFromAnotherProcess(const QString &message, QObject *);
        void onSendNotifAsked(const QString &title, const QString &message);
        void onAuthorizationCodeReceived(const QString &code, const QString &state);
        void onOpenFileDeeplinkReceived(const QString &urlStr);
};
} // namespace KDC
