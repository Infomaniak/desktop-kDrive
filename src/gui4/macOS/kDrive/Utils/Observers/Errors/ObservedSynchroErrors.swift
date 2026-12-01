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
import SwiftUI

@propertyWrapper
struct ObservedSynchroErrors: DynamicProperty {
    @StateObject private var model: UISynchroErrorsModel

    init(synchroDbId: Int? = nil) {
        _model = StateObject(wrappedValue: UISynchroErrorsModel(synchroDbId: synchroDbId))
    }

    var wrappedValue: [UISynchroErrorCategory: [SynchroError]] {
        model.synchroErrors
    }

    var projectedValue: ObservedSynchroErrors {
        self
    }
}

extension [UISynchroErrorCategory: [SynchroError]] {
    /// User-resolvable conflicts are categorized as `.conflicts`, other conflicts stay in `.filesToCheck`.
    var allConflicts: [SynchroError] {
        let resolvableConflicts = self[.conflicts] ?? []
        let otherConflicts = (self[.filesToCheck] ?? []).filter { $0.kind == .conflict }
        return resolvableConflicts + otherConflicts
    }
}

final class UISynchroErrorsModel: ObservableObject {
    private let synchroErrorsObserver: SynchroErrorsObserving

    @Published private(set) var synchroErrors = [UISynchroErrorCategory: [SynchroError]]()

    private var cancellable: AnyCancellable?

    init(synchroDbId: Int? = nil) {
        if synchroDbId != nil {
            synchroErrorsObserver = SynchroErrorsObserver()
        } else {
            @InjectService var observer: SynchroErrorsObserving
            synchroErrorsObserver = observer
        }

        synchroErrors = synchroErrorsObserver.synchroErrors

        cancellable = synchroErrorsObserver.synchroErrorsPublisher
            .receive(on: RunLoop.main)
            .sink { [weak self] output in
                withAnimation {
                    self?.synchroErrors = output
                }
            }

        if let synchroDbId {
            synchroErrorsObserver.observeSynchro(synchroDbId)
        }
    }
}
