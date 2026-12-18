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
import Foundation
import InfomaniakDI
import kDriveCore
import kDriveCoreUI
import OrderedCollections

@MainActor
final class MainViewModel: ObservableObject {
    @LazyInjectService private var coherentCache: CoherentCache
    @LazyInjectService private var cacheObservable: CoherentCacheObservable
    @LazyInjectService private var vfsConversionCache: VFSConversionCacheObservable

    @LazyInjectService private var router: MainViewRouter

    @LazyInjectService private var synchroStateObserver: UISynchroStateObserving
    @LazyInjectService private var synchroNodesObserver: UISynchroNodesObserving
    @LazyInjectService private var synchroErrorsObserver: SynchroErrorsObserving

    @Published private(set) var showOnboarding = false
    @Published private(set) var convertingSynchroIds: Set<Int32> = []
    @Published private(set) var currentSynchroErrors: [SynchroError] = []
    /// The server reuses an error's id when it occurs again and only refreshes its date, so a dismissal is tied to both.
    @Published private var dismissedQuotaErrorDates: [SynchroError.ID: Date] = [:]

    var isCurrentSynchroConverting: Bool {
        guard let currentSynchro else { return false }
        return convertingSynchroIds.contains(Int32(currentSynchro.dbId))
    }

    @Published private(set) var currentSynchroContext: UISynchroContext? {
        didSet {
            // Observers reset their state when they start observing, so only restart them when the synchro actually changes.
            guard let currentSynchroContext, currentSynchroContext.synchro.id != oldValue?.synchro.id else {
                return
            }

            synchroStateObserver.observeSynchro(currentSynchroContext.synchro.id)
            synchroNodesObserver.observeSynchro(currentSynchroContext.synchro.id)
            synchroErrorsObserver.observeSynchro(currentSynchroContext.synchro.id)
        }
    }

    var currentSynchroContextPublisher: AnyPublisher<UISynchroContext?, Never> {
        return $currentSynchroContext.eraseToAnyPublisher()
    }

    /// Connected user when no synchro is selected, so the home page can still greet them.
    @Published private var fallbackUser: UIUser?

    var currentUser: UIUser? {
        return currentSynchroContext?.user ?? fallbackUser
    }

    var currentDrive: UIDrive? {
        return currentSynchroContext?.drive
    }

    var currentSynchro: UISynchro? {
        return currentSynchroContext?.synchro
    }

    var currentBlockingError: UIBlockingError? {
        return currentSynchroContext?.blockingError
    }

    private var bindStore = Set<AnyCancellable>()

    init() {
        vfsConversionCache.convertingSynchroIdsPublisher
            .receiveOnMain(store: &bindStore) { [weak self] in
                self?.convertingSynchroIds = $0
            }

        let liveUsers = cacheObservable.usersPublisher.share()
        let cachedUsers = Publishers.task { [coherentCache] in await coherentCache.getUsers() }
            .prefix(untilOutputFrom: liveUsers)

        liveUsers
            .merge(with: cachedUsers)
            .map { $0.values.first.map(UIUser.init(user:)) }
            .removeDuplicates()
            .receiveOnMain(store: &bindStore) { [weak self] in
                self?.fallbackUser = $0
            }

        Task {
            let synchroContexts = await coherentCache.getSynchroContexts()
            handleUpdatedSynchroContexts(UIIndexedSynchroContext(indexedSynchro: synchroContexts))
        }

        cacheObservable.usersPublisher
            .allSynchrosPublisher()
            .map { UIIndexedSynchroContext(indexedSynchro: $0) }
            .removeDuplicates()
            .receiveOnMain(store: &bindStore) { [weak self] synchroContext in
                self?.handleUpdatedSynchroContexts(synchroContext)
            }

        $currentSynchroContext
            .map { $0?.synchro.dbId }
            .removeDuplicates()
            .map { [cacheObservable, coherentCache] synchroDbId in
                Self.synchroErrorsPublisher(
                    synchroDbId: synchroDbId,
                    cacheObservable: cacheObservable,
                    coherentCache: coherentCache
                )
            }
            .switchToLatest()
            // `SynchroError` equality only compares ids, but a recurring error keeps its id and refreshes its date.
            .removeDuplicates { $0.map(\.id) == $1.map(\.id) && $0.map(\.metadata.date) == $1.map(\.metadata.date) }
            .receive(on: RunLoop.main)
            .assign(to: &$currentSynchroErrors)
    }

