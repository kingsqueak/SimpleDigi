namespace SimpleDigi.Help;

/// <summary>A row of the tag list: the tags as written, ready to put in a macro
/// (<c>&lt;TIMER:60&gt;</c>), and what they send or do, with the help's examples.</summary>
public sealed record MacroTagEntry(IReadOnlyList<string> Tags, string Does);

/// <summary>A group of the tag list: "Your station", "Date and time".</summary>
public sealed record MacroTagGroup(string Title, IReadOnlyList<MacroTagEntry> Entries);

/// <summary>
/// The macro editor's list of tags, by example. It is read from the help's
/// Macro tags page (macro-tags.md), so the two never disagree: each table whose
/// first column is "Tag", under its heading, up to the tags SimpleDigi does not
/// carry out, which are left out.
/// </summary>
public static class MacroTagGuide
{
    public const string TopicId = "macro-tags";
    private const string NotCarriedOut = "Tags SimpleDigi does not carry out";

    public static IReadOnlyList<MacroTagGroup> FromHelp(HelpLibrary help) =>
        help.Find(TopicId) is { } t ? FromBlocks(t.Blocks) : [];

    public static IReadOnlyList<MacroTagGroup> FromBlocks(IReadOnlyList<Block> blocks)
    {
        var groups = new List<MacroTagGroup>();
        string title = "";
        foreach (var block in blocks)
        {
            if (block is Heading { Level: 2 } h)
            {
                title = Markdown.Plain(h.Text);
                if (title.StartsWith(NotCarriedOut, StringComparison.OrdinalIgnoreCase)) break;
                continue;
            }
            if (block is not Table table || table.Header.Count < 2 || Markdown.Plain(table.Header[0]).Trim() != "Tag") continue;
            var entries = new List<MacroTagEntry>();
            foreach (var row in table.Rows)
            {
                if (row.Count < 2) continue;
                var tags = row[0].Where(i => i.Style.HasFlag(InlineStyle.Code) && i.Text.StartsWith('<')).Select(i => i.Text).ToList();
                if (tags.Count == 0) continue;
                entries.Add(new MacroTagEntry(tags, Markdown.Plain(row[1]).Trim()));
            }
            if (entries.Count > 0) groups.Add(new MacroTagGroup(title, entries));
        }
        return groups;
    }

    /// <summary>The groups with an entry whose tags or words hold <paramref name="find"/>; all of them for "".</summary>
    public static IReadOnlyList<MacroTagGroup> Filter(IReadOnlyList<MacroTagGroup> groups, string find)
    {
        find = find.Trim();
        if (find.Length == 0) return groups;
        bool Has(string s) => s.Contains(find, StringComparison.OrdinalIgnoreCase);
        return groups
            .Select(g => Has(g.Title) ? g : new MacroTagGroup(g.Title, g.Entries.Where(e => e.Tags.Any(Has) || Has(e.Does)).ToList()))
            .Where(g => g.Entries.Count > 0)
            .ToList();
    }
}
