using System.Globalization;
using System.Text;

namespace SimpleDigi.Macros;

/// <summary>What a macro's tags stand for when it runs: the contact being made,
/// the operator's station, the radio and the clock. A snapshot, taken by the UI
/// when the button is pressed.</summary>
public sealed class MacroContext
{
    // The contact (fldigi's QSO fields).
    public string Call { get; init; } = "";
    public string Name { get; init; } = "";
    public string Qth { get; init; } = "";
    public string Locator { get; init; } = "";
    /// <summary>The report sent (fldigi's RST out): &lt;RST&gt;.</summary>
    public string RstSent { get; init; } = "";
    /// <summary>The report received (fldigi's RST in): &lt;MYRST&gt;.</summary>
    public string RstRcvd { get; init; } = "";
    public string State { get; init; } = "";
    /// <summary>A Canadian province (&lt;PR&gt;); SimpleDigi keeps it in the state field.</summary>
    public string Province { get; init; } = "";
    public string Power { get; init; } = "";
    /// <summary>When the contact began, if it has.</summary>
    public DateTime? TimeOnUtc { get; init; }

    // The operator's station.
    public string MyCall { get; init; } = "";
    public string MyName { get; init; } = "";
    public string MyQth { get; init; } = "";
    public string MyLocator { get; init; } = "";
    public string MyState { get; init; } = "";
    public string MyCounty { get; init; } = "";
    public string MyAntenna { get; init; } = "";
    public string MyPower { get; init; } = "";

    // The radio and the modem.
    /// <summary>The contact's frequency in kHz, as fldigi's frequency field shows it ("14070.150").</summary>
    public string FreqKhz { get; init; } = "";
    /// <summary>"20m".</summary>
    public string Band { get; init; } = "";
    /// <summary>The mode's name, as the engine names it ("BPSK31").</summary>
    public string Mode { get; init; } = "";

    // The log and the contest counter.
    public int LogCount { get; init; }
    public int Counter { get; init; }
    public int CounterDigits { get; init; } = 3;
    public bool CounterLeadingZeros { get; init; } = true;

    // Contests (S5f).
    /// <summary>The exchange received (&lt;XIN&gt;).</summary>
    public string ExchangeIn { get; init; } = "";
    /// <summary>The operator's own exchange (&lt;XOUT&gt;, &lt;X1&gt;).</summary>
    public string MyExchange { get; init; } = "";
    /// <summary>Field Day: their class and section (&lt;CLASS&gt;, &lt;SECTION&gt;, &lt;FDCLASS&gt;, &lt;FDSECT&gt;).</summary>
    public string Class { get; init; } = "";
    public string Section { get; init; } = "";
    /// <summary>Field Day: the operator's class and section (&lt;MYCLASS&gt;, &lt;MYSECTION&gt;).</summary>
    public string MyClass { get; init; } = "";
    public string MySection { get; init; } = "";

    public DateTime UtcNow { get; init; } = DateTime.UtcNow;
    public TimeZoneInfo Zone { get; init; } = TimeZoneInfo.Local;

    /// <summary>Reads a text file for &lt;FILE:path&gt;; null when it cannot.</summary>
    public Func<string, string?>? ReadFile { get; init; }

    /// <summary>Set when the macro runs because its &lt;SKED:&gt; time came: the tag
    /// is then left out, as fldigi leaves it out.</summary>
    public bool SkipSked { get; init; }
}

public enum MacroActionKind
{
    TxRsid, RxRsid, Afc, Squelch, SquelchLevel, Reverse,
    CwWpm, CwRise, CwPre, CwPost, TxAtten,
    Mode, GoFreq, GoHome, Qsy, SearchUp, SearchDown, RigMode, Push, Pop,
    ClearRx, ClearTx, ClearQso, Log, Eqsl, LogFieldsClear,
    Wait, Tune,
}

