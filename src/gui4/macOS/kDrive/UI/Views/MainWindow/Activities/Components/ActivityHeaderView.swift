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
import kDriveCoreUI
import kDriveResources
import SwiftUI

extension VisibleActivities {
    var icon: Image {
        switch self {
        case .myActivityOnly:
            return KDriveResources.person.swiftUIImage
        case .allActivities:
            return KDriveResources.people.swiftUIImage
        }
    }

    var title: String {
        switch self {
        case .myActivityOnly:
            return KDriveLocalizable.activitiesTypeThisComputer
        case .allActivities:
            return KDriveLocalizable.activitiesTypeAllActivities
        }
    }

    var matomoName: String {
        switch self {
        case .myActivityOnly:
            return "showMyActivities"
        case .allActivities:
            return "showAllActivities"
        }
    }
}

struct ActivityHeaderView: View {
    @StateObject private var networkObserver = NetworkObserver()

    @Binding var visibleActivities: VisibleActivities

    let synchroStatus: UISynchroStatus
    let syncProgressDescription: String?
    let hasAnyActivity: Bool

    var title: String {
        guard networkObserver.isConnected else {
            return KDriveLocalizable.activitiesTitleOffline
        }

        guard hasAnyActivity else {
            return KDriveLocalizable.activitiesTitleNoActivity
        }

        switch synchroStatus {
        case .idle:
            return KDriveLocalizable.activitiesTitleIdle
        case .starting, .running:
            return KDriveLocalizable.activitiesTitleInProgress
        case .paused, .stopped, .error:
            return KDriveLocalizable.activitiesTitlePause
        case .pauseAsked, .stopAsked:
            return "Placeholder string for loading"
        }
    }

    var isLoading: Bool {
        switch synchroStatus {
        case .pauseAsked, .stopAsked:
            return true
        default:
            return false
        }
    }

    var body: some View {
        HStack(alignment: .top, spacing: AppPadding.padding8) {
            VStack(alignment: .leading, spacing: AppPadding.padding8) {
                Text(title)
                    .font(.Tokens.title2)
                    .foregroundStyle(ColorToken.Text.primary.asColor)
                    .redacted(reason: isLoading ? .placeholder : [])

                if networkObserver.isConnected, let syncProgressDescription {
                    HStack(spacing: AppPadding.padding8) {
                        ProgressView()
                            .progressViewStyle(.circular)
                            .controlSize(.small)

                        Text(syncProgressDescription)
                            .font(.Tokens.body)
                            .foregroundStyle(ColorToken.Text.secondary.asColor)
                    }
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)

            Picker(KDriveLocalizable.accessibilityActivityTypePicker, selection: $visibleActivities) {
                ForEach(VisibleActivities.allCases) { activity in
                    Label { Text(activity.title) } icon: { activity.icon }
                        .tag(activity)
                }
            }
            .pickerStyle(.menu)
            .labelsHidden()
            .onChange(of: visibleActivities) { newValue in
                @InjectService var matomo: MatomoUtils
                matomo.track(eventWithCategory: .activityPage, name: newValue.matomoName)
            }
        }
    }
}

@available(macOS 14.0, *)
#Preview("In Progress") {
    @Previewable @State var visibleActivities: VisibleActivities = .myActivityOnly
    ActivityHeaderView(
        visibleActivities: $visibleActivities,
        synchroStatus: .running,
        syncProgressDescription: "Listing files to sync (12 files listed)",
        hasAnyActivity: true
    )
}

@available(macOS 14.0, *)
#Preview("No Activity") {
    @Previewable @State var visibleActivities: VisibleActivities = .myActivityOnly
    ActivityHeaderView(
        visibleActivities: $visibleActivities,
        synchroStatus: .idle,
        syncProgressDescription: nil,
        hasAnyActivity: false
    )
    .padding()
}

@available(macOS 14.0, *)
#Preview("Idle") {
    @Previewable @State var visibleActivities: VisibleActivities = .myActivityOnly
    ActivityHeaderView(
        visibleActivities: $visibleActivities,
        synchroStatus: .idle,
        syncProgressDescription: nil,
        hasAnyActivity: true
    )
}

@available(macOS 14.0, *)
#Preview("Pause") {
    @Previewable @State var visibleActivities: VisibleActivities = .myActivityOnly
    ActivityHeaderView(
        visibleActivities: $visibleActivities,
        synchroStatus: .paused,
        syncProgressDescription: nil,
        hasAnyActivity: true
    )
}

@available(macOS 14.0, *)
#Preview("Loading") {
    @Previewable @State var visibleActivities: VisibleActivities = .myActivityOnly
    ActivityHeaderView(
        visibleActivities: $visibleActivities,
        synchroStatus: .stopAsked,
        syncProgressDescription: nil,
        hasAnyActivity: true
    )
}
