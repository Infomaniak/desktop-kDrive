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
 */using Infomaniak.kDrive.ViewModels;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.UI.Xaml;
using System;

namespace Infomaniak.kDrive.CustomControls
{
    /// Standalone pop-up window informing the user that a file opening requested through a "kdrive://open/..." deeplink
    /// failed, and offering to download the item into the download folder of the user. It replaces the progress
    /// pop-up window of the request when the server reports a failure phase. When the item does not exist on the
    /// remote side (NotFound), there is nothing to download: the window shows a dedicated message and offers no
    /// download. While the download triggered from this window runs, the actions give way to its progress; when it
    /// fails, the window shows an error and the download button downloads the item again.
    public sealed partial class FileOpeningFailureWindow : Window
    {
        // Effective pixels: the window carries a failure title that wraps on two lines, an explanation that wraps
        // on two lines, the item card, and the two actions stacked on two full-width rows so that the longest
        // localized labels never clip, and must hug this content. The not-found variant drops the explanation and
        // the download button, a running download drops the actions for the progress, and the failed download
        // adds the error message.
        private const int _width = 420;
        private const int _height = 430;
        private const int _heightNotFound = 280;
        private const int _heightDownloadFailed = 450;
        private const int _heightItemDownloading = 370;

        private readonly FileOpeningRequest _request;
        /// Index of the window in the cascade of the failure windows currently presented: 0 for the only or first
        /// one, 1 for the second, etc. The failure windows are centered on the work area and visually identical for
        /// the same failure: without the offset, the identical window underneath would take the place of the one the
        /// user closes, making the Close button appear ineffective.
        private readonly int _cascadeOffsetIndex;

        public FileOpeningFailureWindow(FileOpeningRequest request, int cascadeOffsetIndex)
        {
            InitializeComponent();
            _request = request;
            _cascadeOffsetIndex = cascadeOffsetIndex;
            RootPanel.DataContext = request;
            _request.PropertyChanged += Request_PropertyChanged;
            Closed += (_, _) => _request.PropertyChanged -= Request_PropertyChanged;
            if (request.IsNotFound)
            {
                FailureTitleTextBlock.Text = Localizer.Instance.GetString("fileOpeningNotFoundMessage");
                FailureExplanationTextBlock.Visibility = Visibility.Collapsed;
                DownloadButton.Visibility = Visibility.Collapsed;
            }
            else
            {
                FailureTitleTextBlock.Text = Localizer.Instance.GetString("fileOpeningFailureTitle");
                FailureExplanationTextBlock.Text = Localizer.Instance.GetString("fileOpeningFailureExplanation");
                DownloadButton.Content = Localizer.Instance.GetString("fileOpeningDownloadButton");
                // The download of the item into the download folder of the user requires its identity, reported by
                // the failure signal: hide the button when it is unknown.
                DownloadButton.Visibility = request.HasItemIdentity ? Visibility.Visible : Visibility.Collapsed;
            }

            CloseButton.Content = Localizer.Instance.GetString("buttonCancel");
            UpdateActionsVisibility();
            Logger.LogInfo($"Presenting the failure window: phase={_request.Phase}, hasItemIdentity={_request.HasItemIdentity}, "
                                   + $"driveDbId={_request.DriveDbId}, remoteNodeId={_request.RemoteNodeId}. JobId: {_request.JobId}");
            Utility.SetWindowProperties(this, _width, ContentHeight(), Utility.WindowResizeOptions.None);
            AppWindow.TitleBar.PreferredTheme = Microsoft.UI.Windowing.TitleBarTheme.UseDefaultAppMode;
            AppWindow.IsShownInSwitchers = false;
            Activated += FileOpeningFailureWindow_Activated;
        }

        /// Content height of the window for the current state of the request: the download of the item into the
        /// download folder of the user replaces the actions with its progress, and its failure adds an error
        /// message to the explanation.
        private int ContentHeight()
        {
            if (_request.IsItemDownloading) return _heightItemDownloading;
            if (_request.IsNotFound) return _heightNotFound;
            return _request.IsItemDownloadFailed ? _heightDownloadFailed : _height;
        }

        private void FileOpeningFailureWindow_Activated(object sender, WindowActivatedEventArgs args)
        {
            Utility.CenterWindow(this);
            if (_cascadeOffsetIndex > 0)
            {
                Utility.OffsetWindow(this, (_cascadeOffsetIndex % 6) * 24);
            }

            Activated -= FileOpeningFailureWindow_Activated;
        }

        private void Request_PropertyChanged(object? sender, System.ComponentModel.PropertyChangedEventArgs e)
        {
            switch (e.PropertyName)
            {
                case nameof(FileOpeningRequest.IsItemDownloading):
                case nameof(FileOpeningRequest.IsItemDownloadFailed):
                    // The download of the item into the download folder of the user started or reached its terminal
                    // phase: swap the actions for the progress, or add the error message, and resize.
                    UpdateActionsVisibility();
                    ItemDownloadProgressPanel.Visibility = _request.IsItemDownloading ? Visibility.Visible : Visibility.Collapsed;
                    ItemDownloadErrorTextBlock.Text = _request.IsItemDownloadFailed
                        ? Localizer.Instance.GetString("fileOpeningDownloadFailureMessage") : "";
                    ItemDownloadErrorTextBlock.Visibility = _request.IsItemDownloadFailed ? Visibility.Visible : Visibility.Collapsed;
                    UpdateItemDownloadProgress();
                    Utility.SetWindowProperties(this, _width, ContentHeight(), Utility.WindowResizeOptions.None);
                    break;
                case nameof(FileOpeningRequest.HasItemDownloadProgress):
                    UpdateItemDownloadProgress();
                    break;
            }
        }

        /// The two actions make no sense while the download of the item runs: the window then shows its progress
        /// alone, until the download fails and brings them back (the download button then downloads the item again).
        private void UpdateActionsVisibility()
        {
            ActionsPanel.Visibility = _request.IsItemDownloading ? Visibility.Collapsed : Visibility.Visible;
        }

        private void UpdateItemDownloadProgress()
        {
            ItemDownloadProgressBar.Maximum = _request.ItemDownloadGaugeMaximum;
            ItemDownloadProgressBar.Value = _request.ItemDownloadGaugeValue;
            ItemDownloadProgressBar.IsIndeterminate = _request.IsItemDownloading && !_request.HasItemDownloadProgress;
            ItemDownloadProgressTextBlock.Text = _request.HasItemDownloadProgress ? _request.ItemDownloadProgressText : "";
        }

        private async void OnDownloadClicked(object sender, RoutedEventArgs e)
        {
            // Download the item into the download folder of the user: the window shows the progress of the download,
            // and closes once the item has been downloaded. On a failure, the button downloads the item again.
            if (!DownloadButton.IsEnabled) return;
            DownloadButton.IsEnabled = false;
            try
            {
                var fileOpeningController = App.ServiceProvider.GetRequiredService<AppModel>().FileOpeningController;
                if (!await fileOpeningController.DownloadRequestItemAsync(_request.JobId))
                {
                    Logger.LogError($"Failed to start the download of the item of the file opening request. JobId: {_request.JobId}",
                        "FileOpeningFailureWindow: Failed to start the item download");
                }
            }
            finally
            {
                DownloadButton.IsEnabled = true;
            }
        }

        private void OnCloseClicked(object sender, RoutedEventArgs e)
        {
            Close();
        }
    }
}
