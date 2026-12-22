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
using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.Types;
using Microsoft.Extensions.DependencyInjection;
using System;
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.Drawing;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive.ViewModels
{
    public class Drive : UISafeObservableObject, IDrive
    {
        public DbId UserDbId { get => Account.User.DbId; }

        public DbId DbId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = -1;

        public DriveId DriveId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = -1;

        public AccountId AccountId
        {
            get => Account.Id;
        }

        public string AccountName
        {
            get => Account.Name;
        }

        public string Name
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public Color Color
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = Color.Blue;

        public bool IsAdmin
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public System.Int64 Size
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public System.Int64 UsedSize
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public bool PackIsFree
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }
        public string PackName
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public string PackDisplayName
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public UInt64 PackId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public KSuiteId KSuiteId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public UpsellTarget PackUpsellTarget
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = UpsellTarget.Unknown;

        public bool IsAsleep
        {
            get => field;
            set { if (SetPropertyInUIThread(ref field, value)) RefreshSyncsErrorState(); }
        }

        public bool IsNotRenew
        {
            get => field;
            set { if (SetPropertyInUIThread(ref field, value)) RefreshSyncsErrorState(); }
        }

        public bool IsWakingUp
        {
            get => field;
            set { if (SetPropertyInUIThread(ref field, value)) RefreshSyncsErrorState(); }
        }

        public bool IsInMaintenance
        {
            get => field;
            set { if (SetPropertyInUIThread(ref field, value)) RefreshSyncsErrorState(); }
        }

        public ObservableCollection<Sync> Syncs
        {
            get => field;
        } = [];

        public Sync? MainSync
        {
            get => field;
            set
            {
                SetPropertyInUIThread(ref field, value);
                IsConfigured = value is not null;
            }
        }

        public bool IsConfigured
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public ObservableCollection<Sync> AdvancedSyncs
        {
            get => field;
        } = [];

        public bool DisplayRemoteSpaceWarning
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public Account Account
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public Drive(DbId dbId, Account account)
        {
            DbId = dbId;
            Account = account;
            Syncs.CollectionChanged += Syncs_CollectionChanged;

        }

        public Uri GetWebUri() => App.ServiceProvider.GetRequiredService<IUriStore>().WebAppHomeUrl(DriveId);

        public Uri GetWebTrashUri() => App.ServiceProvider.GetRequiredService<IUriStore>().WebAppTrashUrl(DriveId);

        public Uri GetWebFavoritesUri() => App.ServiceProvider.GetRequiredService<IUriStore>().WebAppFavoritesUrl(DriveId);

        public Uri GetWebSharedUri() => App.ServiceProvider.GetRequiredService<IUriStore>().WebAppSharedUrl(DriveId);


        private void Syncs_CollectionChanged(object? sender, NotifyCollectionChangedEventArgs e)
        {
            RefreshAdvancedSyncsMap();
        }
        private void RefreshAdvancedSyncsMap()
        {
            MainSync = Syncs.FirstOrDefault(s => s.RemotePath == "/" || s.RemotePath == "");

            var advancedSyncs = Syncs.Where(s => s != MainSync);
            foreach (int i in Enumerable.Range(0, AdvancedSyncs.Count).Reverse())
            {
                Sync? sync = AdvancedSyncs[i];
                if (!advancedSyncs.Contains(sync))
                    AdvancedSyncs.Remove(sync);
            }

            foreach (var sync in advancedSyncs)
                if (!AdvancedSyncs.Contains(sync))
                    AdvancedSyncs.Add(sync);
        }

        public void RefreshSyncsErrorState()
        {
            foreach (var sync in Syncs)
                _ = sync.RefreshErrorState();
        }

        public async Task<bool> RemoveSync(Sync sync, CancellationToken cancellationToken)
        {
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            return await commService.RemoveSync(sync.DbId, cancellationToken);
        }
    }
}