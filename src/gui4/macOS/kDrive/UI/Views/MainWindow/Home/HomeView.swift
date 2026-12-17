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

import Combine
import InfomaniakDI
import kDriveCore
import kDriveCoreUI
import kDriveResources
import OrderedCollections
import SwiftUI

struct HomeView: View {
    @Environment(\.openURL) private var openURL
    static let spacing = AppPadding.padding24

    @State private var avatar: Image?

    @StateObject private var networkObserver = NetworkObserver()

    @ObservedObject var mainViewModel: MainViewModel
    @ObservedUISynchroState private var synchroState: UISynchroState

    private var userName: String {
        return mainViewModel.currentUser?.firstName ?? ""
    }

    private var showsWebShortcuts: Bool {
        state != .noSync
    }

    private var state: HomeState {
        if mainViewModel.currentSynchro == nil {
            return .noSync
        }

        guard networkObserver.isConnected else {
            return .offline
        }

        switch synchroState.status {
        case .idle:
            return .synchroIsUpToDate
        case .starting, .running:
            return .synchroIsRunning
        case .paused, .stopped, .error:
            return .synchroIsPaused
        case .pauseAsked, .stopAsked:
            return .loading
        }
    }

    var body: some View {
        VStack(alignment: .leading, spacing: AppPadding.padding24) {
            GreetingStatusView(name: userName, state: state)
                .padding(.bottom, AppPadding.padding8)

            SynchroBannerView(mainViewModel: mainViewModel)

            if mainViewModel.showOnboarding && synchroState.errorCount == 0 {
                InformationBlockView(
                    icon: KDriveResources.kdriveFoldersStacked.swiftUIImage,
                    title: KDriveLocalizable.onboardingV4Title,
                    subtitle: KDriveLocalizable.onboardingV4Subtitle,
                    button: .init(title: KDriveLocalizable.onboardingV4Faq) {
                        openURL(URLConstants.faq)
                    }
                ) {
                    mainViewModel.dismissOnboarding()
                }
            }

            GeometryReader { proxy in
                HStack(spacing: HomeView.spacing) {
                    SynchroStatusView(
                        state: state,
                        progressDescription: synchroState.progressDescription,
                        synchroDbId: mainViewModel.currentSynchro?.id,
                        isConverting: mainViewModel.isCurrentSynchroConverting
                    )
                    .frame(maxWidth: showsWebShortcuts ? (proxy.size.width - HomeView.spacing / 2) * 2 / 3 : .infinity)

                    if showsWebShortcuts {
                        DriveWebShortcutsView(
                            avatar: avatar,
                            drive: mainViewModel.currentDrive,
                            userDbId: mainViewModel.currentUser?.id,
                            remoteFolderId: mainViewModel.currentSynchro?.targetNodeId
                        )
                        .frame(maxWidth: (proxy.size.width - HomeView.spacing / 2) * 1 / 3)
                    }
                }
            }
        }
        .padding(AppPadding.page)
        .task {
            try? await UtilityJobs().activateLoadInfo()
            mainViewModel.loadShowOnboarding()
        }
        .onAppear {
            avatar = mainViewModel.currentUser?.avatar
        }
        .onChange(of: mainViewModel.currentUser?.avatarData) { _ in
            avatar = mainViewModel.currentUser?.avatar
        }
    }
}

#Preview {
    HomeView(mainViewModel: MainViewModel())
}
