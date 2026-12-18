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

using Infomaniak.kDrive.ViewModels;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.UI.Xaml;

namespace Infomaniak.kDrive.CustomControls
{
    /// Standalone pop-up window presenting the progress of a single file opening request, with cancellation
    /// affordances forwarding the cancellation to the <see cref="FileOpeningController"/>: a full-width cancel
    /// button while waiting for the synchronization, and a compact cross next to the gauge while the item
    /// downloads. It lives outside the main window so that the progress and the cancellation remain available
    /// in tray-only or cold launch scenarios, in which the main window does not exist.
    public sealed partial class FileOpeningWindow : Window
    {
        // Effective pixels of the outer window, i.e. including the caption drawn by the OS: the window carries a
        // title or an explanation, the item card, a progress gauge with a compact cancellation cross, the
        // downloaded amount, and the full-width cancellation button of the waiting state, and must hug this
        // content. The card state must fit all of them at once, counting the spacing that the StackPanel applies
        // around the collapsed elements as well, hence the generous heights.
        private const int _width = 420;
        private const int _heightWithCard = 300;
        private const int _heightCompact = 210;

        private readonly FileOpeningController _controller = App.ServiceProvider.GetRequiredService<AppModel>().FileOpeningController;
        private readonly FileOpeningRequest _request;

        public FileOpeningWindow(FileOpeningRequest request)
        {
            InitializeComponent();
            _request = request;
            RootPanel.DataContext = request;
            request.PropertyChanged += OnRequestPropertyChanged;
            Closed += (_, _) => request.PropertyChanged -= OnRequestPropertyChanged;
            // The request may already have a download progress when the window is presented (e.g. replayed after the
            // user closed an earlier window of the same request): reflect its current state before first showing.
            UpdateProgressText();
            Microsoft.UI.Xaml.Automation.AutomationProperties.SetName(CancelGaugeButton, Localizer.Instance.GetString("buttonCancel"));
            CancelWaitingButton.Content = Localizer.Instance.GetString("buttonCancel");
            Utility.SetWindowProperties(this, _width, ContentHeight(), Utility.WindowResizeOptions.AllowMinimize);
            AppWindow.TitleBar.PreferredTheme = Microsoft.UI.Windowing.TitleBarTheme.UseDefaultAppMode;
            AppWindow.IsShownInSwitchers = false;
            Activated += FileOpeningWindow_Activated;
        }

        /// Returns the window height for the current state of the request: compact while the item has not been
        /// identified yet (waiting for the synchronization), with room for the item card otherwise.
        private int ContentHeight() => _request.HasItemName || _request.IsDownloading ? _heightWithCard : _heightCompact;

        private void OnRequestPropertyChanged(object? sender, System.ComponentModel.PropertyChangedEventArgs e)
        {
            switch (e.PropertyName)
            {
                case nameof(FileOpeningRequest.HasItemName):
                case nameof(FileOpeningRequest.IsDownloading):
                case nameof(FileOpeningRequest.HasDownloadProgress):
                    // The visible content changed (the downloaded amount appears under the gauge once the bytes
                    // flow): refresh the amount line and the height that hugs the content.
                    UpdateProgressText();
                    Utility.SetWindowProperties(this, _width, ContentHeight(), Utility.WindowResizeOptions.AllowMinimize);
                    break;
                case nameof(FileOpeningRequest.ProgressText):
                    UpdateProgressText();
                    break;
            }
        }

        /// Shows the downloaded amount under the gauge once both the downloaded amount and the total size of the
        /// item are known, and hides it otherwise. The text is set from the code-behind, like the progress of the
        /// failure window, rather than left to a XAML binding.
        private void UpdateProgressText()
        {
            bool hasProgress = _request.HasDownloadProgress;
            bool wasVisible = ProgressTextBlock.Visibility == Visibility.Visible;
            ProgressTextBlock.Text = hasProgress ? _request.ProgressText : "";
            ProgressTextBlock.Visibility = hasProgress ? Visibility.Visible : Visibility.Collapsed;
            if (hasProgress && !wasVisible)
            {
                Logger.LogInfo($"Presenting the downloaded amount under the gauge: {_request.ProgressText}. JobId: {_request.JobId}");
            }
        }

        private void FileOpeningWindow_Activated(object sender, WindowActivatedEventArgs args)
        {
            Utility.CenterWindow(this);
            Activated -= FileOpeningWindow_Activated;
        }

        private async void OnCancelClicked(object sender, RoutedEventArgs e)
        {
            if (RootPanel.DataContext is not FileOpeningRequest request)
                return;

            // The server confirms the cancellation by reporting the Finished phase of the request, which closes
            // this window. Until then, the window stays open and the progress keeps being refreshed.
            await _controller.CancelRequestAsync(request.JobId);
        }
    }
}
