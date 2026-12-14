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
using DynamicData;
using DynamicData.Binding;
using Infomaniak.kDrive.Analytics;
using Infomaniak.kDrive.ServerCommunication.Interfaces;
using Infomaniak.kDrive.Types;
using Infomaniak.kDrive.ViewModels;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.Linq;
using System.Reactive.Disposables;
using System.Threading;
using System.Threading.Tasks;

namespace Infomaniak.kDrive.CustomControls
{
    /*
    //  SyncExclusionSelector: A UI control for managing which remote folders are EXCLUDED from synchronization.
    //  
    //  Purpose:
    //  Allows users to define a blacklist of remote folders (and their contents) that should NOT be synced locally.
    //  The UI presents a tree view of the remote folder hierarchy, with tri-state checkboxes for inclusion/exclusion.
    //  
    //  Tree Structure & Behavior:
    //  - Displays only directories (no files) in a hierarchical tree.
    //  - Each folder has a tri-state checkbox:
    //      • Checked: Included in sync -> all descendants are implicitly included.
    //      • Unchecked: Excluded from sync -> all descendants are implicitly excluded.
    //      • Indeterminate (-): Mixed state — some descendants are excluded, some are included.
    //  
    //  Persistence & State Management:
    //  - On load: Fetches the current list of excluded node IDs + their paths from the server.
    //  - UI tree is built and tri-state states are computed from this exclusion map.
    //  - User changes are tracked locally; no server calls until SaveChanges() is called.
    //  - HasPendingChanges becomes true when UI differs from the original server state.
    //  - SaveChanges(): Uploads the new list of excluded node IDs (unselected nodes).
    //  - CancelChanges(): Reverts UI to original server state.
    //  
    //  Notes:
    //  - The root folder cannot be excluded.
    //  - Children are lazily loaded on expand (TreeView_Expanding).
    //  - File size is lazily loaded on view (SizeContentLoader_DataContextChanged).
    //  - HasPendingChanges is updated automatically when selections change.
    //  - Uses DynamicData for reactive collections and binding.
    //  - AccessDenied nodes are read-only and cannot be modified.
    */
    public sealed partial class SyncExclusionSelector : FolderTreeSelectorBase
    {
        #region Private fields
        private readonly IAnalyticsService _analyticsService = App.ServiceProvider.GetRequiredService<IAnalyticsService>();

        // Node IDs currently excluded on the server for this sync
        private List<NodeId> _excludedNodeIds = [];

        // Node IDs currently excluded on the server for this sync, but for which we were unable to fetch the path.
        // They are included in every save to avoid unintentionally unblacklisting directories due to transient errors.
        private List<NodeId> _unprocessableExcludedNodeIds = [];

        // Map of excluded node id -> full remote path (needed to infer exclusion state for unloaded descendants)
        private readonly Dictionary<NodeId, string> _excludedNodePathsMap = [];

        // Root level items displayed in the TreeView (children of the logical root folder)
        private readonly ObservableCollection<TreeItem> _rootLevelItems = [];
        #endregion

        #region Constructor / lifecycle
        public SyncExclusionSelector()
        {
            InitializeComponent();
            EnableTreeScrollChaining();
        }

        #endregion

        #region Abstract overrides
        protected override TreeView FolderTreeView => FolderTree;
        #endregion

        #region Dependency Properties
        private DbId UserDbId
        {
            get => (DbId)GetValue(UserDbIdProperty);
            set => SetValue(UserDbIdProperty, value);
        }
        public static readonly DependencyProperty UserDbIdProperty =
            DependencyProperty.Register(nameof(UserDbId), typeof(DbId), typeof(SyncExclusionSelector), new PropertyMetadata(null));

        private DriveId DriveId
        {
            get => (DriveId)GetValue(DriveIdProperty);
            set => SetValue(DriveIdProperty, value);
        }
        public static readonly DependencyProperty DriveIdProperty =
            DependencyProperty.Register(nameof(DriveId), typeof(DriveId), typeof(SyncExclusionSelector), new PropertyMetadata(null));

        private NodeId RemoteRootNodeId
        {
            get => (NodeId)GetValue(RemoteNodeIdProperty);
            set => SetValue(RemoteNodeIdProperty, value);
        }
        public static readonly DependencyProperty RemoteNodeIdProperty =
            DependencyProperty.Register(nameof(RemoteRootNodeId), typeof(NodeId), typeof(SyncExclusionSelector), new PropertyMetadata(""));

