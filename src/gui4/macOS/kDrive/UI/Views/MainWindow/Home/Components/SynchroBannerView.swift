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

import kDriveCore
import SwiftUI

/// Shows the quota exceeded banner when every synchro error is a quota error, the synchro errors banner otherwise.
struct SynchroBannerView: View {
    @ObservedObject var mainViewModel: MainViewModel
    @ObservedSynchroErrors private var synchroErrors

    let errorCount: Int

    private var errors: [SynchroError] {
        return Array(synchroErrors.values.joined())
    }

    private var onlyHasQuotaExceededErrors: Bool {
        return !errors.isEmpty && errors.allSatisfy { $0.kind == .quotaExceeded }
    }

    private var hasUndismissedQuotaError: Bool {
        return errors.contains { !mainViewModel.dismissedQuotaErrorIds.contains($0.id) }
    }

    var body: some View {
        if onlyHasQuotaExceededErrors {
            if hasUndismissedQuotaError {
                QuotaExceededInformationBlockView(drive: mainViewModel.currentDrive) {
                    mainViewModel.dismissQuotaExceededBanner(errorIds: errors.map(\.id))
                }
            }
        } else if errorCount > 0 {
            SynchroErrorsInformationBlockView(errorCount: errorCount)
        }
    }
}