    /// Publishes the errors of `synchroDbId`: its cached errors first, then every live update.
    private static func synchroErrorsPublisher(
        synchroDbId: Int?,
        cacheObservable: CoherentCacheObservable,
        coherentCache: CoherentCache
    ) -> AnyPublisher<[SynchroError], Never> {
        guard let synchroDbId else {
            return Just([]).eraseToAnyPublisher()
        }

        let liveErrors = cacheObservable.usersPublisher
            .synchroPublisher(dbId: Int32(synchroDbId))
            .removeDuplicates { $0?.errors == $1?.errors }
            .map { synchroErrors(of: $0) }
            .share()
        // The cache only publishes changes, so read the current errors once, unless a live update arrives first.
        let cachedErrors = Publishers.task { await synchroErrors(of: coherentCache.getSynchro(synchroDbId: Int32(synchroDbId))) }
            .prefix(untilOutputFrom: liveErrors)

        return liveErrors
            .merge(with: cachedErrors)
            .prepend([])
            .eraseToAnyPublisher()
    }

    private static func synchroErrors(of synchro: Synchro?) -> [SynchroError] {
        let errorInfos = synchro.map { Array($0.errors.values) } ?? []
        return errorInfos
            .map(SynchroError.init(errorInfo:))
            .sorted { $0.id < $1.id }
    }

    func setCurrentSynchro(_ synchro: UISynchro) {
        Task {
            guard let synchroContext = await coherentCache.getSynchroContext(Int32(synchro.dbId)) else {
                return
            }

            currentSynchroContext = UISynchroContext(synchroContext: synchroContext)
            UserDefaults.standard.selectedSynchroDbId = synchro.dbId
            updateRouterTabForCurrentSynchro()
        }
    }

    func isQuotaExceededBannerVisible() -> Bool {
        guard currentSynchro != nil else { return false }
        return currentSynchroErrors.onlyHasQuotaExceededErrors
            && currentSynchroErrors.contains { dismissedQuotaErrorDates[$0.id] != $0.metadata.date }
    }

    func dismissQuotaExceededBanner() {
        for error in currentSynchroErrors {
            dismissedQuotaErrorDates[error.id] = error.metadata.date
        }
    }

    func loadShowOnboarding() {
        Task {
            let appState = try? await UtilityJobs().getAppState(key: KDC.AppStateKey.ShowV4Onboarding)
            showOnboarding = appState == "1"
        }
    }

    func dismissOnboarding() {
        Task {
            try? await UtilityJobs().setAppState(key: KDC.AppStateKey.ShowV4Onboarding, value: false)
            loadShowOnboarding()
        }
    }

    private func handleUpdatedSynchroContexts(_ context: UIIndexedSynchroContext) {
        updateCurrentSynchro(context)
        updateRouterTabForCurrentSynchro()
    }

    private func updateRouterTabForCurrentSynchro() {
        if currentBlockingError != nil {
            router.setCurrentTab(.blockingError)
        } else if router.currentPath.mainTab == .blockingError {
            router.setCurrentTab(.home)
        }
    }

    private func updateCurrentSynchro(_ context: UIIndexedSynchroContext) {
        guard currentSynchroContext != nil else {
            restoreLastSelection(context)
            return
        }

        guard let currentSynchro, let synchroContext = context[currentSynchro.id] else {
            selectFirstAvailableSynchro(context)
            return
        }

        currentSynchroContext = synchroContext
    }

    private func restoreLastSelection(_ context: UIIndexedSynchroContext) {
        let synchroDbId = UserDefaults.standard.selectedSynchroDbId
        guard let synchroContext = context[synchroDbId] else {
            selectFirstAvailableSynchro(context)
            return
        }

        setCurrentSynchro(synchroContext.synchro)
    }

    private func selectFirstAvailableSynchro(_ context: UIIndexedSynchroContext) {
        guard let firstAvailableSynchroContext = context.values.first else {
            currentSynchroContext = nil
            return
        }

        setCurrentSynchro(firstAvailableSynchroContext.synchro)
    }
}