        public ISync? Sync
        {
            get => (ISync?)GetValue(SyncProperty);
            set
            {
                SetValue(SyncProperty, value);
                if (value is not null)
                {
                    DriveId = value.Drive.DriveId;
                    UserDbId = value.Drive.UserDbId;
                    RemoteRootNodeId = value.RemoteNodeId;
                }
            }
        }
        public static readonly DependencyProperty SyncProperty =
            DependencyProperty.Register(nameof(Sync), typeof(ISync), typeof(SyncExclusionSelector), new PropertyMetadata(null, OnSyncChanged));

        public bool HasPendingChanges
        {
            get => (bool)GetValue(HasPendingChangesProperty);
            set
            {
                SetValue(HasPendingChangesProperty, value);
                if (CanShowSaveMenu)
                    ShowSaveMenu = value;
            }
        }
        public static readonly DependencyProperty HasPendingChangesProperty =
            DependencyProperty.Register(nameof(HasPendingChanges), typeof(bool), typeof(SyncExclusionSelector), new PropertyMetadata(false));

        public bool HasSubDirectory
        {
            get => (bool)GetValue(HasSubDirectoryProperty);
            set => SetValue(HasSubDirectoryProperty, value);

        }
        public static readonly DependencyProperty HasSubDirectoryProperty =
            DependencyProperty.Register(nameof(HasSubDirectory), typeof(bool), typeof(SyncExclusionSelector), new PropertyMetadata(false));

        public bool CanShowSaveMenu
        {
            get => (bool)GetValue(CanShowSaveMenuProperty);
            set
            {
                SetValue(CanShowSaveMenuProperty, value);
                if (!value)
                    ShowSaveMenu = false;
            }
        }

        public static readonly DependencyProperty CanShowSaveMenuProperty =
            DependencyProperty.Register(nameof(CanShowSaveMenu), typeof(bool), typeof(SyncExclusionSelector), new PropertyMetadata(false));

        // Internal root item
        private TreeItem? RootTreeItem
        {
            get => (TreeItem?)GetValue(RootTreeItemProperty);
            set => SetValue(RootTreeItemProperty, value);
        }
        private static readonly DependencyProperty RootTreeItemProperty =
            DependencyProperty.Register(nameof(RootTreeItem), typeof(TreeItem), typeof(SyncExclusionSelector), new PropertyMetadata(null));

        public bool ShowSaveMenu
        {
            get => (bool)GetValue(ShowSaveMenuProperty);
            set => SetValue(ShowSaveMenuProperty, value);
        }
        public static readonly DependencyProperty ShowSaveMenuProperty =
            DependencyProperty.Register(nameof(ShowSaveMenu), typeof(bool), typeof(SyncExclusionSelector), new PropertyMetadata(false));

        #endregion

        #region Public methods
        public async Task SaveChanges(XamlRoot? dialogXamlRoot = null)
        {
            if (IsLoading)
                return;

            if (Sync is null)
            {
                Logger.LogError("Cannot save sync exclusion changes: Sync is null.");
                Utility.ShowUnexpectedErrorTeachingTip();
                return;
            }

            if (RootTreeItem is null)
            {
                Logger.LogError("Cannot save sync changes: RootTreeItem is null.");
                Utility.ShowUnexpectedErrorTeachingTip();
                return;
            }

            var updatedExclusionListWithPaths = GetExcludedNodesWithPaths();
            var updatedExclusionList = updatedExclusionListWithPaths.Select(pair => pair.Key).ToList();
            updatedExclusionList.AddRange(_unprocessableExcludedNodeIds);

            if (Sync is NewSync tmpSync)
            {
                _analyticsService.TrackClick(Analytics.Keys.Category.ExclusionSelector, Analytics.Keys.EventName.Confirm);
                tmpSync.ExcludedNodeIds.Clear();
                tmpSync.ExcludedNodeIds.AddRange(updatedExclusionList);
                return;
            }

            if (Sync is not ViewModels.Sync dbSync)
            {
                Logger.LogError("Cannot save sync exclusion changes: Unsupported Sync type.");
                Utility.ShowUnexpectedErrorTeachingTip();
                return;
            }

            var newExclusionsCount = SyncExclusionChanges.CountNewExclusions(updatedExclusionListWithPaths, _excludedNodeIds, _excludedNodePathsMap);
            if (!await ConfirmNewExclusionsAsync(newExclusionsCount, dialogXamlRoot ?? XamlRoot))
                return;

            await SaveExcludedNodeIdsAsync(dbSync, updatedExclusionList);
        }

