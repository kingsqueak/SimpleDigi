using SimpleDigi.Help;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>The help (section 7): the Markdown the topics are written in, the search, and that no reader meets a dead end.</summary>
public class HelpTests
{
    // ----- the help that is built in -----

    [Fact]
    public void BuiltInHelpHasNoDeadEnds()
    {
        // Every file is in contents.md, every entry is a file with that title,
        // every link leads to a topic and a heading, every window's topic exists.
        Assert.Empty(HelpLibrary.Embedded.Problems);
    }

    [Fact]
    public void BuiltInHelpHasItsSectionsAndTopics()
    {
        var help = HelpLibrary.Embedded;
        Assert.Equal(["Getting started", "The main window", "Modes", "Logging and online", "When something is wrong"], help.Sections.Select(s => s.Title));
        Assert.All(help.Sections, s => Assert.NotEmpty(s.Topics));
        Assert.All(HelpContext.All, id => Assert.NotNull(help.Find(id)));
        Assert.Null(help.Find("using-help")!.StubSession);
    }

    [Fact]
    public void NoStubIsLeft()
    {
        // H7 ended the help: every topic is written. A new topic is written before it is listed.
        Assert.All(HelpLibrary.Embedded.Topics, t => Assert.True(t.StubSession == null, $"{t.Id}.md is a stub"));
        Assert.All(HelpLibrary.Embedded.Topics, t => Assert.True(t.Blocks.Count > 5, $"{t.Id}.md has next to nothing in it"));
    }

    [Fact]
    public void GettingStartedIsWritten()
    {
        // H2: a new operator gets from install to a contact from this section alone.
        var section = HelpLibrary.Embedded.Sections.First(s => s.Title == "Getting started");
        Assert.All(section.Topics, t => Assert.True(t.StubSession == null, $"{t.Id}.md is still a stub"));
        Assert.All(section.Topics, t => Assert.True(t.Blocks.Count > 5, $"{t.Id}.md has next to nothing in it"));
    }

    [Fact]
    public void MainWindowIsWritten()
    {
        // H3: every control of the main window is described, and the Settings and Events windows.
        var section = HelpLibrary.Embedded.Sections.First(s => s.Title == "The main window");
        Assert.All(section.Topics, t => Assert.True(t.StubSession == null, $"{t.Id}.md is still a stub"));
        Assert.All(section.Topics, t => Assert.True(t.Blocks.Count > 5, $"{t.Id}.md has next to nothing in it"));
    }

    [Fact]
    public void ModesPartOneIsWritten()
    {
        // H4: choosing a mode, PSK, RTTY, CW and JTTY say what the mode is for, when to pick it and what its options do.
        var help = HelpLibrary.Embedded;
        foreach (string id in new[] { "choosing-a-mode", "mode-psk", "mode-rtty", "mode-cw", "mode-jtty" })
        {
            var t = help.Find(id);
            Assert.NotNull(t);
            Assert.True(t!.StubSession == null, $"{id}.md is still a stub");
            Assert.True(t.Blocks.Count > 15, $"{id}.md has next to nothing in it");
        }
        // Choosing a mode leads to every mode's topic.
        string choosing = File.ReadAllText(HelpFile("choosing-a-mode.md"));
        var modes = help.Sections.First(s => s.Title == "Modes").Topics.Where(t => t.Id != "choosing-a-mode");
        Assert.All(modes, t => Assert.True(choosing.Contains($"({t.Id}.md)"), $"choosing-a-mode.md has no link to {t.Id}.md"));
    }

