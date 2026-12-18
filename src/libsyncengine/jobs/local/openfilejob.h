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

#include "jobs/syncjob.h"
#include "libcommon/data/user.h"
#include "libcommon/utility/cstypes.h"
#include "libcommon/utility/types.h"
#include "syncpal/syncpal.h"

#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace KDC {

//! Asynchronous job performing the whole "open the item indicated by a kDrive deeplink" flow.
/*!
 * The job first resolves the item indicated by the URL against the syncs configured for the drive. While the item has
 * not been synchronized yet, the job checks every 2 seconds whether it still exists on the remote side, and keeps
 * resolving it during 10 minutes before giving up with a timeout error.
 *
 * Once the item has been resolved, it is made available locally:
 * - if it is not a dehydrated placeholder, it can be opened right away;
 * - otherwise, the job sets the pin state of the item, enqueues a direct download job (SyncPal::addDlDirectJob), and
 *   waits for the download to complete, during 1 hour at most, before giving up with a timeout error.
 *
 * While the item is being synchronized, and while it is being hydrated, the job reports its state through
 * `feedbackCallback` (see setFeedbackCallback) so that the user can be informed of the progress and cancel the
 * request (see cancel()).
 *
 * The job must be provided with two callbacks giving access to the state of the running syncs, as this state is owned
 * by the application layer:
 * - `getSyncPal` returns the SyncPal of a sync whose engine is running, nullptr when the engine is not running;
 * - `getVfs` returns the VFS instance of a sync, nullptr when the sync has no VFS.
 *
 * The last step of the flow, i.e. actually opening the item and providing feedback to the user, is left to the caller
 * as it requires GUI capabilities that a job must not have: when the job completes, inspect outcome() and localPath().
 */
class OpenFileJob : public SyncJob {
    public:
        //! Returns the SyncPal of a sync whose engine is running, nullptr when the engine is not running.
        using GetSyncPalCallback = std::function<std::shared_ptr<SyncPal>(SyncDbId)>;
        //! Returns the VFS instance of a sync, nullptr when the sync has no VFS.
        using GetVfsCallback = std::function<std::shared_ptr<Vfs>(SyncDbId)>;

        //! Outcome of the job, allowing the caller to provide the appropriate user feedback.
        enum class Outcome {
            Failed, //!< An error occurred: the item could not be opened (see exitInfo() for details).
            NotFound, //!< The item does not exist on the remote side anymore.
            ResolveTimedOut, //!< The item was not synchronized before the deadline.
            HydrationTimedOut, //!< The hydration did not complete before the deadline.
            ReadyToOpen, //!< The item is available locally: the caller can open it.
            Canceled, //!< The user canceled the request from the client interface.
        };

        struct Request {
                User user;
                DriveId driveId{0};
                RemoteNodeId remoteNodeId;
        };

        //! \param url is a "kdrive://open/user/<user id>/drive/<drive id>/file/<node id>" URL.
        OpenFileJob(std::string url, GetSyncPalCallback getSyncPal, GetVfsCallback getVfs);

        //! Returns true if `urlStr` is a syntactically valid file opening URI, i.e. "kdrive://open/...", without
        //! checking its path segments.
        static bool isFileOpeningUri(const std::string &urlStr);

        //! Returns true if `urlStr` is a file opening URL, i.e. "kdrive://open/...", and extracts the user id, the
        //! drive id, and the node id from it.
        static bool parseDeeplinkUrl(const std::string &urlStr, Request &request);

        [[nodiscard]] Outcome outcome() const { return _outcome; }
        //! Absolute path of the resolved item. Only meaningful when outcome() is Outcome::ReadyToOpen.
        [[nodiscard]] const SyncPath &localPath() const { return _localPath; }
        //! Id of the sync through which the item has been resolved. Only meaningful when outcome() is
        //! Outcome::ReadyToOpen.
        [[nodiscard]] SyncDbId syncDbId() const { return _syncDbId; }

        //! Callback through which the job reports its progress to the user interface: FileOpeningPhase::WaitingSync
        //! while the item is being synchronized (percent is -1), FileOpeningPhase::Hydrating while it is being
        //! downloaded (percent is 0-100). `itemName` is the name of the item being opened, and `itemPath` the path of
        //! its parent folder, relative to the home directory when possible. While the item has not been resolved
        //! (i.e. during the WaitingSync phase), both hold instead the identity fetched from the API, `itemPath` being
        //! relative to the drive root, and both are empty if that fetch failed. These are display paths, anchored
        //! differently from the internal download path, which is relative to the local folder of the sync (see
        //! `_relativePath`). `receivedBytes` and `totalBytes` describe the download progress in bytes, and are -1
        //! while unknown or not downloading. Invoked on a job manager worker thread.
        using FeedbackCallback = std::function<void(FileOpeningPhase, int8_t, const CommString &itemName,
                                                    const CommString &itemPath, int64_t receivedBytes, int64_t totalBytes)>;
        void setFeedbackCallback(FeedbackCallback callback) { _feedbackCallback = std::move(callback); }

