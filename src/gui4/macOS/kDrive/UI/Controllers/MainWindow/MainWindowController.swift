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

import Cocoa
import Combine
import InfomaniakDI
import kDriveCore
import kDriveCoreUI
import OrderedCollections
import SwiftUI

final class MainWindowController: NSWindowController {
    enum WindowConstants {
        static let frameName = "kDriveMainWindow"
        static let initialSize = NSRect(origin: .zero, size: CGSize(width: 900, height: 600))
        static let minimumSize = NSSize(width: 800, height: 550)
        static let properties: NSWindow.StyleMask = [.titled, .closable, .resizable, .miniaturizable, .fullSizeContentView]
    }

    @LazyInjectService private var router: MainWindowRouter
    @LazyInjectService private var xpcConnectionProvider: XPCConnectionProvider
    @LazyInjectService private var coherentCache: CoherentCache
    @LazyInjectService private var cacheObservable: CoherentCacheObservable

    // periphery:ignore - We keep a strong reference on the viewController being presented
    private var viewController: NSViewController?
    private var bindStore = Set<AnyCancellable>()

    init() {
        let window = NSWindow(
            contentRect: WindowConstants.initialSize,
            styleMask: WindowConstants.properties,
            backing: .buffered,
            defer: true
        )
        super.init(window: window)

        window.center()
        window.setFrameAutosaveName(WindowConstants.frameName)
        window.applyMinimumSize(WindowConstants.minimumSize)
        window.collectionBehavior = [.managed, .moveToActiveSpace]
        window.delegate = self

        observeRouter()
        observeXPConnectionState()
        observeLoginItemAgentConnectionState()
        observerServerError()
        observeUsersCache()
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }

    private func observeRouter() {
        router.$currentRoute
            .receiveOnMain(store: &bindStore) { [weak self] route in
                self?.onRouteChange(route: route)
            }
    }

    private func observeXPConnectionState() {
        xpcConnectionProvider.guiConnectionStatePublisher
            .receiveOnMain(store: &bindStore) { [weak self] state in
                self?.navigateAfterPreloading(state: state)
            }
    }

    private func observeLoginItemAgentConnectionState() {
        xpcConnectionProvider.loginItemAgentConnectionStatePublisher
            .receiveOnMain(store: &bindStore) { [weak self] state in
                self?.handleLoginItemAgentConnectionState(state)
            }
    }

    private func handleLoginItemAgentConnectionState(_ state: XPCLoginItemAgentConnectionState) {
        switch state {
        case .connecting:
            break
        case .connected:
            if case .enableBackgroundActivity = router.currentRoute {
                navigateAfterPreloading(state: xpcConnectionProvider.guiConnectionState)
            }
        case .disconnected:
            guard xpcConnectionProvider.guiConnectionState != .connected else { return }
            guard router.currentRoute != .enableBackgroundActivity else { return }
            router.navigate(to: .enableBackgroundActivity)
        }
    }

    private func observerServerError() {
        cacheObservable.serverErrorsPublisher
            .receiveOnMain(store: &bindStore) { [weak self] errors in
                self?.handleServerError(errors)
            }
    }

    private func observeUsersCache() {
        cacheObservable.usersPublisher.map { $0.isEmpty }.removeDuplicates()
            .receiveOnMain(store: &bindStore) { [weak self] noAccount in
                guard let self else { return }

                guard noAccount else { return }

                guard case .mainWindow = router.currentRoute else {
                    return
                }

                router.navigate(to: .onboarding())
            }
    }

    private func handleServerError(_ errors: IndexedErrors) {
        if errors.contains(where: { $0.1.exitCode == KDC.ExitCode.UpdateRequired }) {
            router.navigate(to: .updateRequired)
        } else if router.currentRoute == .updateRequired {
            navigateAfterPreloading(state: xpcConnectionProvider.guiConnectionState)
        }
    }

