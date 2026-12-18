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
import Foundation
@testable import InfomaniakDI
@testable import kDrive
@testable import kDriveCore
import kDriveCoreUI
import OrderedCollections
import Testing

extension SharedDITests {
    @MainActor
    @Suite(.timeLimit(.minutes(1)))
    struct MainViewModelTests {}
}

/// Two synchros linked to two different accounts: synchro A (`CacheData`) and synchro B (fixture data).
extension SharedDITests.MainViewModelTests {
    private final class Fixture {
        static let accountBDbId = Int32.random(in: 20001 ... 30000)
        static let accountBApiId = Int32.random(in: 20001 ... 30000)
        static let driveBDbId = Int32.random(in: 20001 ... 30000)
        static let driveBApiId = Int32.random(in: 20001 ... 30000)
        static let synchroBDbId = Int32.random(in: 20001 ... 30000)
        static let asleepErrorBDbId = Int32.random(in: 20001 ... 30000)

        static let accountB = Account(
            dbId: accountBDbId, userDbId: CacheData.expectedUserDbId, name: "accountB", drives: [:]
        )

        static let driveB = Drive.some(
            driveDbId: driveBDbId,
            driveId: driveBApiId,
            accountDbId: accountBDbId,
            accountId: accountBApiId,
            userDbId: CacheData.expectedUserDbId,
            userId: CacheData.expectedUserAPIId,
            name: "Drive B",
            color: .init(hex: "33ff57")!,
            synchros: [:]
        )

        static let synchroB = Synchro(
            dbId: synchroBDbId,
            driveDbId: driveBDbId,
            localPath: "/dev/null-B",
            targetPath: "dev/bin-B",
            targetNodeId: UUID().uuidString,
            supportVfs: true,
            virtualFileMode: KDC.VirtualFileMode.Mac
        )

        static let asleepErrorB = ErrorInfo(
            dbId: asleepErrorBDbId,
            synchroDbId: synchroBDbId,
            time: Date().timeIntervalSince1970,
            level: KDC.ErrorLevel.SyncPal,
            functionName: "",
            workerName: "",
            exitCode: KDC.ExitCode.Unknown,
            exitCause: KDC.ExitCause.DriveAsleep,
            localNodeId: "",
            remoteNodeId: "",
            nodeType: KDC.NodeType.Unknown,
            path: "",
            conflictType: KDC.ConflictType.None,
            cancelType: KDC.CancelType.None,
            inconsistencyType: KDC.InconsistencyType.None,
            destinationPath: "",
            autoResolved: false
        )

        static func makeErrorInfo(synchroDbId: Int32, dbId: Int32, exitCause: KDC.ExitCause) -> ErrorInfo {
            ErrorInfo(
                dbId: dbId,
                synchroDbId: synchroDbId,
                time: Date().timeIntervalSince1970,
                level: KDC.ErrorLevel.SyncPal,
                functionName: "",
                workerName: "",
                exitCode: exitCause == .LoginError ? .InvalidToken : .Unknown,
                exitCause: exitCause,
                localNodeId: "",
                remoteNodeId: "",
                nodeType: KDC.NodeType.Unknown,
                path: "",
                conflictType: KDC.ConflictType.None,
                cancelType: KDC.CancelType.None,
                inconsistencyType: KDC.InconsistencyType.None,
                destinationPath: "",
                autoResolved: false
            )
        }

        static func makeQuotaExceededErrorInfo(
            synchroDbId: Int32,
            dbId: Int32,
            time: TimeInterval = Date().timeIntervalSince1970
        ) -> ErrorInfo {
            ErrorInfo(
                dbId: dbId,
                synchroDbId: synchroDbId,
                time: time,
                level: .Node,
                functionName: "",
                workerName: "",
                exitCode: .BackError,
                exitCause: .QuotaExceeded,
                localNodeId: "",
                remoteNodeId: "",
                nodeType: .File,
                path: "",
                conflictType: .None,
                cancelType: .None,
                inconsistencyType: .None,
                destinationPath: "",
                autoResolved: false
            )
        }

        static func makeConflict(synchroDbId: Int32, dbId: Int32) -> ErrorInfo {
            ErrorInfo(
                dbId: dbId,
                synchroDbId: synchroDbId,
                time: Date().timeIntervalSince1970,
                level: .Node,
                functionName: "",
                workerName: "",
                exitCode: .Unknown,
                exitCause: .Unknown,
                localNodeId: "",
                remoteNodeId: "",
                nodeType: .File,
                path: "conflict-\(dbId)",
                conflictType: .CreateCreate,
                cancelType: .None,
                inconsistencyType: .None,
                destinationPath: "",
                autoResolved: false
            )
        }

