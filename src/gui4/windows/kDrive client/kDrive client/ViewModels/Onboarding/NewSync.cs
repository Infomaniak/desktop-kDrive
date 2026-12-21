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

using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.Types;
using Microsoft.Extensions.DependencyInjection;
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive.ViewModels
{
    public class NewSync : UISafeObservableObject, ISync
    {
        public NewSync(IDrive drive)
        {
            Drive = drive;
        }

        public NewSync(NewSync other)
        {
            DefaultPath = other.DefaultPath;
            LocalPath = other.LocalPath;
            RemotePath = other.RemotePath;
            RemoteNodeId = other.RemoteNodeId;
            SyncType = other.SyncType;
            SupportsLiteSync = other.SupportsLiteSync;
            Drive = other.Drive;
            ExcludedNodeIds = new ObservableCollection<NodeId>(other.ExcludedNodeIds);
        }

        public string DefaultPath
        {
            get => field;
            init => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public string LocalPath
        {
            get => field;
            set
            {
                SetPropertyInUIThread(ref field, value);
                IsDefaultLocalPath = field == DefaultPath;
            }
        } = string.Empty;

        public bool IsDefaultLocalPath
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        }

        public string RemotePath
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public NodeId RemoteNodeId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public IDrive Drive
        {
            get => field;
            init => SetPropertyInUIThread(ref field, value);
        }

        public SyncType SyncType
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = SyncType.Unknown;

        public bool SupportsLiteSync
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public ObservableCollection<NodeId> ExcludedNodeIds
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = [];

        public async Task SelectBestVfsMode()
        {
            var commServices = App.ServiceProvider.GetRequiredService<IServerCommService>();
            bool? canSupportOnlineMode = await commServices.CanPathSupportLiteSync(LocalPath, CancellationToken.None);
            if (canSupportOnlineMode is null)
                Logger.LogError($"Could not determine if the path '{LocalPath}' supports online mode. Defaulting to offline sync.",
                    "NewSync: Failed to determine online mode support");

            SupportsLiteSync = canSupportOnlineMode ?? false;
            SyncType = SupportsLiteSync ? SyncType.Online : SyncType.Offline;
        }

        public Task<List<NodeId>?> GetExcludedNodeIds() => Task.FromResult<List<NodeId>?>(new List<NodeId>(ExcludedNodeIds));

    }
}