    private func navigateAfterPreloading(state: XPCConnectionState) {
        switch state {
        case .notConnected:
            guard !isOnboardingInProgress else { return }
            router.navigate(to: .preloading(isShowingError: false))
        case .error:
            guard !isOnboardingInProgress else { return }
            router.navigate(to: .preloading(isShowingError: true))
        case .serverCrashed:
            IKLogger.general.error("[KD] Server connection interrupted (possible server crash), terminating the app")
            NSApp.terminate(nil)
        case .connected:
            Task {
                guard await !presentPermissionsViewIfNecessary() else { return }

                let route = await guessBestRouteWhenXPCIsConnected()
                if isOnboardingInProgress, route != .updateRequired {
                    return
                }
                router.navigate(to: route)
            }
        }
    }

    // Transitional XPC states must not discard an onboarding already in progress.
    private var isOnboardingInProgress: Bool {
        if case .onboarding = router.currentRoute {
            return true
        }
        return false
    }

    private func guessBestRouteWhenXPCIsConnected() async -> WindowRoute {
        // A cached UpdateRequired error must win over main window and onboarding, otherwise the
        // blocking view is lost when the error was loaded from the cache before .connected
        if await coherentCache.hasUpdateRequiredError() {
            return .updateRequired
        }

        let hasConnectedUser = await coherentCache.getFirstAvailableUser() != nil

        if hasConnectedUser {
            return .mainWindow()
        } else {
            return .onboarding()
        }
    }

    private func onRouteChange(route: WindowRoute) {
        switch route {
        case .preloading(let isShowingError):
            setViewController(PreloadingViewController(isShowingError: isShowingError))
        case .onboarding(let user, let steps, let initialStep):
            setViewController(OnboardingViewController(user: user, steps: steps, initialStep: initialStep))
        case .mainWindow(let tab):
            @InjectService var mainViewRouter: MainViewRouter
            if let tab {
                mainViewRouter.setCurrentTab(tab)
            } else {
                mainViewRouter.resetToDefaultState()
            }
            setViewController(MainViewController())
        case .updateRequired:
            setViewController(UpdateRequiredViewController())
        case .enableBackgroundActivity:
            setViewController(EnableBackgroundActivityViewController())
        }
    }

    private func setViewController(_ viewController: NSViewController) {
        self.viewController = viewController
        window?.contentView = viewController.view
        // Replacing a content view backed by SwiftUI resets the window's minimum size.
        window?.applyMinimumSize(WindowConstants.minimumSize)
    }

    @discardableResult
    private func presentPermissionsViewIfNecessary() async -> Bool {
        #if DEBUG
        return false
        #else
        guard xpcConnectionProvider.guiConnectionState == .connected else {
            return false
        }

        @InjectService var windowRouter: MainWindowRouter
        if case .onboarding = windowRouter.currentRoute {
            return false
        }

        @InjectService var permissionHander: MacOSPermissionHandling
        var missingPermissions = [MacOSPermission]()
        for requiredPermission in PermissionsViewModel.requiredPermissions {
            if await !permissionHander.isAuthorized(for: requiredPermission) {
                missingPermissions.append(requiredPermission)
            }
        }

        guard !missingPermissions.isEmpty else {
            return false
        }

        let hasLoggedInUser = await coherentCache.getFirstAvailableUser() != nil
        let steps = OnboardingFlowCoordinator.permissionsFirstSteps(
            missingPermissions: missingPermissions,
            hasLoggedInUser: hasLoggedInUser
        )
        windowRouter.navigate(to: .onboarding(nil, steps, steps.first))

        return true
        #endif
    }

    // MARK: - Search

    @objc func showSearchSheet() {
        guard let mainViewController = viewController as? MainViewController else { return }
        mainViewController.showSearchSheet()
    }
}

// MARK: - NSWindowDelegate

extension MainWindowController: NSWindowDelegate {
    func windowDidBecomeMain(_ notification: Notification) {
        Task {
            handleLoginItemAgentConnectionState(xpcConnectionProvider.loginItemAgentConnectionState)
            guard router.currentRoute != .enableBackgroundActivity else { return }
            await presentPermissionsViewIfNecessary()
        }
    }

    func windowWillClose(_ notification: Notification) {
        guard case .onboarding = router.currentRoute else { return }

        Task {
            guard await coherentCache.getFirstAvailableUser() != nil,
                  case .onboarding = router.currentRoute else { return }
            router.navigate(to: .mainWindow())
        }
    }
}
