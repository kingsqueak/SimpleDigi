using SimpleDigi.Help;
using SimpleDigi.Macros;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>The macro editor's tag list, read from the help's Macro tags page.</summary>
public class MacroTagGuideTests
{
    private static IReadOnlyList<MacroTagGroup> Guide => MacroTagGuide.FromHelp(HelpLibrary.Embedded);

    [Fact]
    public void ReadsTheGroupsOfTheHelpPage()
    {
        var g = Guide;
        Assert.Contains(g, x => x.Title == "Your station" && x.Entries.Any(e => e.Tags.Contains("<MYCALL>") && e.Does == "Your call"));
        Assert.Contains(g, x => x.Title == "Date and time" && x.Entries.Any(e => e.Tags.Contains("<ZT>") && e.Does.Contains("1432Z")));
        Assert.Contains(g, x => x.Entries.Any(e => e.Tags.SequenceEqual(["<AFC:on>", "<AFC:off>"])));
        Assert.True(g.Count >= 10, $"only {g.Count} groups");
    }

    [Fact]
    public void ListsOnlyTagsThatRun()
    {
        foreach (var tag in Guide.SelectMany(g => g.Entries).SelectMany(e => e.Tags))
        {
            var t = MacroTags.At(tag, 0);
            Assert.True(t is { Status: TagStatus.Runs }, $"{tag} is in the editor's list but {(t == null ? "is no tag" : "is " + t.Status)}");
        }
        Assert.DoesNotContain(Guide.SelectMany(g => g.Entries).SelectMany(e => e.Tags), t => t.StartsWith("<EXEC", StringComparison.Ordinal));
    }

    [Fact]
    public void FindsByTagOrWords()
    {
        var log = MacroTagGuide.Filter(Guide, "log");
        Assert.Contains(log, g => g.Entries.Any(e => e.Tags.Contains("<LOG>")));
        Assert.Contains(MacroTagGuide.Filter(Guide, "zt").SelectMany(g => g.Entries), e => e.Tags.Contains("<ZT>"));
        Assert.Empty(MacroTagGuide.Filter(Guide, "nothing-like-this"));
    }
}