        let cache = ServerCoherentCache()
        let conversions = VFSConversionCache()
        let router = MainViewRouter(defaultTab: .home)
        let synchroErrorsObserver = SynchroErrorsObserver()

        private var restorations: [() -> Void] = []

        /// - Parameters:
        ///   - selectedSynchroDbId: Synchro the view model should restore on startup.
        ///   - errorOnA: Attach a blocking logging error to synchro A.
        ///   - errorOnB: Attach a blocking asleep error to synchro B.
        init(
            selectedSynchroDbId: Int32? = nil,
            errorOnA: Bool = false,
            errorOnB: Bool = false
        ) async throws {
            register(CoherentCache.self, service: cache)
            register(CoherentCacheObservable.self, service: cache)
            register(VFSConversionCaching.self, service: conversions)
            register(VFSConversionCacheObservable.self, service: conversions)
            register(MainViewRouter.self, service: router)
            register(UISynchroStateObserving.self, service: UISynchroStateObserver())
            register(UISynchroNodesObserving.self, service: UISynchroNodesObserver())
            register(SynchroErrorsObserving.self, service: synchroErrorsObserver)

            await cache.addUser(CacheData.expectedUser)
            try await cache.addOrUpdateAccount(CacheData.expectedAccount)
            try await cache.addDrive(CacheData.expectedDrive, accountDbId: CacheData.expectedAccountDbId)
            try await cache.addSynchro(CacheData.expectedSynchro)
            try await cache.addOrUpdateAccount(Self.accountB)
            try await cache.addDrive(Self.driveB, accountDbId: Self.accountBDbId)
            try await cache.addSynchro(Self.synchroB)

            if errorOnA {
                let loginError = Self.makeErrorInfo(
                    synchroDbId: CacheData.expectedSynchroDbId,
                    dbId: CacheData.expectedLoginErrorDbId,
                    exitCause: .LoginError
                )
                try await cache.addOrUpdateError(loginError)
            }

            if errorOnB {
                try await cache.addOrUpdateError(Self.asleepErrorB)
            }

            if let selectedSynchroDbId {
                UserDefaults.standard.selectedSynchroDbId = Int(selectedSynchroDbId)
            }
        }

        deinit {
            restorations.reversed().forEach { $0() }
            UserDefaults.standard.removeObject(forKey: UserDefaults.Key.selectedSynchroDbId)
        }

        private func register<Service>(_ type: Service.Type, service: Service) {
            let resolver = SimpleResolver.sharedResolver
            let identifier = resolver.buildIdentifier(type: type)
            let previousFactory = resolver.factories[identifier]
            let previousService = resolver.store[identifier]
            restorations.append {
                resolver.factories[identifier] = previousFactory
                resolver.store[identifier] = previousService
            }
            // Replacing a factory alone does not evict the previously resolved singleton.
            resolver.store.removeValue(forKey: identifier)
            resolver.store(factory: Factory(type: type) { _, _ in service })
        }
    }

    private func waitFor(
        _ condition: @autoclosure @MainActor () -> Bool,
        timeout: TimeInterval = 5,
        _ message: @autoclosure @MainActor () -> String = "Condition not met in time"
    ) async {
        let deadline = Date().addingTimeInterval(timeout)
        while !condition() && Date() < deadline {
            await Task.yield()
            try? await Task.sleep(for: .milliseconds(10))
        }
        #expect(condition(), Comment(stringLiteral: message()))
    }

    @Test("Conflict categories are combined without unrelated file errors")
    func combinedConflicts() {
        let synchroDbId = CacheData.expectedSynchroDbId
        let first = SynchroError(errorInfo: Fixture.makeConflict(synchroDbId: synchroDbId, dbId: 41001))
        let second = SynchroError(errorInfo: Fixture.makeConflict(synchroDbId: synchroDbId, dbId: 41002))
        let other = SynchroError(errorInfo: Fixture.makeErrorInfo(
            synchroDbId: synchroDbId,
            dbId: 41003,
            exitCause: .Unknown
        ))
        let errors: [UISynchroErrorCategory: [SynchroError]] = [
            .conflicts: [first],
            .filesToCheck: [second, other]
        ]

        #expect(errors.allConflicts.map(\.id) == [first.id, second.id])
    }