/// <summary>Something a macro does besides sending text. <see cref="Arg"/>:
/// "on", "off" or "t" (toggle) for a switch; a mode's name; a note for the log.
/// <see cref="Value"/> and <see cref="Value2"/>: numbers (seconds, Hz, WPM, dB).</summary>
public sealed record MacroAction(MacroActionKind Kind, string Arg = "", double Value = double.NaN, double Value2 = double.NaN)
{
    public override string ToString() =>
        Kind + (Arg.Length > 0 ? ":" + Arg : "") + (double.IsNaN(Value) ? "" : ":" + Value.ToString(CultureInfo.InvariantCulture))
        + (double.IsNaN(Value2) ? "" : ":" + Value2.ToString(CultureInfo.InvariantCulture));
}

/// <summary>A macro worked out: the text it sends and what it does.</summary>
public sealed class MacroPlan
{
    /// <summary>The text for the transmitter, tags replaced and removed.</summary>
    public string Text { get; set; } = "";
    /// <summary>&lt;TX&gt;: start transmitting.</summary>
    public bool StartTx { get; set; }
    /// <summary>&lt;RX&gt;: back to receive when the text has been sent.</summary>
    public bool ReturnToRx { get; set; }
    /// <summary>&lt;TX/RX&gt;: transmit when receiving, receive when transmitting.</summary>
    public bool ToggleTxRx { get; set; }
    /// <summary>&lt;IDLE:s&gt;: the modem idles this long before the text.</summary>
    public double IdleSeconds { get; set; }
    /// <summary>&lt;WAIT:s&gt;: wait this long before keying.</summary>
    public double WaitSeconds { get; set; }
    /// <summary>&lt;TUNE:s&gt;: a tune carrier for this long first.</summary>
    public double TuneSeconds { get; set; }
    /// <summary>&lt;TIMER:s&gt;: run the macro again this long after the transmission.</summary>
    public int TimerSeconds { get; set; }
    /// <summary>&lt;SKED:&gt;: run the macro at this time (UTC) instead of now.</summary>
    public DateTime? SkedAtUtc { get; set; }
    /// <summary>&lt;ID&gt; and &lt;CWID&gt;: the mode's name on the waterfall
    /// before, the call in Morse after, this transmission only.</summary>
    public bool ModeId { get; set; }
    public bool CwId { get; set; }
    /// <summary>&lt;GET&gt;: nothing is sent; the fields come from the text.</summary>
    public bool Get { get; set; }
    public string GetName { get; set; } = "";
    public string GetQth { get; set; } = "";
    public string GetLocator { get; set; } = "";
    /// <summary>The contest counter after the macro's &lt;INCR&gt; and &lt;DECR&gt;.</summary>
    public int Counter { get; set; }
    /// <summary>The serial number the text sends (&lt;CNTR&gt; or &lt;SERNO&gt;), to log
    /// as the number sent; null when it sends none.</summary>
    public int? SerialSent { get; set; }
    /// <summary>What the text sends as the exchange, for the log (STX_STRING): the
    /// part between &lt;XBEG&gt; and &lt;XEND&gt;, or the whole text with &lt;SAVEXCHG&gt;;
    /// null when the macro marks none.</summary>
    public string? SavedExchange { get; set; }
    /// <summary>Done before the text is sent.</summary>
    public List<MacroAction> Now { get; } = [];
    /// <summary>&lt;@...&gt;, &lt;LNW&gt;, &lt;CLRLOG&gt;: done when the transmission
    /// has ended (at once when the macro does not transmit).</summary>
    public List<MacroAction> AfterTx { get; } = [];
    /// <summary>Tags left out: not in SimpleDigi (yet).</summary>
    public List<MacroTags.Unsupported> Skipped { get; } = [];
    /// <summary>Problems worth telling the operator ("no file x").</summary>
    public List<string> Warnings { get; } = [];
}

