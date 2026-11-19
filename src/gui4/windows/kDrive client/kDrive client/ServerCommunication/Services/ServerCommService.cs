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
using Infomaniak.kDrive.ServerCommunication.CommStruct;
using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.ServerCommunication.JsonConverters;
using Infomaniak.kDrive.Types;
using Infomaniak.kDrive.ViewModels;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.UI.Xaml;
using System;
using System.Collections.Generic;
using System.Data;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using System.Threading;
using System.Threading.Tasks;
using static Infomaniak.kDrive.ServerCommunication.Interfaces.IServerCommClient;
using static Infomaniak.kDrive.ServerCommunication.Interfaces.IServerCommService;

namespace Infomaniak.kDrive.ServerCommunication.Services
{

    // This class manages the queue of requests to ensure that we don't send too many concurrent requests to the server which could lead to performance issues.
    // It uses a semaphore to limit the number of concurrent requests and queues additional requests until one of the ongoing requests is completed.
    internal class RequestQueue
    {
        private readonly IServerCommClient _commClient;
        private readonly SemaphoreSlim _semaphore;
        public RequestQueue(IServerCommClient commClient, int maxConcurrentRequests)
        {
            _commClient = commClient;
            _semaphore = new SemaphoreSlim(maxConcurrentRequests, maxConcurrentRequests);
        }

        // If concurrent request is < max, the request is sent immediately, otherwise it is queued and sent when one of the ongoing request is completed.
        public async Task<CommData> SendRequestAsync(RequestNum requestNum, JsonObject parameters, CancellationToken cancellationToken)
        {
            try
            {
                const int timeout = 1000 * 60 * 5; // 5 minutes 
                cancellationToken.ThrowIfCancellationRequested();
                if (!await _semaphore.WaitAsync(timeout, cancellationToken).ConfigureAwait(false))
                {
                    return new CommData
                    {
                        Code = ExitCode.OperationCanceled
                    };
                }
            }
            catch (OperationCanceledException)
            {
                return new CommData
                {
                    Code = ExitCode.OperationCanceled
                };
            }

            try
            {
                return await _commClient.SendRequestAsync(requestNum, parameters, cancellationToken).ConfigureAwait(false);
            }
            catch (OperationCanceledException)
            {
                return new CommData
                {
                    Code = ExitCode.OperationCanceled
                };
            }
            finally
            {
                _semaphore.Release();
            }
        }
    }

    public class ServerCommService : IServerCommService
    {
        private readonly IServerCommClient _commClient;
        private readonly AppModel _viewModel;
        private const int _maxErrorLimit = 1000;
        private object _errorLock = new object();
        private Int64 _errorCount = 0;
        private bool _hasMoreError;

        public ServerCommService(IServerCommClient commClient, AppModel viewModel)
        {
            _commClient = commClient;
            _viewModel = viewModel;
            _commClient.SignalReceived += OnSignalReceived;
            _commClient.ConnectionLost += OnConnectionLost;

            _getFolderSizeQueue = new RequestQueue(_commClient, 5);
            _getSubFolderQueue = new RequestQueue(_commClient, 5);
        }

        private void OnConnectionLost(object? sender, ConnectionLostArgs e)
        {
            if (e.Reason == ConnectionLostArgs.ConnectionLostReason.ServerDisconnected)
            {
                Logger.LogFatal("Connection to server lost, this application will close.");
                App.ExitApplication();
            }
            else if (e.Reason == ConnectionLostArgs.ConnectionLostReason.ServerUnreachable)
            {
                Logger.LogInfo("Connection to server lost due to server being unreachable. Starting it");
                App.StartServer();
                App.ExitApplication();
            }
            else
            {
                Logger.LogError("Connection to server lost due to unknown reason.");
                App.ExitApplication();
            }
        }

        public async Task<bool> Init(CancellationToken cancellationToken)
        {
            return await _commClient.InitConnection(cancellationToken).ConfigureAwait(false);
        }

        // Utility methods
        private static bool HasRequiredParam(CommData data, string key, [CallerMemberName] string callerName = "")
        {
            if (data.Params is null || !data.Params.ContainsKey(key))
            {
                Logger.LogError($"{callerName}: {key} not found in response.",
                    "ServerCommService: Required response parameter missing");
                return false;
            }
            return true;
        }

        private static bool CheckJobResultAndLogIfError(CommData? data, CancellationToken cancellationToken, [CallerMemberName] string callerName = "")
        {
            if (cancellationToken.IsCancellationRequested)
            {
                Logger.LogInfo($"Job cancelled at {callerName}.");
                return false;
            }

            if (data is null)
            {
                Logger.LogError($"Job result check failed at {callerName}, CommData is null.");
                return false;
            }

            if (data.Params is null)
            {
                Logger.LogError($"Job result check failed at {callerName}, Params is null.");
                return false;
            }

            if (data.Code != ExitCode.Ok)
            {
                Logger.LogError($"Job result check failed at {callerName}, exit code: {data.Code}, exit cause: {data.Cause}.");
                return false;
            }
            return true;
        }

        // Requests
        public async Task<List<DbId>?> GetUserDbIds(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.USER_DBIDLIST, [], cancellationToken);
            if (data.Params is null || !data.Params.ContainsKey(JsonKeys.UserDbIds))
            {
                Logger.LogError($"{JsonKeys.UserDbIds} not found in response.",
                    "ServerCommService: User database IDs missing from response");
                return null;
            }
            return data.Params[JsonKeys.UserDbIds].Deserialize<List<DbId>>();
        }