        public async Task CancelChanges()
        {
            HasPendingChanges = false;
            _analyticsService.TrackClick(Analytics.Keys.Category.ExclusionSelector, Analytics.Keys.EventName.Cancel);
            await ReloadAsync();
        }

        #endregion

        #region Saving helpers
        private async Task<bool> ConfirmNewExclusionsAsync(int newExclusionsCount, XamlRoot dialogXamlRoot)
        {
            if (newExclusionsCount == 0)
                return true;

            var localizer = kDrive.Localizer.Instance;
            ContentDialog dialog = new ContentDialog
            {
                Title = localizer.GetStringWithPlural("dialogExcludedFoldersDeletionTitle", newExclusionsCount, newExclusionsCount),
                Content = localizer.GetStringWithPlural("dialogExcludedFoldersDeletionDescription", newExclusionsCount),
                PrimaryButtonText = localizer.GetString("buttonDeleteAndSave"),
                SecondaryButtonText = localizer.GetString("buttonCancel"),
                DefaultButton = ContentDialogButton.Secondary,
                XamlRoot = dialogXamlRoot
            };

            dialog.Closing += (_, args) => args.Cancel = args.Result == ContentDialogResult.None;

            if (await dialog.ShowAsync() == ContentDialogResult.Primary)
                return true;

            Logger.LogInfo("User canceled saving sync exclusion changes.");
            return false;
        }

        private async Task SaveExcludedNodeIdsAsync(ViewModels.Sync sync, List<NodeId> excludedNodeIds)
        {
            IsLoading = true;
            try
            {
                _analyticsService.TrackClick(Analytics.Keys.Category.ExclusionSelector, Analytics.Keys.EventName.Confirm);
                if (!await sync.SetExcludedNodeIds(excludedNodeIds))
                {
                    Logger.LogWarning("Failed to save BlacklistedNodeIdList");
                    Utility.ShowUnexpectedErrorTeachingTip();
                    return;
                }

                await ReloadAsync();
            }
            finally
            {
                IsLoading = false;
            }
        }
        #endregion

        #region Exclusion computation helpers
        private List<KeyValuePair<NodeId, string>> GetExcludedNodesWithPaths()
        {
            List<KeyValuePair<NodeId, string>> excluded = [];
            foreach (var item in _rootLevelItems)
            {
                excluded.AddRange(GetExcludedDescendantNodeIds(item));
            }
            return excluded;
        }

        // Recursively accumulate excluded node IDs.
        private List<KeyValuePair<NodeId, string>> GetExcludedDescendantNodeIds(TreeItem parent)
        {
            if (parent.Node is null || parent.Node.AccessDenied)
                return [];

            if (parent.IsSelected is not null) // If the parent is explicitly included or excluded (ie. not indeterminate)
            {
                if (parent.IsSelected == false) // Explicitly excluded -> all descendants implicitly excluded
                    return [new KeyValuePair<NodeId, string>(parent.Node.NodeId, parent.Node.Path)];
                else // Explicitly included -> descendants included
                    return [];
            }
            else if (parent.ChildrenLoaded) // Indeterminate and children loaded: evaluate children individually
            {
                List<KeyValuePair<NodeId, string>> excluded = [];
                foreach (var child in parent.Children)
                {
                    excluded.AddRange(GetExcludedDescendantNodeIds(child));
                }
                if (excluded.Count == 0)
                    Logger.LogError($"Logic error: parent node {parent.Node.NodeId} - {parent.Node.Name} is indeterminate but all children are selected.",
                        "SyncExclusionSelector: Inconsistent parent node selection state");
                return excluded;
            }
            else
            {
                // Indeterminate but children not loaded: look up exclusion map for any descendant path starting with this path
                List<KeyValuePair<NodeId, string>> excluded = [.. _excludedNodePathsMap.Where(pair => pair.Value.StartsWith(parent.Node.Path))];
                if (excluded.Count == 0)
                    Logger.LogError($"Logic error: parent node {parent.Node.NodeId} - {parent.Node.Name} is indeterminate but all children are selected.",
                        "SyncExclusionSelector: Inconsistent parent node selection state");
                return excluded;
            }
        }
        #endregion

