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
using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.Types;
using Infomaniak.kDrive.ViewModels;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.UI.Xaml;
using System.Collections.Generic;
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive.CustomControls
{
    /// <summary>
    /// Non-generic base for lazy-loaded tree items. It exposes the members the shared
    /// <see cref="FolderTreeSelectorBase"/> control needs to manipulate items without knowing
    /// their concrete type (loading state, the loadable node and the lazy child loading entry point).
    /// </summary>
    public abstract class LazyLoadedTreeItemBase : UISafeObservableObject, System.IDisposable
    {
        #region Private fields
        private bool _isLoadingChildren = false;
        private bool _childrenLoaded = false;
        private bool _disposed = false;
        #endregion

        #region Public properties
        public bool IsLoadingChildren
        {
            get => _isLoadingChildren;
            protected set => SetPropertyInUIThread(ref _isLoadingChildren, value);
        }

        public bool ChildrenLoaded
        {
            get => _childrenLoaded;
            protected set => SetPropertyInUIThread(ref _childrenLoaded, value);
        }

        private Node? _node;
        private bool? _isSelected;

        // Node whose sub folders / size should be loaded, or null when this item has no real node yet
        // (e.g. a temporary item created while the user types a new folder name).
        public Node? Node
        {
            get => _node;
            protected set => SetPropertyInUIThread(ref _node, value);
        }

        public virtual bool? IsSelected
        {
            get => _isSelected;
            set => SetPropertyInUIThread(ref _isSelected, value);
        }

        public bool IsCommonDocuments { get => Node is not null && Node.ParentNodeId == App.Constants.Sync.RootNodeId && Node.Name == App.Constants.Sync.CommonDocumentsFolderName; }

        public bool IsShared { get => Node is not null && Node.ParentNodeId == App.Constants.Sync.RootNodeId && Node.Name == App.Constants.Sync.SharedFolderName; }
        public string IconUri
        {
            get
            {
                string ressourceKey = "";
                if (IsCommonDocuments)
                    ressourceKey = "Infomaniak.DS.Icons.Documents.folder-users";
                else if (IsShared)
                    ressourceKey = "Infomaniak.DS.Icons.Documents.folder-share";
                else
                    ressourceKey = "Infomaniak.DS.Icons.Documents.folder-outline";


                var application = Application.Current;
                if (application is not null && application.Resources.ContainsKey(ressourceKey))
                    return application.Resources[ressourceKey] as string ?? "";
                return "";
            }
        }
        #endregion

        // Lazy load direct child directories.
        public abstract Task LoadImmediateChildrenAsync(CancellationToken cancellationToken);

        public void Dispose()
        {
            if (_disposed)
                return;

            _disposed = true;

            DisposeManagedResources();
            DisposeChildren();
        }

        // Recursively dispose the typed children collection owned by the derived class.
        protected abstract void DisposeChildren();

        // Hook letting derived items release their own resources before children are disposed.
        protected virtual void DisposeManagedResources()
        {
        }
    }

    /// <summary>
    /// Base class shared by the tree items of <see cref="SyncExclusionSelector"/> and
    /// <see cref="RemoteLocationSelector"/>. It centralizes the concurrency-safe, cancellable
    /// lazy loading of direct child directories as well as the recursive disposal logic.
    /// Concrete items only have to expose their drive context and provide a factory for children.
    /// </summary>
    public abstract class LazyLoadedTreeItem<TSelf> : LazyLoadedTreeItemBase
        where TSelf : LazyLoadedTreeItem<TSelf>
    {
        #region Public properties
        public SortedObservableCollection<TSelf> Children { get; } = new(IsBefore);
        public TSelf? ParentItem { get; }
        #endregion

        // Ordering: temporary items (no node), common documents, shared folder, alphabetical, then access denied folders.
        private static int SortRank(TSelf item)
        {
            if (item.Node is null)
                return 0;
            if (item.IsCommonDocuments)
                return 1;
            if (item.IsShared)
                return 2;
            if (item.Node.AccessDenied)
                return 4;
            return 3;
        }

        private static bool IsBefore(TSelf a, TSelf b)
        {
            int rankA = SortRank(a);
            int rankB = SortRank(b);
            if (rankA != rankB)
                return rankA < rankB;
            return string.Compare(a.Node?.Name, b.Node?.Name, System.StringComparison.CurrentCultureIgnoreCase) < 0;
        }

        protected LazyLoadedTreeItem(TSelf? parentItem)
        {
            ParentItem = parentItem;
        }

        #region Abstract members
        // Drive context used to fetch the children from the server.
        protected abstract DbId UserDbId { get; }
        protected abstract DriveId DriveId { get; }

        // Factory creating a concrete child item for the given node.
        protected abstract TSelf CreateChild(Node node);
        #endregion

        // Lazy load direct child directories
        public override async Task LoadImmediateChildrenAsync(CancellationToken cancellationToken)
        {
            if (ChildrenLoaded || Node is null || Node.AccessDenied || IsLoadingChildren)
                return;

            IsLoadingChildren = true;
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            List<Node>? nodes = await commService.GetSubFolders(UserDbId, DriveId, Node.NodeId, cancellationToken);
            if (nodes is null)
            {
                if (!cancellationToken.IsCancellationRequested)
                {
                    Logger.LogError("Failed to load child folders.");
                    Utility.ShowUnexpectedErrorTeachingTip();
                }
                ChildrenLoaded = true;
                IsLoadingChildren = false;
                return;
            }

            foreach (Node child in nodes)
                await Utility.RunOnUIThread(() => Children.Add(CreateChild(child)));
            ChildrenLoaded = true;
            IsLoadingChildren = false;
        }

        protected override void DisposeChildren()
        {
            foreach (var child in Children)
            {
                child.Dispose();
            }
            Children.Clear();
        }
    }
}
