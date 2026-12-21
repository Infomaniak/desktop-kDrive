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

using Infomaniak.kDrive.ServerCommunication.CommStruct;
using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.Types;
using Microsoft.Extensions.DependencyInjection;
using System;
using System.Threading;
using System.Threading.Tasks;
using Windows.System;

namespace Infomaniak.kDrive.ViewModels
{
    public class Error : UISafeObservableObject
    {
        // UI properties
        public string NodeTypeTranslationKey => NodeType switch
        {
            NodeType.File => "labelFileLowerCase",
            NodeType.Directory => "labelFolderLowerCase",
            _ => "labelFileLowerCase"
        };

        public Error(Sync sync)
        {
            Sync = sync;
        }

        public Error(Sync sync, ErrorInfo errorInfo)
        {
            DbId = errorInfo.DbId ?? DbId;
            Timestamp = errorInfo.Time ?? Timestamp;
            ErrorLevel = errorInfo.Level ?? ErrorLevel;
            ExitCode = errorInfo.ExitCode ?? ExitCode;
            ExitCause = errorInfo.ExitCause ?? ExitCause;
            NodeType = errorInfo.NodeType ?? NodeType;
            Path = errorInfo.Path ?? Path;
            DestinationPath = errorInfo.DestinationPath ?? DestinationPath;
            LocalNodeId = errorInfo.LocalNodeId ?? LocalNodeId;
            RemoteNodeId = errorInfo.RemoteNodeId ?? RemoteNodeId;
            ConflictType = errorInfo.ConflictType ?? ConflictType;
            InconsistencyType = errorInfo.InconsistencyType ?? InconsistencyType;
            CancelType = errorInfo.CancelType ?? CancelType;
            AutoResolved = errorInfo.AutoResolved ?? AutoResolved;
            Sync = sync;
        }
        public Error(ErrorInfo errorInfo)
        {
            DbId = errorInfo.DbId ?? DbId;
            Timestamp = errorInfo.Time ?? Timestamp;
            ErrorLevel = errorInfo.Level ?? ErrorLevel;
            ExitCode = errorInfo.ExitCode ?? ExitCode;
            ExitCause = errorInfo.ExitCause ?? ExitCause;
            NodeType = errorInfo.NodeType ?? NodeType;
            Path = errorInfo.Path ?? Path;
            DestinationPath = errorInfo.DestinationPath ?? DestinationPath;
            LocalNodeId = errorInfo.LocalNodeId ?? LocalNodeId;
            RemoteNodeId = errorInfo.RemoteNodeId ?? RemoteNodeId;
            ConflictType = errorInfo.ConflictType ?? ConflictType;
            InconsistencyType = errorInfo.InconsistencyType ?? InconsistencyType;
            CancelType = errorInfo.CancelType ?? CancelType;
            AutoResolved = errorInfo.AutoResolved ?? AutoResolved;
        }

        public override string ToString()
        {
            return $"Error: DbId={DbId}, Timestamp={Timestamp}, ErrorLevel={ErrorLevel}, ExitCode={ExitCode}, ExitCause={ExitCause}, NodeType={NodeType}, Path={Path}, DestinationPath={DestinationPath}, LocalNodeId={LocalNodeId}, RemoteNodeId={RemoteNodeId}, ConflictType={ConflictType}, InconsistencyType={InconsistencyType}, CancelType={CancelType}, AutoResolved={AutoResolved}";
        }

        public DbId DbId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = -1;

        public DateTime Timestamp
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = DateTime.MinValue;

        public ErrorLevel ErrorLevel
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = ErrorLevel.Unknown;

        public Sync? Sync
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        }

        public ExitCode ExitCode
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = ExitCode.Unknown;

        public ExitCause ExitCause
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = ExitCause.Unknown;

        public NodeType NodeType
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = NodeType.Unknown;

        public string Path
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value.Replace('\\', '/'));
        } = String.Empty;

        public string DestinationPath
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value.Replace('\\', '/'));
        } = String.Empty;

        public NodeId LocalNodeId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = String.Empty;

        public NodeId RemoteNodeId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = String.Empty;

        public ConflictType ConflictType
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = ConflictType.None;

        public InconsistencyType InconsistencyType
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = InconsistencyType.None;

        public CancelType CancelType
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = CancelType.None;

        public bool AutoResolved
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public async Task<NodeConflictInfo?> GetConflictNodeVersionInfo(ReplicaSide side, CancellationToken cancellationToken)
        {
            if (Sync is null) return null;
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            var path = side == ReplicaSide.Local ? DestinationPath : Path;
            return await commService.GetNodeConflictInfo(Sync.DbId, path, side, cancellationToken);
        }

        public bool IsConflictUserResolvable()
        {
            return ErrorLevel == ErrorLevel.Node && IsConflictUserResolvable(ConflictType);
        }

        public static bool IsConflictUserResolvable(ConflictType conflictType)
        {
            return conflictType == ConflictType.CreateCreate || conflictType == ConflictType.EditEdit;
        }

        public async Task<bool> OpenItemInWebViewAsync()
        {
            if (string.IsNullOrEmpty(RemoteNodeId))
            {
                Logger.LogError("Error RemoteNodeId is null or empty. Cannot navigate to node.");
                return false;
            }

            try
            {
                if (Sync is null)
                {
                    Logger.LogError("Sync is null");
                    return false;
                }

                var uriStore = App.ServiceProvider.GetRequiredService<IUriStore>();
                if (!await uriStore.OpenInBrowserAsync(uriStore.WebAppItemUrl(Sync.Drive.DriveId, RemoteNodeId)))
                {
                    Logger.LogWarning("Failed to open WebAppItemUrl in browser");
                    return false;

                }
            }
            catch (Exception ex)
            {
                Logger.LogError($"Failed to launch URI for node with RemoteNodeId: {RemoteNodeId}. Exception: {ex.Message}",
                    "Error: Failed to launch node URI");
                return false;
            }
            return true;
        }
    }
}