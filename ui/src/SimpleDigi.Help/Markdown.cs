using System.Text;
using System.Text.RegularExpressions;

namespace SimpleDigi.Help;

/// <summary>How a piece of text inside a line is shown.</summary>
[Flags]
public enum InlineStyle { None = 0, Bold = 1, Italic = 2, Code = 4 }

/// <summary>A piece of a line: its text, how it is shown, and where it leads when it is a link.</summary>
public sealed record Inline(string Text, InlineStyle Style = InlineStyle.None, string? Link = null);

public abstract record Block;
/// <summary>A heading. <see cref="Anchor"/> is what a link's <c>#part</c> names.</summary>
public sealed record Heading(int Level, IReadOnlyList<Inline> Text, string Anchor) : Block;
public sealed record Paragraph(IReadOnlyList<Inline> Text) : Block;
public sealed record ListBlock(bool Numbered, IReadOnlyList<IReadOnlyList<Inline>> Items) : Block;
public sealed record Table(IReadOnlyList<IReadOnlyList<Inline>> Header, IReadOnlyList<IReadOnlyList<IReadOnlyList<Inline>>> Rows) : Block;
public sealed record Code(string Text) : Block;
/// <summary>A tip or a warning set apart from the text: a line that starts with <c>&gt;</c>.</summary>
public sealed record Note(IReadOnlyList<Inline> Text) : Block;
/// <summary>The mark of a topic not written yet: <c>&lt;!-- stub: H3 --&gt;</c>, naming the session that writes it.</summary>
public sealed record Stub(string Session) : Block;

/// <summary>
/// The Markdown the help topics are written in, and no more of it: headings,
/// paragraphs, one level of bullet or numbered list, tables, fenced code,
/// notes (&gt;), and in a line **bold**, *italic*, `code` and [links](topic.md#part).
/// Anything else is shown as it was typed, so a topic should keep to these.
/// </summary>
public static partial class Markdown
{
    [GeneratedRegex(@"^(#{1,6})\s+(.*?)\s*#*$")] private static partial Regex HeadingLine();
    [GeneratedRegex(@"^\s*[-*]\s+(.*)$")] private static partial Regex BulletLine();
    [GeneratedRegex(@"^\s*\d+[.)]\s+(.*)$")] private static partial Regex NumberLine();
    [GeneratedRegex(@"^\s*\|?\s*:?-{3,}:?\s*(\|\s*:?-{3,}:?\s*)*\|?\s*$")] private static partial Regex TableRule();
    [GeneratedRegex(@"^<!--\s*stub:\s*(\S+)\s*-->$")] private static partial Regex StubLine();

    public static IReadOnlyList<Block> Parse(string text)
    {
        var lines = text.Replace("\r\n", "\n").Split('\n');
        var blocks = new List<Block>();
        int i = 0;
        while (i < lines.Length)
        {
            string line = lines[i];
            string t = line.Trim();
            if (t.Length == 0) { i++; continue; }

            if (t.StartsWith("<!--"))
            {
                if (StubLine().Match(t) is { Success: true } stub) blocks.Add(new Stub(stub.Groups[1].Value));
                while (i < lines.Length && !lines[i].Contains("-->")) i++;   // a comment may run over lines
                i++;
                continue;
            }
            if (t.StartsWith("```"))
            {
                var code = new List<string>();
                for (i++; i < lines.Length && !lines[i].TrimStart().StartsWith("```"); i++) code.Add(lines[i]);
                i++;
                blocks.Add(new Code(string.Join('\n', code)));
                continue;
            }
            if (HeadingLine().Match(t) is { Success: true } h)
            {
                var inl = Inlines(h.Groups[2].Value);
                blocks.Add(new Heading(h.Groups[1].Length, inl, Slug(Plain(inl))));
                i++;
                continue;
            }
            if (t.StartsWith('|') && i + 1 < lines.Length && TableRule().IsMatch(lines[i + 1]))
            {
                var header = Cells(t);
                var rows = new List<IReadOnlyList<IReadOnlyList<Inline>>>();
                for (i += 2; i < lines.Length && lines[i].TrimStart().StartsWith('|'); i++) rows.Add(Cells(lines[i].Trim()));
                blocks.Add(new Table(header, rows));
                continue;
            }
            if (t.StartsWith('>'))
            {
                var sb = new StringBuilder();
                for (; i < lines.Length && lines[i].TrimStart().StartsWith('>'); i++)
                    sb.Append(lines[i].TrimStart()[1..].Trim()).Append(' ');
                blocks.Add(new Note(Inlines(sb.ToString().Trim())));
                continue;
            }
            if (BulletLine().IsMatch(line) || NumberLine().IsMatch(line))
            {
                bool numbered = !BulletLine().IsMatch(line);
                var marker = numbered ? NumberLine() : BulletLine();
                var items = new List<IReadOnlyList<Inline>>();
                while (i < lines.Length && marker.Match(lines[i]) is { Success: true } m)
                {
                    var sb = new StringBuilder(m.Groups[1].Value);
                    // the lines that carry an item on: until a blank line or the start of something else
                    for (i++; i < lines.Length && lines[i].Trim().Length > 0 && !StartsBlock(lines[i]); i++)
                        sb.Append(' ').Append(lines[i].Trim());
                    items.Add(Inlines(sb.ToString()));
                }
                blocks.Add(new ListBlock(numbered, items));
                continue;
            }

            var para = new StringBuilder(t);
            for (i++; i < lines.Length && lines[i].Trim().Length > 0 && !StartsBlock(lines[i]); i++)
                para.Append(' ').Append(lines[i].Trim());
            blocks.Add(new Paragraph(Inlines(para.ToString())));
        }
        return blocks;
    }

