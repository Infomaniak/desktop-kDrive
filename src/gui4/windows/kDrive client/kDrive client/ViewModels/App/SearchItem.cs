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
using Infomaniak.kDrive.Types;
using System;

namespace Infomaniak.kDrive.ViewModels
{
    public class SearchItem : UISafeObservableObject
    {
        public SearchItem(NodeId nodeId, string name, NodeType type, string path, string displayPath, DateTime modifiedTime, Int64 size, bool isAvailableLocally)
        {
            // Run the property assignments on the UI thread to avoid back and forth between threads when creating a new SearchItem from a background thread.
            Utility.RunOnUIThread(() =>
            {
                NodeId = nodeId;
                Name = name;
                Type = type;
                Path = path;
                DisplayPath = displayPath;
                ModifiedTime = modifiedTime;
                Size = size;
                IsAvailableLocally = isAvailableLocally;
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

        public NodeType Type
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = NodeType.Unknown;

        public string? Path
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public string? DisplayPath
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public DateTime? ModifiedTime
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public Int64? Size
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public bool IsAvailableLocally
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }
    }
}
