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

struct QuotaExceededInformationBlockView: View {
    @Environment(\.openURL) private var openURL

    let drive: UIDrive?
    let dismissHandler: () -> Void

    var body: some View {
        InformationBlockView(
            title: KDriveLocalizable.informationBlockKDriveFullTitle,
            subtitle: KDriveLocalizable.informationBlockKDriveFullSubtitle,
            button: addStorageButton,
            dismissHandler: dismissHandler
        )
    }

    private var addStorageButton: InformationBlockButton? {
        guard let drive, drive.isAdmin else { return nil }

        return .init(title: KDriveLocalizable.buttonAddStorage) {
            @InjectService var nodeURLGenerator: NodeURLGenerator
            openURL(nodeURLGenerator.upsellURL(forDriveId: drive.driveId, offer: drive.upsellOffer))
        }
    }
}

#Preview("Admin") {
    QuotaExceededInformationBlockView(
        drive: UIDrive(dbId: 1, driveId: 1, name: "Drive", isAdmin: true, hexColor: nil),
        dismissHandler: {}
    )
    .padding(AppPadding.padding32)
}