        #region DependencyProperty change handlers
        private static async void OnSyncChanged(DependencyObject d, DependencyPropertyChangedEventArgs e)
        {
            if (d is SyncExclusionSelector control && control.IsLoaded)
                await control.ReloadAsync();
        }
        #endregion

        #region Loading / refreshing
        // Clear all tree items and dispose them
        protected override void ClearAllTreeItems()
        {
            if (RootTreeItem is not null)
            {
                RootTreeItem.Dispose();
                RootTreeItem = null;
            }
            foreach (var item in _rootLevelItems)
            {
                item.Dispose();
            }
            _rootLevelItems.Clear();
        }

        // Refresh exclusion map before rebuilding the tree
        protected override Task<bool> RefreshDataBeforeBuildAsync() => RefreshExcludedNodesAsync();

        // (Re)build root level items under the logical root folder using current exclusion map
        protected override async Task BuildRootLevelItemsAsync()
        {

            ClearAllTreeItems();

            // Logical root node
            Node rootNode = new Node(RemoteRootNodeId, "", -1, "", "", UserDbId, DriveId, false);
            RootTreeItem = new TreeItem(rootNode, UserDbId, DriveId, null, _excludedNodePathsMap);

            try
            {
                await RootTreeItem.LoadImmediateChildrenAsync(CancellationTokenSource.Token);
            }
            catch (OperationCanceledException)
            {
                Logger.LogInfo("Loading root tree item children was canceled.");
                return;
            }
            catch (Exception ex)
            {
                Logger.LogError($"Failed to load root tree item children: {ex.Message}", "SyncExclusionSelector: Failed to load root tree item children");
                Utility.ShowUnexpectedErrorTeachingTip();
                return;
            }

            HasSubDirectory = RootTreeItem.Children.Any();
            _rootLevelItems.AddRange(RootTreeItem.Children);
            List<Task> tasks = new List<Task>();
            foreach (var item in _rootLevelItems)
            {
                tasks.Add(item.LoadImmediateChildrenAsync(CancellationTokenSource.Token));
            }
            await Task.WhenAll(tasks);
            HasPendingChanges = false;
        }

        // Refresh exclusion map from server
        private async Task<bool> RefreshExcludedNodesAsync()
        {
            _excludedNodeIds.Clear();
            if (Sync is null)
            {
                Logger.LogError("Cannot refresh excluded nodes: Sync is null.");
                return false;
            }

            var res = await Sync.GetExcludedNodeIds();
            if (res is null)
            {
                Logger.LogWarning("Failed to load blaklisted node ids");
                _excludedNodeIds.Clear();
                return false;
            }
            _excludedNodeIds = res;
            await RefreshExcludedNodePathsAsync();
            return true;
        }

        // Ensure path map for excluded nodes is up to date (add new)
        private async Task RefreshExcludedNodePathsAsync()
        {
            var commService = App.ServiceProvider.GetRequiredService<IServerCommService>();
            async Task loadPath(NodeId nodeId)
            {
                if (nodeId is null)
                {
                    Logger.LogError("Cannot load path for null nodeId.");
                    return;
                }

                var getNodeInfoResult = await commService.GetNodeInfo(UserDbId, DriveId, nodeId, CancellationToken.None);
                if (getNodeInfoResult.IsSuccess && getNodeInfoResult.Node is not null)
                {
                    _excludedNodePathsMap.TryAdd(nodeId, getNodeInfoResult.Node.Path);
                    return;
                }
                _excludedNodePathsMap.Remove(nodeId); // Remove from exclusion list if we cannot fetch its path
                _unprocessableExcludedNodeIds.Add(nodeId);

                string logMessage = $"Failed to load node info for nodeId: {nodeId} - Code : {getNodeInfoResult.Code} Cause: {getNodeInfoResult.Cause}. Node will be removed from exclusion list.";
                switch (getNodeInfoResult.Cause)
                {
                    case ExitCause.FileAccessError:
                    case ExitCause.NotFound:
                        Logger.LogInfo(logMessage);
                        return;
                    default:
                        Logger.LogWarning(logMessage, "SyncExclusionSelector: Failed to load node info");
                        return;
                }
            }

            var newExcludedNodePathsMap = _excludedNodePathsMap.Where(pair => _excludedNodeIds.Contains(pair.Key)).ToDictionary(); // Remove all the nodes that are not blacklisted anymore.
            _excludedNodePathsMap.Clear(); // Cannot just use "=" because of references held by TreeItems.
            _unprocessableExcludedNodeIds.Clear();

            foreach (var pair in newExcludedNodePathsMap)
            {
                _excludedNodePathsMap.TryAdd(pair.Key, pair.Value);
            }

            // Fetch path for newly excluded nodes
            List<Task> loadTasks = [];
            foreach (var nodeId in _excludedNodeIds.Where(id => !_excludedNodePathsMap.ContainsKey(id)))
            {
                loadTasks.Add(loadPath(nodeId));
            }
            await Task.WhenAll(loadTasks);
        }
        #endregion

