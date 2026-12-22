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

using System.Collections.ObjectModel;

namespace Infomaniak.kDrive.ViewModels
{
    public class Account : UISafeObservableObject
    {
        public Account(DbId dbId, User user)
        {
            DbId = dbId;
            User = user;
        }

        public DbId DbId
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public User User
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }
        public ObservableCollection<Drive> Drives
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = new ObservableCollection<Drive>();

        public string Name
        {
            get => string.IsNullOrEmpty(field) ? $"Account {DbId}" : field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public AccountId Id
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }
    }
}