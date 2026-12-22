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

using DynamicData;
using DynamicData.Binding;
using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.Types;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.UI.Xaml;
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive.ViewModels
{
    public class Sync : UISafeObservableObject, ISync
    {
        private Task? _hasExcludedFolderLoadingTask = null;
        private Task<HydratedFileSizeResult>? _hydratedFileSizeTask = null;
        private readonly object _hydratedFileSizeLock = new();

        public Sync(DbId dbId, Drive drive)
        {
            DbId = dbId;
            Drive = drive;

            App.ServiceProvider.GetRequiredService<AppModel>().WhenAnyPropertyChanged("NetworkAvailable").Subscribe(appModel =>
            {
                if (SyncStatus == SyncStatus.Paused || SyncStatus == SyncStatus.Offline)
                {
                    bool networkAvailable = appModel?.NetworkAvailable ?? true;
                    SyncStatus = networkAvailable ? SyncStatus.Paused : SyncStatus.Offline;
                }
            });

            SyncActivities.CollectionChanged += SyncActivities_CollectionChanged;
        }


        public SyncProgress SyncProgress { get; } = new SyncProgress();

        public SyncStep SyncStep
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = SyncStep.None;

        public ulong NbItems
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public SyncStatus SyncStatus
        {
            get
            {
                if (field == SyncStatus.Paused && !App.ServiceProvider.GetRequiredService<AppModel>().NetworkAvailable)
                {
                    return SyncStatus.Offline;
                }

                return field;
            }
            set
            {
                if (SetPropertyInUIThread(ref field, value) && (value == SyncStatus.Paused || value == SyncStatus.Stopped))
                {
                    AppModel.UIThreadDispatcher.TryEnqueue(ClearOngoingActivities);
                }
            }
        } = SyncStatus.Paused;

        public DbId DbId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public SyncPath LocalPath
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public SyncPath RemotePath
        {
            get => field;
            set
            {
                // Ensure the path ends with a directory separator
                if (!string.IsNullOrEmpty(field) && !field.EndsWith(Path.DirectorySeparatorChar.ToString()))
                {
                    field += Path.DirectorySeparatorChar;
                }
                SetPropertyInUIThread(ref field, value);
            }
        } = string.Empty;

        public NodeId RemoteNodeId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public bool SupportOnlineMode
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = true;

        public SyncType SyncType
        {
            get => field;
            set
            {
                SetPropertyInUIThread(ref field, value);
                IsTypeOnline = value == SyncType.Online;
            }
        } = SyncType.Unknown;

        public bool SyncTypeMigrationInProgress
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public bool IsTypeOnline
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        }

        public bool IsAdvanced => RemoteNodeId.Count() >= 1;


        public ObservableCollection<SyncFileItem> SyncActivities
        {
            get => field;
        } = [];

        // The list of sync and node errors
        public ObservableCollection<Error> SyncErrors = [];

        public SyncErrorStates SyncErrorState
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        } = SyncErrorStates.Undefined;

        public Drive Drive
        {
            get => field;
            init => SetPropertyInUIThread(ref field, value);
        }
        IDrive ISync.Drive => Drive;

        public SyncFileItem? LastActivity
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public bool ShowIncomingActivity
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = true;

        public bool? HasExcludedFolder
        {
            get
            {
                if (field is null)
                    RefreshHasExcludedFolder();
                return field;
            }
            set => SetPropertyInUIThread(ref field, value);
        }

        public long? CachedHydratedFileSize
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public string RescueFolderPath => System.IO.Path.Combine(LocalPath, App.Constants.Sync.RescueFolderName);

        private void SyncActivities_CollectionChanged(object? sender, NotifyCollectionChangedEventArgs e)
        {

            if (!SyncActivities.Any())
            {
                LastActivity = null;
                return;
            }
            try
            {
                LastActivity = SyncActivities[0];
            }
            catch (ArgumentOutOfRangeException)
            {
                LastActivity = null;
            }
        }

        public readonly record struct HydratedFileSizeResult(ExitCode ExitCode, long Value);

        public async Task<HydratedFileSizeResult> GetHydratedFileSizeAsync(bool forceRefresh, CancellationToken cancellationToken)
        {
            Task<HydratedFileSizeResult> task;
            lock (_hydratedFileSizeLock)
            {
                if (_hydratedFileSizeTask is null || (forceRefresh && _hydratedFileSizeTask.IsCompleted))
                    _hydratedFileSizeTask = LoadHydratedFileSizeAsync();
                task = _hydratedFileSizeTask;
            }

            try
            {
                return await task.WaitAsync(cancellationToken);
            }
            catch (OperationCanceledException)
            {
                return new HydratedFileSizeResult(ExitCode.OperationCanceled, -1);
            }
        }

        private async Task<HydratedFileSizeResult> LoadHydratedFileSizeAsync()
        {
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            ulong? res = await commService.GetSyncOfflineFilesSize(DbId, CancellationToken.None);

            if (res is null)
            {
                Logger.LogWarning("GetSyncOfflineFilesSize returned null");
                return new HydratedFileSizeResult(ExitCode.DataError, -1);
            }


            long hydratedFileSize = (res.Value > long.MaxValue) ? long.MaxValue : (long)res.Value;
            CachedHydratedFileSize = hydratedFileSize;
            return new HydratedFileSizeResult(ExitCode.Ok, hydratedFileSize);
        }

        public async Task<bool> Start()
        {
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            return await commService.StartSync(DbId, CancellationToken.None);
        }

        public async Task<bool> Pause()
        {
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            return await commService.PauseSync(DbId, CancellationToken.None);
        }

        public async Task<bool> ChangeSyncType(SyncType newType)
        {
            SyncTypeMigrationInProgress = true;
            var previousType = SyncType;
            SyncType = newType;
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            bool result = await commService.SetSyncType(DbId, newType, CancellationToken.None);
            if (!result)
                SyncType = previousType;
            SyncTypeMigrationInProgress = false;
            return result;
        }

        public async Task<bool> RefreshErrors()
        {
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            bool result = await commService.RefreshSyncErrors(DbId, CancellationToken.None);
            return result;
        }

        public async Task AddErrorAsync(Error error)
        {
            if (error.ErrorLevel != Types.ErrorLevel.SyncPal && error.ErrorLevel != Types.ErrorLevel.Node)
            {
                Logger.LogError($"Sync {DbId}: Ignoring error {error.ExitCode} - {error.Path} with level {error.ErrorLevel}",
                    "Sync: Ignoring unsupported error level");
                return;
            }

            Logger.LogInfo($"Sync {DbId}: Adding error {error.ExitCode} - {error.Path}");
            await Utility.RunOnUIThread(() => SyncErrors.Add(error));

            await RefreshErrorState();
        }

        public async Task RemoveErrorAsync(Error error, bool refreshErrorState = true)
        {
            Logger.LogInfo($"Sync {DbId}: Removing error {error.ExitCode} - {error.Path}");
            await Utility.RunOnUIThread(() =>
            {
                if (!SyncErrors.Remove(error))
                    Logger.LogWarning($"Sync {DbId}: Tried to remove non-existing error {error.ExitCode} - {error.Path}",
                        "Sync: Error to remove not found");
            });

            if (refreshErrorState)
                await RefreshErrorState();
        }

        public async Task ClearAllErrorsAsync()
        {
            await Utility.RunOnUIThread(() => SyncErrors.Clear());
            await RefreshErrorState();
        }

        public async Task RefreshErrorState()
        {
            await Utility.RunOnUIThread(() =>
            {

                SyncErrorState = SyncErrorStates.Undefined;

                if (Drive.IsAsleep) SyncErrorState = SyncErrorStates.Asleep;
                else if (Drive.IsWakingUp) SyncErrorState = SyncErrorStates.WakingUp;
                else if (Drive.IsNotRenew) SyncErrorState = SyncErrorStates.NotRenew;
                else if (!Drive.Account.User.IsConnected) SyncErrorState = SyncErrorStates.LoggingError;
                else if (Drive.IsInMaintenance) SyncErrorState = SyncErrorStates.Maintenance;
                if (SyncErrorState != SyncErrorStates.Undefined) return;

                bool hasQuotaExceeded = false;
                foreach (var error in SyncErrors)
                {
                    SyncErrorState = error.ExitCause switch
                    {
                        Types.ExitCause.DriveAccessError => SyncErrorStates.AccessDenied,
                        Types.ExitCause.DriveAsleep => SyncErrorStates.Asleep,
                        Types.ExitCause.DriveWakingUp => SyncErrorStates.WakingUp,
                        Types.ExitCause.DriveMaintenance => SyncErrorStates.Maintenance,
                        Types.ExitCause.DriveNotRenew => SyncErrorStates.NotRenew,
                        Types.ExitCause.LoginError => SyncErrorStates.LoggingError,
                        _ => SyncErrorStates.Undefined
                    };
                    if (error.ExitCode == ExitCode.InvalidToken)
                    {
                        SyncErrorState = SyncErrorStates.LoggingError;
                    }

                    if (SyncErrorState != SyncErrorStates.Undefined)
                    {
                        Logger.LogInfo($"Sync {DbId}: Setting SyncErrorState to {SyncErrorState} based on error {error.ExitCode} - {error.Path}");
                        return;
                    }

                    hasQuotaExceeded |= error.ExitCause == Types.ExitCause.QuotaExceeded;

                }

                Drive.DisplayRemoteSpaceWarning = hasQuotaExceeded;
            });
        }

        public async Task<bool> SolveConflictsQuick(ConflictResolutionStrategy resolutionStrategy)
        {
            List<DbId> conflictsToResolve = SyncErrors.Where(e => e.IsConflictUserResolvable()).Select(e => e.DbId).ToList() ?? new List<DbId>();

            if (conflictsToResolve.Count == 0)
            {
                Logger.LogInfo("No user-resolvable conflicts found to resolve.");
                return true;
            }

            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            return await commService.ResolveConflictsQuick(conflictsToResolve, resolutionStrategy, CancellationToken.None);
        }

        public Uri GetWebUri()
        {
            if (!IsAdvanced)
                return Drive.GetWebUri();
            else
            {
                var uriStore = App.ServiceProvider.GetRequiredService<IUriStore>();
                return uriStore.WebAppItemUrl(Drive.DriveId, RemoteNodeId);
            }
        }

        public async Task<List<NodeId>?> GetExcludedNodeIds()
        {
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            return await commService.GetBlacklistedNodeIdList(DbId, CancellationToken.None);
        }

        public async Task<bool> SetExcludedNodeIds(List<NodeId> excludedNodeIds)
        {
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            if (!await commService.SetBlacklistedNodeIdList(DbId, excludedNodeIds, CancellationToken.None))
            {
                Logger.LogWarning("Failed to save BlacklistedNodeIdList");
                return false;
            }
            HasExcludedFolder = excludedNodeIds.Count > 0;
            return true;
        }

        public void ClearOngoingActivities()
        {
            var toBeRemoved = SyncActivities.Where(a => a.Status == SyncFileStatus.Syncing);
            SyncActivities.RemoveMany(toBeRemoved);
        }

        private void RefreshHasExcludedFolder()
        {
            if (_hasExcludedFolderLoadingTask is not null && !_hasExcludedFolderLoadingTask.IsCompleted)
            {
                Logger.LogInfo($"Sync {DbId}: Already loading excluded folders, skipping refresh.");
                return;
            }
            _hasExcludedFolderLoadingTask = Task.Run(async () =>
            {
                var excludedNodeIds = await GetExcludedNodeIds();
                HasExcludedFolder = excludedNodeIds is not null && excludedNodeIds.Count > 0;
                Logger.LogInfo($"Sync {DbId}: RefreshHasExcludedFolder completed. HasExcludedFolder set to {HasExcludedFolder}");
            });
        }

        public Visibility GetSyncSelectorInfoBadgeVisibility(IList<Error> errors, Sync selectedSync)
        {
            bool isVisible = selectedSync is not null && errors.Any() && selectedSync != this;
            return isVisible ? Visibility.Visible : Visibility.Collapsed;
        }
    }

    public class SyncProgress : UISafeObservableObject
    {
        private Int64 _completedSize = 0;
        private Int64 _currentFile = 0;
        private Int64 _estimatedRemainingTime = 0;
        private Int64 _totalFiles = 0;
        private Int64 _totalSize = 0;

        public Int64 CompletedSize { get => _completedSize; set => SetPropertyInUIThread(ref _completedSize, value); }
        public Int64 CurrentFile { get => _currentFile; set => SetPropertyInUIThread(ref _currentFile, value); }
        public Int64 EstimatedRemainingTime { get => _estimatedRemainingTime; set => SetPropertyInUIThread(ref _estimatedRemainingTime, value); }
        public Int64 TotalFiles { get => _totalFiles; set => SetPropertyInUIThread(ref _totalFiles, value); }
        public Int64 TotalSize { get => _totalSize; set => SetPropertyInUIThread(ref _totalSize, value); }
    }
}