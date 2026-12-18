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

import CppInterop

/// The subscription of a drive.
///
/// Computed in kDriveCore because members typed with `KDC.Subscription` are not visible from other modules.
public enum CurrentPlan: Sendable, Hashable {
    case kDriveStandAlone
    case myKSuite
    case myKSuitePlus
    case kSuitePro
}

public extension PackInfo {
    var currentPlan: CurrentPlan? {
        switch subscription {
        case .kDriveStandAlone:
            return .kDriveStandAlone
        case .mykSuite:
            return .myKSuite
        case .mykSuitePlus:
            return .myKSuitePlus
        case .kSuitePro:
            return .kSuitePro
        case .Unknown:
            return nil
        case .EnumEnd:
            ReportHelper.reportToSentryIfProd(message: "PackInfo.currentPlan received EnumEnd case")
            return nil
        @unknown default:
            ReportHelper.reportToSentryIfProd(message: "PackInfo.currentPlan received @unknown case")
            return nil
        }
    }
}