/// <summary>
/// A macro's text worked out as fldigi's expandMacro works it out (macros.cxx),
/// so that the same macro sends the same text: tags replaced in order, a tag
/// that stands for an action taking the newline just before it away, a "&lt;"
/// that starts no tag left as it is, and everything after &lt;STOP&gt; left
/// unexpanded until &lt;CONT&gt;.
/// </summary>
public static class MacroExpander
{
    public static MacroPlan Expand(string macro, MacroContext ctx)
    {
        var p = new MacroPlan { Counter = ctx.Counter };
        var s = new StringBuilder(macro);
        bool expand = true, saveAll = false;
        int idx = 0, xbeg = -1, xend = -1, files = 0;
        while ((idx = IndexOf(s, '<', idx)) >= 0)
        {
            int end = IndexOf(s, '>', idx);
            var tag = MacroTags.At(s.ToString(idx, Math.Min(s.Length - idx, 32)), 0);
            if (tag?.Prefix == "<CONT>" && end > idx) { s.Remove(idx, end - idx + 1); expand = true; continue; }
            if (!expand || tag == null || end < 0) { idx++; continue; }
            string whole = s.ToString(idx, end - idx + 1);
            string arg = Arg(whole, tag.Prefix);

            if (tag.Prefix == "<STOP>") { s.Remove(idx, end - idx + 1); expand = false; continue; }
            if (tag.Status != TagStatus.Runs)
            {
                p.Skipped.Add(new MacroTags.Unsupported(whole, tag));
                Substitute(s, ref idx, end, Marker(tag.Prefix), tag.EatsNewline);
                continue;
            }
            if (tag.Prefix is "<XBEG>" or "<XEND>" or "<SAVEXCHG>")
            {
                // fldigi: the exchange sent is kept for the log (its MYXCHG).
                Substitute(s, ref idx, end, "", true);
                if (tag.Prefix == "<XBEG>") xbeg = idx;
                else if (tag.Prefix == "<XEND>") xend = idx;
                else saveAll = true;
                continue;
            }
            string? value = Value(tag.Prefix, arg, ctx, p);
            if (value != null) { s.Remove(idx, end - idx + 1); s.Insert(idx, value); idx += value.Length; continue; }
            if (tag.Prefix == "<FILE:")
            {
                // fldigi: the file's text, a space added when it does not end in a
                // space or a newline, in place of the tag (and the newline before it).
                // Its tags are worked out in turn.
                // A file that names itself would go on for ever.
                var t = ++files <= MacroFiles.MaxPerMacro ? ctx.ReadFile?.Invoke(arg.Trim()) : null;
                if (files > MacroFiles.MaxPerMacro) p.Warnings.Add($"{whole}: too many files in one macro");
                else if (t == null) p.Warnings.Add($"{whole}: the file could not be read");
                else if (t.Length > 0 && t[^1] != ' ' && t[^1] != '\n') t += " ";
                int at = idx;
                Substitute(s, ref at, end, t ?? "", true);
                idx = at - (t ?? "").Length;
                continue;
            }
            string replacement = Action(tag.Prefix, arg, whole, ctx, p) + Marker(tag.Prefix);
            // <MODEM:name> alone is erased without the newline before it (fldigi's pMODEM).
            bool eats = tag.EatsNewline && !(tag.Prefix == "<MODEM:" && !arg.Contains(':'));
            Substitute(s, ref idx, end, replacement, eats);
        }
        if (xbeg >= 0 && xend > xbeg && xend <= s.Length) p.SavedExchange = Unmark(s.ToString(xbeg, xend - xbeg)).Trim();
        // The control codes fldigi leaves in its transmit text (^r and the rest)
        // have done their part: they kept the newline before the next tag.
        var text = s.ToString().Replace(Mark + "r", "").Replace(Mark + "L", "").Replace(Mark + "C", "")
                               .Replace(Mark + "!", "").Replace(Mark + "p", "");
        if (p.Get)
        {
            // <GET>: "$NAME Bob $QTH Paris $LOC JN18" in the text fills the fields; nothing is sent.
            int n = text.IndexOf("$NAME", StringComparison.OrdinalIgnoreCase), q = text.IndexOf("$QTH", StringComparison.OrdinalIgnoreCase),
                l = text.IndexOf("$LOC", StringComparison.OrdinalIgnoreCase);
            if (n >= 0 && q >= 0 && q > n) p.GetName = text[(n + 5)..q].Trim();
            if (q >= 0) p.GetQth = text[(q + 4)..(l > q ? l : text.Length)].Trim();
            if (l >= 0) p.GetLocator = text[(l + 4)..].Trim();
            text = "";
        }
        p.Text = text;
        if (p.SavedExchange == null && saveAll) p.SavedExchange = text.Trim();
        return p;
    }

