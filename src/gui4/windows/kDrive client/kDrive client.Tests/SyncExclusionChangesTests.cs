namespace Infomaniak.kDrive.Tests;

public class SyncExclusionChangesTests
{
    [Fact]
    public void CountNewExclusions_CountsOnlyNewFolders()
    {
        KeyValuePair<string, string>[] updated =
        [
            new("existing", "/Photos"),
            new("new", "/Documents"),
            new("another-new", "/Music")
        ];
        Dictionary<string, string> excludedPaths = new() { ["existing"] = "/Photos" };

        Assert.Equal(2, SyncExclusionChanges.CountNewExclusions(updated, ["existing"], excludedPaths));
    }

    [Theory]
    [InlineData("/Photos/2026", 0)]
    [InlineData("/Photos-2026", 1)]
    [InlineData("/Photos/2026/Holidays", 0)]
    [InlineData("/Photo", 1)]
    [InlineData("/photos/2026", 1)]
    [InlineData(@"Photos\2026", 0)]
    [InlineData(@"Photos-2026", 1)]
    public void CountNewExclusions_DistinguishesDescendantsFromSharedPrefixes(string path, int expected)
    {
        KeyValuePair<string, string>[] updated = [new("new", path)];
        string excludedPath = path.StartsWith('/') ? "/Photos" : "Photos";
        Dictionary<string, string> excludedPaths = new() { ["existing"] = excludedPath };

        Assert.Equal(expected, SyncExclusionChanges.CountNewExclusions(updated, ["existing"], excludedPaths));
    }

    [Fact]
    public void CountNewExclusions_CountsParentWhenOnlyChildWasExcluded()
    {
        KeyValuePair<string, string>[] updated = [new("parent", "/Photos")];
        Dictionary<string, string> excludedPaths = new() { ["child"] = "/Photos/2026" };

        Assert.Equal(1, SyncExclusionChanges.CountNewExclusions(updated, ["child"], excludedPaths));
    }

    [Fact]
    public void CountNewExclusions_DoesNotCountExistingNodeWithoutKnownPath()
    {
        KeyValuePair<string, string>[] updated = [new("existing", "/Photos")];

        Assert.Equal(0, SyncExclusionChanges.CountNewExclusions(updated, ["existing"], new Dictionary<string, string>()));
    }

    [Fact]
    public void CountNewExclusions_DoesNotWarnWhenOnlyIncludingFolders()
    {
        Dictionary<string, string> excludedPaths = new() { ["existing"] = "/Photos" };

        Assert.Equal(0, SyncExclusionChanges.CountNewExclusions([], ["existing"], excludedPaths));
    }
}
