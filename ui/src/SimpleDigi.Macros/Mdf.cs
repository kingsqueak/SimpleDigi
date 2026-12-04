using System.Text;

namespace SimpleDigi.Macros;

/// <summary>One macro of an .mdf file: its slot (0 to 47: F1 to F12 on four
/// rows), its label and its text, tags and all.</summary>
public sealed record MdfMacro(int Slot, string Label, string Text)
{
    /// <summary>A slot with neither label nor text, as fldigi leaves the unused ones.</summary>
    public bool IsEmpty => Label.Trim().Length == 0 && Text.Trim().Length == 0;
}

/// <summary>
/// fldigi's macro definition files (.mdf), read and written as fldigi does it
/// (macros.cxx, loadMacros and saveMacros): a first line naming the format, lines
/// starting // are comments, "/$ n label" starts macro n, and each other line is
/// added to that macro's text, a literal \n at its end standing for a newline.
/// Empty lines are left out.
/// </summary>
public static class Mdf
{
    public const int Slots = 48;
    private const string Magic = "//fldigi macro definition file";

    /// <summary>Not an .mdf file: its first line is not fldigi's.</summary>
    public sealed class FormatException(string message) : Exception(message);

    /// <summary>The macros of an .mdf file, by slot. Slots the file leaves out
    /// are not in the list; empty ones are (see <see cref="MdfMacro.IsEmpty"/>).
    /// A file without "extended" in its first line is the old layout of ten
    /// macros a row: its slots from 10 on move up by two, as fldigi moves them.</summary>
    public static List<MdfMacro> Parse(string text)
    {
        var lines = text.Replace("\r\n", "\n").Split('\n');
        if (lines.Length == 0 || !lines[0].StartsWith(Magic, StringComparison.Ordinal))
            throw new FormatException("not an fldigi macro file: its first line is not \"" + Magic + "\"");
        bool convert = !lines[0].Contains("extended", StringComparison.Ordinal);
        var label = new string?[Slots];
        var body = new StringBuilder[Slots];
        int n = 0;
        for (int i = 1; i < lines.Length; i++)
        {
            var line = lines[i].TrimEnd('\r');
            if (line.Length == 0 || line.StartsWith("//", StringComparison.Ordinal)) continue;
            if (line.StartsWith("/$", StringComparison.Ordinal))
            {
                // "/$ 7 Brag": the number from the 4th character, the label after the
                // first space from there. A line with no such space changes nothing.
                int sp = line.Length > 3 ? line.IndexOf(' ', 3) : -1;
                if (sp < 0) continue;
                int num = Atoi(line, 3);
                if (num < 0 || num >= Slots) break;   // fldigi stops reading there
                if (convert && num > 9) num += 2;
                if (num >= Slots) break;
                n = num;
                label[n] = line[(sp + 1)..];
                body[n] ??= new StringBuilder();
                continue;
            }
            int nl = line.LastIndexOf("\\n", StringComparison.Ordinal);
            if (nl >= 0) line = line[..nl] + "\n";
            (body[n] ??= new StringBuilder()).Append(line);
        }
        var list = new List<MdfMacro>();
        for (int i = 0; i < Slots; i++)
            if (label[i] != null || body[i] != null)
                list.Add(new MdfMacro(i, label[i] ?? "", body[i]?.ToString() ?? ""));
        return list;
    }

    // atoi from position p: optional spaces and sign, then digits.
    private static int Atoi(string s, int p)
    {
        while (p < s.Length && s[p] == ' ') p++;
        int sign = 1;
        if (p < s.Length && (s[p] == '-' || s[p] == '+')) { if (s[p] == '-') sign = -1; p++; }
        long v = 0;
        while (p < s.Length && char.IsAsciiDigit(s[p]) && v < 100000) v = v * 10 + (s[p++] - '0');
        return (int)(sign * v);
    }