        //! Aborts the job and cancels the hydration of the item, if it is in progress: the direct download is aborted
        //! and the pin state set before starting it is reverted.
        void cancel();

        //! The local database id of the drive the item belongs to, 0 while the request has not been resolved.
        [[nodiscard]] DriveDbId driveDbId() const { return _driveDbId; }

        //! Overrides the duration after which the resolution of the item gives up (10 minutes by default). For tests.
        void setSyncWaitTimeout(const std::chrono::milliseconds &syncWaitTimeout) { _syncWaitTimeout = syncWaitTimeout; }

        //! Returns true when the user interface must be informed that the item is being synchronized: the first
        //! notification is due after 5 seconds of waiting, the following ones every 2 minutes. A default-constructed
        //! `lastNotify` means that no notification has been sent yet.
        [[nodiscard]] static bool isWaitNotificationDue(std::chrono::steady_clock::time_point now,
                                                        std::chrono::steady_clock::time_point waitStart,
                                                        std::chrono::steady_clock::time_point lastNotify);

        //! Maximum size of an item hydrated without reporting the download progress to the client interface. This is
        //! deliberate: such a small item hydrates in about a second, and its progress window would flash — appear and
        //! suddenly disappear, leaving the user no time to see it or interact with it. Skipping the window avoids that
        //! unpleasant experience; the item simply opens when the hydration completes. Overridable through the
        //! `KDRIVE_SILENT_HYDRATION_MAX_SIZE` environment variable (in bytes) for tests.
        static constexpr int64_t defaultSilentHydrationMaxFileSize = int64_t{50} * 1024 * 1024;

        //! Returns the maximum size of an item hydrated without reporting the download progress (see
        //! defaultSilentHydrationMaxFileSize for the rationale): `KDRIVE_SILENT_HYDRATION_MAX_SIZE` (in bytes) when the
        //! environment variable holds a strictly positive value, `defaultSilentHydrationMaxFileSize` otherwise.
        [[nodiscard]] static int64_t silentHydrationMaxFileSize();

        //! Returns true when the hydration of an item of the given size reports its progress to the client interface:
        //! items smaller than silentHydrationMaxFileSize() hydrate silently (the progress window would only flash).
        [[nodiscard]] static bool hydrationProgressEnabled(int64_t fileSize);

    protected:
        ExitInfo canRun() override;

    private:
        ExitInfo runJob() override;

        //! Resolves the item indicated by the URL, retrying every 2 seconds while it is being synchronized.
        ExitInfo resolveItem();
        //! Tries to resolve the remote node id into one of the syncs of the drive. Returns an error on DB or API access
        //! error, and sets `found` with false if no admissible sync has been found.
        ExitInfo resolveDeeplink(bool &found);
        //! Sorts `syncs` by examining the syncs whose engine is running first, and makes the examination order
        //! deterministic.
        void sortSyncsByRunningState(std::vector<Sync> &syncs) const;
        //! Returns the live SyncDb of a sync whose engine is running, nullptr otherwise.
        std::shared_ptr<SyncDb> getSyncDb(SyncDbId syncDbId) const;
        //! Returns the SyncDb of `sync` read directly from its DB file when the engine of the sync is not running,
        //! Returns nullptr when the DB file cannot be opened or prepared.
        std::shared_ptr<SyncDb> openSyncDb(const Sync &sync);
        //! Looks for the best admissible sync containing the requested item. Sets `found` with false if none has been
        //! found.
        ExitInfo getBestAdmissibleSync(const std::vector<Sync> &syncs, Sync &bestSync, SyncPath &relativePath, bool &found);
        //! Checks whether the item exists on the remote side. Virtual so that tests can bypass the API call.
        virtual ExitInfo checkRemoteItemExistence(bool &exists) const;
        //! Fetches once, without failing the resolution, the name and the drive-relative parent folder path of the
        //! item from the API while the item is only known by its remote node id (it is not synchronized yet), so that
        //! the user interface can identify it in the pop-up window.
        void fetchRemoteItemInfo();
        //! Opens the resolved item if it is available locally, or hydrates it first if it is a dehydrated placeholder.
        ExitInfo openResolvedLocalItem();
        //! Checks the state of the dehydrated placeholder, enqueues its download through SyncPal::addDlDirectJob, and
        //! waits for the download to complete.
        ExitInfo hydrateResolvedPlaceholder();
        //! Completion state of the hydration, shared with the observers invoked by the download job. Published under
        //! `_hydrationMutex` once the download of the item has been enqueued. Its type is defined in the .cpp file.
        struct HydrationCompletion; // Defined in the .cpp file.
        //! Performs the checks allowing the item to be hydrated: local existence, type (symlinks are not hydrated),
        //! server existence, and placeholder status. Informs the VFS and restores the pin state when a check fails.
        //! Sets `hydrate` with true only if every check has passed; it is left false otherwise, and the returned
        //! ExitInfo must then be propagated by hydrateResolvedPlaceholder (the job outcome is set accordingly).
        ExitInfo checkHydrationPrerequisites(const std::shared_ptr<SyncPal> &syncPal, bool &hydrate);
        //! Sets the pin state of the placeholder to PinState::AlwaysLocal (macOS only: the other platforms use
        //! PinState::OnlineOnly). Sets `pinState` with the state to restore if the hydration is canceled or fails
        //! later. Returns the error that prevented the preparation, if any.
        ExitInfo setHydrationPinState(const std::shared_ptr<Vfs> &vfs, PinState &pinState);
        //! Informs the VFS that the hydration of the item is canceled or has failed, and restores `pinState` if it is
        //! not PinState::Unknown. Mirrors ExtensionJob::cancelHydrate.
        ExitInfo cancelHydrate(const std::shared_ptr<Vfs> &vfs, PinState pinState, const ExitInfo &exitInfo);
        //! Marks the job as ready to open the item and returns `ExitCode::Ok`.
        ExitInfo readyToOpen();