    private static bool StartsBlock(string line)
    {
        string t = line.TrimStart();
        return t.StartsWith('#') && HeadingLine().IsMatch(t) || t.StartsWith("```") || t.StartsWith('|') || t.StartsWith('>')
            || t.StartsWith("<!--") || BulletLine().IsMatch(line) || NumberLine().IsMatch(line);
    }

    private static IReadOnlyList<IReadOnlyList<Inline>> Cells(string row)
    {
        string t = row.Trim();
        if (t.StartsWith('|')) t = t[1..];
        if (t.EndsWith('|')) t = t[..^1];
        return t.Split('|').Select(c => Inlines(c.Trim())).ToList();
    }

    /// <summary>The pieces of one line of text.</summary>
    public static IReadOnlyList<Inline> Inlines(string text)
    {
        var list = new List<Inline>();
        Inlines(text, InlineStyle.None, null, list);
        return list;
    }

    private static void Inlines(string s, InlineStyle style, string? link, List<Inline> into)
    {
        var plain = new StringBuilder();
        void Flush() { if (plain.Length > 0) { into.Add(new Inline(plain.ToString(), style, link)); plain.Clear(); } }

        for (int i = 0; i < s.Length; i++)
        {
            char c = s[i];
            if (c == '\\' && i + 1 < s.Length && "*`[]\\|<>#_".Contains(s[i + 1])) { plain.Append(s[++i]); continue; }
            if (c == '`')
            {
                int end = s.IndexOf('`', i + 1);
                if (end > i) { Flush(); into.Add(new Inline(s[(i + 1)..end], style | InlineStyle.Code, link)); i = end; continue; }
            }
            else if (c == '*' && i + 1 < s.Length && s[i + 1] == '*')
            {
                int end = s.IndexOf("**", i + 2, StringComparison.Ordinal);
                if (end > i + 2) { Flush(); Inlines(s[(i + 2)..end], style | InlineStyle.Bold, link, into); i = end + 1; continue; }
            }
            else if (c == '*' && i + 1 < s.Length && !char.IsWhiteSpace(s[i + 1]))
            {
                int end = s.IndexOf('*', i + 1);
                if (end > i + 1) { Flush(); Inlines(s[(i + 1)..end], style | InlineStyle.Italic, link, into); i = end; continue; }
            }
            else if (c == '[' && link == null)
            {
                int close = s.IndexOf("](", i + 1, StringComparison.Ordinal);
                int end = close > 0 ? s.IndexOf(')', close + 2) : -1;
                if (end > 0) { Flush(); Inlines(s[(i + 1)..close], style, s[(close + 2)..end].Trim(), into); i = end; continue; }
            }
            plain.Append(c);
        }
        Flush();
    }

    public static string Plain(IEnumerable<Inline> inlines) => string.Concat(inlines.Select(x => x.Text));

    /// <summary>A block as plain text, for the search and its snippets. A table row is its cells with a gap between.</summary>
    public static string Plain(Block block) => block switch
    {
        Heading h => Plain(h.Text),
        Paragraph p => Plain(p.Text),
        Note n => Plain(n.Text),
        Code c => c.Text,
        ListBlock l => string.Join('\n', l.Items.Select(Plain)),
        Table t => string.Join('\n', new[] { t.Header }.Concat(t.Rows).Select(r => string.Join("  ", r.Select(Plain)))),
        _ => "",
    };

    /// <summary>Every link in the blocks.</summary>
    public static IEnumerable<string> Links(IEnumerable<Block> blocks)
    {
        foreach (var b in blocks)
        {
            IEnumerable<Inline> all = b switch
            {
                Heading h => h.Text,
                Paragraph p => p.Text,
                Note n => n.Text,
                ListBlock l => l.Items.SelectMany(x => x),
                Table t => t.Header.Concat(t.Rows.SelectMany(r => r)).SelectMany(x => x),
                _ => [],
            };
            foreach (var x in all) if (x.Link != null) yield return x.Link;
        }
    }

    /// <summary>A heading as the part of a link after #: "Finding a topic" is finding-a-topic.</summary>
    public static string Slug(string heading)
    {
        var sb = new StringBuilder();
        foreach (char c in heading.Trim().ToLowerInvariant())
        {
            if (char.IsLetterOrDigit(c)) sb.Append(c);
            else if (sb.Length > 0 && sb[^1] != '-') sb.Append('-');
        }
        return sb.ToString().TrimEnd('-');
    }
}