    [Fact]
    public void ModesPartTwoIsWritten()
    {
        // H5: the rest of the modes. With H4 that is the whole section: no stub is left in it.
        var section = HelpLibrary.Embedded.Sections.First(s => s.Title == "Modes");
        Assert.All(section.Topics, t => Assert.True(t.StubSession == null, $"{t.Id}.md is still a stub"));
        Assert.All(section.Topics, t => Assert.True(t.Blocks.Count > 15, $"{t.Id}.md has next to nothing in it"));
        // Each says where its settings are, by the page's name in the Settings window (tools/settings_groups.py).
        var pages = new Dictionary<string, string>
        {
            ["mode-mfsk"] = "MFSK", ["mode-olivia"] = "Olivia", ["mode-contestia"] = "Contestia", ["mode-mt63"] = "MT63",
            ["mode-thor"] = "Thor", ["mode-dominoex"] = "DominoEX", ["mode-throb"] = "All modes", ["mode-hell"] = "Feld Hell",
            ["mode-fsq"] = "FSQ", ["mode-ifkp"] = "IFKP", ["mode-scamp"] = "SCAMP", ["mode-navtex"] = "NAVTEX and SITOR-B",
            ["mode-wefax"] = "Weather fax",
        };
        foreach (var (id, page) in pages)
            Assert.True(File.ReadAllText(HelpFile(id + ".md")).Contains($"**{page}** page"), $"{id}.md does not name the {page} page");
    }

    [Fact]
    public void LoggingAndOnlineIsWritten()
    {
        // H6: the log, call lookup, contests, the cluster, alerts, the online logs and NBEMS.
        var help = HelpLibrary.Embedded;
        var section = help.Sections.First(s => s.Title == "Logging and online");
        Assert.All(section.Topics, t => Assert.True(t.StubSession == null, $"{t.Id}.md is still a stub"));
        Assert.All(section.Topics, t => Assert.True(t.Blocks.Count > 15, $"{t.Id}.md has next to nothing in it"));
        // The topic a window's ? opens says how that window is opened, by its button's name.
        var buttons = new Dictionary<string, string>
        {
            [HelpContext.Log] = "Log…", [HelpContext.Contest] = "Contest…", [HelpContext.Cluster] = "Cluster…",
            [HelpContext.Alerts] = "Alerts…", [HelpContext.Online] = "Online…",
        };
        foreach (var (id, button) in buttons)
            Assert.True(File.ReadAllText(HelpFile(id + ".md")).Contains($"**{button}**"), $"{id}.md does not name the {button} button");
    }

    [Fact]
    public void WhenSomethingIsWrongIsWritten()
    {
        // H7: troubleshooting leads to each window's and each connection's own table; the glossary has the words the buttons use.
        var help = HelpLibrary.Embedded;
        string trouble = File.ReadAllText(HelpFile("troubleshooting.md"));
        foreach (string id in new[] { "connect-radio", "sound-card", "iq-input", "levels", "tuning", "receive", "transmit", "events", "settings",
                     "log", "lookup", "online", "contest", "cluster", "alerts", "nbems", "glossary" })
            Assert.True(trouble.Contains($"({id}.md"), $"troubleshooting.md has no link to {id}.md");
        string glossary = File.ReadAllText(HelpFile("glossary.md"));
        foreach (string word in new[] { "AFC", "SQL", "REV", "RSID", "SigID", "TCI", "PTT", "ALC", "IMD", "ADIF", "Cabrillo", "Engine", "Macro", "Waterfall", "Locator", "UTC" })
            Assert.True(glossary.Contains($"\n| {word}"), $"glossary.md has no row for {word}");
        Assert.True(help.Find("troubleshooting")!.Blocks.Count > 15);
        Assert.True(help.Find("glossary")!.Blocks.Count > 8);
    }

    [Fact]
    public void EveryControlHasATooltip()
    {
        // H7: no control lacks a tooltip. Lists, the waterfall, the picture and the transmit box have none (it would cover what they show);
        // a setting's switch or list has its help written beside it.
        var dir = new DirectoryInfo(AppContext.BaseDirectory);
        while (dir != null && !File.Exists(Path.Combine(dir.FullName, "SimpleDigi.slnx"))) dir = dir.Parent;
        Assert.NotNull(dir);
        string[] controls = ["Button", "ToggleButton", "CheckBox", "RadioButton", "ComboBox", "TextBox", "Slider", "NumericUpDown", "MenuItem", "TabItem"];
        var missing = new List<string>();
        int seen = 0;
        foreach (var file in Directory.GetFiles(Path.Combine(dir!.FullName, "src", "SimpleDigi", "Views"), "*.axaml"))
        {
            var doc = System.Xml.Linq.XDocument.Load(file, System.Xml.Linq.LoadOptions.SetLineInfo);
            foreach (var e in doc.Descendants().Where(e => controls.Contains(e.Name.LocalName)))
            {
                bool inSetting = e.Ancestors().Any(a => a.Name.LocalName == "DataTemplate"
                    && a.Attributes().Any(x => x.Name.LocalName == "DataType" && x.Value == "vm:SettingItem"));
                if (inSetting && e.Name.LocalName == "ComboBox") continue;
                // The transmit box says what it is for in its placeholder; a tooltip would cover the text being typed.
                if (e.Attribute("Name")?.Value == "TxBox") continue;
                seen++;
                string? tip = e.Attribute("ToolTip.Tip")?.Value;
                if (string.IsNullOrWhiteSpace(tip))
                    missing.Add($"{Path.GetFileName(file)}:{((System.Xml.IXmlLineInfo)e).LineNumber} {e.Name.LocalName}");
            }
        }
        Assert.True(seen > 200, $"only {seen} controls were found");
        Assert.True(missing.Count == 0, "no tooltip: " + string.Join(", ", missing));
    }