        public async Task<User?> AddOrRelogUser(string oAuthCode, string oAuthCodeVerifier, CancellationToken cancellationToken)
        {
            JsonObject parms = new()
            {
                [JsonKeys.OAuthCode] = Utility.ToBase64String(oAuthCode),
                [JsonKeys.OAuthCodeVerifier] = Utility.ToBase64String(oAuthCodeVerifier)
            };

            CommData data = await _commClient.SendRequestAsync(RequestNum.LOGIN_REQUESTTOKEN, parms, cancellationToken).ConfigureAwait(false);

            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.UserDbId))
                return null;

            DbId userDbId = -1;
            try
            {
                userDbId = data.Params[JsonKeys.UserDbId]!.GetValue<DbId>();
            }
            catch (Exception ex)
            {
                Logger.LogError($"Failed to parse UserDbId from response: {ex.Message}",
                    "ServerCommService: Failed to parse user database ID");
                return null;
            }

            User? user = null;
            await Utility.RunOnUIThread(async () =>
            {
                // The server should send a signal user_added that will add the user to the model, we wait here for max 10s for that to happen
                int maxRetries = 100;
                do
                {
                    user = _viewModel.Users.FirstOrDefault(u => u?.DbId == userDbId, null);
                    if (user != null)
                    {
                        Logger.LogInfo($"AddOrRelogUser: User with DbId {userDbId} already exists in the application.");
                        return;
                    }
                    await Task.Delay(100, cancellationToken);
                    --maxRetries;
                } while (!cancellationToken.IsCancellationRequested && maxRetries > 0);
                Logger.LogError($"AddOrRelogUser: Timeout waiting for user with DbId {userDbId} to be added to the application.",
                    "ServerCommService: Timed out waiting for user addition");
            }).ConfigureAwait(false);
            return user;
        }

        public async Task<bool> RefreshUsers(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.USER_INFOLIST, [], cancellationToken).ConfigureAwait(false);

            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            if (!HasRequiredParam(data, JsonKeys.UserInfoList))
                return false;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            List<UserInfo>? userInfos = data.Params[JsonKeys.UserInfoList].Deserialize<List<UserInfo>>(options);
            if (userInfos is null)
            {
                Logger.LogError("Failed to deserialize UserInfoList.");
                return false;
            }

            // Add/update users
            foreach (var userInfo in userInfos)
            {
                if (userInfo.DbId is null)
                {
                    Logger.LogError("userInfo.DbId is null.");
                    continue;
                }
                await AddOrUpdateUserInModel(userInfo).ConfigureAwait(false);
            }

            // Remove users that are no longer present
            var userDbIds = userInfos.Where(u => u.DbId != null).Select(u => u.DbId).ToHashSet();
            await Utility.RunOnUIThread(() =>
            {
                var usersToRemove = _viewModel.Users.Where(u => !userDbIds.Contains(u.DbId)).ToList();
                _viewModel.Users.RemoveMany(usersToRemove);
                Logger.LogInfo($"{usersToRemove.Count} users removed from the application.");
            }).ConfigureAwait(false);
            return true;
        }

        public async Task<bool> RemoveUser(DbId userDbId, CancellationToken cancellationToken)
        {
            JsonObject parms = new()
            {
                [JsonKeys.UserDbId] = userDbId
            };
            var commData = await _commClient.SendRequestAsync(RequestNum.USER_DELETE, parms, cancellationToken).ConfigureAwait(false);

            // If the user is not found on the server, we assume it is already deleted and remove it from the model
            if (commData?.Code == ExitCode.DataError && commData?.Cause == ExitCause.DbEntryNotFound)
            {
                Logger.LogWarning($"User with DbId {userDbId} not found on server, assuming already deleted.",
                    "ServerCommService: User not found on server");
                await Utility.RunOnUIThread(() =>
                {
                    var userToRemove = _viewModel.Users.FirstOrDefault(u => u.DbId == userDbId);
                    if (userToRemove is not null)
                        _viewModel.Users.Remove(userToRemove);
                    Logger.LogInfo($"User with DbId {userDbId} removed.");
                }).ConfigureAwait(false);
                return true;
            }

            return CheckJobResultAndLogIfError(commData, cancellationToken);
        }

        public async Task<bool> RefreshAccounts(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.ACCOUNT_INFOLIST, [], cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            if (!HasRequiredParam(data, JsonKeys.AccountInfoList))
                return false;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            List<AccountInfo>? accountInfos = data.Params[JsonKeys.AccountInfoList].Deserialize<List<AccountInfo>>(options);
            if (accountInfos is null)
            {
                Logger.LogError("Failed to deserialize AccountInfoList.");
                return false;
            }

            // Add/update accounts
            foreach (var accountInfo in accountInfos)
            {
                if (accountInfo.DbId is null)
                {
                    Logger.LogError("accountInfo.DbId is null.");
                    continue;
                }
                await AddOrUpdateAccountInModel(accountInfo).ConfigureAwait(false);
            }

            // Remove accounts that are no longer present
            var accountDbIds = accountInfos.Where(a => a.DbId != null).Select(a => a.DbId).ToHashSet();

            await Utility.RunOnUIThread(() =>
            {
                // Find accounts to remove in all users
                var accountsToRemove = new List<Account>();
                foreach (var user in _viewModel.Users)
                {
                    var userAccountsToRemove = user.Accounts.Where(a => !accountDbIds.Contains(a.DbId)).ToList();
                    accountsToRemove.AddRange(userAccountsToRemove);
                }

                foreach (var account in accountsToRemove)
                {
                    var parentUser = account.User;
                    if (parentUser != null)
                    {
                        parentUser.Accounts.Remove(account);
                        Logger.LogInfo($"Account with DbId {account.DbId} removed from user DbId {parentUser.DbId}.");
                    }
                }
            }).ConfigureAwait(false);
            return true;
        }

        public async Task<bool> RefreshDrives(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.DRIVE_INFOLIST, [], cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            if (!HasRequiredParam(data, JsonKeys.DriveInfoList))
                return false;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            options.Converters.Add(new ColorJsonConverter());
            List<DriveInfo>? driveInfos = data.Params[JsonKeys.DriveInfoList].Deserialize<List<DriveInfo>>(options);
            if (driveInfos is null)
            {
                Logger.LogError("Failed to deserialize DriveInfoList.");
                return false;
            }

            // Add/update drives
            foreach (var driveInfo in driveInfos)
            {
                if (driveInfo.DbId is null)
                {
                    Logger.LogError("driveInfo.DbId is null.");
                    continue;
                }
                await AddOrUpdateDriveInModel(driveInfo).ConfigureAwait(false);
            }

            // Remove drives that are no longer present
            var driveDbIds = driveInfos.Where(d => d.DbId != null).Select(d => d.DbId).ToHashSet();

            await Utility.RunOnUIThread(() =>
            {
                // Find drives to remove in all users
                var drivesToRemove = new List<Drive>();
                foreach (var user in _viewModel.Users)
                {
                    var userDrivesToRemove = user.Drives.Where(d => !driveDbIds.Contains(d.DbId)).ToList();
                    drivesToRemove.AddRange(userDrivesToRemove);
                }

                foreach (var drive in drivesToRemove)
                {
                    var parentAccount = drive.Account;
                    if (parentAccount != null)
                    {
                        parentAccount.Drives.Remove(drive);
                        Logger.LogInfo($"Drive with DbId {drive.DbId} removed from account DbId {parentAccount.DbId}.");
                    }
                }
            }).ConfigureAwait(false);
            return true;
        }

        public async Task<bool> RefreshUserDrivesAvailable(DbId userDbId, CancellationToken cancellationToken)
        {
            JsonObject parms = new()
            {
                [JsonKeys.UserDbId] = userDbId
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.USER_AVAILABLEDRIVES, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            if (!HasRequiredParam(data, JsonKeys.DriveAvailableInfoList))
                return false;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            options.Converters.Add(new ColorJsonConverter());
            List<DriveAvailableInfo>? driveAvailableInfoList = data.Params[JsonKeys.DriveAvailableInfoList].Deserialize<List<DriveAvailableInfo>>(options);
            if (driveAvailableInfoList is null)
            {
                Logger.LogError("Failed to deserialize DriveAvailableInfoList.");
                return false;
            }


            User? user = null;
            await Utility.RunOnUIThread(() => user = _viewModel.Users.FirstOrDefault<User>(u => u.DbId == userDbId));
            if (user is null)
            {
                Logger.LogError($"User not found with dbID {userDbId}.",
                    "ServerCommService: User not found in model");
                return false;
            }

            // We don't clear and re-add all items to avoid UI flickering
            // Build sets for fast lookup
            var newIds = driveAvailableInfoList.Select(d => d.DriveId).ToHashSet();
            var existingIds = user.DrivesAvailable.Select(d => d.DriveId).ToHashSet();

            // Add new drives
            foreach (var info in driveAvailableInfoList)
            {
                if (!existingIds.Contains(info.DriveId ?? -1))
                {
                    var drive = new DriveAvailable();
                    CommStruct.ConversionHelper.CopyToDriveAvailable(info, drive);
                    await Utility.RunOnUIThread(() => { user.DrivesAvailable.Add(drive); }).ConfigureAwait(false);
                    continue;
                }

                // Check if any of the properties have changed, if yes remove and re-add to trigger UI update
                var existingDrive = user.DrivesAvailable.FirstOrDefault(d => d.DriveId == info.DriveId);
                if (existingDrive is null)
                    continue;

                var tempDrive = new DriveAvailable();
                CommStruct.ConversionHelper.CopyToDriveAvailable(info, tempDrive);
                // compare properties individually
                foreach (var prop in typeof(DriveAvailable).GetProperties())
                {
                    var existingValue = prop.GetValue(existingDrive);
                    var newValue = prop.GetValue(tempDrive);
                    if (!Equals(existingValue, newValue))
                    {
                        await Utility.RunOnUIThread(() =>
                        {
                            user.DrivesAvailable.Remove(existingDrive);
                            user.DrivesAvailable.Add(tempDrive);
                        }).ConfigureAwait(false);
                        break;
                    }
                }
            }


            // Remove drives no longer available
            foreach (var existingId in existingIds)
            {
                if (!newIds.Contains(existingId))
                {
                    var driveToRemove = user.DrivesAvailable.FirstOrDefault(d => d.DriveId == existingId);
                    if (driveToRemove != null)
                    {
                        await Utility.RunOnUIThread(() => { user.DrivesAvailable.Remove(driveToRemove); }).ConfigureAwait(false);
                    }
                }
            }
            return true;
        }

        public async Task<bool> RefreshSyncs(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.SYNC_INFOLIST, [], cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            if (!HasRequiredParam(data, JsonKeys.SyncInfoList))
                return false;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            List<SyncInfo>? syncInfos = data.Params[JsonKeys.SyncInfoList].Deserialize<List<SyncInfo>>(options);
            if (syncInfos is null)
            {
                Logger.LogError("Failed to deserialize SyncInfoList.");
                return false;
            }

            // Add/update drives
            foreach (var syncInfo in syncInfos)
            {
                if (syncInfo.DbId is null)
                {
                    Logger.LogError("syncInfo.DbId is null.");
                    continue;
                }
                await AddOrUpdateSyncInModel(syncInfo).ConfigureAwait(false);
            }

            // Remove syncs that are no longer present
            var syncDbIds = syncInfos.Where(d => d.DbId != null).Select(d => d.DbId).ToHashSet();

            await Utility.RunOnUIThread(() =>
            {
                // Find sync to remove in all users
                var syncsToRemove = new List<Sync>();
                foreach (var drive in _viewModel.AllDrives)
                {
                    var driveSyncsToRemove = drive.Syncs.Where(s => !syncDbIds.Contains(s.DbId)).ToList();
                    syncsToRemove.AddRange(driveSyncsToRemove);

                }

                foreach (var sync in syncsToRemove)
                {
                    var parentDrive = sync.Drive;
                    if (parentDrive != null)
                    {
                        parentDrive.Syncs.Remove(sync);
                        Logger.LogInfo($"Sync with DbId {sync.DbId} removed from drive DbId {parentDrive.DbId}.");
                    }
                }
            }).ConfigureAwait(false);
            return true;
        }
        public async Task<bool> AddSync(NewSync newSync, CancellationToken cancellationToken)
        {
            if (newSync.Drive is null)
            {
                Logger.LogError("NewSync Drive is null.");
                return false;
            }

            JsonObject parms = new()
            {
                [JsonKeys.UserDbId] = newSync.Drive.UserDbId,
                [JsonKeys.AccountId] = newSync.Drive.AccountId,
                [JsonKeys.DriveId] = newSync.Drive.DriveId,
                [JsonKeys.LocalFolderPath] = Utility.ToBase64String(newSync.LocalPath),
                [JsonKeys.ServerFolderPath] = Utility.ToBase64String(newSync.RemotePath),
                [JsonKeys.ServerFolderNodeId] = Utility.ToBase64String(newSync.RemoteNodeId),
                [JsonKeys.LiteSync] = newSync.SyncType == SyncType.Online,
                [JsonKeys.BlackList] = JsonSerializer.SerializeToNode(newSync.ExcludedNodeIds, new JsonSerializerOptions { Converters = { new Base64StringJsonConverter() } })
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.SYNC_ADD, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            if (!HasRequiredParam(data, JsonKeys.SyncInfo))
                return false;

            // Rely on signal to add the sync to the model
            return true;
        }

        public async Task<bool> SetSyncType(DbId syncDbId, SyncType type, CancellationToken cancellationToken)
        {
            Sync? sync = null;
            await Utility.RunOnUIThread(() => sync = _viewModel.AllSyncs.FirstOrDefault(s => s.DbId == syncDbId));
            if (sync is null)
            {
                Logger.LogError($"Sync with DbId {syncDbId} not found in model.",
                    "ServerCommService: Sync not found in model");
                return false;
            }

            if (type == SyncType.Online)
            {
                // Ensure the path supports online mode
                bool? supportsLiteSync = await CanPathSupportLiteSync(sync.LocalPath, CancellationToken.None);
                if (!supportsLiteSync.HasValue || !supportsLiteSync.Value)
                {
                    Logger.LogWarning($"Cannot set sync DbId {syncDbId} to online mode, local path does not support it.",
                        "ServerCommService: Local path does not support online mode");
                    return false;
                }
            }

            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId,
                [JsonKeys.Value] = type == SyncType.Online
            };

            CommData data = await _commClient.SendRequestAsync(RequestNum.SYNC_SETSUPPORTSVIRTUALFILES, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            return true;
        }

        public async Task<bool> RemoveSync(DbId syncDbId, CancellationToken cancellationToken)
        {
            JsonObject parms = new()
            {
                [JsonKeys.SyncDbId] = syncDbId
            };
            var commData = await _commClient.SendRequestAsync(RequestNum.SYNC_DELETE, parms, cancellationToken).ConfigureAwait(false);

            // If the sync is not found on the server, we assume it is already deleted and remove it from the model
            if (commData?.Code == ExitCode.DataError && commData?.Cause == ExitCause.DbEntryNotFound)
            {
                Logger.LogInfo($"Sync with DbId {syncDbId} not found on server, assuming already deleted.");
                await Utility.RunOnUIThread(() =>
                {
                    var syncToRemove = _viewModel.AllSyncs.FirstOrDefault(s => s.DbId == syncDbId);
                    if (syncToRemove is not null)
                        syncToRemove.Drive.Syncs.Remove(syncToRemove);
                    Logger.LogInfo($"Sync with DbId {syncDbId} removed.");
                }).ConfigureAwait(false);
                return true;
            }

            if (!CheckJobResultAndLogIfError(commData, cancellationToken))
                return false;

            // Rely on signal to remove the sync from the model
            return true;
        }

        public async Task<bool> StartSync(DbId syncDbId, CancellationToken cancellationToken)
        {
            Sync? sync = null;
            await Utility.RunOnUIThread(() => sync = _viewModel.AllSyncs.FirstOrDefault(s => s.DbId == syncDbId));
            if (sync is null)
            {
                Logger.LogError($"Sync with DbId {syncDbId} not found in model.",
                    "ServerCommService: Sync not found in model");
                return false;
            }
            var previousStatus = sync.SyncStatus;
            sync.SyncStatus = SyncStatus.Starting;

            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.SYNC_START, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
            {
                sync.SyncStatus = previousStatus;
                return false;
            }

            return true;
        }

        public async Task<bool> PauseSync(DbId syncDbId, CancellationToken cancellationToken)
        {
            Sync? sync = null;
            await Utility.RunOnUIThread(() => sync = _viewModel.AllSyncs.FirstOrDefault(s => s.DbId == syncDbId));
            if (sync is null)
            {
                Logger.LogError($"Sync with DbId {syncDbId} not found in model.",
                    "ServerCommService: Sync not found in model");
                return false;
            }
            var previousStatus = sync.SyncStatus;
            sync.SyncStatus = SyncStatus.StopAsked;

            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.SYNC_STOP, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
            {
                sync.SyncStatus = previousStatus;
                return false;
            }
            return true;
        }

        public async Task<bool?> CanPathSupportLiteSync(string absoluteLocalPath, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.Path] = Utility.ToBase64String(absoluteLocalPath)
            };

            CommData data = await _commClient.SendRequestAsync(RequestNum.UTILITY_BESTVFSAVAILABLEMODE, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.BestMode))
                return null;

            VirtualFileMode? bestMode = (VirtualFileMode?)(data.Params[JsonKeys.BestMode]?.GetValue<int>());
            if (!bestMode.HasValue)
            {
                Logger.LogError($"Failed to parse {JsonKeys.BestMode} from response: {data.Params}",
                    "ServerCommService: Failed to parse best virtual file mode");
                return null;
            }

            return bestMode == VirtualFileMode.Win;
        }

        public async Task<string?> GetGoodPathForNewSync(IDrive? drive, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.DriveName] = Utility.ToBase64String(drive?.Name)
            };

            CommData data = await _commClient.SendRequestAsync(RequestNum.UTILITY_FINDGOODPATHFORNEWSYNC, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.GoodPath) || !HasRequiredParam(data, JsonKeys.ErrorMessage))
                return null;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());

            string? result;
            result = data.Params[JsonKeys.GoodPath].Deserialize<string>(options);

            if (result is null)
            {
                Logger.LogError($"Failed to deserialize {JsonKeys.GoodPath} from response: {data.Params}",
                    "ServerCommService: Failed to deserialize recommended sync path");
                return null;
            }

            return result;
        }
        public async Task<bool?> IsPathValidForNewSync(string path, SyncConfiguration syncConfiguration, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.Path] = Utility.ToBase64String(path),
                [JsonKeys.SyncConfiguration] = (int)syncConfiguration
            };

            CommData data = await _commClient.SendRequestAsync(RequestNum.UTILITY_ISPATHVALIDFORNEWSYNC, parms, cancellationToken);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.IsValid))
                return null;

            bool? result = data.Params[JsonKeys.IsValid]?.GetValue<bool>();
            if (result is null)
            {
                Logger.LogError($"Failed to parse {JsonKeys.IsValid} from response: {data.Params}",
                    "ServerCommService: Failed to parse path validity");
                return null;
            }

            return result;
        }

        public async Task<SearchItemResult> SearchItem(Sync? sync, string searchString, string cursor, CancellationToken cancellationToken)
        {
            if (sync is null)
            {
                Logger.LogError("Sync is null.");
                return SearchItemResult.Failed(ExitCode.DataError);
            }

            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = sync.DbId,
                [JsonKeys.SearchString] = Utility.ToBase64String(searchString),
                [JsonKeys.Cursor] = Utility.ToBase64String(cursor)
            };

            CommData data = await _commClient.SendRequestAsync(RequestNum.DRIVE_SEARCH, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return SearchItemResult.Failed(data.Code);

            if (!HasRequiredParam(data, JsonKeys.SearchInfoList) || !HasRequiredParam(data, JsonKeys.Cursor))
                return SearchItemResult.Failed(ExitCode.DataError);

            if (data.Params[JsonKeys.HasMore] is not JsonValue hasMoreValue || !hasMoreValue.TryGetValue<bool>(out bool hasMore))
            {
                Logger.LogError("Missing or invalid hasMore in search response.");
                return SearchItemResult.Failed(ExitCode.DataError);
            }

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            options.Converters.Add(new IntToDateTimeConverter());
            List<SearchInfo>? resultInfos = data.Params[JsonKeys.SearchInfoList]?.Deserialize<List<SearchInfo>>(options);
            string resultCursor = Utility.FromBase64String(data.Params[JsonKeys.Cursor]?.GetValue<string>() ?? "") ?? "";

            if (resultInfos is null)
            {
                Logger.LogError($"Failed to deserialize SearchInfo list from ${data.Params[JsonKeys.SearchInfoList]}.",
                    "ServerCommService: Failed to deserialize search results");
                return SearchItemResult.Failed(ExitCode.DataError);
            }

            var resultItems = new List<SearchItem>();

            foreach (var item in resultInfos)
            {
                if (typeof(SearchInfo).GetProperties().Any(p => p.GetValue(item) is null))
                {
                    Logger.LogError($"SearchInfo contains null properties for item with NodeId {item.Id}. Skipping this item.",
                        "ServerCommService: Search result contains null properties");
                    continue;
                }

                resultItems.Add(new SearchItem(
                    item.Id!,
                    item.Name!,
                    item.Type!.Value,
                    item.Path!,
                    System.IO.Path.Combine(sync.Drive.Name, item.Path!),
                    item.ModifiedTime!.Value,
                    item.Size!.Value,
                    item.IsAvailableLocally!.Value
                ));
            }

            return SearchItemResult.Success(resultItems, resultCursor, hasMore);
        }
        public async Task<UInt64?> GetSyncOfflineFilesSize(DbId syncDbId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId
            };

            CommData data = await _commClient.SendRequestAsync(RequestNum.SYNC_OFFLINE_FILES_SIZE, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.Size))
                return null;

            UInt64? size = data.Params[JsonKeys.Size]?.GetValue<UInt64>();
            if (!size.HasValue)
            {
                Logger.LogError($"Failed to parse {JsonKeys.Size} from response: {data.Params}",
                    "ServerCommService: Failed to parse offline files size");
                return null;
            }
            return size;
        }

        private readonly RequestQueue _getSubFolderQueue;
        public async Task<List<Node>?> GetSubFolders(DbId userDbId, DriveId driveId, NodeId parentNodeId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.UserDbId] = userDbId,
                [JsonKeys.DriveId] = driveId,
                [JsonKeys.NodeId] = Utility.ToBase64String(parentNodeId) ?? "",
                [JsonKeys.WithPath] = true
            };
            CommData data = await _getSubFolderQueue.SendRequestAsync(RequestNum.NODE_SUBFOLDERS, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.NodeSubFolderInfoList))
                return null;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            List<NodeInfo>? nodeList = data.Params[JsonKeys.NodeSubFolderInfoList].Deserialize<List<NodeInfo>>(options);
            if (nodeList is null)
            {
                Logger.LogError($"Failed to deserialize nodeList from ${data.Params[JsonKeys.NodeSubFolderInfoList]}.",
                    "ServerCommService: Failed to deserialize node list");
                return null;
            }

            List<Node> nodes = nodeList.Select(n =>
            {
                return new Node(n.NodeId ?? "", n.Name ?? "", n.Size ?? 0, n.ParentNodeId ?? "", n.Path ?? "", userDbId, driveId, n.AccessDenied ?? false);
            }).ToList();

            return nodes;
        }

        public async Task<GetNodeInfoResult> GetNodeInfo(DbId userDbId, DriveId driveId, NodeId nodeId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.UserDbId] = userDbId,
                [JsonKeys.DriveId] = driveId,
                [JsonKeys.NodeId] = Utility.ToBase64String(nodeId),
                [JsonKeys.WithPath] = true
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.NODE_INFO, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return new GetNodeInfoResult(data.Code, data.Cause, null);

            if (!HasRequiredParam(data, JsonKeys.NodeInfo))
                return new GetNodeInfoResult(data.Code, data.Cause, null);

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            NodeInfo? nodeInfo = data.Params[JsonKeys.NodeInfo].Deserialize<NodeInfo>(options);
            if (nodeInfo is null)
            {
                Logger.LogError($"Failed to deserialize nodeInfo from ${data.Params[JsonKeys.NodeInfo]}.",
                    "ServerCommService: Failed to deserialize node info");
                return new GetNodeInfoResult(data.Code, data.Cause, null);
            }
            return new GetNodeInfoResult(data.Code, data.Cause, new Node(nodeInfo.NodeId ?? "", nodeInfo.Name ?? "", nodeInfo.Size ?? 0, nodeInfo.ParentNodeId ?? "", nodeInfo.Path ?? "", userDbId, driveId, nodeInfo?.AccessDenied ?? false));
        }

        private readonly RequestQueue _getFolderSizeQueue;
        public async Task<Int64?> GetFolderSize(long userDbId, long driveId, string nodeId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.UserDbId] = userDbId,
                [JsonKeys.DriveId] = driveId,
                [JsonKeys.NodeId] = Utility.ToBase64String(nodeId),
            };
            CommData data = await _getFolderSizeQueue.SendRequestAsync(RequestNum.NODE_FOLDER_SIZE, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.FolderSize))
                return null;

            Int64? folderSize = data.Params[JsonKeys.FolderSize]?.GetValue<Int64>();
            if (!folderSize.HasValue)
            {
                Logger.LogError($"Failed to parse {JsonKeys.FolderSize} from response: {data.Params}",
                    "ServerCommService: Failed to parse folder size");
                return null;
            }

            return folderSize;
        }

        public async Task<List<NodeId>?> GetBlacklistedNodeIdList(DbId syncDbId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId,
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.BLACKLISTED_NODE_LIST, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.NodeIdList))
                return null;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            List<NodeId>? result = data.Params[JsonKeys.NodeIdList].Deserialize<List<NodeId>>(options);
            if (result is null)
            {
                Logger.LogError($"Failed to parse {JsonKeys.NodeIdList} from response: {data.Params}",
                    "ServerCommService: Failed to parse excluded node IDs");
                return null;
            }
            return result;
        }

        public async Task<bool> SetBlacklistedNodeIdList(DbId syncDbId, List<NodeId> idList, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId,
                [JsonKeys.NodeIdList] = JsonSerializer.SerializeToNode(idList, new JsonSerializerOptions { Converters = { new Base64StringJsonConverter() } })
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.BLACKLISTED_NODE_SETLIST, parms, cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<NodeId?> CreateMissingDirectories(IDrive drive, NodeId parentNodeId, string path, CancellationToken cancellationToken)
        {
            if (string.IsNullOrEmpty(parentNodeId))
                parentNodeId = App.Constants.Sync.RootNodeId;

            var parms = new JsonObject
            {
                [JsonKeys.UserDbId] = drive.UserDbId,
                [JsonKeys.DriveId] = drive.DriveId,
                [JsonKeys.ParentNodeId] = Utility.ToBase64String(parentNodeId),
                [JsonKeys.RelativePath] = Utility.ToBase64String(path),

            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.NODE_CREATEMISSINGFOLDERS, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.NodeId))
                return null;

            var options = new JsonSerializerOptions();
            options.Converters.Add(new Base64StringJsonConverter());
            NodeId? nodeId = data.Params[JsonKeys.NodeId].Deserialize<NodeId>(options);
            if (string.IsNullOrEmpty(nodeId))
            {
                Logger.LogError($"Failed to deserialize {JsonKeys.NodeId} from response: {data.Params}",
                    "ServerCommService: Failed to deserialize created node ID");
                return null;
            }

            return nodeId;
        }

        public async Task<Uri?> GetPublicLink(DbId driveDbId, NodeId nodeId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.DriveDbId] = driveDbId,
                [JsonKeys.NodeId] = Utility.ToBase64String(nodeId)
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.SYNC_GETPUBLICLINKURL, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.LinkUrl))
                return null;

            var options = new JsonSerializerOptions();
            options.Converters.Add(new Base64StringJsonConverter());
            string? linkStr = data.Params[JsonKeys.LinkUrl].Deserialize<string>(options);
            if (linkStr is null)
            {
                Logger.LogError($"Failed to deserialize {JsonKeys.LinkUrl} from response: {data.Params}",
                    "ServerCommService: Failed to deserialize public link URL");
                return null;
            }

            try
            {
                return new Uri(linkStr);
            }
            catch (UriFormatException)
            {
                Logger.LogError($"Invalid URI format received: {linkStr}",
                    "ServerCommService: Invalid public link URI");
                return null;
            }
        }

        public async Task<NodeConflictInfo?> GetNodeConflictInfo(DbId syncDbId, string relativePath, ReplicaSide replicaSide, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId,
                [JsonKeys.RelativePath] = Utility.ToBase64String(relativePath),
                [JsonKeys.ReplicaSide] = (int)replicaSide
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.NODE_CONFLICT_INFO, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.NodeConflictInfo))
                return null;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            options.Converters.Add(new IntToDateTimeConverter());

            NodeConflictInfo? nodeVersionInfo = data.Params[JsonKeys.NodeConflictInfo].Deserialize<NodeConflictInfo>(options);
            if (nodeVersionInfo is null)
            {
                Logger.LogError($"Failed to deserialize nodeVersionInfo from {data.Params[JsonKeys.NodeConflictInfo]}.",
                    "ServerCommService: Failed to deserialize node conflict info");
                return null;
            }

            return nodeVersionInfo;
        }

        public async Task<bool> StartUpdate(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.UPDATER_START_INSTALLER, [], cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> SkipVersion(CancellationToken cancellationToken)
        {
            var availableUpdate = _viewModel.Settings?.UpdateManager?.AvailableUpdate;
            if (availableUpdate is null)
            {
                Logger.LogWarning("SkipVersion called but no available update.");
                return false;
            }

            JsonObject parms = new()
            {
                [JsonKeys.SkippedVersion] = Utility.ToBase64String($"{availableUpdate.Tag}.{availableUpdate.BuildVersion}")
            };

            CommData data = await _commClient.SendRequestAsync(RequestNum.UPDATER_SKIP_VERSION, parms, cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> RefreshUpdaterVersionInfo(UpdateState? updateState, CancellationToken cancellationToken)
        {
            // First check the update state
            if (updateState is null)
            {
                CommData data = await _commClient.SendRequestAsync(RequestNum.UPDATER_STATE, [], cancellationToken);
                if (!CheckJobResultAndLogIfError(data, cancellationToken))
                    return false;

                if (!HasRequiredParam(data, JsonKeys.UpdateState))
                    return false;

                updateState = (UpdateState?)data.Params[JsonKeys.UpdateState]?.GetValue<int>();

                if (updateState is null)
                {
                    Logger.LogError($"Failed to parse {JsonKeys.UpdateState} from response: {data.Params}",
                        "ServerCommService: Failed to parse update state");
                    return false;
                }
            }


            // UpdateState.NoUpdate means that the current setup does not allow for updates at all, so we should disable update functionality in the UI and clear any available update info.
            if (updateState == UpdateState.NoUpdate)
            {
                _viewModel.Settings.UpdateManager.UpdateEnabled = false;
                _viewModel.Settings.UpdateManager.AvailableUpdate = null;
                return true;
            }
            _viewModel.Settings.UpdateManager.UpdateEnabled = true;

            if (updateState == UpdateState.Checking || updateState == UpdateState.Downloading)
            {
                _viewModel.Settings.UpdateManager.FetchingUpdate = true;
                if (updateState == UpdateState.Checking)
                    return true;
            }
            else
            {
                _viewModel.Settings.UpdateManager.FetchingUpdate = false;
            }

            List<UpdateState> notReadyStates =
            [
                UpdateState.UpToDate,
                UpdateState.Available,
                UpdateState.Downloading,
                UpdateState.CheckError,
                UpdateState.DownloadError,
                UpdateState.UpdateError
            ];

            if (notReadyStates.Contains(updateState.Value))
            {
                _viewModel.Settings.UpdateManager.AvailableUpdate = null;
                return true;
            }

            // If we are here, it means we are in a state where an update is available, we can fetch the version details.
            var channel = _viewModel.Settings.UpdateManager.CurrentChannel;
            var parms = new JsonObject
            {
                [JsonKeys.UpdateChannel] = (int)channel
            };
            CommData data2 = await _commClient.SendRequestAsync(RequestNum.UPDATER_VERSION_INFO, parms, cancellationToken);
            if (!CheckJobResultAndLogIfError(data2, cancellationToken))
                return false;

            if (!HasRequiredParam(data2, JsonKeys.VersionInfo))
                return false;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            AppVersion? versionInfo = data2.Params[JsonKeys.VersionInfo].Deserialize<AppVersion>(options);
            if (versionInfo is null || versionInfo.Tag == "")
            {
                Logger.LogError($"Failed to deserialize VersionInfo from ${data2.Params[JsonKeys.VersionInfo]}.",
                    "ServerCommService: Failed to deserialize version info");
                return false;
            }

            if (_viewModel.Settings.AppVersion.IsLowerThan(versionInfo))
                _viewModel.Settings.UpdateManager.AvailableUpdate = versionInfo;
            else
                _viewModel.Settings.UpdateManager.AvailableUpdate = null;

            return true;
        }

        public async Task<bool> StartLogUpload(bool includeArchivedLogs, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.IncludeArchivedLogs] = includeArchivedLogs
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.UTILITY_SEND_LOG_TO_SUPPORT, parms, cancellationToken);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> CancelLogUpload(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.UTILITY_CANCEL_LOG_TO_SUPPORT, [], cancellationToken);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> RefreshSettings(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.PARAMETERS_INFO, [], cancellationToken);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            if (!HasRequiredParam(data, JsonKeys.ParmsInfo))
                return false;

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            ParmsInfo? parametersInfo = data.Params[JsonKeys.ParmsInfo].Deserialize<ParmsInfo>(options);
            if (parametersInfo is null)
            {
                Logger.LogError($"Failed to deserialize parmsInfo from ${data.Params["parmsInfo"]}.",
                    "ServerCommService: Failed to deserialize settings");
                return false;
            }
            CommStruct.ConversionHelper.CopyToSettings(parametersInfo, _viewModel.Settings);
            return true;
        }

        public async Task<bool> ActivateLoadInfo(CancellationToken cancellationToken)
        {
            CommData data = await _commClient.SendRequestAsync(RequestNum.UTILITY_ACTIVATELOADINFO, [], cancellationToken);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> SetAppState(AppStateKey key, string value, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.Key] = (int)key,
                [JsonKeys.Value] = Utility.ToBase64String(value)
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.UTILITY_SET_APPSTATE, parms, cancellationToken);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<string?> GetAppState(AppStateKey key, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.Key] = (int)key
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.UTILITY_GET_APPSTATE, parms, cancellationToken);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return null;

            if (!HasRequiredParam(data, JsonKeys.Value))
                return null;

            var options = new JsonSerializerOptions
            {
                PropertyNamingPolicy = JsonNamingPolicy.CamelCase
            };
            options.Converters.Add(new Base64StringJsonConverter());

            string? value = data.Params[JsonKeys.Value].Deserialize<string>(options);
            return value;
        }

        public async Task Exit()
        {
            // Try and forget, no need to wait for response on exit
            await _commClient.SendRequestAsync(RequestNum.UTILITY_QUIT, [], CancellationToken.None);
        }

        public async Task<bool> SaveSettings(CancellationToken cancellationToken)
        {
            ParmsInfo ParmsInfo = new();
            CommStruct.ConversionHelper.CopyToParmsInfo(_viewModel.Settings, ParmsInfo);
            JsonObject parms = new()
            {
                [JsonKeys.ParmsInfo] = new JsonObject()
            };
            var options = new JsonSerializerOptions
            {
                PropertyNamingPolicy = JsonNamingPolicy.CamelCase
            };
            options.Converters.Add(new Base64StringJsonConverter());
            string ParmsInfoJson = JsonSerializer.Serialize(ParmsInfo, options);
            parms[JsonKeys.ParmsInfo] = JsonNode.Parse(ParmsInfoJson);

            if (parms[JsonKeys.ParmsInfo] is null)
            {
                Logger.LogError("Failed to serialize ParmsInfo for saving settings.");
                return false;
            }

            CommData data = await _commClient.SendRequestAsync(RequestNum.PARAMETERS_UPDATE, parms, cancellationToken);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            return true;
        }

        public async Task<List<ExclusionTemplate>?> GetExclusionTemplates(CancellationToken cancellationToken)
        {
            List<ExclusionTemplate> result = [];

            foreach (bool def in new bool[] { false, true })
            {
                JsonObject parms = new()
                {
                    [JsonKeys.Default] = def
                };
                CommData data = await _commClient.SendRequestAsync(RequestNum.EXCLTEMPL_GETLIST, parms, cancellationToken).ConfigureAwait(false);
                if (!CheckJobResultAndLogIfError(data, cancellationToken))
                    return null;

                if (!HasRequiredParam(data, JsonKeys.ExclusionTemplatesList))
                    return null;

                var options = new JsonSerializerOptions
                {
                    PropertyNameCaseInsensitive = true
                };
                options.Converters.Add(new Base64StringJsonConverter());
                List<ExclusionTemplateInfo>? exclusionTemplateInfos = data.Params[JsonKeys.ExclusionTemplatesList].Deserialize<List<ExclusionTemplateInfo>>(options);
                if (exclusionTemplateInfos is null)
                {
                    Logger.LogError($"Failed to deserialize ExclusionTemplatesList from ${data.Params[JsonKeys.ExclusionTemplatesList]}.",
                        "ServerCommService: Failed to deserialize exclusion templates");
                    return null;
                }
                foreach (var info in exclusionTemplateInfos)
                {
                    result.Add(CommStruct.ConversionHelper.FromExclusionTemplateInfo(info));
                }
            }
            return result;
        }

        public async Task<bool> SetUserExclusionTemplates(List<ExclusionTemplate> templates, CancellationToken cancellationToken)
        {
            JsonObject parms = new()
            {
                [JsonKeys.ExclusionTemplatesList] = JsonSerializer.SerializeToNode(templates, new JsonSerializerOptions { Converters = { new Base64StringJsonConverter() }, PropertyNamingPolicy = JsonNamingPolicy.CamelCase })
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.EXCLTEMPL_SETUSERLIST, parms, cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> RefreshErrors(CancellationToken cancellationToken)
        {
            JsonObject parms = new()
            {
                [JsonKeys.Limit] = _maxErrorLimit
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.ERROR_INFOLIST, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken))
                return false;

            if (!HasRequiredParam(data, JsonKeys.ErrorInfoList))
                return false;

            if (data.Params[JsonKeys.HasMore] is not JsonValue hasMoreValue || !hasMoreValue.TryGetValue<bool>(out bool hasMore))
            {
                Logger.LogError("Missing or invalid hasMore in error list response.");
                return false;
            }

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            options.Converters.Add(new IntToDateTimeConverter());
            List<ErrorInfo>? errorInfos = data.Params[JsonKeys.ErrorInfoList].Deserialize<List<ErrorInfo>>(options);
            if (errorInfos is null)
            {
                Logger.LogError($"Failed to deserialize errorInfoList from ${data.Params[JsonKeys.ErrorInfoList]}.",
                    "ServerCommService: Failed to deserialize error list");
                return false;
            }
            lock (_errorLock)
            {
                _hasMoreError = hasMore;
                _errorCount = errorInfos.Count;
            }
            await Utility.RunOnUIThread(async () =>
            {
                await _viewModel.ClearAllErrorsAsync();
                foreach (var errorInfo in errorInfos)
                {
                    if (errorInfo.Level == ErrorLevel.Server)
                    {
                        Error error = new(errorInfo);
                        await _viewModel.AddErrorAsync(error);
                    }
                    else if (errorInfo.SyncDbId is not null)
                    {
                        var sync = App.ServiceProvider.GetRequiredService<AppModel>().AllSyncs.FirstOrDefault(s => s.DbId == errorInfo.SyncDbId);

                        if (sync is not null)
                        {
                            Error error = new(sync, errorInfo);
                            await _viewModel.AddErrorAsync(error);
                        }
                        else
                        {
                            Logger.LogError($"Error with DbId {errorInfo.DbId} references Sync with DbId {errorInfo.SyncDbId}, but it was not found among all Syncs, {errorInfo}");
                        }
                    }
                    else
                    {
                        Logger.LogError($"Error with DbId {errorInfo.DbId} references Sync with DbId {errorInfo.SyncDbId}, but it was not found among all Syncs.",
                            "ServerCommService: Error references missing sync");
                    }
                }
            });
            return true;
        }

        public async Task<bool> DeleteError(DbId errorDbId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.ErrorDbId] = errorDbId
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.ERROR_DELETE, parms, cancellationToken).ConfigureAwait(false);
            if (data?.Code == ExitCode.InvalidOperation)
            {
                Logger.LogInfo($"Error with DbId {errorDbId} cannot be deleted as it is kept by the server.");
                return false;
            }
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> RefreshSyncErrors(DbId syncDbId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.ERROR_SYNC_REFRESH, parms, cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> ResolveConflicts(List<DbId> keepLocalErrorDbIds, List<DbId> keepRemoteErrorDbIds, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.KeepLocalErrorDbIdList] = JsonSerializer.SerializeToNode(keepLocalErrorDbIds),
                [JsonKeys.KeepRemoteErrorDbIdList] = JsonSerializer.SerializeToNode(keepRemoteErrorDbIds)
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.ERROR_RESOLVE_CONFLICTS, parms, cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> ResolveConflictsQuick(List<DbId> errorDbIds, ConflictResolutionStrategy strategy, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.ErrorDbIdList] = JsonSerializer.SerializeToNode(errorDbIds),
                [JsonKeys.Strategy] = (int)strategy
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.ERROR_RESOLVE_CONFLICTS_QUICK, parms, cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> AcknowledgeManyDeletes(DbId syncDbId, TooManyDeletesUserChoice userChoice, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.SyncDbId] = syncDbId,
                [JsonKeys.UserChoice] = (int)userChoice
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.SYNC_ACKNOWLEDGE_MANY_DELETES, parms, cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<bool> CancelFileOpening(ulong jobId, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.FileOpeningJobId] = jobId
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.FILE_OPENING_CANCEL, parms, cancellationToken).ConfigureAwait(false);
            return CheckJobResultAndLogIfError(data, cancellationToken);
        }

        public async Task<FileOpeningDownloadResponse?> DownloadFileOpeningItem(long driveDbId, string remoteNodeId,
            string destinationFolderPath, CancellationToken cancellationToken)
        {
            var parms = new JsonObject
            {
                [JsonKeys.FileOpeningDriveDbId] = driveDbId,
                [JsonKeys.FileOpeningRemoteNodeId] = Utility.ToBase64String(remoteNodeId),
                [JsonKeys.FileOpeningDestinationFolderPath] = Utility.ToBase64String(destinationFolderPath)
            };
            CommData data = await _commClient.SendRequestAsync(RequestNum.FILE_OPENING_DOWNLOAD, parms, cancellationToken).ConfigureAwait(false);
            if (!CheckJobResultAndLogIfError(data, cancellationToken) || data.Params is null ||
                !data.Params.ContainsKey(JsonKeys.FileOpeningDownloadId) || !data.Params.ContainsKey(JsonKeys.FileOpeningFinalPath))
            {
                return null;
            }

            return new FileOpeningDownloadResponse
            {
                DownloadId = data.Params[JsonKeys.FileOpeningDownloadId]?.AsValue().GetValue<UInt64>() ?? 0,
                FinalPath = Utility.FromBase64String(data.Params[JsonKeys.FileOpeningFinalPath]?.AsValue().GetValue<string>()) ?? ""
            };
        }

        // Signals
        public async void OnSignalReceived(object? sender, SignalEventArgs args)
        {
            switch (args.SignalNum)
            {
                case SignalNum.USER_UPDATED:
                case SignalNum.USER_ADDED:
                    await HandleUserUpdatedOrAddedAsync(sender, args);
                    break;
                case SignalNum.USER_REMOVED:
                    await HandleUserRemovedAsync(sender, args);
                    break;
                case SignalNum.ACCOUNT_ADDED:
                case SignalNum.ACCOUNT_UPDATED:
                    await HandleAccountUpdatedOrAddedAsync(sender, args);
                    break;
                case SignalNum.ACCOUNT_REMOVED:
                    await HandleAccountRemovedAsync(sender, args);
                    break;
                case SignalNum.DRIVE_ADDED:
                case SignalNum.DRIVE_UPDATED:
                    await HandleDriveUpdatedOrAddedAsync(sender, args);
                    break;
                case SignalNum.DRIVE_REMOVED:
                    await HandleDriveRemovedAsync(sender, args);
                    break;
                case SignalNum.SYNC_ADDED:
                case SignalNum.SYNC_UPDATED:
                    await HandleSyncUpdatedOrAddedAsync(sender, args);
                    break;
                case SignalNum.SYNC_REMOVED:
                    await HandleSyncRemovedAsync(sender, args);
                    break;
                case SignalNum.SYNC_NOTIFY_MANY_DELETES:
                    await HandleSyncNotifyManyDeletesAsync(sender, args);
                    break;
                case SignalNum.FILE_OPENING_STATUS:
                    await HandleFileOpeningStatusAsync(sender, args);
                    break;
                case SignalNum.FILE_OPENING_DOWNLOAD_STATE:
                    await HandleFileOpeningDownloadStateAsync(sender, args);
                    break;
                case SignalNum.UPDATER_SHOW_DIALOG:
                    await HandleUpdaterShowDialog(sender, args);
                    break;
                case SignalNum.UPDATER_STATE_CHANGED:
                    await HandleUpdaterStateChangedAsync(sender, args);
                    break;
                case SignalNum.SYNC_PROGRESSINFO:
                    await HandleSyncProgressInfo(sender, args);
                    break;
                case SignalNum.SYNC_COMPLETEDITEM:
                    await HandleSyncCompletedItem(sender, args);
                    break;
                case SignalNum.UTILITY_ERROR_ADDED:
                    await HandleErrorAddedAsync(sender, args);
                    break;
                case SignalNum.UTILITY_ERROR_REMOVED:
                    await HandleErrorRemovedAsync(sender, args);
                    break;
                case SignalNum.UTILITY_LOG_UPLOAD_STATUS_UPDATED:
                    await HandleLogUploadProgressAsync(sender, args);
                    break;
                case SignalNum.UTILITY_SHOW_NOTIFICATION:
                    await HandleUtilityShowNotification(sender, args);
                    break;
                case SignalNum.UTILITY_SHOW_SYNTHESIS:
                    await HandleUtilityShowSynthesis(sender, args);
                    break;
                case SignalNum.UTILITY_SHOW_SETTINGS:
                    await HandleUtilityShowSettings(sender, args);
                    break;
                default:
                    Logger.LogWarning($"Unhandled signal received: {args.SignalNum}",
                        "ServerCommService: Unhandled signal received");
                    break;
            }
        }

        public async Task HandleUserUpdatedOrAddedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.UserInfo))
            {
                Logger.LogError($"{JsonKeys.UserInfo} not found in parameters.",
                    "ServerCommService: User info missing from signal");
                return;
            }

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            UserInfo? newUserInfo = signalData[JsonKeys.UserInfo].Deserialize<UserInfo>(options);
            if (newUserInfo == null)
            {
                Logger.LogError($"Failed to deserialize userInfo from ${signalData["userInfo"]}.",
                    "ServerCommService: Failed to deserialize user info");
                return;
            }
            if (newUserInfo?.DbId is null)
            {
                Logger.LogError("userInfo.DbId is null.");
                return;
            }
            await AddOrUpdateUserInModel(newUserInfo);
        }

        public async Task HandleAccountUpdatedOrAddedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.AccountInfo))
            {
                Logger.LogError($"{JsonKeys.AccountInfo} not found in parameters.",
                    "ServerCommService: Account info missing from signal");
                return;
            }

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            AccountInfo accountInfo = signalData[JsonKeys.AccountInfo].Deserialize<AccountInfo>(options) ?? new AccountInfo();

            if (accountInfo.DbId is null)
            {
                Logger.LogError("accountInfo.DbId is null.");
                return;
            }
            await AddOrUpdateAccountInModel(accountInfo);
        }
        public async Task HandleAccountRemovedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.AccountDbId))
            {
                Logger.LogError($"{JsonKeys.AccountDbId} not found in parameters.",
                    "ServerCommService: Account database ID missing from signal");
                return;
            }

            DbId? accountDbId = signalData[JsonKeys.AccountDbId]?.AsValue().GetValue<DbId>();

            if (accountDbId is null)
            {
                Logger.LogError("accountDbId is null.");
                return;
            }

            await Utility.RunOnUIThread(() =>
            {
                Account? deletedAccount = _viewModel.Users.SelectMany(u => u.Accounts).FirstOrDefault(a => a.DbId == accountDbId);
                if (deletedAccount == null)
                {
                    Logger.LogError($"Account with dbID {accountDbId} not found in the model.");
                    return;
                }
                deletedAccount.User.Accounts.Remove(deletedAccount);
            });
        }
        public async Task HandleDriveUpdatedOrAddedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.DriveInfo))
            {
                Logger.LogError($"{JsonKeys.DriveInfo} not found in parameters.",
                    "ServerCommService: Drive info missing from signal");
                return;
            }

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            options.Converters.Add(new ColorJsonConverter());
            DriveInfo driveInfo = signalData[JsonKeys.DriveInfo].Deserialize<DriveInfo>(options) ?? new DriveInfo();

            if (driveInfo.DbId is null)
            {
                Logger.LogError("driveInfo.DbId is null.");
                return;
            }
            await AddOrUpdateDriveInModel(driveInfo);
        }
        public async Task HandleDriveRemovedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.DriveDbId))
            {
                Logger.LogError($"{JsonKeys.DriveDbId} not found in parameters.",
                    "ServerCommService: Drive database ID missing from signal");
                return;
            }

            DbId? driveDbId = signalData[JsonKeys.DriveDbId]?.AsValue().GetValue<DbId>();

            if (driveDbId is null)
            {
                Logger.LogError("driveDbId is null.");
                return;
            }

            await Utility.RunOnUIThread(() =>
            {
                Drive? deletedDrive = _viewModel.AllDrives.FirstOrDefault(d => d.DbId == driveDbId);
                if (deletedDrive == null)
                {
                    Logger.LogError($"Drive with dbID {driveDbId} not found in the model.");
                    return;
                }
                deletedDrive.Account.Drives.Remove(deletedDrive);
            });
        }

        public async Task HandleSyncUpdatedOrAddedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.SyncInfo))
            {
                Logger.LogError($"{JsonKeys.SyncInfo} not found in parameters.",
                    "ServerCommService: Sync info missing from signal");
                return;
            }

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            SyncInfo syncInfo = signalData[JsonKeys.SyncInfo].Deserialize<SyncInfo>(options) ?? new SyncInfo();

            if (syncInfo.DbId is null)
            {
                Logger.LogError("syncInfo.DbId is null.");
                return;
            }
            await AddOrUpdateSyncInModel(syncInfo);

            if (args.SignalNum == SignalNum.SYNC_ADDED)
                await Utility.RunOnUIThread(() => _viewModel.SelectedSync = _viewModel.AllSyncs.FirstOrDefault(s => s?.DbId == syncInfo.DbId, _viewModel.SelectedSync));
        }

        public async Task HandleSyncRemovedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.SyncDbId))
            {
                Logger.LogError($"{JsonKeys.SyncDbId} not found in parameters.",
                    "ServerCommService: Sync database ID missing from signal");
                return;
            }

            DbId? syncDbID = signalData[JsonKeys.SyncDbId]?.AsValue().GetValue<DbId>();

            if (syncDbID is null)
            {
                Logger.LogError("syncDbID is null.");
                return;
            }

            await Utility.RunOnUIThread(() =>
            {
                Sync? deletedSync = _viewModel.AllSyncs.FirstOrDefault(s => s.DbId == syncDbID);
                if (deletedSync == null)
                {
                    Logger.LogError($"Sync with dbID {syncDbID} not found in the model.");
                    return;
                }
                deletedSync.Drive.Syncs.Remove(deletedSync);

            });
        }
        public async Task HandleSyncProgressInfo(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.SyncDbId) || !signalData.ContainsKey(JsonKeys.SyncStatus) || !signalData.ContainsKey(JsonKeys.SyncProgress) || !signalData.ContainsKey(JsonKeys.SyncStep) || !signalData.ContainsKey(JsonKeys.NbItems))
            {
                Logger.LogError($"Missing required parameters in signal data: {signalData}",
                    "ServerCommService: Missing required parameters in SyncProgressInfo signal");
                return;
            }

            DbId? syncDbID = signalData[JsonKeys.SyncDbId]?.AsValue().GetValue<DbId>();
            SyncStatus? syncStatus = signalData[JsonKeys.SyncStatus]?.Deserialize<SyncStatus>();
            SyncStep? syncStep = signalData[JsonKeys.SyncStep]?.Deserialize<SyncStep>();
            ulong? nbItems = signalData[JsonKeys.NbItems]?.AsValue().GetValue<ulong>();
            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            SyncProgressInfo? syncProgressInfo = signalData[JsonKeys.SyncProgress]?.Deserialize<SyncProgressInfo>(options);

            if (syncDbID is null)
            {
                Logger.LogError("syncDbID is null.");
                return;
            }
            if (syncStatus is null)
            {
                Logger.LogError("syncStatus is null.");
                return;
            }

            await Utility.RunOnUIThread(() =>
            {
                var updatedSync = _viewModel.AllSyncs.FirstOrDefault(s => s.DbId == syncDbID);
                if (updatedSync == null)
                {
                    Logger.LogError($"Sync with dbID {syncDbID} not found in the model.",
                        "ServerCommService: Sync not found in model");
                    return;
                }

                updatedSync.SyncStatus = syncStatus ?? SyncStatus.Undefined;
                updatedSync.SyncStep = syncStep ?? SyncStep.None;
                updatedSync.NbItems = nbItems ?? 0;

                if (syncProgressInfo is not null)
                    ConversionHelper.CopyToSyncProgress(syncProgressInfo, updatedSync.SyncProgress);
            });
        }

        public async Task HandleSyncCompletedItem(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.SyncDbId))
            {
                Logger.LogError($"{JsonKeys.SyncDbId} not found in parameters.",
                    "ServerCommService: Sync database ID missing from signal");
                return;
            }
            if (signalData == null || !signalData.ContainsKey(JsonKeys.SyncFileItemInfo))
            {
                Logger.LogError($"{JsonKeys.SyncFileItemInfo} not found in parameters.",
                    "ServerCommService: Sync file item info missing from signal");
                return;
            }

            DbId? syncDbID = signalData[JsonKeys.SyncDbId]?.AsValue().GetValue<DbId>();
            if (syncDbID is null)
            {
                Logger.LogError("syncDbID is null.");
                return;
            }
            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            SyncFileItemInfo? fileItemInfo = signalData[JsonKeys.SyncFileItemInfo]?.Deserialize<SyncFileItemInfo>(options);
            if (fileItemInfo is null)
            {
                Logger.LogError("fileItemInfo is null.");
                return;
            }

            await Utility.RunOnUIThread(() =>
            {
                Sync? sync = _viewModel.AllSyncs.FirstOrDefault(s => s.DbId == syncDbID);
                if (sync == null)
                {
                    Logger.LogError($"Sync with dbID {syncDbID} not found in the model.");
                    return;
                }

                const int MaxActivities = 500;

                var activities = sync.SyncActivities;
                var operationId = fileItemInfo.OperationId;

                // Store the position of the last syncing item
                var lastSyncingItem = activities.LastOrDefault(a => a.Status == SyncFileStatus.Syncing);
                int destIndex = lastSyncingItem is null ? 0 : activities.IndexOf(lastSyncingItem);

                // Find existing item
                var existing = activities.FirstOrDefault(a => a.OperationId == operationId);

                if (existing is not null)
                {
                    // Ignore duplicate completion signals
                    if (existing.Status != SyncFileStatus.Syncing)
                    {
                        Logger.LogWarning($"Received completion for already finished item. OperationId: {existing.OperationId}, Existing: {existing.Status}, New: {fileItemInfo.Status}",
                            "ServerCommService: Completion received for already finished item");
                        return;
                    }

                    // Update state
                    CommStruct.ConversionHelper.CopyToSyncFileItem(fileItemInfo, existing);
                    existing.Timestamp = DateTime.Now;

                    Logger.LogExtended($"Updated item {existing.OperationId} to {existing.Status}");

                    // Still syncing -> nothing more to do
                    if (existing.Status == SyncFileStatus.Syncing)
                        return;

                    // Move completed/errored item after syncing group
                    if (destIndex != activities.IndexOf(existing))
                    {
                        activities.Remove(existing);
                        activities.Insert(Math.Min(destIndex, activities.Count), existing);
                    }

                    return;
                }

                Func<SyncFileItemInfo, SyncFileItem, bool> shouldBeRemoved = (info, item) =>
                {
                    // We never want to remove an item that has successfully completed or is still syncing
                    if (item.Status == SyncFileStatus.Success || item.Status == SyncFileStatus.Syncing)
                        return false;


                    if (Error.IsConflictUserResolvable(item.Conflict) && !sync.SyncErrors.Any(e => e.IsConflictUserResolvable() && e.Path == item.Path))
                        return true;

                    if (!string.IsNullOrEmpty(info.RemoteNodeId) && !string.IsNullOrEmpty(item.RemoteNodeId) && info.RemoteNodeId == item.RemoteNodeId && !Error.IsConflictUserResolvable(item.Conflict))
                        return true;

                    if (!string.IsNullOrEmpty(info.LocalNodeId) && !string.IsNullOrEmpty(item.LocalNodeId) && info.LocalNodeId == item.LocalNodeId)
                        return true;

                    if (!sync.SyncErrors.Any(e => e.Path == item.Path))
                        return true;

                    return false;
                };

                // Remove any item with the same remote or local node id which is not syncing or done (ie errored)
                var toBeRemoved = activities.Where(a => shouldBeRemoved(fileItemInfo, a)).ToList();
                activities.RemoveMany(toBeRemoved);

                // Create new item
                var newItem = new SyncFileItem(sync, fileItemInfo);

                const int minFileSizeForTopSticking = 1024; // Don't stick items smaller than 1KB to the top as they are likely to complete very fast, otherwise we might end up with flickering in the UI with items jumping from the top to the middle of the list when they are completed.
                if (newItem.Status != SyncFileStatus.Syncing || newItem.Size < minFileSizeForTopSticking)
                {
                    // Insert item after all syncing items
                    activities.Insert(Math.Clamp(destIndex, 0, activities.Count), newItem);
                }
                else
                {
                    activities.Insert(0, newItem);
                }

                // Enforce max size
                while (activities.Count > MaxActivities)
                    activities.RemoveAt(activities.Count - 1);
            });
        }

        public async Task HandleUpdaterStateChangedAsync(object? sender, SignalEventArgs args)
        {
            await RefreshUpdaterVersionInfo((UpdateState?)args?.SignalData[JsonKeys.UpdateState]?.GetValue<int>(), CancellationToken.None);
        }

        public Task HandleLogUploadProgressAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;
            if (signalData == null || !signalData.ContainsKey(JsonKeys.State) || !signalData.ContainsKey(JsonKeys.Percentage))
            {
                Logger.LogError($"{JsonKeys.State} or {JsonKeys.Percentage} not found in parameters ${signalData}.",
                    "ServerCommService: Log upload progress parameters missing");
                return Task.CompletedTask;
            }
            LogUploadState? state = signalData[JsonKeys.State]?.Deserialize<LogUploadState>();
            int? percentage = signalData[JsonKeys.Percentage]?.GetValue<int>();
            if (state is null)
            {
                Logger.LogError("state is null.");
                return Task.CompletedTask;
            }
            if (percentage is null)
            {
                Logger.LogError("percentage is null.");
                return Task.CompletedTask;
            }
            _viewModel.Settings.LogUploadManager.State = state ?? LogUploadState.Failed;
            _viewModel.Settings.LogUploadManager.PercentComplete = percentage ?? 0;
            return Task.CompletedTask;
        }

        public async Task HandleUserRemovedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.UserDbId))
            {
                Logger.LogError($"{JsonKeys.UserDbId} not found in parameters.",
                    "ServerCommService: User database ID missing from signal");
                return;
            }
            DbId dbId = signalData[JsonKeys.UserDbId]?.GetValue<DbId>() ?? -1;
            await Utility.RunOnUIThread(async () =>
            {
                User? user = _viewModel.Users.FirstOrDefault(u => u.DbId == dbId);
                if (user == null)
                {
                    Logger.LogError($"User with dbId {dbId} not found");
                    return;
                }
                _viewModel.Users.Remove(user);
            });
            return;
        }

        public async Task HandleErrorAddedAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;

            if (signalData == null || !signalData.ContainsKey(JsonKeys.ErrorInfo))
            {
                Logger.LogError($"{JsonKeys.ErrorInfo} not found in parameters.",
                    "ServerCommService: Error info missing from signal");
                return;
            }

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true
            };
            options.Converters.Add(new Base64StringJsonConverter());
            options.Converters.Add(new IntToDateTimeConverter());
            ErrorInfo? errorInfo = signalData[JsonKeys.ErrorInfo]?.Deserialize<ErrorInfo>(options);
            if (errorInfo is null)
            {
                Logger.LogError($"Failed to deserialize errorInfo from {signalData[JsonKeys.ErrorInfo]}.",
                    "ServerCommService: Failed to deserialize error info");
                return;
            }
            await Utility.RunOnUIThread(async () =>
            {
                if (errorInfo.Level == ErrorLevel.Server)
                {
                    lock (_errorLock)
                    {
                        ++_errorCount;
                    }
                    Error error = new(errorInfo);
                    await _viewModel.AddErrorAsync(error).ConfigureAwait(false);

                    return;
                }

                var sync = _viewModel.AllSyncs.FirstOrDefault(s => s.DbId == errorInfo.SyncDbId);
                if (sync is not null)
                {
                    Error error = new(sync, errorInfo);
                    lock (_errorLock)
                    {
                        ++_errorCount;
                    }

                    await _viewModel.AddErrorAsync(error);
                }
                else
                {
                    Logger.LogError($"Error with DbId {errorInfo.DbId} references Sync with DbId {errorInfo.SyncDbId}, but it was not found among all Syncs, ErrorInfo: {signalData[JsonKeys.ErrorInfo] ?? "null"}");
                }
            });
        }
        public async Task HandleErrorRemovedAsync(object? sender, SignalEventArgs args)
        {
            bool refreshNeeded = false;
            lock (_errorLock)
            {
                refreshNeeded = _hasMoreError && _errorCount < _maxErrorLimit / 2;
            }

            if (refreshNeeded)
            {
                if (!await RefreshErrors(CancellationToken.None).ConfigureAwait(false))
                {
                    Logger.LogWarning("Failed to refresh errors"); // If the refresh fails, we must continue to at least remove the error in response to the signal
                }
                else
                {
                    Logger.LogInfo("Errors refreshed successfully in response to error removed signal.");
                    return;
                }
            }


            var signalData = args.SignalData;
            if (signalData == null || !signalData.ContainsKey(JsonKeys.ErrorDbId))
            {
                Logger.LogError($"{JsonKeys.ErrorDbId} not found in parameters.",
                    "ServerCommService: Error database ID missing from signal");
                return;
            }

            DbId? errorDbId = signalData[JsonKeys.ErrorDbId]?.AsValue().GetValue<DbId>();
            if (errorDbId is null)
            {
                Logger.LogError("errorDbId is null.");
                return;
            }
            await Utility.RunOnUIThread(async () =>
            await _viewModel.RemoveErrorByDbIdAsync(errorDbId.Value));
            lock (_errorLock)
            {
                _errorCount = Math.Max(0, _errorCount - 1);
            }
        }

        public Task HandleUtilityShowNotification(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;
            if (signalData == null || !signalData.ContainsKey(JsonKeys.Title) || !signalData.ContainsKey(JsonKeys.Message))
            {
                Logger.LogError($"{JsonKeys.Title} or {JsonKeys.Message} not found in parameters.",
                    "ServerCommService: Notification title or message missing");
                return Task.CompletedTask;
            }
            string? title = signalData[JsonKeys.Title]?.GetValue<string>();
            string? message = signalData[JsonKeys.Message]?.GetValue<string>();

            // Decode base64 encoded 
            try
            {
                title = title is not null ? Encoding.UTF8.GetString(Convert.FromBase64String(title)) : null;
                message = message is not null ? Encoding.UTF8.GetString(Convert.FromBase64String(message)) : null;
            }
            catch (FormatException ex)
            {
                Logger.LogError($"Failed to decode title or message from base64. Title: {title}, Message: {message}. Exception: {ex}",
                    "ServerCommService: Invalid base64 notification content");
                return Task.CompletedTask;
            }
            catch (Exception ex)
            {
                Logger.LogError($"Unexpected error while decoding title or message from base64. Title: {title}, Message: {message}. Exception: {ex}",
                    "ServerCommService: Unexpected notification decoding error");
                return Task.CompletedTask;
            }

            if (title is null || message is null)
            {
                Logger.LogError("title or message is null.");
                return Task.CompletedTask;
            }

            App.ServiceProvider.GetRequiredService<NotificationManager>().ShowNotification(title, message);
            return Task.CompletedTask;
        }

        public async Task HandleSyncNotifyManyDeletesAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;
            if (signalData is null || !signalData.ContainsKey(JsonKeys.SyncDbId) || !signalData.ContainsKey(JsonKeys.NotificationType) || !signalData.ContainsKey(JsonKeys.NbFiles) || !signalData.ContainsKey(JsonKeys.FilesPaths))
            {
                Logger.LogError($"One or more required parameters are missing in signal data: {JsonKeys.SyncDbId}, {JsonKeys.NotificationType}, {JsonKeys.NbFiles}, {JsonKeys.FilesPaths}. Signal data: {signalData}",
                    "ServerCommService: Missing parameters for SYNC_NOTIFY_MANY_DELETES signal");
                return;
            }

            DbId? syncDbID = signalData[JsonKeys.SyncDbId]?.AsValue().GetValue<DbId>();
            TooManyDeletesNotificationType? notificationType = signalData[JsonKeys.NotificationType]?.Deserialize<TooManyDeletesNotificationType>();
            Int32? nbFiles = signalData[JsonKeys.NbFiles]?.AsValue().GetValue<Int32>();
            List<string>? filesPaths = null;
            if (signalData[JsonKeys.FilesPaths]?.AsArray() is { } filesPathsArray)
            {
                filesPaths = new List<string>(filesPathsArray.Count);
                foreach (var node in filesPathsArray)
                {
                    var decoded = Utility.FromBase64String(node!.GetValue<string>());
                    if (!string.IsNullOrEmpty(decoded))
                    {
                        filesPaths.Add(decoded);
                    }
                }
            }
            if (syncDbID is null || notificationType is null || nbFiles is null || filesPaths is null)
            {
                Logger.LogError($"required parameter is null: syncDbID={syncDbID}, notificationType={notificationType}, nbFiles={nbFiles}, filesPaths.Count={filesPaths?.Count}",
                    "ServerCommService: Null parameter for SYNC_NOTIFY_MANY_DELETES signal");
                return;
            }

            await Utility.RunOnUIThread(() =>
            {
                _viewModel.ManyDeletesController.AddOrMergeManyDeletes(new ManyDeletesInfo(
                    syncDbID.Value,
                    notificationType.Value,
                    nbFiles.Value,
                    filesPaths
                ));
            });
        }

        public async Task HandleFileOpeningStatusAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;
            if (signalData is null || !signalData.ContainsKey(JsonKeys.FileOpeningJobId) || !signalData.ContainsKey(JsonKeys.FileOpeningPhase) || !signalData.ContainsKey(JsonKeys.FileOpeningPercent) || !signalData.ContainsKey(JsonKeys.FileOpeningItemName))
            {
                Logger.LogError($"One or more required parameters are missing in signal data: {JsonKeys.FileOpeningJobId}, {JsonKeys.FileOpeningPhase}, {JsonKeys.FileOpeningPercent}, {JsonKeys.FileOpeningItemName}. Signal data: {signalData}",
                    "ServerCommService: Missing parameters for FILE_OPENING_STATUS signal");
                return;
            }

            UInt64? jobId = signalData[JsonKeys.FileOpeningJobId]?.AsValue().GetValue<UInt64>();
            FileOpeningPhase? phase = signalData[JsonKeys.FileOpeningPhase]?.AsValue().Deserialize<FileOpeningPhase>();
            Int32? percent = signalData[JsonKeys.FileOpeningPercent]?.AsValue().GetValue<Int32>();
            string? itemName = Utility.FromBase64String(signalData[JsonKeys.FileOpeningItemName]?.AsValue().GetValue<string>());
            if (jobId is null || phase is null || percent is null || itemName is null)
            {
                Logger.LogError($"required parameter is null: jobId={jobId}, phase={phase}, percent={percent}",
                    "ServerCommService: Null parameter for FILE_OPENING_STATUS signal");
                return;
            }

            // The item path and the download progress in bytes were added later: they are absent from the signals of
            // an older server, in which case the pop-up window simply shows no card path and no downloaded amount.
            string itemPath = "";
            if (signalData.ContainsKey(JsonKeys.FileOpeningItemPath))
            {
                itemPath = Utility.FromBase64String(signalData[JsonKeys.FileOpeningItemPath]?.AsValue().GetValue<string>()) ?? "";
            }

            Int64 receivedBytes = -1;
            if (signalData.ContainsKey(JsonKeys.FileOpeningReceivedBytes))
            {
                receivedBytes = signalData[JsonKeys.FileOpeningReceivedBytes]?.AsValue().GetValue<Int64>() ?? -1;
            }

            Int64 totalBytes = -1;
            if (signalData.ContainsKey(JsonKeys.FileOpeningTotalBytes))
            {
                totalBytes = signalData[JsonKeys.FileOpeningTotalBytes]?.AsValue().GetValue<Int64>() ?? -1;
            }

            // The kDrive web application address of the item was added with the failure window: it is absent from
            // the signals of an older server, and empty while the request has not failed.
            string webUrl = "";
            if (signalData.ContainsKey(JsonKeys.FileOpeningWebUrl))
            {
                webUrl = Utility.FromBase64String(signalData[JsonKeys.FileOpeningWebUrl]?.AsValue().GetValue<string>()) ?? "";
            }

            // The identity of the item (drive database id and remote node id) was added with the download of the item
            // into the download folder of the user: it is absent from the signals of an older server, and from the
            // progress signals.
            long driveDbId = 0;
            if (signalData.ContainsKey(JsonKeys.FileOpeningDriveDbId))
            {
                driveDbId = signalData[JsonKeys.FileOpeningDriveDbId]?.AsValue().GetValue<long>() ?? 0;
            }

            string remoteNodeId = "";
            if (signalData.ContainsKey(JsonKeys.FileOpeningRemoteNodeId))
            {
                remoteNodeId = Utility.FromBase64String(signalData[JsonKeys.FileOpeningRemoteNodeId]?.AsValue().GetValue<string>()) ?? "";
            }

            await Utility.RunOnUIThread(() =>
            {
                _viewModel.FileOpeningController.OnFileOpeningStatus(new FileOpeningStatusUpdate
                {
                    JobId = jobId.Value,
                    Phase = phase.Value,
                    Percent = percent.Value,
                    ItemName = itemName,
                    ItemPath = itemPath,
                    ReceivedBytes = receivedBytes,
                    TotalBytes = totalBytes,
                    WebUrl = webUrl,
                    DriveDbId = driveDbId,
                    RemoteNodeId = remoteNodeId,
                });
            });
        }

        public async Task HandleFileOpeningDownloadStateAsync(object? sender, SignalEventArgs args)
        {
            var signalData = args.SignalData;
            if (signalData is null || !signalData.ContainsKey(JsonKeys.FileOpeningDownloadId) || !signalData.ContainsKey(JsonKeys.FileOpeningDownloadState))
            {
                Logger.LogError($"One or more required parameters are missing in signal data: {JsonKeys.FileOpeningDownloadId}, {JsonKeys.FileOpeningDownloadState}. Signal data: {signalData}",
                    "ServerCommService: Missing parameters for FILE_OPENING_DOWNLOAD_STATE signal");
                return;
            }

            UInt64? downloadId = signalData[JsonKeys.FileOpeningDownloadId]?.AsValue().GetValue<UInt64>();
            FileOpeningDownloadState? state = signalData[JsonKeys.FileOpeningDownloadState]?.AsValue().Deserialize<FileOpeningDownloadState>();
            Int32? percent = signalData[JsonKeys.FileOpeningPercent]?.AsValue().GetValue<Int32>();
            if (downloadId is null || state is null || percent is null)
            {
                Logger.LogError($"required parameter is null: downloadId={downloadId}, state={state}, percent={percent}",
                    "ServerCommService: Null parameter for FILE_OPENING_DOWNLOAD_STATE signal");
                return;
            }

            Int64 receivedBytes = signalData.ContainsKey(JsonKeys.FileOpeningReceivedBytes)
                ? signalData[JsonKeys.FileOpeningReceivedBytes]?.AsValue().GetValue<Int64>() ?? -1 : -1;
            Int64 totalBytes = signalData.ContainsKey(JsonKeys.FileOpeningTotalBytes)
                ? signalData[JsonKeys.FileOpeningTotalBytes]?.AsValue().GetValue<Int64>() ?? -1 : -1;
            string finalPath = signalData.ContainsKey(JsonKeys.FileOpeningFinalPath)
                ? Utility.FromBase64String(signalData[JsonKeys.FileOpeningFinalPath]?.AsValue().GetValue<string>()) ?? "" : "";

            await Utility.RunOnUIThread(() =>
            {
                _viewModel.FileOpeningController.OnFileOpeningDownloadState(new FileOpeningDownloadStateUpdate
                {
                    DownloadId = downloadId.Value,
                    State = state.Value,
                    Percent = percent.Value,
                    ReceivedBytes = receivedBytes,
                    TotalBytes = totalBytes,
                    FinalPath = finalPath,
                });
            });
        }

        public async Task HandleUpdaterShowDialog(object? sender, SignalEventArgs args)
        {
            Logger.LogInfo("Received UPDATER_SHOW_DIALOG signal - showing update window");
            if (Application.Current is App app)
                await Utility.RunOnUIThread(() => app.ShowUpdateWindow());

            _viewModel.Settings.UpdateManager.ShowNotification = true;
        }

        public async Task HandleUtilityShowSynthesis(object? sender, SignalEventArgs args)
        {
            Logger.LogInfo("Received UTILITY_SHOW_SYNTHESIS signal - bringing main window to foreground");
            if (Application.Current is App app)
                await Utility.RunOnUIThread(() => app.CreateWindow(App.CreateWindowOptions.Foreground));
        }

        public async Task HandleUtilityShowSettings(object? sender, SignalEventArgs args)
        {
            Logger.LogInfo("Received UTILITY_SHOW_SETTINGS signal - bringing main window to foreground and navigating to settings");
            if (Application.Current is App app)
            {
                await Utility.RunOnUIThread(() =>
                {
                    app.CreateWindow(App.CreateWindowOptions.Foreground);

                    // Navigate to settings page
                    if (app.CurrentWindow is MainWindow mainWindow)
                    {
                        mainWindow.AppNavView?.Frame?.Navigate(typeof(Pages.Settings.SettingsPage));
                    }
                });
            }
        }

        // Helpers
        private async Task AddOrUpdateUserInModel(UserInfo userInfo)
        {
            await Utility.RunOnUIThread(() =>
            {
                if (!userInfo.DbId.HasValue)
                {
                    Logger.LogError("userInfo.DbId is null.");
                    return;
                }
                DbId dbId = userInfo.DbId.Value;

                User? user = _viewModel.Users.FirstOrDefault(u => u?.DbId == dbId, null);
                if (user is not null)
                {
                    Logger.LogExtended($"User with DbId {dbId} already exists in the application, updating...");
                    ConversionHelper.CopyToUser(userInfo, user);
                    Logger.LogInfo($"User with DbId {dbId} updated.");
                }
                else
                {
                    User newUser = new User(dbId);
                    ConversionHelper.CopyToUser(userInfo, newUser);

                    _viewModel.Users.Add(newUser);

                    Logger.LogInfo($"New user added with DbId {newUser.DbId}.");
                }
            });
        }

        private async Task AddOrUpdateAccountInModel(AccountInfo accountInfo)
        {
            await AutoRetry(async Task<bool> () =>
            {
                return await Utility.RunOnUIThread(Task<bool> () =>
                {
                    foreach (var user in _viewModel.Users)
                    {
                        var account = user.Accounts.FirstOrDefault(a => a.DbId == accountInfo.DbId);
                        if (account == null)
                        {
                            continue;
                        }
                        ConversionHelper.CopyToAccount(accountInfo, account);
                        Logger.LogInfo($"Account with DbId {accountInfo.DbId} updated.");
                        return Task.FromResult(true);
                    }

                    // Account not found, add it to the correct user
                    DbId? userDbId = accountInfo.UserDbId;
                    var parentUser = _viewModel.Users.FirstOrDefault(u => u.DbId == userDbId);
                    if (parentUser == null)
                    {
                        // This might happen due to asynchronous signal processing
                        Logger.LogError($"Parent user with DbId {userDbId} not found for account DbId {accountInfo.DbId}.",
                            "ServerCommService: Parent user not found for account");
                        return Task.FromResult(false);
                    }

                    var newAccount = new Account(accountInfo.DbId ?? throw new InvalidOperationException("DbId should not be null here."), parentUser);
                    ConversionHelper.CopyToAccount(accountInfo, newAccount);
                    parentUser.Accounts.Add(newAccount);
                    Logger.LogInfo($"New account added to user with DbId {userDbId}.");
                    return Task.FromResult(true);
                });
            });

        }

        private async Task AddOrUpdateDriveInModel(DriveInfo driveInfo)
        {
            await AutoRetry(async Task<bool> () =>
            {
                return await Utility.RunOnUIThread(Task<bool> () =>
                {
                    foreach (var user in _viewModel.Users)
                    {

                        var drive = user.Drives.FirstOrDefault(d => d?.DbId == driveInfo.DbId, null);
                        if (drive == null)
                        {
                            continue;
                        }
                        ConversionHelper.CopyToDrive(driveInfo, drive);
                        Logger.LogInfo($"Drive with DbId {driveInfo.DbId} updated.");
                        return Task.FromResult(true);
                    }
                    // Drive not found, add it to the correct account
                    DbId? accountDbId = driveInfo.AccountDbId; // Assuming DriveInfo has an AccountDbId property
                    Account? parentAccount = null;
                    foreach (var user in _viewModel.Users)
                    {
                        parentAccount = user.Accounts.FirstOrDefault(a => a.DbId == accountDbId);
                        if (parentAccount != null)
                            break;
                    }
                    if (parentAccount == null)
                    {
                        // This might happen due to asynchronous signal processing
                        Logger.LogError($"Parent account with DbId {accountDbId} not found for drive DbId {driveInfo.DbId}.",
                            "ServerCommService: Parent account not found for drive");
                        return Task.FromResult(false);
                    }

                    Drive newDrive = new Drive(driveInfo.DbId ?? throw new InvalidOperationException("DbId should not be null here."), parentAccount);
                    ConversionHelper.CopyToDrive(driveInfo, newDrive);
                    parentAccount.Drives.Add(newDrive);


                    Logger.LogInfo($"New drive added to account with DbId {accountDbId}.");
                    return Task.FromResult(true);
                });
            });
        }

        private async Task AddOrUpdateSyncInModel(SyncInfo syncInfo)
        {
            await AutoRetry(async Task<bool> () =>
            {
                return await Utility.RunOnUIThread(Task<bool> () =>
                {
                    List<Drive> allDrives = [];
                    foreach (var user in _viewModel.Users)
                    {
                        allDrives.AddRange(user.Drives);
                    }

                    foreach (var drive in allDrives)
                    {
                        var sync = drive.Syncs.FirstOrDefault(s => s?.DbId == syncInfo.DbId, null);
                        if (sync == null)
                        {
                            continue;
                        }
                        ConversionHelper.CopyToSync(syncInfo, sync);
                        Logger.LogInfo($"Sync with DbId {syncInfo.DbId} updated.");
                        return Task.FromResult(true);
                    }

                    // Sync not found, add it to the correct drive
                    DbId? driveDbId = syncInfo.DriveDbId; // Assuming SyncInfo has a DriveDbId property
                    var parentDrive = allDrives.FirstOrDefault(d => d.DbId == driveDbId);
                    if (parentDrive == null)
                    {
                        // This might happen due to asynchronous signal processing
                        Logger.LogError($"Parent drive with DbId {driveDbId} not found for sync DbId {syncInfo.DbId}.",
                            "ServerCommService: Parent drive not found for sync");
                        return Task.FromResult(false);
                    }

                    Sync newSync = new Sync(syncInfo.DbId ?? throw new InvalidOperationException("DbId should not be null here."), parentDrive);
                    ConversionHelper.CopyToSync(syncInfo, newSync);
                    parentDrive.Syncs.Add(newSync);

                    Logger.LogInfo($"New sync added to drive with DbId {driveDbId}.");
                    return Task.FromResult(true);
                });
            });
        }

        private async Task AutoRetry(Func<Task<bool>> action, int maxRetries = 3, int delayMilliseconds = 1000, [CallerMemberName] string callerName = "?")
        {
            int attempt = 0;
            while (attempt < maxRetries)
            {
                if (await action())
                {
                    return;
                }

                attempt++;
                if (attempt < maxRetries)
                {
                    await Task.Delay(delayMilliseconds);
                    Logger.LogInfo($"AutoRetry: Attempt {attempt} failed for action in {callerName}, retrying after {delayMilliseconds}ms...");
                }
            }
            Logger.LogError($"AutoRetry: Failed to complete action in {callerName} after {maxRetries} attempts separated by {delayMilliseconds}ms.",
                "ServerCommService: Retry attempts exhausted");
        }
    }
}


