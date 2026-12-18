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

import kDriveCoreUI
import kDriveResources
import SwiftUI

struct GeneralPreferencesView: View {
    @ObservedObject var repository: PreferencesRepository
    @ObservedObject var viewModel: PreferencesViewModel

    private var containsStaffUser: Bool {
        return viewModel.users.contains(where: \.isStaff)
    }

    var body: some View {
        IKForm {
            GeneralPreferencesVersionSection(repository: repository, containsStaffUser: containsStaffUser)
            GeneralPreferencesMiscSection(repository: repository)
            GeneralPreferencesHelpSection()
            IKSection {
                IKLabeledContent(KDriveLocalizable.aboutKDrive) {
                    InformationButton {
                        (NSApp.delegate as? AppDelegate)?.showAboutPanel()
                    }
                }
            }
        }
    }
}

#Preview {
    GeneralPreferencesView(repository: PreferencesRepository(), viewModel: PreferencesViewModel())
}