    // A help topic's file in docs/help, found from the solution's folder (ui/).
    private static string HelpFile(string name)
    {
        var dir = new DirectoryInfo(AppContext.BaseDirectory);
        while (dir != null && !File.Exists(Path.Combine(dir.FullName, "SimpleDigi.slnx"))) dir = dir.Parent;
        Assert.NotNull(dir);
        return Path.Combine(dir!.Parent!.FullName, "docs", "help", name);
    }

    [Fact]
    public void TagReferenceNamesEveryTag()
    {
        // H3: the macro tag reference lists every tag in the table SimpleDigi runs by.
        var text = File.ReadAllText(HelpFile("macro-tags.md"));
        var missing = new List<string>();
        foreach (var tag in SimpleDigi.Macros.MacroTags.All)
        {
            var name = tag.Prefix.TrimEnd(':', '>');
            if (name.StartsWith("<!", StringComparison.Ordinal)) continue;   // listed as "tags starting <!"
            if (name.StartsWith("<CPS_", StringComparison.Ordinal) || name.StartsWith("<WAV_", StringComparison.Ordinal)
                || name.StartsWith("<GEN_", StringComparison.Ordinal)) continue;   // listed as families
            if (!text.Contains(name, StringComparison.Ordinal)) missing.Add(tag.Display);
        }
        Assert.True(missing.Count == 0, "macro-tags.md does not name " + string.Join(", ", missing));
    }

    [Fact]
    public void EveryWindowHasAHelpButton()
    {
        var dir = new DirectoryInfo(AppContext.BaseDirectory);
        while (dir != null && !File.Exists(Path.Combine(dir.FullName, "SimpleDigi.slnx"))) dir = dir.Parent;
        Assert.NotNull(dir);
        var windows = Directory.GetFiles(Path.Combine(dir!.FullName, "src", "SimpleDigi", "Views"), "*Window.axaml")
            .Where(f => Path.GetFileName(f) != "HelpWindow.axaml").ToList();
        Assert.True(windows.Count >= 8);
        foreach (var file in windows)
        {
            Assert.True(File.ReadAllText(file).Contains("Click=\"OnHelp\""), Path.GetFileName(file) + " has no ? button");
            Assert.True(File.ReadAllText(file + ".cs").Contains("HelpWindow.Open(SimpleDigi.Help.HelpContext."), Path.GetFileName(file) + ".cs opens no topic");
        }
    }

    // ----- Markdown -----

    [Fact]
    public void InlinesKeepStyleAndLinks()
    {
        var x = Markdown.Inlines("Press **Send** or *wait*, set `rsid`, see [the **log**](log.md#adif).");
        Assert.Equal("Press Send or wait, set rsid, see the log.", Markdown.Plain(x));
        Assert.Contains(x, i => i is { Text: "Send", Style: InlineStyle.Bold, Link: null });
        Assert.Contains(x, i => i is { Text: "wait", Style: InlineStyle.Italic });
        Assert.Contains(x, i => i is { Text: "rsid", Style: InlineStyle.Code });
        Assert.Contains(x, i => i is { Text: "the ", Link: "log.md#adif", Style: InlineStyle.None });
        Assert.Contains(x, i => i is { Text: "log", Link: "log.md#adif", Style: InlineStyle.Bold });
    }

