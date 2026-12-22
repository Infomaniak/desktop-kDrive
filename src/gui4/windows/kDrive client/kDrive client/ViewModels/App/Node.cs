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
using Microsoft.Extensions.DependencyInjection;
using System;
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive.ViewModels
{
    public class Node : UISafeObservableObject
    {
        public Node(NodeId nodeId, string name, Int64 size, NodeId parentNodeId, string path, DbId userDbId, DriveId driveId, bool accessDenied)
        {
            // Run the property assignments on the UI thread to avoid back and forth between threads when creating a new Node from a background thread.
            Utility.RunOnUIThread(() =>
            {
                NodeId = nodeId;
                Name = name;
                Size = size;
                ParentNodeId = parentNodeId;
                Path = path;
                UserDbId = userDbId;
                DriveId = driveId;
                AccessDenied = accessDenied;
            });
        }

        public NodeId NodeId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = NodeId.Empty;

        public string Name
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public Int64 Size
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public NodeId ParentNodeId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = NodeId.Empty;

        public string Path
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value.Replace('\\', '/'));
        } = string.Empty;

        public bool IsLoadingSize
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public DbId UserDbId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = -1;

        public DriveId DriveId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = -1;

        public bool AccessDenied
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public async Task LoadSize(CancellationToken cancellationToken)
        {
            if (UserDbId == -1 || DriveId == -1 || string.IsNullOrEmpty(NodeId))
            {
                Logger.LogError("Cannot load node size: UserDbId, DriveId or NodeId is not set.");
                return;
            }
            if (IsLoadingSize || AccessDenied)
            {
                return;
            }
            IsLoadingSize = true;
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            var res = await commService.GetFolderSize(UserDbId, DriveId, NodeId, cancellationToken);
            if (res is null)
                Logger.LogWarning($"Failed to fetch size for NodeId: {NodeId} ",
                    "Node: Failed to fetch node size");

            Size = res ?? -1;
            IsLoadingSize = false;
        }
    }
}