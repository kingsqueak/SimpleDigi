namespace SimpleDigi.Macros;

/// <summary>Whether SimpleDigi carries out a tag.</summary>
public enum TagStatus
{
    /// <summary>Carried out, as fldigi does.</summary>
    Runs,
    /// <summary>Not yet: a later session or a feature SimpleDigi does not have yet.</summary>
    Later,
    /// <summary>Left out on purpose (section 5 of the engine plan): never carried out.</summary>
    Dropped,
}

/// <summary>One of fldigi's macro tags: how it starts (fldigi matches the start
/// only: "&lt;LT" is &lt;LT&gt; and &lt;LT:format&gt;), what SimpleDigi does with it,
/// and whether fldigi takes a newline just before the tag away with it (its
/// substitute(): every tag that stands for an action rather than a value).</summary>
public sealed record MacroTag(string Prefix, TagStatus Status, bool EatsNewline, string Note = "")
{
    /// <summary>The tag as the operator knows it: "&lt;TX&gt;", "&lt;TIMER:…&gt;".</summary>
    public string Display => Prefix.EndsWith('>') ? Prefix : Prefix.EndsWith(':') ? Prefix + "…>" : Prefix + "…>";
}

/// <summary>
/// fldigi's tag table (macros.cxx, mtags[]), in its order, which decides which
/// tag a "&lt;" starts when two begin alike. A "&lt;" that starts none of them is
/// left in the text, as fldigi leaves it ("&lt;&lt; N0CALL &gt;&gt;").
/// </summary>
public static class MacroTags
{
    private const string Contest = "contest exchanges come with contest support (S5f)";
    private const string Instream = "commands run at a point inside the transmission (<!…>) are not in SimpleDigi yet";
    private const string RigFilter = "setting the radio's filter from a macro is not in SimpleDigi yet";

    private static MacroTag R(string p, bool eats = false) => new(p, TagStatus.Runs, eats);
    private static MacroTag L(string p, bool eats, string why) => new(p, TagStatus.Later, eats, why);
    private static MacroTag D(string p, bool eats, string why) => new(p, TagStatus.Dropped, eats, why);

