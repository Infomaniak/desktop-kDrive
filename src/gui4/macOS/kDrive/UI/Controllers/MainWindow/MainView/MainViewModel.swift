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
    @Published private var quotaExceededBannerDismissedSynchroIds: Set<UISynchro.ID> = []

    private var shouldIgnoreNextSynchroErrorsUpdate = false
    private var quotaErrorIdsBySynchroId = [UISynchro.ID: Set<Int>]()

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
            shouldIgnoreNextSynchroErrorsUpdate = true
            synchroErrorsObserver.observeSynchro(currentSynchroContext.synchro.id)
        }
    }

    var currentSynchroContextPublisher: AnyPublisher<UISynchroContext?, Never> {
        return $currentSynchroContext.eraseToAnyPublisher()
    }

    var currentUser: UIUser? {
        return currentSynchroContext?.user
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

        synchroErrorsObserver.synchroErrorsPublisher
            .receiveOnMain(store: &bindStore) { [weak self] errors in
                self?.handleUpdatedSynchroErrors(errors)
            }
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

    func isQuotaExceededBannerVisible(errors: [SynchroError]) -> Bool {
        guard let currentSynchro else { return false }
        let displayedErrorIds = Set(errors.map(\.id))
        let observedErrors = Array(synchroErrorsObserver.synchroErrors.values.joined())
        let observedErrorIds = Set(observedErrors.map(\.id))
        guard displayedErrorIds.isSubset(of: observedErrorIds) else { return false }

        let newlyObservedErrors = observedErrors.filter { !displayedErrorIds.contains($0.id) }
        guard newlyObservedErrors.allSatisfy({ $0.kind == .quotaExceeded }) else { return false }

        return errors.onlyHasQuotaExceededErrors && !quotaExceededBannerDismissedSynchroIds.contains(currentSynchro.id)
    }

    func dismissQuotaExceededBanner() {
        guard let currentSynchro else { return }
        quotaExceededBannerDismissedSynchroIds.insert(currentSynchro.id)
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

    private func handleUpdatedSynchroErrors(_ errors: [UISynchroErrorCategory: [SynchroError]]) {
        guard let currentSynchro else { return }

        if shouldIgnoreNextSynchroErrorsUpdate {
            shouldIgnoreNextSynchroErrorsUpdate = false
            return
        }

        let quotaErrorIds = Set(errors.values.joined().filter { $0.kind == .quotaExceeded }.map(\.id))
        let previousQuotaErrorIds = quotaErrorIdsBySynchroId[currentSynchro.id, default: []]

        if !quotaErrorIds.subtracting(previousQuotaErrorIds).isEmpty {
            quotaExceededBannerDismissedSynchroIds.remove(currentSynchro.id)
        }

        quotaErrorIdsBySynchroId[currentSynchro.id] = quotaErrorIds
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
            return
        }

        setCurrentSynchro(firstAvailableSynchroContext.synchro)
    }
}
