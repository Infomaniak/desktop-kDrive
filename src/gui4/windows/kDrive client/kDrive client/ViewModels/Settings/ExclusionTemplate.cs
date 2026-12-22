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
namespace Infomaniak.kDrive.ViewModels
{
    public class ExclusionTemplate : UISafeObservableObject
    {
        public ExclusionTemplate(string template, bool warning = true, bool isDefault = false)
        {
            // Run the property assignments on the UI thread to avoid back and forth between threads when creating a new ExclusionTemplate from a background thread.
            Utility.RunOnUIThread(() =>
            {
                Template = template;
                Warning = warning;
                Default = isDefault;
                IsSelected = false;
            });
        }

        public bool Warning
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }


        // True if the template is a default one, false if it's user-defined
        public bool Default
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }

        public string Template
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        } = string.Empty;

        public bool IsSelected
        {
            get => field;
            set => SetPropertyInUIThread(ref field, value);
        }
    }
}