        #region Checkbox event handlers

        private void CheckBox_Click(object sender, RoutedEventArgs e)
        {
            Logger.LogDebug("CheckBox_Click event triggered.");
            if (e.OriginalSource is CheckBox checkBox)
            {
                if (checkBox.IsChecked == true)
                {
                    CheckBox_Checked(sender);
                    _analyticsService.TrackClick(Analytics.Keys.Category.ExclusionSelector, Analytics.Keys.EventName.SelectDir);
                }
                else if (checkBox.IsChecked == false)
                {
                    CheckBox_Unchecked(sender);
                    _analyticsService.TrackClick(Analytics.Keys.Category.ExclusionSelector, Analytics.Keys.EventName.UnselectDir);
                }
                else
                {
                    CheckBox_Indeterminate(sender);
                    _analyticsService.TrackClick(Analytics.Keys.Category.ExclusionSelector, Analytics.Keys.EventName.UnselectDir);
                }
            }
        }

        private void CheckBox_Checked(object sender)
        {
            var treeItem = ExtractTreeItemFromSender(sender);
            if (treeItem is not null)
            {
                SelectAllDescendants(treeItem, true);
                if (!IsLoading)
                    UpdateHasPendingChanges();
            }
        }

        private void CheckBox_Unchecked(object sender)
        {
            var treeItem = ExtractTreeItemFromSender(sender);
            if (treeItem is not null)
            {
                if (treeItem.ParentItem is null) // The root of the drive cannot be excluded
                {
                    CheckBox_Checked(sender);
                    return;
                }

                DeselectAllDescendants(treeItem, true);
                if (!IsLoading)
                    UpdateHasPendingChanges();
            }
        }

        private void CheckBox_Indeterminate(object sender)
        {
            var treeItem = ExtractTreeItemFromSender(sender);
            if (treeItem is not null)
            {
                DeselectAllDescendants(treeItem, false);
                treeItem.IsSelected = false;
                if (!IsLoading)
                    UpdateHasPendingChanges();
            }
        }
        #endregion

        #region Selection propagation helpers
        private static TreeItem? ExtractTreeItemFromSender(object sender)
        {
            var control = sender as Control;
            return control?.DataContext as TreeItem;
        }

        private static void SelectAllDescendants(TreeItem parent, bool selectParent = false)
        {
            if (parent.Node is not null && parent.Node.AccessDenied)
                return;

            foreach (var child in parent.Children)
            {
                SelectAllDescendants(child, true);
            }

            if (selectParent)
                parent.IsSelected = true;
        }

        private static void DeselectAllDescendants(TreeItem parent, bool deselectParent = false)
        {
            if (parent.Node is not null && parent.Node.AccessDenied)
                return;

            foreach (var child in parent.Children)
            {
                DeselectAllDescendants(child, true);
            }

            if (deselectParent)
                parent.IsSelected = false;
        }
        #endregion

        #region Misc UI helpers

        // Recompute HasPendingChanges by comparing current excluded ids with original server exclusion set
        private void UpdateHasPendingChanges()
        {
            if (RootTreeItem is null)
            {
                Logger.LogError("Cannot update HasPendingChanges: RootTreeItem is null.");
                HasPendingChanges = false;
                return;
            }
            var currentExcluded = GetExcludedDescendantNodeIds(RootTreeItem).Select(pair => pair.Key).ToList();
            currentExcluded.AddRange(_unprocessableExcludedNodeIds);
            var currentSet = new HashSet<string>(currentExcluded);
            var excludedSet = new HashSet<string>(_excludedNodeIds);
            HasPendingChanges = !currentSet.SetEquals(excludedSet);
        }