        //! Reports the job state to the user interface through the feedback callback, when set. The name of the item
        //! being opened and the path of its parent folder are included, both empty while the item has not been resolved,
        //! along with the download progress in bytes while it is being hydrated.
        void notifyFeedback(FileOpeningPhase phase, int8_t percent) const;
        //! Reports the download progress to the user interface through the feedback callback, throttled, as soon as
        //! the percent or the downloaded amount changed since the previous report.
        void notifyProgressIfChanged(const std::shared_ptr<HydrationCompletion> &completion);
        //! Returns the path of the parent folder of the item, relative to the home directory when the item lies inside
        //! it, absolute otherwise, and empty while the item has not been resolved.
        [[nodiscard]] CommString itemPathForDisplay() const;

        const std::string _url;
        const GetSyncPalCallback _getSyncPal;
        const GetVfsCallback _getVfs;

        Request _request;
        std::unordered_set<DriveDbId> _driveDbIds;
        DriveDbId _driveDbId{0};
        SyncDbId _syncDbId{0};
        SyncPath _relativePath; // Relative to the local folder of the sync.
        SyncPath _localPath; // Absolute path of the item on the local file system.

        //! The identity of the item fetched once from the API while it is only known by its remote node id (it is
        //! not synchronized yet): the name, and the parent folder path relative to the drive root. Empty when the
        //! fetch failed. `fetched` guards the single fetch of the identity.
        struct RemoteItemInfo {
                std::string name;
                SyncPath path;
                bool fetched{false};
        };

        RemoteItemInfo _remoteItemInfo;

        //! The requested item may have been created on the remote side recently: keep resolving it during
        //! `_syncWaitTimeout` (10 minutes by default) before giving up.
        std::chrono::milliseconds _syncWaitTimeout{std::chrono::minutes(10)};

        Outcome _outcome{Outcome::Failed};

        //! Guards publication of and access to `_hydration`: it is published by the thread running the job, and loaded
        //! by cancel() on the thread processing the cancellation and by notifyFeedback() on the job manager worker
        //! thread (hence `mutable`, as notifyFeedback() is const). The internals of the pointed-to state have their
        //! own finer-grained mutex (see HydrationCompletion in the .cpp file).
        mutable std::mutex _hydrationMutex;

        std::shared_ptr<HydrationCompletion> _hydration;

        FeedbackCallback _feedbackCallback;
        int8_t _lastNotifiedProgress{-1}; // Only accessed on the thread running the job.
        int64_t _lastNotifiedReceivedBytes{-1}; // Idem.
        std::chrono::steady_clock::time_point _lastProgressNotify; // Idem.
        bool _hydrationProgressEnabled{true}; // Whether the progress is reported. Only accessed on the thread running the job.
        bool _waitingSyncFeedbackSent{false}; // Whether a WaitingSync feedback has been sent. Idem.
};

} // namespace KDC