    [Fact]
    public void UnpairedMarksStayAsTyped()
    {
        Assert.Equal("5 * 3 and a [bracket and a ` tick", Markdown.Plain(Markdown.Inlines("5 * 3 and a [bracket and a ` tick")));
        Assert.Equal("a * b * c", Markdown.Plain(Markdown.Inlines("a * b * c")));
        Assert.Equal("<CALL> *not italic*", Markdown.Plain(Markdown.Inlines(@"<CALL> \*not italic\*")));
        Assert.Equal("<MYCALL>", Assert.Single(Markdown.Inlines("`<MYCALL>`")).Text);
    }

    [Fact]
    public void BlocksAreRead()
    {
        var blocks = Markdown.Parse("""
            # A title

            <!-- stub: H3 -->

            First line
            and its second.

            - one
              carried on
            - two

            1. first
            2. second

            | Key | What |
            |---|---|
            | F1 | Help `now` |

            > Mind the
            > drive level.

            ```
            <CALL> de <MYCALL>
            ```

            ## Next part
            <!-- a comment
                 over two lines -->
            Last.
            """);
        Assert.Collection(blocks,
            b => Assert.Equal((1, "A title", "a-title"), Assert.IsType<Heading>(b) is var h ? (h.Level, Markdown.Plain(h.Text), h.Anchor) : default),
            b => Assert.Equal("H3", Assert.IsType<Stub>(b).Session),
            b => Assert.Equal("First line and its second.", Markdown.Plain(b)),
            b => { var l = Assert.IsType<ListBlock>(b); Assert.False(l.Numbered); Assert.Equal(["one carried on", "two"], l.Items.Select(Markdown.Plain)); },
            b => { var l = Assert.IsType<ListBlock>(b); Assert.True(l.Numbered); Assert.Equal(["first", "second"], l.Items.Select(Markdown.Plain)); },
            b =>
            {
                var t = Assert.IsType<Table>(b);
                Assert.Equal(["Key", "What"], t.Header.Select(Markdown.Plain));
                Assert.Equal(["F1", "Help now"], Assert.Single(t.Rows).Select(Markdown.Plain));
            },
            b => Assert.Equal("Mind the drive level.", Markdown.Plain(Assert.IsType<Note>(b))),
            b => Assert.Equal("<CALL> de <MYCALL>", Assert.IsType<Code>(b).Text),
            b => Assert.Equal("next-part", Assert.IsType<Heading>(b).Anchor),
            b => Assert.Equal("Last.", Markdown.Plain(Assert.IsType<Paragraph>(b))));
    }

    [Theory]
    [InlineData("Finding a topic", "finding-a-topic")]
    [InlineData("AFC, SQL and REV", "afc-sql-and-rev")]
    [InlineData("  What's new?  ", "what-s-new")]
    public void HeadingsBecomeAnchors(string heading, string anchor) => Assert.Equal(anchor, Markdown.Slug(heading));

    // ----- the checks, on a help made for the test -----

    private static Dictionary<string, string> Small() => new()
    {
        ["contents.md"] = "# Help\n\n## Start\n\n- [Welcome](welcome.md)\n- [Tuning in](tuning.md)\n\n## Modes\n\n- [PSK](mode-psk.md)\n",
        ["welcome.md"] = "# Welcome\n\nSimpleDigi sends and receives text by radio. See [tuning](tuning.md#afc) or [below](#more).\n\n## More\n\nNothing more.\n",
        ["tuning.md"] = "# Tuning in\n\nClick the waterfall on a signal.\n\n## AFC\n\nAFC follows a drifting PSK signal. Squelch hides noise. " + new string('x', 200) + " and the squelch again.\n",
        ["mode-psk.md"] = "# PSK\n\n<!-- stub: H4 -->\n\nBPSK31 for a keyboard chat.\n",
    };

    private static HelpLibrary Lib(Action<Dictionary<string, string>>? change = null)
    {
        var files = Small();
        change?.Invoke(files);
        // the windows' topics are not in this small help: leave those lines out
        return new HelpLibrary(files);
    }

