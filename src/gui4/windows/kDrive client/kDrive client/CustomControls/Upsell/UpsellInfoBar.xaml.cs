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
using Infomaniak.kDrive.ViewModels;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using System;
using System.ComponentModel;

namespace Infomaniak.kDrive.CustomControls.Upsell
{
    public sealed partial class UpsellInfoBar : UserControl
    {
        public static readonly DependencyProperty DriveProperty =
            DependencyProperty.Register(
                nameof(Drive),
                typeof(Drive),
                typeof(UpsellInfoBar),
                new PropertyMetadata(null, OnDriveChanged));

        public Drive? Drive
        {
            get => (Drive?)GetValue(DriveProperty);
            set => SetValue(DriveProperty, value);
        }

        public UpsellInfoBarViewModel ViewModel { get; } = new();

        public UpsellInfoBar()
        {
            InitializeComponent();

            Loaded += OnLoaded;
            Unloaded += OnUnloaded;
        }

        private void OnLoaded(object sender, RoutedEventArgs e)
        {
            ViewModel.Drive = Drive;
        }

        private void OnUnloaded(object sender, RoutedEventArgs e)
        {
            ViewModel.Drive = null;
        }

        private static void OnDriveChanged(
            DependencyObject sender,
            DependencyPropertyChangedEventArgs args)
        {
            if (sender is UpsellInfoBar control && control.IsLoaded)
                control.ViewModel.Drive = (Drive?)args.NewValue;
        }
    }

    public class UpsellInfoBarViewModel : UISafeObservableObject
    {
        private Drive? _drive;

        public Drive? Drive
        {
            get => _drive;
            set
            {
                if (ReferenceEquals(_drive, value))
                    return;

                if (_drive is not null)
                    _drive.PropertyChanged -= OnDrivePropertyChanged;

                SetPropertyInUIThread(ref _drive, value);

                if (_drive is not null)
                    _drive.PropertyChanged += OnDrivePropertyChanged;

                NotifyUpsellPropertiesChanged();
            }
        }

        public bool CanShowUpsell =>
            Drive is { IsAdmin: true, PackIsFree: true };

        public bool MyKsuiteInfoBarLoad =>
            CanShowUpsell && Drive?.PackUpsellTarget is
                UpsellTarget.MykSuiteToMykSuitePlus or
                UpsellTarget.StandAloneToMykSuitePlus;

        public bool KsuiteInfoBarLoad =>
            CanShowUpsell && Drive?.PackUpsellTarget is
                UpsellTarget.kSuiteUpgrade or
                UpsellTarget.StandAloneTokSuitePro;

        public bool IsUpsellInfoBarVisible =>
            MyKsuiteInfoBarLoad || KsuiteInfoBarLoad;

        private void OnDrivePropertyChanged(object? sender, PropertyChangedEventArgs e)
        {
            if (e.PropertyName is null or "" or nameof(Drive.PackUpsellTarget) or nameof(Drive.PackIsFree) or nameof(Drive.IsAdmin))
                NotifyUpsellPropertiesChanged();
        }

        private void NotifyUpsellPropertiesChanged()
        {
            OnPropertyChangedInUIThread(nameof(CanShowUpsell));
            OnPropertyChangedInUIThread(nameof(MyKsuiteInfoBarLoad));
            OnPropertyChangedInUIThread(nameof(KsuiteInfoBarLoad));
            OnPropertyChangedInUIThread(nameof(IsUpsellInfoBarVisible));
        }
    }
}