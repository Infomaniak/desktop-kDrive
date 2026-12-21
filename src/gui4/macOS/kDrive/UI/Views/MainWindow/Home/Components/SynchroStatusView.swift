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
import Lottie
import SwiftUI

extension HomeState {
    var animation: ThemedAnimation {
        switch self {
        case .synchroIsUpToDate:
            return .kDriveCheckmark
        case .synchroIsPaused:
            return .cloudPause
        case .synchroIsRunning, .loading:
            return .cloudSync
        case .offline:
            return .offline
        case .noSync:
            return .kDriveLoader
        }
    }

    var animationLoopMode: Lottie.LottieLoopMode {
        switch self {
        case .synchroIsUpToDate:
            return .playOnce
        default:
            return .loop
        }
    }

    var title: String {
        switch self {
        case .loading, .synchroIsUpToDate:
            return KDriveLocalizable.synchroStatusUpToDateTitle
        case .synchroIsPaused:
            return KDriveLocalizable.synchroStatusPausedTitle
        case .synchroIsRunning:
            return KDriveLocalizable.synchroStatusInProgressTitle
        case .offline:
            return KDriveLocalizable.synchroStatusOfflineTitle
        case .noSync:
            return KDriveLocalizable.labelSyncYourKDrive
        }
    }

    var description: String {
        switch self {
        case .loading, .synchroIsUpToDate:
            return KDriveLocalizable.synchroStatusUpToDateDescription
        case .synchroIsPaused:
            return KDriveLocalizable.synchroStatusPausedDescription
        case .synchroIsRunning:
            return KDriveLocalizable.synchroStatusInProgressDescription
        case .offline:
            return KDriveLocalizable.synchroStatusOfflineDescription
        case .noSync:
            return "" // No description
        }
    }

    var buttonTitle: String? {
        switch self {
        case .synchroIsPaused:
            return KDriveLocalizable.buttonRestartSynchro
        case .synchroIsRunning:
            return KDriveLocalizable.buttonSeeActivities
        case .loading, .synchroIsUpToDate, .offline:
            return nil
        case .noSync:
            return KDriveLocalizable.buttonConfigure
        }
    }
}

struct SynchroStatusView: View {
    @State private var isShowingGenericError = false

    let state: HomeState
    let progressDescription: String?
    let synchroDbId: UISynchro.ID?
    let isConverting: Bool

    var description: String? {
        guard state == .synchroIsRunning else {
            return state.description
        }

        return progressDescription.map { "\($0)…" }
    }

    private var buttonIsEnabled: Bool {
        switch state {
        case .synchroIsPaused:
            return !isConverting
        default:
            return true
        }
    }

    var body: some View {
        VStack(spacing: AppPadding.padding32) {
            ThemedLottieView(animation: state.animation, loopMode: state.animationLoopMode)
                .opacity(state.isRedacted ? 0 : 1)
                .accessibilityHidden(state.isRedacted)
                .overlay {
                    if state.isRedacted {
                        redactedAnimation
                    }
                }

            VStack(spacing: AppPadding.padding8) {
                Text(state.title)
                    .font(.Tokens.title3Emphasized)

                if let description {
                    Text(description)
                        .font(.Tokens.body)
                }

                Button(state.buttonTitle ?? "") {
                    didTapStateButton(for: state)
                }
                .buttonStyle(.borderless)
                .foregroundStyle(.tint)
                .opacity(state.buttonTitle == nil ? 0 : 1)
                .accessibilityHidden(state.buttonTitle == nil)
                .allowsHitTesting(state.buttonTitle != nil)
                .disabled(!buttonIsEnabled)
            }
            .foregroundStyle(ColorToken.Text.primary.asColor)
            .multilineTextAlignment(.center)
        }
        .redacted(reason: state.isRedacted ? .placeholder : [])
        .id(state)
        .padding(AppPadding.padding8)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background {
            GeometryReader { proxy in
                RadialGradient(
                    colors: [
                        ColorToken.Action.primary.asColor.opacity(0.4),
                        ColorToken.Surface.primary.asColor
                    ],
                    center: UnitPoint(x: 0.5, y: -0.5),
                    startRadius: 0,
                    endRadius: max(proxy.size.width, proxy.size.height)
                )
            }
        }
        .clipShape(.rect(cornerRadius: AppRadius.radius16))
        .genericErrorAlert(isPresented: $isShowingGenericError)
    }

    /// We use a random image to serve as a redacted view
    private var redactedAnimation: some View {
        KDriveResources.checkmark.swiftUIImage
            .resizable()
            .redacted(reason: .placeholder)
    }

    private func didTapStateButton(for state: HomeState) {
        @InjectService var matomo: MatomoUtils
        switch state {
        case .synchroIsRunning:
            @InjectService var router: MainViewRouter
            matomo.track(eventWithCategory: .homePage, name: "openActivity")
            router.setCurrentTab(.activities)
        case .synchroIsPaused:
            matomo.track(eventWithCategory: .homePage, name: "startSync")
            resumeSynchro()
        case .noSync:
            matomo.track(eventWithCategory: .homePage, name: "configureSync")
            (NSApp.delegate as? AppDelegate)?.openPreferences(tab: .accounts)
        default:
            break
        }
    }

    func resumeSynchro() {
        guard let synchroDbId else { return }

        Task {
            do {
                try await SyncJobs().startSync(syncDbId: Int32(synchroDbId))
            } catch {
                IKLogger.general.error("Failed to resume synchro: \(error)")
                guard error.isWellDefinedSyncError else {
                    isShowingGenericError = true
                    return
                }
            }
        }
    }
}

#Preview("Up To Date") {
    SynchroStatusView(state: .synchroIsUpToDate, progressDescription: nil, synchroDbId: nil, isConverting: false)
}

#Preview("Running") {
    SynchroStatusView(state: .synchroIsRunning, progressDescription: nil, synchroDbId: nil, isConverting: false)
}

#Preview("Paused") {
    SynchroStatusView(state: .synchroIsPaused, progressDescription: nil, synchroDbId: nil, isConverting: false)
}

#Preview("Offline") {
    SynchroStatusView(state: .offline, progressDescription: nil, synchroDbId: nil, isConverting: false)
}

#Preview("Loading") {
    SynchroStatusView(state: .loading, progressDescription: nil, synchroDbId: nil, isConverting: false)
}

#Preview("No sync") {
    SynchroStatusView(state: .noSync, progressDescription: nil, synchroDbId: nil, isConverting: false)
}