    @Test("Bulk conflict navigation retains the sync ID and rejects mixed syncs")
    func bulkConflictRouteUsesOriginalSynchro() async throws {
        let fixture = try await Fixture()
        let synchroA = CacheData.expectedSynchroDbId
        let first = SynchroError(errorInfo: Fixture.makeConflict(synchroDbId: synchroA, dbId: 41001))
        let second = SynchroError(errorInfo: Fixture.makeConflict(synchroDbId: synchroA, dbId: 41002))
        let other = SynchroError(errorInfo: Fixture.makeConflict(synchroDbId: Fixture.synchroBDbId, dbId: 41003))
        let manager = SynchroErrorManager()

        manager.handleConflicts([first, other])
        #expect(fixture.router.currentPath.details == [.home])

        manager.handleConflicts([first, second])
        #expect(fixture.router.currentPath.details.last == .quickConflictsResolution(synchroDbId: Int(synchroA)))
    }

    @Test("Conflict views keep observing their original sync after the selection changes")
    func conflictObserversStayScopedToOriginalSynchro() async throws {
        let fixture = try await Fixture()
        let firstId: Int32 = 41001
        let secondId: Int32 = 41002
        let otherId: Int32 = 41003
        let synchroA = CacheData.expectedSynchroDbId
        let synchroB = Fixture.synchroBDbId
        try await fixture.cache.addOrUpdateError(Fixture.makeConflict(synchroDbId: synchroA, dbId: firstId))
        try await fixture.cache.addOrUpdateError(Fixture.makeConflict(synchroDbId: synchroB, dbId: otherId))

        @InjectService var selectedObserver: SynchroErrorsObserving
        selectedObserver.observeSynchro(Int(synchroA))
        let bulkModel = UISynchroErrorsModel(synchroDbId: Int(synchroA))
        let listModel = UISynchroErrorsModel(synchroDbId: Int(synchroA))
        await waitFor(
            bulkModel.synchroErrors.allConflicts.map(\.id) == [Int(firstId)] &&
                listModel.synchroErrors.allConflicts.map(\.id) == [Int(firstId)]
        )

        selectedObserver.observeSynchro(Int(synchroB))
        await waitFor(selectedObserver.synchroErrors.allConflicts.map(\.id) == [Int(otherId)])
        try await fixture.cache.addOrUpdateError(Fixture.makeConflict(synchroDbId: synchroA, dbId: secondId))
        await waitFor(
            Set(bulkModel.synchroErrors.allConflicts.map(\.id)) == [Int(firstId), Int(secondId)] &&
                Set(listModel.synchroErrors.allConflicts.map(\.id)) == [Int(firstId), Int(secondId)]
        )

        try await fixture.cache.removeError(firstId)
        await waitFor(
            bulkModel.synchroErrors.allConflicts.map(\.id) == [Int(secondId)] &&
                listModel.synchroErrors.allConflicts.map(\.id) == [Int(secondId)]
        )

        try await fixture.cache.removeSynchro(synchroDbId: synchroA)
        await waitFor(bulkModel.synchroErrors.allConflicts.isEmpty && listModel.synchroErrors.allConflicts.isEmpty)
    }

    @Test("Selecting a healthy synchro while a blocking error page is shown returns to the home tab")
    func switchingFromSynchroWithErrorToHealthySynchroShowsHome() async throws {
        // GIVEN - synchro A has a blocking "signed out" error and is restored on startup
        let fixture = try await Fixture(
            selectedSynchroDbId: CacheData.expectedSynchroDbId,
            errorOnA: true
        )
        let viewModel = MainViewModel()
        await waitFor(viewModel.currentBlockingError?.error == .loggingError, "Startup should show the blocking error")

        // WHEN - user picks the healthy synchro B in the SynchroSelector
        viewModel.setCurrentSynchro(UISynchro(synchro: Fixture.synchroB))

        // THEN - the router leaves the blocking error page
        await waitFor(
            fixture.router.currentPath.mainTab == .home && viewModel.currentBlockingError == nil,
            "Selecting a healthy synchro should navigate back to the home tab"
        )
        #expect(viewModel.currentSynchro?.dbId == Int(Fixture.synchroBDbId))
    }

