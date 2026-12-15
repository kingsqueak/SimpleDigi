using System.Reflection;

namespace SimpleDigi.Help;

/// <summary>One topic: a file of docs/help. Its id is the file's name without .md.</summary>
public sealed class HelpTopic
{
    public required string Id { get; init; }
    public required string Title { get; init; }
    public required string Section { get; init; }
    public required IReadOnlyList<Block> Blocks { get; init; }
    /// <summary>The session that is to write it, when it is not written yet.</summary>
    public string? StubSession => Blocks.OfType<Stub>().FirstOrDefault()?.Session;
    public IEnumerable<string> Anchors => Blocks.OfType<Heading>().Select(h => h.Anchor);
}

public sealed record HelpSection(string Title, IReadOnlyList<HelpTopic> Topics);

/// <summary>A topic the search found, with the line where it found the first word.</summary>
public sealed record HelpHit(HelpTopic Topic, string Snippet);

/// <summary>The topics each window's ? button opens. A test checks that each exists.</summary>
public static class HelpContext
{
    public const string Start = "welcome";
    public const string Main = "main-window";
    public const string Settings = "settings";
    public const string Events = "events";
    public const string Heard = "signals-heard";
    public const string Log = "log";
    public const string Contest = "contest";
    public const string Cluster = "cluster";
    public const string Alerts = "alerts";
    public const string Online = "online";
    public const string Help = "using-help";
    public const string Macros = "macros";
    public const string TextLook = "text-look";
    public const string Pictures = "messages-pictures";

    public static IReadOnlyList<string> All { get; } = [Start, Main, Settings, Events, Heard, Log, Contest, Cluster, Alerts, Online, Help, Macros, TextLook, Pictures];
}

/// <summary>
/// The help: the topics, in the order and sections of contents.md, the search,
/// and <see cref="Problems"/>, which names everything that would leave a
/// reader at a dead end.
/// </summary>
public sealed class HelpLibrary
{
    public const string ContentsFile = "contents.md";

    private static readonly Lazy<HelpLibrary> s_embedded = new(() => new HelpLibrary(ReadEmbedded()));
    /// <summary>The help built into the program.</summary>
    public static HelpLibrary Embedded => s_embedded.Value;

    private readonly Dictionary<string, HelpTopic> _byId = new(StringComparer.OrdinalIgnoreCase);
    private readonly List<string> _problems = [];

    public IReadOnlyList<HelpSection> Sections { get; }
    public IReadOnlyList<HelpTopic> Topics { get; }

    /// <param name="files">File name (welcome.md) to its text; contents.md among them.</param>
    public HelpLibrary(IReadOnlyDictionary<string, string> files)
    {
        var sections = new List<HelpSection>();
        var topics = new List<HelpTopic>();
        var listed = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

        if (!files.TryGetValue(ContentsFile, out var contents))
        {
            _problems.Add($"{ContentsFile} is missing");
            contents = "";
        }
        string section = "";
        List<HelpTopic>? current = null;
        foreach (var block in Markdown.Parse(contents))
        {
            if (block is Heading { Level: 2 } h)
            {
                section = Markdown.Plain(h.Text);
                current = [];
                sections.Add(new HelpSection(section, current));
            }
            else if (block is ListBlock list)
            {
                foreach (var item in list.Items)
                {
                    string title = Markdown.Plain(item);
                    if (item.FirstOrDefault(x => x.Link != null)?.Link is not { } file) { _problems.Add($"{ContentsFile}: \"{title}\" is not a link"); continue; }
                    if (current == null) { _problems.Add($"{ContentsFile}: \"{title}\" comes before the first section"); continue; }
                    if (!listed.Add(file)) { _problems.Add($"{ContentsFile}: {file} is listed twice"); continue; }
                    if (!files.TryGetValue(file, out var text)) { _problems.Add($"{ContentsFile}: {file} does not exist"); continue; }

                    var blocks = Markdown.Parse(text);
                    string id = file[..^".md".Length];
                    if (blocks.FirstOrDefault() is not Heading { Level: 1 } first)
                        _problems.Add($"{file}: does not start with a \"# Title\" line");
                    else if (Markdown.Plain(first.Text) != title)
                        _problems.Add($"{file}: its title \"{Markdown.Plain(first.Text)}\" is \"{title}\" in {ContentsFile}");
                    var topic = new HelpTopic { Id = id, Title = title, Section = section, Blocks = blocks };
                    current.Add(topic);
                    topics.Add(topic);
                    _byId[id] = topic;
                }
            }
        }
        foreach (var file in files.Keys.Where(f => f != ContentsFile && !listed.Contains(f)).Order())
            _problems.Add($"{file} is not in {ContentsFile}");

        Sections = sections;
        Topics = topics;

        foreach (var topic in topics)
        {
            foreach (var link in Markdown.Links(topic.Blocks))
            {
                if (IsWeb(link)) continue;
                var (id, anchor) = SplitLink(link, topic.Id);
                if (!_byId.TryGetValue(id, out var target)) _problems.Add($"{topic.Id}.md: the link {link} leads to no topic");
                else if (anchor != null && !target.Anchors.Contains(anchor)) _problems.Add($"{topic.Id}.md: the link {link} names a heading {target.Id}.md does not have");
            }
            var twice = topic.Anchors.GroupBy(a => a).FirstOrDefault(g => g.Count() > 1);
            if (twice != null) _problems.Add($"{topic.Id}.md: two headings read \"{twice.Key}\", so a link cannot tell them apart");
        }
        foreach (var id in HelpContext.All)
            if (!_byId.ContainsKey(id)) _problems.Add($"a window's ? button opens \"{id}\", which is no topic");
    }

