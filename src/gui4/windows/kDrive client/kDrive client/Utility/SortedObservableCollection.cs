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
using System.Collections.ObjectModel;

namespace Infomaniak.kDrive
{
    /// <summary>
    /// An <see cref="ObservableCollection{T}"/> that keeps its items sorted.
    /// By default, items are ordered using <see cref="Comparer{T}.Default"/> (i.e. the natural "less than" ordering of <typeparamref name="T"/>).
    /// A custom "less than" function can be provided to override the ordering.
    /// Insertion is stable: an item equal to existing items is inserted after them.
    /// </summary>
    public class SortedObservableCollection<T> : ObservableCollection<T>
    {
        private readonly Func<T, T, bool> _lessThan;

        public SortedObservableCollection()
            : this(DefaultLessThan)
        {
        }

        public SortedObservableCollection(Func<T, T, bool> lessThan)
        {
            _lessThan = lessThan ?? throw new ArgumentNullException(nameof(lessThan));
        }

        public SortedObservableCollection(IEnumerable<T> items)
            : this(items, DefaultLessThan)
        {
        }

        public SortedObservableCollection(IEnumerable<T> items, Func<T, T, bool> lessThan)
            : this(lessThan)
        {
            ArgumentNullException.ThrowIfNull(items);
            foreach (var item in items)
            {
                Add(item);
            }
        }

        private static bool DefaultLessThan(T a, T b) => Comparer<T>.Default.Compare(a, b) < 0;

        // The requested index is ignored: items are always inserted at their sorted position.
        protected override void InsertItem(int index, T item)
        {
            base.InsertItem(FindInsertionIndex(item), item);
        }

        protected override void SetItem(int index, T item)
        {
            RemoveItem(index);
            InsertItem(index, item);
        }

        protected override void MoveItem(int oldIndex, int newIndex)
        {
            throw new NotSupportedException("Items of a SortedObservableCollection cannot be moved manually.");
        }

        /// <summary>
        /// Re-positions the given item, to be called when a property affecting its ordering has changed.
        /// </summary>
        public void Reposition(T item)
        {
            int oldIndex = IndexOf(item);
            if (oldIndex < 0)
            {
                return;
            }

            CheckReentrancy();
            Items.RemoveAt(oldIndex);
            int newIndex = FindInsertionIndex(item);
            Items.Insert(newIndex, item);
            if (oldIndex != newIndex)
            {
                OnCollectionChanged(new System.Collections.Specialized.NotifyCollectionChangedEventArgs(
                    System.Collections.Specialized.NotifyCollectionChangedAction.Move, item, newIndex, oldIndex));
            }
        }

        private int FindInsertionIndex(T item)
        {
            int low = 0;
            int high = Count;
            while (low < high)
            {
                int mid = low + (high - low) / 2;
                if (_lessThan(item, this[mid]))
                {
                    high = mid;
                }
                else
                {
                    low = mid + 1;
                }
            }
            return low;
        }
    }
}