    /// <summary>An .mdf file as fldigi writes one: every slot from 0 to 47, each
    /// newline of a text written as \n and a line break.</summary>
    public static string Write(IEnumerable<MdfMacro> macros)
    {
        var bySlot = new MdfMacro?[Slots];
        foreach (var m in macros)
            if (m.Slot >= 0 && m.Slot < Slots) bySlot[m.Slot] = m;
        var sb = new StringBuilder();
        sb.Append(Magic).Append(" extended\n");
        sb.Append("// This file defines the macro structure(s) for the digital modem program, fldigi\n");
        sb.Append("// It also serves as a basis for any macros that are written by the user\n");
        sb.Append("//\n");
        sb.Append("// The top line of this file should always be the first line in every macro \n");
        sb.Append("// definition file (.mdf) for the fldigi program to recognize it as such.\n");
        sb.Append("//\n");
        for (int i = 0; i < Slots; i++)
        {
            var m = bySlot[i];
            sb.Append("\n//\n// Macro # ").Append(i + 1).Append("\n/$ ").Append(i).Append(' ')
              .Append((m?.Label ?? "").Replace("\n", " ")).Append('\n');
            sb.Append((m?.Text ?? "").Replace("\n", "\\n\n")).Append('\n');
        }
        return sb.ToString();
    }

    /// <summary>
    /// A label as fldigi's buttons show it. fldigi's labels are FLTK labels, where
    /// "@" at the start or the end draws a symbol ("ANS @&gt;|", "Rx @||",
    /// "CQ @-3+"): those become plain characters. A label without one is returned
    /// as it is.
    /// </summary>
    public static string ButtonLabel(string label)
    {
        label = label.Trim();
        // "@@" is a literal "@" in FLTK.
        string lead = "", trail = "", text = label;
        if (text.StartsWith('@') && !text.StartsWith("@@", StringComparison.Ordinal))
        {
            int sp = text.IndexOf(' ');
            lead = sp < 0 ? text : text[..sp];
            text = sp < 0 ? "" : text[(sp + 1)..];
        }
        int at = text.LastIndexOf(" @", StringComparison.Ordinal);
        if (at >= 0 && text.IndexOf(' ', at + 1) < 0 && !text[(at + 1)..].StartsWith("@@", StringComparison.Ordinal))
        {
            trail = text[(at + 1)..];
            text = text[..at];
        }
        text = text.Replace("@@", "@").Trim();
        var parts = new List<string>();
        if (lead.Length > 0 && Symbol(lead) is { Length: > 0 } l) parts.Add(l);
        if (text.Length > 0) parts.Add(text);
        if (trail.Length > 0 && Symbol(trail) is { Length: > 0 } t) parts.Add(t);
        return string.Join(" ", parts);
    }

    // "@-3+": an optional '#', a size (+ or - and a digit), '$' or '%' (flips), a
    // digit (turn), then the symbol's name.
    private static string Symbol(string s)
    {
        int p = 1;
        if (p < s.Length && s[p] == '#') p++;
        if (p + 1 < s.Length && (s[p] == '+' || s[p] == '-') && char.IsAsciiDigit(s[p + 1])) p += 2;
        while (p < s.Length && (s[p] == '$' || s[p] == '%')) p++;
        if (p < s.Length && char.IsAsciiDigit(s[p]) && p + 1 < s.Length) p++;
        return s[p..] switch
        {
            "->" => "→", ">" => "▶", ">>" => "▶▶", ">|" => "▶|", "|>" => "|▶",
            "<-" => "←", "<" => "◀", "<<" => "◀◀", "|<" => "|◀", "<|" => "◀|",
            "||" => "||", "[]" or "square" => "■", "circle" => "●", "+" => "+",
            "UpArrow" or "8>" => "↑", "DnArrow" or "2>" => "↓", "line" => "—", "menu" => "≡",
            "returnarrow" => "↵", "refresh" or "reload" => "↻", "undo" => "↶", "redo" => "↷",
            "search" => "🔍", "fileopen" or "filesave" or "filenew" or "fileprint" => "",
            _ => "",
        };
    }
}
