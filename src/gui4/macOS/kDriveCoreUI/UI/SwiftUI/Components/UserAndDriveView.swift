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

import kDriveResources
import SwiftUI

public struct UserAndDriveView: View {
    let avatar: Image?
    let driveColor: Color?
    let avatarAccessibilityLabel: String
    let driveAccessibilityLabel: String
    let isAdvancedSynchro: Bool

    var onAvatarTap: (() -> Void)?
    var onDriveTap: (() -> Void)?

    @State private var isAvatarHovered = false
    @State private var isDriveHovered = false

    public init(
        avatar: Image?,
        driveColor: Color?,
        onAvatarTap: (() -> Void)?,
        onDriveTap: (() -> Void)?,
        avatarAccessibilityLabel: String,
        driveAccessibilityLabel: String,
        isAdvancedSynchro: Bool
    ) {
        self.avatar = avatar
        self.driveColor = driveColor
        self.onAvatarTap = onAvatarTap
        self.onDriveTap = onDriveTap
        self.avatarAccessibilityLabel = avatarAccessibilityLabel
        self.driveAccessibilityLabel = driveAccessibilityLabel
        self.isAdvancedSynchro = isAdvancedSynchro
    }

    public var body: some View {
        ZStack(alignment: .bottomTrailing) {
            Button {
                onAvatarTap?()
            } label: {
                avatarView
                    .frame(width: 44, height: 44)
                    .overlay {
                        Circle()
                            .stroke(ColorToken.Accent.primary.asColor, lineWidth: 1)
                            .background(
                                isAvatarHovered ? ColorToken.Accent.secondary.asColor.opacity(0.6) : Color.clear
                            )
                            .overlay {
                                KDriveResources.cog.swiftUIImage
                                    .opacity(isAvatarHovered ? 1 : 0)
                                    .accessibilityHidden(true)
                            }
                    }
                    .clipShape(Circle())
                    .padding(AppPadding.padding4)
                    .onHover { hovering in
                        isAvatarHovered = hovering
                    }
            }
            .buttonStyle(.plain)
            .accessibilityLabel(avatarAccessibilityLabel)

            Button {
                onDriveTap?()
            } label: {
                Circle()
                    .fill(Color(nsColor: .windowBackgroundColor))
                    .frame(width: 20, height: 20)
                    .overlay {
                        (isAdvancedSynchro ? KDriveResources.folderFill.swiftUIImage : KDriveResources.kdriveFoldersStackedFilled
                            .swiftUIImage)
                            .resizable(at: AppIconSize.iconSize12)
                            .scaledToFit()
                            .foregroundStyle(driveColor ?? ColorToken.Drive.defaultColor.asColor)
                    }
                    .overlay {
                        Circle()
                            .fill(isDriveHovered ? ColorToken.Accent.secondary.asColor.opacity(0.6) : Color.clear)
                            .overlay {
                                KDriveResources.cog.swiftUIImage
                                    .resizable()
                                    .padding(AppPadding.padding4)
                                    .scaledToFit()
                                    .opacity(isDriveHovered ? 1 : 0)
                                    .accessibilityHidden(true)
                            }
                    }
                    .clipShape(Circle())
                    .onHover { hovering in
                        isDriveHovered = hovering
                    }
            }
            .buttonStyle(.plain)
            .accessibilityLabel(driveAccessibilityLabel)
        }
    }

    @ViewBuilder
    private var avatarView: some View {
        if let avatar {
            avatar
                .resizable()
                .scaledToFill()
        } else {
            ColorToken.Surface.tertiary.asColor
        }
    }
}

#Preview("Default") {
    UserAndDriveView(
        avatar: Image(nsImage: PreviewHelper.userImage),
        driveColor: .yellow,
        onAvatarTap: nil,
        onDriveTap: nil,
        avatarAccessibilityLabel: KDriveLocalizable.sidebarItemAccounts,
        driveAccessibilityLabel: KDriveLocalizable.helpKDriveName(PreviewHelper.drive1.name),
        isAdvancedSynchro: true
    )
}

#Preview("No Data") {
    UserAndDriveView(
        avatar: nil,
        driveColor: nil,
        onAvatarTap: nil,
        onDriveTap: nil,
        avatarAccessibilityLabel: KDriveLocalizable.sidebarItemAccounts,
        driveAccessibilityLabel: KDriveLocalizable.sidebarItemAccounts,
        isAdvancedSynchro: false
    )
}
