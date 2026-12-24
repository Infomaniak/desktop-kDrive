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
using Infomaniak.kDrive.Converters;
using Infomaniak.kDrive.ServerCommunication.CommStruct;
using Infomaniak.kDrive.Types;
using System;

namespace Infomaniak.kDrive.ViewModels
{

    public class SyncFileItem : UISafeObservableObject
    {
        // SyncFileItem properties
        public Sync Sync { get; }

        public SyncFileItem(Sync sync)
        {
            Sync = sync;
        }

        public SyncFileItem(Sync sync, SyncFileItemInfo info)
        {
            Sync = sync;
            Type = info.Type ?? NodeType.File;
            Path = info.Path ?? string.Empty;
            NewPath = info.NewPath ?? string.Empty;
            LocalNodeId = info.LocalNodeId ?? string.Empty;
            RemoteNodeId = info.RemoteNodeId ?? string.Empty;
            Direction = info.Direction ?? SyncDirection.Unknown;
            Instruction = info.Instruction ?? SyncFileInstruction.None;
            Status = info.Status ?? SyncFileStatus.Unknown;
            Conflict = info.Conflict ?? ConflictType.None;
            Inconsistency = info.Inconsistency ?? InconsistencyType.None;
            CancelType = info.CancelType ?? CancelType.None;
            Size = info.Size ?? 0;
            Error = info.Error ?? string.Empty;
            ProgressPercent = info.Progress ?? 0;
            OperationId = info.OperationId ?? 0;
        }

        public NodeType Type
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = NodeType.Unknown;

        public string Path
        {
            get => field;
            set
            {
                SetPropertyInUIThread(ref field, value);
                LocalPath = System.IO.Path.Combine(Sync.LocalPath, field.TrimStart(System.IO.Path.DirectorySeparatorChar));
                ParentFolderPath = System.IO.Path.GetDirectoryName(LocalPath) ?? "";

                StringPathToFileNameConverter converter = new StringPathToFileNameConverter();
                var result = converter.Convert(ParentFolderPath, typeof(string), "", "") as string;
                ParentFolderName = result ?? "";
            }
        } = string.Empty;

        public string LocalPath
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public string NewPath
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public string LocalNodeId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;
        public string RemoteNodeId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public SyncDirection Direction
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = SyncDirection.Unknown;

        public SyncFileInstruction Instruction
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = SyncFileInstruction.None;

        public bool IsDeletion
        {
            get => Instruction == SyncFileInstruction.Remove;
        }

        public SyncFileStatus Status
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = SyncFileStatus.Unknown;

        public int ProgressPercent
        {
            get => field;
            set
            {
                if (SetPropertyInUIThread(ref field, value))
                    OnPropertyChanged(nameof(HasIndeterminateProgress));
            }
        }

        public bool HasIndeterminateProgress => ProgressPercent <= 0;

        public ConflictType Conflict
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = ConflictType.None;

        public InconsistencyType Inconsistency
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = InconsistencyType.None;
        public CancelType CancelType
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = CancelType.None;
        public string Error
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public Int64 Size
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public DateTime Timestamp
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = DateTime.Now;

        public Int64 OperationId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        // Calculated properties
        public string ParentFolderPath
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public string ParentFolderName
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public string RelevantFilePath
        {
            get => String.IsNullOrEmpty(NewPath) ? Path : NewPath;
        }

        public string RelevantParentFolderPath
        {
            get => System.IO.Path.Combine(Sync.LocalPath, System.IO.Path.GetDirectoryName(RelevantFilePath) ?? "");
        }

        public string SyncFileItemToInstructionText(SyncFileInstruction instruction, SyncFileStatus status, DateTime timeStamp)
        {
            if (status == SyncFileStatus.Syncing)
            {
                return Localizer.Instance.GetString("labelSynchronisation");
            }

            switch (instruction)
            {
                case SyncFileInstruction.Get:
                    return Localizer.Instance.GetString1s("activityInstructionGetWithTimeLabel", Utilities.Time.DateTimeElapsedToString(timeStamp, Utilities.DateTimeToStringMode.ElapsedAgo));
                case SyncFileInstruction.Put:
                    return Localizer.Instance.GetString1s("activityInstructionPutWithTimeLabel", Utilities.Time.DateTimeElapsedToString(timeStamp, Utilities.DateTimeToStringMode.ElapsedAgo));
                case SyncFileInstruction.Move:
                    if (System.IO.Path.GetDirectoryName(Path) != System.IO.Path.GetDirectoryName(NewPath))
                        return Localizer.Instance.GetString1s("activityInstructionMoveWithTimeLabel", Utilities.Time.DateTimeElapsedToString(timeStamp, Utilities.DateTimeToStringMode.ElapsedAgo));
                    else
                        return Localizer.Instance.GetString1s("activityInstructionRenameWithTimeLabel", Utilities.Time.DateTimeElapsedToString(timeStamp, Utilities.DateTimeToStringMode.ElapsedAgo));

                case SyncFileInstruction.Remove:
                    return Localizer.Instance.GetString1s("activityInstructionRemoveWithTimeLabel", Utilities.Time.DateTimeElapsedToString(timeStamp, Utilities.DateTimeToStringMode.ElapsedAgo));
                case SyncFileInstruction.Update:
                case SyncFileInstruction.UpdateMetadata:
                    return Localizer.Instance.GetString1s("activityInstructionUpdateWithTimeLabel", Utilities.Time.DateTimeElapsedToString(timeStamp, Utilities.DateTimeToStringMode.ElapsedAgo));
                default:
                    return Localizer.Instance.GetString1s("activityInstructionUpdateWithTimeLabel", Utilities.Time.DateTimeElapsedToString(timeStamp, Utilities.DateTimeToStringMode.ElapsedAgo));
            }
        }

    }
}
