/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
using System;
using System.Collections.Generic;
using System.Linq;

namespace Infomaniak.kDrive
{
    internal static class SyncExclusionChanges
    {
        public static int CountNewExclusions(
            IEnumerable<KeyValuePair<string, string>> updatedExclusions,
            IReadOnlyCollection<string> excludedNodeIds,
            IReadOnlyDictionary<string, string> excludedNodePaths)
        {
            return updatedExclusions.Count(exclusion =>
                !excludedNodeIds.Contains(exclusion.Key) &&
                !excludedNodePaths.Values.Any(path =>
                    exclusion.Value.Equals(path, StringComparison.Ordinal) ||
                    exclusion.Value.StartsWith(path + "/", StringComparison.Ordinal) ||
                    exclusion.Value.StartsWith(path + "\\", StringComparison.Ordinal)));
        }
    }
}
