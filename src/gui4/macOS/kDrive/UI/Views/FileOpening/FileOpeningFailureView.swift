/*
 Infomaniak kDrive - Desktop
 Copyright (C) 2023-2026 Infomaniak Network SA

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import AppKit
import kDriveCore
import kDriveCoreUI
import kDriveResources
import SwiftUI
import UniformTypeIdentifiers

/// Window title of the file opening pop-up windows: horizontally centered in the title bar strip, where the traffic
/// lights sit. The native title is left-aligned next to the traffic lights since macOS 26, while the design requires
/// it centered: the presenter hides the native title, makes the title bar transparent, and the row extends over it.
/// Shared by the status and the failure windows; the not-found variant of the failure window uses the standard title
/// bar instead.
struct FileOpeningWindowTitleRow: View {
    var body: some View {
        Text(KDriveLocalizable.fileOpeningWindowTitle)
            .font(Font.Tokens.headline)
            .foregroundStyle(ColorToken.Text.primary.asColor)
            .frame(maxWidth: .infinity)
            .frame(height: 28)
    }
}

/// Card identifying an item through its icon, name, and parent folder path, shared by the status and failure
/// windows of the file opening flow.
struct FileOpeningItemCard: View {
    let itemName: String
    let itemPath: String

    var body: some View {
        HStack(spacing: AppPadding.padding12) {
            Image(nsImage: fileIcon)
                .resizable()
                .frame(width: 40, height: 40)
            VStack(alignment: .leading, spacing: 2) {
                Text(itemName)
                    .font(.headline)
                    .foregroundStyle(ColorToken.Text.primary.asColor)
                    .lineLimit(1)
                    .truncationMode(.middle)
                if !itemPath.isEmpty {
                    Text(itemPath)
                        .font(.subheadline)
                        .foregroundStyle(ColorToken.Text.secondary.asColor)
                        .lineLimit(1)
                        .truncationMode(.middle)
                }
            }
            Spacer(minLength: 0)
        }
        .padding(AppPadding.padding12)
        .background(RoundedRectangle(cornerRadius: AppRadius.radius12).fill(ColorToken.Surface.primary.asColor))
    }

    private var fileIcon: NSImage {
        let pathExtension = (itemName as NSString).pathExtension
        let fileType = UTType(filenameExtension: pathExtension) ?? .data
        let icon = NSWorkspace.shared.icon(for: fileType)
        icon.size = NSSize(width: 40, height: 40)
        return icon
    }
}

/// Pop-up window presented when the opening of an item through a file opening deeplink failed. The presenter shows
/// it for the Failed and NotFound outcomes of a request (see FileOpeningModalPresenter). The window is final and
/// has no action button: it explains the failure and suggests to open the item from the web interface, and the user
/// closes it with the window chrome. The content differs per variant:
/// - The `Failed` variant shows a title, an explanation suggesting to open the item from the kDrive web interface,
///   and the card identifying the item when its identity is known.
/// - The `NotFound` variant reports that the item does not exist on the remote side anymore: the window shows a
///   dedicated message and uses the standard title bar instead of a drawn title row.
struct FileOpeningFailureView: View {
    let itemName: String
    let itemPath: String
    let isNotFound: Bool

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            // The not-found variant is a standard window whose title bar carries the "kDrive" title: it draws no
            // title row of its own.
            if !isNotFound {
                FileOpeningWindowTitleRow()
            }

            VStack(alignment: .leading, spacing: AppPadding.padding16) {
                Text(isNotFound ? KDriveLocalizable.fileOpeningNotFoundMessage : KDriveLocalizable.fileOpeningFailureTitle)
                    .font(Font.Tokens.title2Emphasized)
                    .foregroundStyle(ColorToken.Text.primary.asColor)

                if !isNotFound {
                    Text(KDriveLocalizable.fileOpeningFailureExplanation)
                        .font(.body)
                        .foregroundStyle(ColorToken.Text.primary.asColor)
                }

                if !itemName.isEmpty {
                    FileOpeningItemCard(itemName: itemName, itemPath: itemPath)
                }
            }
            .padding(AppPadding.padding16)
        }
        .frame(width: 392)
        .ignoresSafeArea(edges: isNotFound ? [] : .top)
    }
}
