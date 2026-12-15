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

import InfomaniakDI
import kDriveCore
import kDriveCoreUI
import kDriveResources
import SwiftUI

struct WebFolder: Identifiable, Equatable {
    let id: Int
    let name: String
    let icon: Image
    let path: String
    let matomo: String

    func url(driveID: Int, remoteFolderId: String? = nil) -> URL {
        let base = URLConstants.kDrive(for: driveID).appendingPathComponent(path)
        guard let remoteFolderId, self == WebFolder.kDriveHome else { return base }
        return base.appendingPathComponent(remoteFolderId)
    }

    static let favorites = WebFolder(
        id: 0,
        name: KDriveLocalizable.folderFavorites,
        icon: KDriveResources.star.swiftUIImage,
        path: "favorites",
        matomo: "openFavoritesWeb"
    )
    static let sharedWithMe = WebFolder(
        id: 1,
        name: KDriveLocalizable.folderShares,
        icon: KDriveResources.folderShare.swiftUIImage,
        path: "shared-with-me",
        matomo: "openSharedWeb"
    )
    static let kDriveHome = WebFolder(
        id: 2,
        name: KDriveLocalizable.buttonKDriveOnline,
        icon: KDriveResources.kdriveFoldersStacked.swiftUIImage,
        path: "files",
        matomo: "openKDriveWeb"
    )
    static let trash = WebFolder(
        id: 3,
        name: KDriveLocalizable.folderTrash,
        icon: KDriveResources.trash.swiftUIImage,
        path: "trash",
        matomo: "openTrashWeb"
    )
}

struct DriveWebShortcutsView: View {
    let avatar: Image?
    let drive: UIDrive?
    let userDbId: Int?
    var remoteFolderId: String? = nil

    private var topFolders: [WebFolder] {
        return [.favorites, .sharedWithMe, .kDriveHome]
    }

    private var isAdvancedSynchro: Bool {
        return remoteFolderId != nil
    }

    var body: some View {
        VStack(spacing: AppPadding.padding24) {
            VStack(spacing: AppPadding.padding8) {
                UserAndDriveView(
                    avatar: avatar,
                    driveColor: drive?.color,
                    onAvatarTap: { navigateToAccountSettings() },
                    onDriveTap: { navigateToDriveSettings() },
                    avatarAccessibilityLabel: KDriveLocalizable.sidebarItemAccounts,
                    driveAccessibilityLabel: KDriveLocalizable.helpKDriveName(drive?.name ?? ""),
                    isAdvancedSynchro: isAdvancedSynchro
                )
                .help(KDriveLocalizable.helpKDriveName(drive?.name ?? ""))
                .padding(.top, AppPadding.padding8)

                if let driveName = drive?.name {
                    Text(driveName)
                        .font(.Tokens.bodyEmphasized)
                        .lineLimit(2)
                        .multilineTextAlignment(.center)
                }
            }

            VStack(spacing: AppPadding.padding8) {
                ForEach(topFolders) { folder in
                    ExternalLinkButton(icon: folder.icon, title: folder.name) {
                        didTapFolder(folder)
                    }
                }
            }
            .frame(maxHeight: .infinity, alignment: .top)

            ExternalLinkButton(icon: WebFolder.trash.icon, title: WebFolder.trash.name) {
                didTapFolder(WebFolder.trash)
            }
        }
        .padding(AppPadding.padding16)
        .background(ColorToken.Surface.secondary.asColor)
        .clipShape(RoundedRectangle(cornerRadius: AppRadius.radius16))
    }

    private func didTapFolder(_ folder: WebFolder) {
        guard let drive else {
            return
        }

        @InjectService var matomo: MatomoUtils
        matomo.track(eventWithCategory: .homePage, name: folder.matomo)

        let url = folder.url(driveID: drive.driveId, remoteFolderId: remoteFolderId)
        NSWorkspace.shared.open(url)
    }

    private func navigateToAccountSettings() {
        navigateToSettings()
    }

    private func navigateToDriveSettings() {
        navigateToSettings(drive: drive, userDbId: userDbId)
    }

    private func navigateToSettings(drive: UIDrive? = nil, userDbId: Int? = nil) {
        (NSApp.delegate as? AppDelegate)?.openPreferencesWindow()

        @InjectService var router: PreferencesViewRouter
        router.setCurrentTab(.accounts)
        router.popToRoot()
        guard let drive, let userDbId else {
            return
        }

        if isAdvancedSynchro {
            router.append(.advancedSynchros(drive))
        } else {
            router.append(.syncedKDrive(drive, userDbId: userDbId))
        }
    }
}

#Preview {
    DriveWebShortcutsView(avatar: PreviewHelper.user.avatar, drive: PreviewHelper.drive1, userDbId: 1)
}