    /// <summary>What is wrong with the help; empty when every topic can be reached and every link leads somewhere.</summary>
    public IReadOnlyList<string> Problems => _problems;

    public HelpTopic? Find(string id) => _byId.GetValueOrDefault(id);

    public static bool IsWeb(string link) => link.StartsWith("http://", StringComparison.OrdinalIgnoreCase) || link.StartsWith("https://", StringComparison.OrdinalIgnoreCase);

    /// <summary>A link as written in a topic (tuning.md, tuning.md#afc, #afc) to the topic's id and the heading's anchor.</summary>
    public static (string Id, string? Anchor) SplitLink(string link, string fromTopic)
    {
        string file = link, anchor = "";
        int hash = link.IndexOf('#');
        if (hash >= 0) { file = link[..hash]; anchor = link[(hash + 1)..]; }
        if (file.EndsWith(".md", StringComparison.OrdinalIgnoreCase)) file = file[..^3];
        return (file.Length > 0 ? file : fromTopic, anchor.Length > 0 ? anchor : null);
    }

    /// <summary>
    /// The topics that hold every word of the query, best first: a word in the
    /// title counts far more than one in the text. No words, no hits.
    /// </summary>
    public IReadOnlyList<HelpHit> Search(string query)
    {
        var words = query.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        if (words.Length == 0) return [];
        var hits = new List<(int Score, int Order, HelpHit Hit)>();
        for (int n = 0; n < Topics.Count; n++)
        {
            var topic = Topics[n];
            var lines = topic.Blocks.Skip(1).SelectMany(b => Markdown.Plain(b).Split('\n')).Where(l => l.Length > 0).ToList();
            int score = 0;
            bool all = true;
            foreach (var w in words)
            {
                bool inTitle = topic.Title.Contains(w, StringComparison.OrdinalIgnoreCase);
                int inText = lines.Sum(l => Count(l, w));
                if (!inTitle && inText == 0) { all = false; break; }
                score += (inTitle ? 100 : 0) + Math.Min(inText, 20);
            }
            if (!all) continue;
            string? line = words.Select(w => lines.FirstOrDefault(l => l.Contains(w, StringComparison.OrdinalIgnoreCase))).FirstOrDefault(l => l != null);
            hits.Add((score, n, new HelpHit(topic, line == null ? "" : Snippet(line, words))));
        }
        return hits.OrderByDescending(h => h.Score).ThenBy(h => h.Order).Select(h => h.Hit).ToList();
    }

    private static int Count(string text, string word)
    {
        int n = 0;
        for (int i = text.IndexOf(word, StringComparison.OrdinalIgnoreCase); i >= 0; i = text.IndexOf(word, i + word.Length, StringComparison.OrdinalIgnoreCase)) n++;
        return n;
    }

    private const int SnippetLength = 110;

    /// <summary>The part of a line around the first word found in it.</summary>
    private static string Snippet(string line, string[] words)
    {
        line = line.Trim();
        if (line.Length <= SnippetLength) return line;
        int at = words.Select(w => line.IndexOf(w, StringComparison.OrdinalIgnoreCase)).Where(i => i >= 0).DefaultIfEmpty(0).Min();
        int start = Math.Max(0, Math.Min(at - 30, line.Length - SnippetLength));
        if (start > 0) { int sp = line.IndexOf(' ', start); if (sp >= 0 && sp < at) start = sp + 1; }
        string cut = line.Substring(start, Math.Min(SnippetLength, line.Length - start));
        return (start > 0 ? "…" : "") + cut.Trim() + (start + cut.Length < line.Length ? "…" : "");
    }

    private static Dictionary<string, string> ReadEmbedded()
    {
        var files = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        var asm = typeof(HelpLibrary).Assembly;
        foreach (var name in asm.GetManifestResourceNames())
        {
            if (!name.StartsWith("help/", StringComparison.Ordinal)) continue;
            using var reader = new StreamReader(asm.GetManifestResourceStream(name)!);
            files[name["help/".Length..]] = reader.ReadToEnd();
        }
        return files;
    }
}