    public static readonly IReadOnlyList<MacroTag> All =
    [
        D("<CPS_FILE:", true, "speed tests are not in SimpleDigi"), D("<CPS_N:", false, "speed tests are not in SimpleDigi"),
        D("<CPS_STRING:", false, "speed tests are not in SimpleDigi"), D("<CPS_TEST", false, "speed tests are not in SimpleDigi"),
        D("<WAV_FILE:", true, "speed tests are not in SimpleDigi"), D("<WAV_N:", false, "speed tests are not in SimpleDigi"),
        D("<WAV_STRING:", false, "speed tests are not in SimpleDigi"), D("<WAV_TEST", false, "speed tests are not in SimpleDigi"),
        R("<COMMENT:", true), R("<#", true),
        R("<CALL>"), R("<FREQ>"), R("<BAND>"), R("<TX_PWR>"), R("<LOC>"), R("<MODE>"), R("<NAME>"), R("<QTH>"),
        R("<RST>"), R("<ST>"), R("<PR>"), R("<MYCALL>"), R("<MYLOC>"), R("<MYNAME>"), R("<MYQTH>"), R("<MYRST>"),
        L("<MYCLASS>", false, Contest), L("<MYSECTION>", false, Contest),
        R("<MYSTATE>"), R("<MYST>"), R("<MYCOUNTY>"), R("<MYCNTY>"), R("<ANTENNA>"),
        R("<QSOTIME>"), R("<QSONBR>"), R("<NXTNBR>"),
        L("<INFO1>", false, "the modem's signal report is not passed to macros yet"),
        L("<INFO2>", false, "the modem's signal report is not passed to macros yet"),
        R("<LDT>"), R("<LDT:"), R("<ILDT"), R("<ZDT>"), R("<ZDT:"), R("<IZDT"), R("<LT"), R("<ZT"),
        R("<LD>"), R("<LD:"), R("<ZD>"), R("<ZD:"),
        R("<ID>", true),
        L("<TEXT>", true, "the text ID from a macro is not in SimpleDigi yet (the setting sends it with every transmission)"),
        L("<VIDEO:", true, "waterfall text from a macro is not in SimpleDigi yet"),
        R("<CWID>", true),
        D("<VER>", false, "the program version is left out"),
        D("<RIGCAT:", true, "raw radio commands are left out: SimpleDigi talks to the radio through TCI or rigctld"),
        D("<FLRIG:", true, "flrig is not used by SimpleDigi"),
        R("<CNTR>"), R("<DECR>", true), R("<INCR>", true),
        L("<X1>", false, Contest), L("<XIN>", false, Contest), L("<XOUT>", false, Contest),
        L("<FDCLASS>", false, Contest), L("<FDSECT>", false, Contest), L("<CLASS>", false, Contest), L("<SECTION>", false, Contest),
        L("<XBEG>", true, Contest), L("<XEND>", true, Contest), L("<SAVEXCHG>", true, Contest),
        L("<SERNO>", false, Contest), L("<LASTNO>", false, Contest),
        R("<LOG", true), R("<LNW", true), R("<CLRLOG>", true),
        L("<EQSL", true, "eQSL comes with the online logs (S5c)"),
        R("<TIMER:", true),
        L("<AFTER:", true, "<AFTER:> is not in SimpleDigi yet; <TIMER:> is"),
        R("<IDLE:", true), R("<TUNE:", true), R("<WAIT:", true),
        L("<NRSID:", true, "the number of RSIDs is not in SimpleDigi yet"),
        L("<MODEM>", false, "the contest form <MODEM> name is not in SimpleDigi yet; <MODEM:name> is"),
        R("<MODEM:", true),
        D("<EXEC>", false, "running programs from a macro is left out: it is a security risk"),
        D("</EXEC>", true, "running programs from a macro is left out: it is a security risk"),
        R("<STOP>"), R("<CONT>"),
        L("<PAUSE>", true, "pausing a transmission is not in SimpleDigi yet"),
        R("<GET>"),
        R("<CLRRX>", true), R("<CLRTX>", true), R("<CLRQSO>", true),
        D("<FOCUS>", true, "left out: there is only one transmit box"),
        L("<QSY+:", true, "stepping the radio's frequency is not in SimpleDigi yet; <QSY:> is"),
        R("<FILE:", true),
        R("<WPM:", true), R("<RISE:", true), R("<PRE:", true), R("<POST:", true),
        R("<AFC:", true),
        L("<LOCK:", true, "SimpleDigi always transmits where it receives: there is no separate transmit frequency to lock"),
        R("<SQL:", true), R("<SQLCH:", true), R("<REV:", true),
        L("<HS:", true, "the high-speed Hell setting is not in SimpleDigi yet"),
        R("<RXRSID:", true), R("<TXRSID:", true),
        D("<DTMF:", true, "DTMF tones are left out"),
        R("<SRCHUP>", true), R("<SRCHDN>", true), R("<GOHOME>", true), R("<GOFREQ:", true),
        L("<QRG:", true, "writing the frequency into the receive text is not in SimpleDigi yet"),
        R("<QSY:", true),
        L("<QSYTO>", true, "the frequency stored with <QSYTO> is not in SimpleDigi yet"),
        L("<QSYFM>", true, "the frequency stored with <QSYTO> is not in SimpleDigi yet"),
        R("<RIGMODE:", true),
        L("<FILWID:", true, RigFilter), L("<RIGHI:", true, RigFilter), L("<RIGLO:", true, RigFilter),
        D("<MAPIT:", false, "maps are left out"), D("<MAPIT>", false, "maps are left out"),
        L("<REPEAT>", true, "repeating a macro without end is not in SimpleDigi yet; <TIMER:> is"),
        R("<SKED:", true),
        L("<UNTIL:", true, "<UNTIL:> is not in SimpleDigi yet"),
        D("<LOCAL>", true, "left out: <SKED:> times are UTC"),
        R("<TXATTEN:", true), R("<POP>", true), R("<PUSH", true),
        D("<DIGI>", false, "left out"),
        D("<ALERT:", true, "left out: notifications take its place (S5e)"),
        D("<AUDIO:", true, "left out"),
        D("<GEN_START>", true, "left out: writing a transmission to WAV comes in S5h"),
        D("<GEN_STOP>", false, "left out: writing a transmission to WAV comes in S5h"),
        D("<GEN_PAUSE>", false, "left out: writing a transmission to WAV comes in S5h"),
        L("<BUFFERED>", true, "buffered macros are not in SimpleDigi yet"),
        D("<TALK:", true, "left out"), D("<CSV:", true, "left out"), D("<WX>", false, "weather reports are left out"),
        D("<WX:", true, "weather reports are left out"),
        L("<IMAGE:", true, "pictures from a macro are not in SimpleDigi yet"),
        L("<AVATAR>", true, "pictures from a macro are not in SimpleDigi yet"),
        L("<!WPM:", true, Instream), L("<!RISE:", true, Instream), L("<!PRE:", true, Instream), L("<!POST:", true, Instream),
        L("<!GOHOME>", true, Instream), L("<!GOFREQ:", true, Instream), L("<!QSY:", true, Instream), L("<!IDLE:", true, Instream),
        L("<!WAIT:", true, Instream), L("<!SKED:", true, Instream), L("<!MODEM:", true, Instream), L("<!RIGMODE:", true, Instream),
        L("<!FILWID:", true, Instream), L("<!RIGHI:", true, Instream), L("<!RIGLO:", true, Instream), L("<!TXATTEN:", true, Instream),
        D("<!RIGCAT:", true, "raw radio commands are left out"), D("<!FLRIG:", true, "flrig is not used by SimpleDigi"),
        L("<!PUSH", true, Instream), L("<!POP>", true, Instream), D("<!DIGI>", true, "left out"),
        L("<!FREQ>", true, Instream), L("<!TUNE:", true, Instream),
        R("<@MODEM:", true),
        D("<@RIGCAT:", true, "raw radio commands are left out"), D("<@FLRIG:", true, "flrig is not used by SimpleDigi"),
        R("<@GOFREQ:", true), R("<@GOHOME>", true), R("<@RIGMODE:", true),
        L("<@FILWID:", true, RigFilter), L("<@QSY+:", true, "stepping the radio's frequency is not in SimpleDigi yet"),
        L("<@RIGHI:", true, RigFilter), L("<@RIGLO:", true, RigFilter),
        R("<@TXRSID:", true),
        L("<@LOCK:", true, "SimpleDigi always transmits where it receives: there is no separate transmit frequency to lock"),
        R("<@WAIT:", true), R("<@TUNE:", true), R("<@PUSH", true), R("<@POP>", true),
        R("<RX>", true), R("<TX>", true), R("<TX/RX>", true),
        // Not in mtags[]: expandMacro handles them before the table.
        L("<SAVE", true, "saving the macro file from a macro is not in SimpleDigi"),
        L("<MACROS:", true, "loading another macro file from a macro is not in SimpleDigi yet"),
    ];