        private async void SaveSyncSelection_click(object sender, Microsoft.UI.Xaml.RoutedEventArgs e)
        {
            Control? control = sender as Control;
            if (control is not null)
                control.IsEnabled = false;

            try
            {
                await SaveChanges();
            }
            finally
            {
                if (control is not null)
                    control.IsEnabled = true;
            }
        }

        private async void CancelSyncSelection_click(object sender, Microsoft.UI.Xaml.RoutedEventArgs e)
        {
            Control? control = sender as Control;
            if (control is not null)
                control.IsEnabled = false;

            await CancelChanges();

            if (control is not null)
                control.IsEnabled = true;
        }

        #endregion
    }

    /// <summary>
    /// TreeItem wraps a Node and adds UI-only state: tri-state selection plus lazy child loading logic.
    /// </summary>
    public class TreeItem : LazyLoadedTreeItem<TreeItem>
    {
        #region Private fields
        private readonly DbId _userDbId = 0;
        private readonly DriveId _driveId;
        private readonly Dictionary<NodeId, string> _excludedNodes;
        private readonly CompositeDisposable _disposables = [];
        #endregion

        public TreeItem(Node node, DbId userDbId, DriveId driveId, TreeItem? parentItem, Dictionary<NodeId, string> excluded)
            : base(parentItem)
        {
            Node = node;
            _userDbId = userDbId;
            _driveId = driveId;
            _excludedNodes = excluded;

            Children.CollectionChanged += OnChildrenCollectionChanged;
            _disposables.Add(Disposable.Create(() => Children.CollectionChanged -= OnChildrenCollectionChanged));

            RegisterSelectionCallbacks(Children);

            RecomputeSelectionFromExclusionMap();
        }

        #region LazyLoadedTreeItem overrides
        protected override DbId UserDbId => _userDbId;
        protected override DriveId DriveId => _driveId;
        protected override TreeItem CreateChild(Node node) => new TreeItem(node, _userDbId, _driveId, this, _excludedNodes);
        #endregion

        // Recompute tri-state based on exclusion map
        public void RecomputeSelectionFromExclusionMap()
        {
            if (Node is null || Node.AccessDenied)
                return;

            if (ParentItem is not null && ParentItem.IsSelected is not null)
            {
                IsSelected = ParentItem.IsSelected;
            }
            else
            {
                if (_excludedNodes.Any(pair => pair.Key == Node.NodeId || pair.Value == Node.Path))
                {
                    IsSelected = false; // this node explicitly excluded
                }
                else if (_excludedNodes.Any(pair => Utility.IsSubPathOf(pair.Value, Node.Path)))
                {
                    IsSelected = null; // some descendant excluded -> partial
                }
                else
                {
                    IsSelected = true; // fully included
                }
            }
            foreach (var child in Children)
            {
                child.RecomputeSelectionFromExclusionMap();
            }
        }

        private void OnChildrenCollectionChanged(object? sender, NotifyCollectionChangedEventArgs e)
        {
            if (e.OldItems != null)
            {
                foreach (TreeItem item in e.OldItems.OfType<TreeItem>())
                {
                    item.Dispose();
                }
            }

            RegisterSelectionCallbacks(e.NewItems?.Cast<TreeItem>().ToList());
        }

        private void RegisterSelectionCallbacks(IEnumerable<TreeItem>? newItems)
        {
            if (newItems != null)
                foreach (var item in newItems)
                    if (item is TreeItem treeItem)
                    {
                        var subscription = treeItem.WhenAnyPropertyChanged(nameof(TreeItem.IsSelected)).Subscribe(changedItem =>
                        {
                            UpdateDirectoryTriStateFromChildren();
                        });
                        _disposables.Add(subscription);
                    }
        }


        // Refresh directory tri-state based on children states
        private void UpdateDirectoryTriStateFromChildren()
        {
            if (Children.All(c => c.IsSelected == true || (c.Node is not null && c.Node.AccessDenied)))
            {
                IsSelected = true;
            }
            else
            {
                IsSelected = null; // partial
            }
        }

        protected override void DisposeManagedResources()
        {
            Children.CollectionChanged -= OnChildrenCollectionChanged;
            _disposables?.Dispose();
        }
    }

    public partial class FolderTreeViewItemTemplateSelector : FolderTreeItemTemplateSelectorBase<TreeItem>
    {
        public DataTemplate? DirectoryTemplate
        {
            get => FolderTemplate;
            set => FolderTemplate = value;
        }
    }
}