    private static string Unmark(string t)
    {
        var sb = new StringBuilder(t.Length);
        for (int i = 0; i < t.Length; i++)
        {
            if (t[i] == Mark) { i++; continue; }
            sb.Append(t[i]);
        }
        return sb.ToString();
    }

    // fldigi puts a control code in its transmit text for some tags ("^r" for
    // <RX>), so a tag right after one of them finds no newline before it to take.
    // These stand in for them while the text is worked out.
    private const char Mark = '\u0001';

    private static string Marker(string prefix) => prefix switch
    {
        "<RX>" => Mark + "r",
        "<LNW" => Mark + "L",
        "<CLRLOG>" => Mark + "C",
        "<PAUSE>" => Mark + "p",
        _ when prefix.StartsWith("<!", StringComparison.Ordinal) => Mark + "!",
        _ => "",
    };

    private static int IndexOf(StringBuilder s, char c, int from)
    {
        for (int i = Math.Max(from, 0); i < s.Length; i++) if (s[i] == c) return i;
        return -1;
    }

    // What follows the prefix inside the brackets: "<TIMER:25>" gives "25",
    // "<LOG:note>" gives "note", "<ZDT:%H%M>" gives "%H%M".
    private static string Arg(string whole, string prefix)
    {
        var inner = whole[1..^1];
        int colon = inner.IndexOf(':');
        return colon < 0 ? "" : inner[(colon + 1)..];
    }

    // fldigi's substitute(): a newline just before the tag goes with it.
    private static void Substitute(StringBuilder s, ref int idx, int end, string with, bool eats)
    {
        int start = idx;
        if (eats && start > 0 && s[start - 1] == '\n') start--;
        s.Remove(start, end - start + 1);
        s.Insert(start, with);
        idx = start + with.Length;
    }

    private static string? Value(string prefix, string arg, MacroContext c, MacroPlan p)
    {
        switch (prefix)
        {
            case "<CALL>": return c.Call;
            case "<FREQ>": return c.FreqKhz;
            case "<BAND>": return c.Band;
            case "<TX_PWR>": return c.Power.Length > 0 ? c.Power : c.MyPower;
            case "<LOC>": return c.Locator;
            case "<MODE>": return c.Mode;
            case "<NAME>": return c.Name;
            case "<QTH>": return c.Qth;
            case "<RST>": return c.RstSent;
            case "<ST>": return c.State;
            case "<PR>": return c.Province;
            case "<MYCALL>": return c.MyCall;
            case "<MYLOC>": return c.MyLocator;
            case "<MYNAME>": return c.MyName;
            case "<MYQTH>": return c.MyQth;
            case "<MYRST>": return c.RstRcvd;
            case "<MYSTATE>": case "<MYST>": return c.MyState;
            case "<MYCOUNTY>": case "<MYCNTY>": return c.MyCounty;
            case "<ANTENNA>": return c.MyAntenna;
            case "<QSOTIME>": return (c.TimeOnUtc ?? c.UtcNow).ToString("HHmm", CultureInfo.InvariantCulture);
            case "<QSONBR>": return c.LogCount.ToString(CultureInfo.InvariantCulture);
            case "<NXTNBR>": return (c.LogCount + 1).ToString(CultureInfo.InvariantCulture);
            // fldigi: <CNTR> and <SERNO> both send the counter (the serial number
            // field shows it), <LASTNO> one less; nothing when that is 0.
            case "<CNTR>":
            case "<SERNO>":
                if (p.Counter <= 0) return "";
                p.SerialSent = p.Counter;
                return Serial(p.Counter, c);
            case "<LASTNO>": return p.Counter - 1 <= 0 ? "" : Serial(p.Counter - 1, c);
            case "<XIN>": return c.ExchangeIn;
            case "<XOUT>": case "<X1>": return c.MyExchange;
            case "<CLASS>": case "<FDCLASS>": return c.Class;
            case "<SECTION>": case "<FDSECT>": return c.Section;
            case "<MYCLASS>": return c.MyClass;
            case "<MYSECTION>": return c.MySection;
            // Dates and times: the format after ':' (quotes taken off), else fldigi's.
            case "<LDT>": case "<LDT:": return Time(arg, "%x %H:%M %Z", c, utc: false);
            case "<ILDT": return Time(arg, "%Y-%m-%d %H:%M%z", c, utc: false);
            case "<ZDT>": case "<ZDT:": return Time(arg, "%x %H:%MZ", c, utc: true);
            case "<IZDT": return Time(arg, "%Y-%m-%d %H:%MZ", c, utc: true);
            case "<LT": return Time(arg, "%H%ML", c, utc: false);
            case "<ZT": return Time(arg, "%H%MZ", c, utc: true);
            case "<LD>": case "<LD:": return Time(arg, "%Y-%m-%d", c, utc: false);
            case "<ZD>": case "<ZD:": return Time(arg, "%Y-%m-%d", c, utc: true);
            default: return null;
        }
    }

