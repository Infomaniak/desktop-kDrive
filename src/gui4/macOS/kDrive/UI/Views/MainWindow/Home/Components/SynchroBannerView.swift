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

    private var errors: [SynchroError] {
        return Array(synchroErrors.values.joined())
    }

    var body: some View {
        if errors.onlyHasQuotaExceededErrors {
            if mainViewModel.isQuotaExceededBannerVisible(errors: errors) {
                QuotaExceededInformationBlockView(drive: mainViewModel.currentDrive) {
                    mainViewModel.dismissQuotaExceededBanner()
                }
            }
        } else if !errors.isEmpty {
            SynchroErrorsInformationBlockView(errorCount: errors.count)
        }
    }
}

extension [SynchroError] {
    var onlyHasQuotaExceededErrors: Bool {
        return !isEmpty && allSatisfy { $0.kind == .quotaExceeded }
    }
}
