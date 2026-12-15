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
using Microsoft.UI.Xaml;

namespace Infomaniak.kDrive.CustomControls
{
    /// Standalone pop-up window informing the user that a file opening requested through a "kdrive://open/..." deeplink
    /// failed. It replaces the progress pop-up window of the request when the server reports a failure phase. The
    /// window is final and has no action button: it explains the failure and suggests to open the item from the kDrive
    /// web interface, and the user closes it with the window chrome. When the item does not exist on the remote side
    /// (NotFound), the window shows a dedicated message instead of the failure explanation.
    public sealed partial class FileOpeningFailureWindow : Window
    {
        // Effective pixels: the window carries a failure title that wraps on two lines, an explanation that wraps
        // on two lines, and the item card, and must hug this content. The not-found variant drops the explanation.
        private const int _width = 420;
        private const int _height = 320;
        private const int _heightNotFound = 280;

        private readonly FileOpeningRequest _request;
        /// Index of the window in the cascade of the failure windows currently presented: 0 for the only or first
        /// one, 1 for the second, etc. The failure windows are centered on the work area and visually identical for
        /// the same failure: without the offset, the identical window underneath would take the place of the one the
        /// user closes with the window chrome.
        private readonly int _cascadeOffsetIndex;

        public FileOpeningFailureWindow(FileOpeningRequest request, int cascadeOffsetIndex)
        {
            InitializeComponent();
            _request = request;
            _cascadeOffsetIndex = cascadeOffsetIndex;
            RootPanel.DataContext = request;
            if (request.IsNotFound)
            {
                FailureTitleTextBlock.Text = Localizer.Instance.GetString("fileOpeningNotFoundMessage");
                FailureExplanationTextBlock.Visibility = Visibility.Collapsed;
            }
            else
            {
                FailureTitleTextBlock.Text = Localizer.Instance.GetString("fileOpeningFailureTitle");
                FailureExplanationTextBlock.Text = Localizer.Instance.GetString("fileOpeningFailureExplanation");
            }

            Logger.LogInfo($"Presenting the failure window: phase={_request.Phase}. JobId: {_request.JobId}");
            Utility.SetWindowProperties(this, _width, ContentHeight(), Utility.WindowResizeOptions.None);
            AppWindow.TitleBar.PreferredTheme = Microsoft.UI.Windowing.TitleBarTheme.UseDefaultAppMode;
            AppWindow.IsShownInSwitchers = false;
            Activated += FileOpeningFailureWindow_Activated;
        }

        /// Content height of the window for the current state of the request.
        private int ContentHeight()
        {
            return _request.IsNotFound ? _heightNotFound : _height;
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
    }
}
