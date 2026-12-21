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
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices.WindowsRuntime;
using System.Threading;
using System.Threading.Tasks;
using Windows.Storage.Streams;

namespace Infomaniak.kDrive.ViewModels
{
    public class User : UISafeObservableObject, IDisposable
    {
        private readonly AppModel _appModel = App.ServiceProvider.GetRequiredService<AppModel>();
        private Task<bool>? _refreshAvailableDrivesTask;
        private readonly IDisposable _allDriveSubscribtion;
        public User(DbId dbId)
        {
            DbId = dbId;
            // Listen to changes in the accounts collection to update the drives collection
            _allDriveSubscribtion = Accounts.ToObservableChangeSet()
                     .TransformMany(a => a.Drives)
                     .Bind(out var allDrives)
                     .Subscribe();
            Drives = allDrives;
            Drives.AsObservableChangeSet().Subscribe(_ => MergeDrives());
        }

        public void Dispose()
        {
            _allDriveSubscribtion.Dispose();
        }

        public AppModel AppModel => _appModel;

        public DbId DbId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = -1;

        public UserId UserId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = -1;

        public string Name
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = String.Empty;

        public string FirstName
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = String.Empty;
        public string Email
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = String.Empty;

        public byte[]? Avatar
        {
            get => field;
            set
            {
                if (SetPropertyInUIThread(ref field, value))
                    OnPropertyChangedInUIThread(nameof(GetAvatarImageSource));
            }
        }

        public bool IsConnected
        {
            get => field;
            set
            {
                if (SetPropertyInUIThread(ref field, value))
                    foreach (var drive in Drives)
                        drive.RefreshSyncsErrorState();
            }
        }

        public bool IsStaff
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public ObservableCollection<Account> Accounts
        {
            get => field;
        } = [];

        public ObservableCollection<DriveAvailable> DrivesAvailable
        {
            get => field;
        } = [];

        public bool DriveRefreshInProgress
        {
            get => field;
            private set => SetPropertyInUIThread(ref field, value);
        }

        public ReadOnlyObservableCollection<Drive> Drives
        {
            get;
        }

        // Combined collection of all drives (configured in db and available)
        public ObservableCollection<IDrive> AllDrives { get; } = [];

        public ImageSource? GetAvatarImageSource(int size)
        {
            return ByteArrayToImageSource(Avatar, size);
        }

        public static ImageSource? ByteArrayToImageSource(byte[]? imageData, int decodePixelWidth)
        {
            if (imageData == null || imageData.Length == 0)
                return null;

            using var stream = new InMemoryRandomAccessStream();
            var writeStream = stream.AsStreamForWrite();
            writeStream.Write(imageData, 0, imageData.Length);
            writeStream.Flush();

            stream.Seek(0);

            var bitmap = new BitmapImage();
            if (decodePixelWidth > 0)
            {
                bitmap.DecodePixelType = DecodePixelType.Physical;
                double rasterization = (App.Current as App)?.CurrentWindow?.Content?.XamlRoot?.RasterizationScale ?? 1.0;
                bitmap.DecodePixelWidth = (int)(decodePixelWidth * rasterization);
            }
            bitmap.SetSource(stream);
            return bitmap;
        }

        public async Task<bool> RefreshAvailableDrives(CancellationToken cancellationToken)
        {
            if (_refreshAvailableDrivesTask is not null && !_refreshAvailableDrivesTask.IsCompleted)
            {
                Logger.LogInfo($"Drive refresh already in progress for user {Name} ({DbId}), awaiting existing task.");
                return await _refreshAvailableDrivesTask;
            }

            _refreshAvailableDrivesTask = RefreshAvailableDrivesInternal(cancellationToken);
            return await _refreshAvailableDrivesTask;
        }

        private async Task<bool> RefreshAvailableDrivesInternal(CancellationToken cancellationToken)
        {
            DriveRefreshInProgress = true;
            bool result = await App.ServiceProvider.GetRequiredService<IServerCommService>().RefreshUserDrivesAvailable(this.DbId, cancellationToken);
            if (!result)
            {
                Logger.LogWarning($"Failed to refresh available drives for user {Name} ({DbId}), clearing available drives.",
                    "User: Failed to refresh available drives");
                DrivesAvailable.Clear();
            }
            MergeDrives();
            DriveRefreshInProgress = false;
            return result;
        }

        /* Merges the Drives and DrivesAvailable collections into the AllDrives collection,
         * ensuring no duplicates based on DriveId.
         * If a drive id exists in Drives and DrivesAvailable, the one from Drives is kept.
         */
        private void MergeDrives()
        {
            List<IDrive> drives = [.. Drives];

            foreach (var drive in DrivesAvailable)
                if (drives.FirstOrDefault(d => d.DriveId == drive.DriveId) is null)
                    drives.Add(drive);

            for (int i = AllDrives.Count - 1; i >= 0; i--)
            {
                var drive = AllDrives[i];
                if (drives.FirstOrDefault(d => d == drive) is null)
                    AllDrives.RemoveAt(i);
            }

            foreach (var drive in drives)
                if (AllDrives.FirstOrDefault(d => d == drive) is null)
                    AllDrives.Add(drive);

            var orderedDrives = AllDrives.OrderBy(d => d is Drive ? 0 : 1).ThenBy(d => d.Name).ToList();
            for (int i = 0; i < orderedDrives.Count; i++)
            {
                var drive = orderedDrives[i];
                var currentIndex = AllDrives.IndexOf(drive);
                if (currentIndex != i)
                    AllDrives.Move(currentIndex, i);
            }
        }
    }
}