    /// <summary>The tag starting at <paramref name="i"/> (a '&lt;'), as fldigi
    /// would pick it, or null. Case is ignored, as fldigi ignores it.</summary>
    public static MacroTag? At(string s, int i)
    {
        // expandMacro looks for these two before the table.
        foreach (var t in All)
            if ((t.Prefix == "<SAVE" || t.Prefix == "<MACROS:") && string.Compare(s, i, t.Prefix, 0, t.Prefix.Length, StringComparison.OrdinalIgnoreCase) == 0)
                return t;
        foreach (var t in All)
            if (string.Compare(s, i, t.Prefix, 0, t.Prefix.Length, StringComparison.OrdinalIgnoreCase) == 0)
                return t;
        return null;
    }

    /// <summary>A tag of a macro that SimpleDigi does not carry out.</summary>
    public sealed record Unsupported(string Text, MacroTag Tag)
    {
        public override string ToString() => $"{Text}: {Tag.Note}";
    }

    /// <summary>The tags of a macro's text that SimpleDigi does not carry out,
    /// each once, in the order they come.</summary>
    public static List<Unsupported> Check(string text)
    {
        var list = new List<Unsupported>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        for (int i = text.IndexOf('<'); i >= 0 && i < text.Length; i = text.IndexOf('<', i + 1))
        {
            var t = At(text, i);
            if (t == null || t.Status == TagStatus.Runs) continue;
            int end = text.IndexOf('>', i);
            var whole = end < 0 ? text[i..] : text[i..(end + 1)];
            if (seen.Add(whole)) list.Add(new Unsupported(whole, t));
        }
        return list;
    }
}