    @Test("Selecting a synchro with a blocking error from the home tab shows the blocking error page")
    func switchingToSynchroWithErrorShowsBlockingError() async throws {
        // GIVEN - synchro B (healthy) is restored on startup, synchro A has a blocking error
        let fixture = try await Fixture(
            selectedSynchroDbId: Fixture.synchroBDbId,
            errorOnA: true
        )
        let viewModel = MainViewModel()
        await waitFor(
            viewModel.currentSynchro?.dbId == Int(Fixture.synchroBDbId) && viewModel.currentBlockingError == nil,
            "Startup should select the healthy synchro B"
        )

        // WHEN - user picks the failing synchro A in the SynchroSelector
        viewModel.setCurrentSynchro(UISynchro(synchro: CacheData.expectedSynchro))

        // THEN - the router shows the blocking error page for synchro A
        await waitFor(
            viewModel.currentBlockingError?.error == .loggingError,
            "Selecting a synchro with a blocking error should show the blocking error page"
        )
        #expect(viewModel.currentSynchro?.dbId == Int(CacheData.expectedSynchroDbId))
        #expect(fixture.router.currentPath.mainTab == .blockingError)
    }

    @Test("Switching between two failing synchros keeps the blocking error page updated")
    func switchingBetweenSynchrosWithErrorsUpdatesBlockingError() async throws {
        // GIVEN - both synchros have blocking errors, synchro A is restored on startup
        let fixture = try await Fixture(
            selectedSynchroDbId: CacheData.expectedSynchroDbId,
            errorOnA: true,
            errorOnB: true
        )
        let viewModel = MainViewModel()
        var navigatedToBlockingErrorOfB = false
        let subscription = fixture.router.$currentPath.sink { [weak viewModel] path in
            MainActor.assumeIsolated {
                if path.mainTab == .blockingError, viewModel?.currentSynchro?.dbId == Int(Fixture.synchroBDbId) {
                    navigatedToBlockingErrorOfB = true
                }
            }
        }
        defer { subscription.cancel() }
        await waitFor(viewModel.currentBlockingError?.error == .loggingError, "Startup should show synchro A error")

        // WHEN - user picks synchro B in the SynchroSelector
        viewModel.setCurrentSynchro(UISynchro(synchro: Fixture.synchroB))

        // THEN - the router navigates again to the blocking error page, now showing synchro B error
        await waitFor(
            navigatedToBlockingErrorOfB && viewModel.currentBlockingError?.error == .asleep,
            "Selecting synchro B should refresh the blocking error page with its error"
        )
        #expect(viewModel.currentSynchro?.dbId == Int(Fixture.synchroBDbId))
        #expect(fixture.router.currentPath.mainTab == .blockingError)
    }

    @Test("Resolving the blocking error from the cache navigates back to the home tab")
    func cacheUpdateResolvingErrorReturnsToHome() async throws {
        // GIVEN - synchro A has a blocking error and is restored on startup
        let fixture = try await Fixture(
            selectedSynchroDbId: CacheData.expectedSynchroDbId,
            errorOnA: true
        )
        let viewModel = MainViewModel()
        await waitFor(viewModel.currentBlockingError?.error == .loggingError, "Startup should show the blocking error")

        // WHEN - the server signals that the error is resolved
        try await fixture.cache.removeError(CacheData.expectedLoginErrorDbId)

        // THEN - the router leaves the blocking error page
        await waitFor(
            fixture.router.currentPath.mainTab == .home && viewModel.currentBlockingError == nil,
            "Resolving the blocking error should navigate back to the home tab"
        )
    }

    @Test("Removing all synchros clears selection and returns a blocking error page to home")
    func removingAllSynchrosClearsSelectionAndReturnsToHome() async throws {
        // GIVEN - synchro A has a blocking error and is the active selection
        let fixture = try await Fixture(
            selectedSynchroDbId: CacheData.expectedSynchroDbId,
            errorOnA: true
        )
        let viewModel = MainViewModel()
        await waitFor(viewModel.currentBlockingError?.error == .loggingError, "Startup should show the blocking error")

        // WHEN - every configured synchro is removed, starting with the healthy one
        try await fixture.cache.removeSynchro(synchroDbId: Fixture.synchroBDbId)
        await waitFor(viewModel.currentBlockingError?.error == .loggingError, "The blocking synchro should remain active")
        try await fixture.cache.removeSynchro(synchroDbId: CacheData.expectedSynchroDbId)

        // THEN - selection-dependent state clears while the connected user remains available
        await waitFor(
            fixture.router.currentPath.mainTab == .home &&
                viewModel.currentSynchroContext == nil &&
                viewModel.currentDrive == nil &&
                viewModel.currentSynchroErrors.isEmpty,
            "Removing the last synchro should return to Home and clear selection state"
        )
        #expect(viewModel.currentSynchro == nil)
        #expect(viewModel.currentBlockingError == nil)
        #expect(viewModel.currentUser?.dbId == Int(CacheData.expectedUserDbId))
    }

