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
    public class ProxyConfig : UISafeObservableObject
    {
        public bool ManualConfigurationRequired
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public ProxyType Type
        {
            get => field;
            set
            {
                SetPropertyInUIThread(ref field, value);
                UpdateManualConfigurationRequired();
            }
        } = ProxyType.None;

        public string HostName
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public int Port
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public bool NeedsAuth
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public string User
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public string Pwd
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        private void UpdateManualConfigurationRequired()
        {
            ManualConfigurationRequired = Type == ProxyType.HTTP;
        }

        internal ProxyConfig Clone()
        {
            return new ProxyConfig
            {
                Type = this.Type,
                HostName = this.HostName,
                Port = this.Port,
                NeedsAuth = this.NeedsAuth,
                User = this.User,
                Pwd = this.Pwd
            };
        }
    }
}