    private static List<string> Problems(HelpLibrary lib) => lib.Problems.Where(p => !p.StartsWith("a window's ? button")).ToList();

    [Fact]
    public void ASoundHelpHasNoProblems()
    {
        var lib = Lib();
        Assert.Empty(Problems(lib));
        Assert.Equal(["Start", "Modes"], lib.Sections.Select(s => s.Title));
        Assert.Equal(["welcome", "tuning", "mode-psk"], lib.Topics.Select(t => t.Id));
        Assert.Equal("Modes", lib.Find("mode-psk")!.Section);
        Assert.Equal("H4", lib.Find("mode-psk")!.StubSession);
        Assert.Equal(HelpContext.All.Count - 1, lib.Problems.Count);   // of the windows' topics only welcome is here: each other one is named
    }

    [Fact]
    public void DeadEndsAreNamed()
    {
        Assert.Contains("extra.md is not in contents.md", Problems(Lib(f => f["extra.md"] = "# Extra\n")));
        Assert.Contains("contents.md: tuning.md does not exist", Problems(Lib(f => f.Remove("tuning.md"))));
        Assert.Contains(Problems(Lib(f => f["welcome.md"] = "# Welcome\n\n[x](nowhere.md)\n")), p => p.Contains("nowhere.md leads to no topic"));
        Assert.Contains(Problems(Lib(f => f["welcome.md"] = "# Welcome\n\n[x](tuning.md#squelch)\n")), p => p.Contains("names a heading tuning.md does not have"));
        Assert.Contains(Problems(Lib(f => f["welcome.md"] = "# Hello\n")), p => p.Contains("its title \"Hello\" is \"Welcome\""));
        Assert.Contains(Problems(Lib(f => f["welcome.md"] = "Welcome\n")), p => p.Contains("does not start with"));
        Assert.Contains(Problems(Lib(f => f["welcome.md"] = "# Welcome\n\n## More\n\n## More\n")), p => p.Contains("two headings"));
        Assert.Contains(Problems(Lib(f => f["contents.md"] += "- [PSK](mode-psk.md)\n")), p => p.Contains("listed twice"));
        Assert.Empty(Problems(Lib(f => f["welcome.md"] = "# Welcome\n\n[the web](https://example.org/x)\n")));
        Assert.Contains("contents.md is missing", new HelpLibrary(new Dictionary<string, string>()).Problems);
    }

    [Fact]
    public void LinksSplitIntoTopicAndHeading()
    {
        Assert.Equal(("tuning", "afc"), HelpLibrary.SplitLink("tuning.md#afc", "welcome"));
        Assert.Equal(("tuning", null), HelpLibrary.SplitLink("tuning.md", "welcome"));
        Assert.Equal(("welcome", "more"), HelpLibrary.SplitLink("#more", "welcome"));
    }

    // ----- the search -----

    [Fact]
    public void SearchWantsEveryWordAndPutsTitlesFirst()
    {
        var lib = Lib();
        Assert.Empty(lib.Search("   "));
        Assert.Empty(lib.Search("olivia"));
        Assert.Equal(["tuning"], lib.Search("waterfall SIGNAL").Select(h => h.Topic.Id));
        Assert.Empty(lib.Search("waterfall keyboard"));
        // "psk" is in the text of tuning and in the title of mode-psk: the title wins
        Assert.Equal(["mode-psk", "tuning"], lib.Search("psk").Select(h => h.Topic.Id));
        // "tuning" is a title and also a word in welcome
        Assert.Equal(["tuning", "welcome"], lib.Search("tuning").Select(h => h.Topic.Id));
    }

    [Fact]
    public void SearchShowsTheLineItFound()
    {
        var lib = Lib();
        Assert.Equal("Click the waterfall on a signal.", Assert.Single(lib.Search("waterfall")).Snippet);
        Assert.Equal("BPSK31 for a keyboard chat.", lib.Search("psk")[0].Snippet);
        // a long line is cut around the word
        string cut = Assert.Single(lib.Search("squelch")).Snippet;
        Assert.Contains("Squelch hides noise", cut);
        Assert.True(cut.Length < 120);
        Assert.EndsWith("…", cut);
    }
}