    @Test("Dismissing the quota banner only applies to the selected synchro until a quota error occurs again")
    func quotaBannerDismissalIsScopedToSynchro() async throws {
        // GIVEN - both synchros have quota errors, and synchro A is restored on startup
        let fixture = try await Fixture(selectedSynchroDbId: CacheData.expectedSynchroDbId)
        let quotaErrorInfo = Fixture.makeQuotaExceededErrorInfo(
            synchroDbId: CacheData.expectedSynchroDbId,
            dbId: 41001
        )
        let quotaErrorInfoB = Fixture.makeQuotaExceededErrorInfo(
            synchroDbId: Fixture.synchroBDbId,
            dbId: 41002
        )
        try await fixture.cache.addOrUpdateError(quotaErrorInfo)
        try await fixture.cache.addOrUpdateError(quotaErrorInfoB)

        let viewModel = MainViewModel()
        await waitFor(
            viewModel.isQuotaExceededBannerVisible(),
            "The quota banner should appear for the selected synchro"
        )

        // WHEN - the user dismisses the banner on synchro A
        viewModel.dismissQuotaExceededBanner()

        // THEN - it is hidden on synchro A
        #expect(!viewModel.isQuotaExceededBannerVisible())

        viewModel.setCurrentSynchro(UISynchro(synchro: Fixture.synchroB))
        await waitFor(
            viewModel.currentSynchro?.dbId == Int(Fixture.synchroBDbId) &&
                viewModel.currentSynchroErrors.contains { $0.id == quotaErrorInfoB.id } &&
                viewModel.isQuotaExceededBannerVisible(),
            "Selecting synchro B should show its quota banner"
        )

        viewModel.setCurrentSynchro(UISynchro(synchro: CacheData.expectedSynchro))
        await waitFor(viewModel.currentSynchro?.dbId == Int(CacheData.expectedSynchroDbId), "Selecting synchro A should succeed")
        await waitFor(
            viewModel.currentSynchroErrors.contains { $0.id == quotaErrorInfo.id },
            "Synchro A's quota error should be observed again"
        )
        // Dismissing synchro A's banner must remain effective when switching back.
        #expect(!viewModel.isQuotaExceededBannerVisible())

        // WHEN - the server reports the same quota error again: it keeps its id and refreshes its time
        let recurringQuotaErrorInfo = Fixture.makeQuotaExceededErrorInfo(
            synchroDbId: CacheData.expectedSynchroDbId,
            dbId: quotaErrorInfo.dbId,
            time: quotaErrorInfo.time + 60
        )
        try await fixture.cache.addOrUpdateError(recurringQuotaErrorInfo)

        // THEN - the banner is shown again
        await waitFor(
            viewModel.isQuotaExceededBannerVisible(),
            "A recurring quota error should show the banner again"
        )

        // A non-quota error should take precedence over the quota banner.
        let otherErrorInfo = Fixture.makeErrorInfo(
            synchroDbId: CacheData.expectedSynchroDbId,
            dbId: 41003,
            exitCause: .Unknown
        )
        try await fixture.cache.addOrUpdateError(otherErrorInfo)
        await waitFor(
            !viewModel.isQuotaExceededBannerVisible(),
            "The quota banner should hide when a non-quota error is added"
        )
        withExtendedLifetime(fixture) {}
    }

    @Test("Removing a quota error keeps the banner visible while other quota errors remain")
    func removingQuotaErrorKeepsBannerVisibleWhileQuotaErrorsRemain() async throws {
        let fixture = try await Fixture(selectedSynchroDbId: CacheData.expectedSynchroDbId)
        let firstError = Fixture.makeQuotaExceededErrorInfo(synchroDbId: CacheData.expectedSynchroDbId, dbId: 42001)
        let secondError = Fixture.makeQuotaExceededErrorInfo(synchroDbId: CacheData.expectedSynchroDbId, dbId: 42002)
        try await fixture.cache.addOrUpdateError(firstError)
        try await fixture.cache.addOrUpdateError(secondError)

        let viewModel = MainViewModel()
        await waitFor(viewModel.isQuotaExceededBannerVisible(), "The quota banner should appear")

        try await fixture.cache.removeError(firstError.dbId)
        await waitFor(
            viewModel.currentSynchroErrors.map(\.id) == [Int(secondError.dbId)],
            "The removed quota error should disappear from the observer"
        )
        #expect(viewModel.isQuotaExceededBannerVisible())

        try await fixture.cache.removeError(secondError.dbId)
        await waitFor(
            !viewModel.isQuotaExceededBannerVisible(),
            "The quota banner should hide after the last quota error is removed"
        )
        withExtendedLifetime(fixture) {}
    }
}
