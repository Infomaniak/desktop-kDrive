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
import kDriveCoreUI

typealias MainViewRouter = ViewRouter<MainViewTab>

extension SidebarItem {
    var mainViewTab: MainViewTab? {
        switch self {
        case .home:
            return .home
        case .activities:
            return .activities
        case .storage:
            return .storage
        default:
            return nil
        }
    }
}

enum MainViewTab: RouterTab {
    case home
    case activities
    case storage
    case blockingError

    var rootPath: MainViewDetail {
        switch self {
        case .home:
            return .home
        case .activities:
            return .activities
        case .storage:
            return .storage
        case .blockingError:
            return .blockingError
        }
    }
}

enum MainViewDetail: RouterDetail {
    case home
    case activities
    case storage
    case blockingError

    case errors

    case quickConflictsResolution(synchroDbId: Int)
    case conflictsList(synchroDbId: Int)
}