    private static string Serial(int n, MacroContext c) =>
        c.CounterLeadingZeros ? n.ToString(CultureInfo.InvariantCulture).PadLeft(c.CounterDigits, '0') : n.ToString(CultureInfo.InvariantCulture);

    private static string Time(string arg, string dflt, MacroContext c, bool utc)
    {
        var fmt = arg.Length > 0 ? arg : dflt;
        if (fmt.Length > 0 && fmt[0] == '"') fmt = fmt[1..];
        if (fmt.Length > 0 && fmt[^1] == '"') fmt = fmt[..^1];
        var t = utc ? DateTime.SpecifyKind(c.UtcNow, DateTimeKind.Utc) : TimeZoneInfo.ConvertTimeFromUtc(DateTime.SpecifyKind(c.UtcNow, DateTimeKind.Utc), c.Zone);
        return Strftime.Format(fmt, t, utc, c.Zone);
    }

    private static double Num(string s)
    {
        s = s.Trim();
        int n = 0;
        while (n < s.Length && (char.IsAsciiDigit(s[n]) || s[n] == '.' || (n == 0 && (s[n] == '-' || s[n] == '+')))) n++;
        return double.TryParse(s[..n], NumberStyles.Float, CultureInfo.InvariantCulture, out var v) ? v : double.NaN;
    }

    // on, off or t (toggle), as fldigi reads them: by their start.
    private static string Switch(string arg)
    {
        var a = arg.Trim().ToLowerInvariant();
        return a.StartsWith("on", StringComparison.Ordinal) ? "on" : a.StartsWith("off", StringComparison.Ordinal) ? "off"
             : a.StartsWith('t') ? "t" : "";
    }

