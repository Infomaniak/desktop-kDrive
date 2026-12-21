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
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive.ViewModels
{
    public class UpdateManager : UISafeObservableObject
    {
        public bool UpdateEnabled
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = false;

        public bool AutoUpdateEnabled
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = false;

        public DistributionChannel CurrentChannel
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = DistributionChannel.Prod;

        public AppVersion? AvailableUpdate
        {
            get => field;
            set
            {
                SetPropertyInUIThread(ref field, value);
            }
        }

        public bool FetchingUpdate
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public bool ShowNotification
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public static async Task<bool> StartUpdate()
        {
            return await App.ServiceProvider.GetRequiredService<IServerCommService>().StartUpdate(CancellationToken.None);
        }

        public async Task<bool> SkipVersion()
        {
            bool res = await App.ServiceProvider.GetRequiredService<IServerCommService>().SkipVersion(CancellationToken.None);
            if (res)
                ShowNotification = false;
            return res;
        }

        public async Task<bool> ChangeChannel(DistributionChannel newChannel)
        {
            var previousChannel = CurrentChannel;
            CurrentChannel = newChannel;

            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                CurrentChannel = previousChannel;
                return false;
            }
            AvailableUpdate = null;
            ShowNotification = false;
            return true;
        }

        public async Task<bool> ChangeAutoUpdate(bool activated)
        {
            AutoUpdateEnabled = activated;
            if (!await App.ServiceProvider.GetRequiredService<IServerCommService>().SaveSettings(CancellationToken.None))
            {
                AutoUpdateEnabled = !activated;
                return false;
            }
            return true;
        }
    }
}