    // The tags that stand for an action: what they leave in the text ("" mostly).
    private static string Action(string prefix, string arg, string whole, MacroContext c, MacroPlan p)
    {
        bool after = prefix.StartsWith("<@", StringComparison.Ordinal);
        var list = after ? p.AfterTx : p.Now;
        string bare = after ? "<" + prefix[2..] : prefix;
        switch (bare)
        {
            case "<COMMENT:": case "<#": break;
            case "<TX>": p.StartTx = true; break;
            case "<RX>": p.ReturnToRx = true; break;
            case "<TX/RX>": p.ToggleTxRx = true; break;
            case "<ID>": p.ModeId = true; break;
            case "<CWID>": p.CwId = true; break;
            case "<INCR>": p.Counter++; break;
            case "<DECR>": p.Counter = Math.Max(0, p.Counter - 1); break;
            case "<IDLE:": if (Num(arg) is > 0 and var idle) p.IdleSeconds = idle; break;
            case "<TIMER:": if (Num(arg) is >= 1 and var timer) p.TimerSeconds = (int)timer; break;
            case "<WAIT:":
                if (Num(arg) is > 0 and var w)
                {
                    if (after) list.Add(new MacroAction(MacroActionKind.Wait, Value: w));
                    else p.WaitSeconds = w;
                }
                break;
            case "<TUNE:":
                if (Num(arg) is var tn && !double.IsNaN(tn))
                {
                    if (tn <= 0) tn = 1;
                    if (after) list.Add(new MacroAction(MacroActionKind.Tune, Value: tn));
                    else p.TuneSeconds = tn;
                }
                break;
            case "<SKED:":
                if (!c.SkipSked && Sked(arg, c.UtcNow) is { } skedAt) p.SkedAtUtc = skedAt;
                break;
            case "<GET>": p.Get = true; break;
            case "<LOG":
            case "<LNW":
            {
                // <LOG> logs as the macro runs; <LNW> when the transmission it is in has
                // been sent (fldigi: at that point in the text). ":note" is added to the notes.
                var note = whole.Contains(':') ? whole[(whole.IndexOf(':') + 1)..^1] : "";
                // Value: the counter at the tag, the serial number this contact was given
                // when the text sent none (fldigi logs its serial field as it is then:
                // "<LOG><INCR>" logs the number before the step).
                (bare == "<LNW" ? p.AfterTx : list).Add(new MacroAction(MacroActionKind.Log, note, Value: p.Counter));
                break;
            }
            case "<EQSL":
                // fldigi's <EQSL> and <EQSL:message>: the contact goes to eQSL too
                // (with that card message), whether it is logged before or after.
                list.Add(new MacroAction(MacroActionKind.Eqsl, whole.Contains(':') ? whole[(whole.IndexOf(':') + 1)..^1] : ""));
                break;
            case "<CLRLOG>": p.AfterTx.Add(new MacroAction(MacroActionKind.ClearQso)); break;
            case "<CLRRX>": list.Add(new MacroAction(MacroActionKind.ClearRx)); break;
            case "<CLRTX>": list.Add(new MacroAction(MacroActionKind.ClearTx)); break;
            case "<CLRQSO>": list.Add(new MacroAction(MacroActionKind.ClearQso)); break;
            case "<TXRSID:": if (Switch(arg) is { Length: > 0 } a1) list.Add(new MacroAction(MacroActionKind.TxRsid, a1)); break;
            case "<RXRSID:": if (Switch(arg) is { Length: > 0 } a2) list.Add(new MacroAction(MacroActionKind.RxRsid, a2)); break;
            case "<AFC:": if (Switch(arg) is { Length: > 0 } a3) list.Add(new MacroAction(MacroActionKind.Afc, a3)); break;
            case "<SQL:": if (Switch(arg) is { Length: > 0 } a4) list.Add(new MacroAction(MacroActionKind.Squelch, a4)); break;
            case "<REV:": if (Switch(arg) is { Length: > 0 } a5) list.Add(new MacroAction(MacroActionKind.Reverse, a5)); break;
            case "<SQLCH:": if (Num(arg) is var sq && !double.IsNaN(sq)) list.Add(new MacroAction(MacroActionKind.SquelchLevel, Value: Math.Clamp(sq, 0, 100))); break;
            case "<WPM:":
            {
                // <WPM:speed[:farnsworth]>
                var parts = arg.Split(':');
                if (Num(parts[0]) is var wpm && !double.IsNaN(wpm))
                    list.Add(new MacroAction(MacroActionKind.CwWpm, Value: Math.Clamp(wpm, 5, 200),
                        Value2: parts.Length > 1 && Num(parts[1]) is var fw && !double.IsNaN(fw) ? fw : double.NaN));
                break;
            }
            case "<RISE:": if (Num(arg) is var ri && !double.IsNaN(ri)) list.Add(new MacroAction(MacroActionKind.CwRise, Value: ri)); break;
            case "<PRE:": if (Num(arg) is var pr && !double.IsNaN(pr)) list.Add(new MacroAction(MacroActionKind.CwPre, Value: pr)); break;
            case "<POST:": if (Num(arg) is var po && !double.IsNaN(po)) list.Add(new MacroAction(MacroActionKind.CwPost, Value: po)); break;
            case "<TXATTEN:": if (Num(arg) is var at && !double.IsNaN(at)) list.Add(new MacroAction(MacroActionKind.TxAtten, Value: Math.Clamp(at, -30, 0))); break;
            case "<MODEM:":
            {
                // <MODEM:name> or <MODEM:name:carrier>
                var parts = arg.Split(':');
                if (parts[0].Trim().Length > 0)
                    list.Add(new MacroAction(MacroActionKind.Mode, parts[0].Trim(),
                        parts.Length > 1 && Num(parts[1]) is var hz && !double.IsNaN(hz) ? hz : double.NaN));
                break;
            }
            case "<GOFREQ:": if (Num(arg) is var gf && !double.IsNaN(gf)) list.Add(new MacroAction(MacroActionKind.GoFreq, Value: gf)); break;
            case "<GOHOME>": list.Add(new MacroAction(MacroActionKind.GoHome)); break;
            case "<SRCHUP>": list.Add(new MacroAction(MacroActionKind.SearchUp)); break;
            case "<SRCHDN>": list.Add(new MacroAction(MacroActionKind.SearchDown)); break;
            case "<QSY:":
            {
                // <QSY:kHz[:audio Hz]>; fldigi steps through a list "a;b;c" one QSY at a
                // time: SimpleDigi takes the first.
                var first = arg.Split(';')[0];
                var parts = first.Split(':');
                if (Num(parts[0]) is var khz && !double.IsNaN(khz) && khz > 0)
                    list.Add(new MacroAction(MacroActionKind.Qsy, Value: khz * 1000.0,
                        Value2: parts.Length > 1 && Num(parts[1]) is var af && !double.IsNaN(af) ? af : double.NaN));
                if (arg.Contains(';')) p.Warnings.Add($"{whole}: only the first frequency of the list is used");
                break;
            }
            case "<RIGMODE:": if (arg.Trim().Length > 0) list.Add(new MacroAction(MacroActionKind.RigMode, arg.Trim())); break;
            case "<PUSH":
            {
                // <PUSH> keeps the mode and the carrier; <PUSH:m>, <PUSH:f>, <PUSH:mf> one or both.
                var what = whole.Contains(':') ? whole[(whole.IndexOf(':') + 1)..^1].ToLowerInvariant() : "mf";
                list.Add(new MacroAction(MacroActionKind.Push, what));
                break;
            }
            case "<POP>": list.Add(new MacroAction(MacroActionKind.Pop)); break;
        }
        return "";
    }

    // <SKED:hhmm[ss][:YYYYMMDD]>, UTC. Without a date: today, or tomorrow when that
    // time has passed today.
    private static DateTime? Sked(string arg, DateTime now)
    {
        var parts = arg.Trim().Split(':');
        var t = parts[0].Trim();
        if (t.Length == 4) t += "00";
        if (t.Length != 6 || !int.TryParse(t, NumberStyles.None, CultureInfo.InvariantCulture, out var hms)) return null;
        int h = hms / 10000, m = hms / 100 % 100, sec = hms % 100;
        if (h > 23 || m > 59 || sec > 59) return null;
        DateTime day;
        if (parts.Length > 1 && parts[1].Trim().Length == 8
            && DateTime.TryParseExact(parts[1].Trim(), "yyyyMMdd", CultureInfo.InvariantCulture, DateTimeStyles.None, out var d))
            day = d;
        else
        {
            day = now.Date;
            if (day + new TimeSpan(h, m, sec) <= now) day = day.AddDays(1);
        }
        return DateTime.SpecifyKind(day + new TimeSpan(h, m, sec), DateTimeKind.Utc);
    }
}
