using System.Globalization;
using System.Text.RegularExpressions;

namespace SimpleDigi.Online;

/// <summary>What kind of signal a spot is, as far as its comment and frequency tell.</summary>
public enum SpotKind
{
    /// <summary>A mode SimpleDigi works, named in the comment (PSK31, RTTY, OLIVIA 8/500...).</summary>
    Ours,
    /// <summary>No mode named, on a frequency where PSK, RTTY and the like are found.</summary>
    DataBand,
    /// <summary>A digital mode SimpleDigi does not work (FT8, JS8, packet...), named or by its usual frequency.</summary>
    OtherDigital,
    /// <summary>CW, phone, or nothing known.</summary>
    Other,
}

/// <summary>Which spots the panel shows.</summary>
public enum SpotFilter
{
    /// <summary>Modes SimpleDigi works, and spots with no mode in the data part of a band.</summary>
    Ours,
    /// <summary>Every digital mode, FT8 and the like too.</summary>
    Digital,
    /// <summary>Everything, CW and phone too.</summary>
    All,
}

/// <summary>A spot from a DX cluster.</summary>
public sealed record DxSpot(
    string Spotter,
    double FrequencyHz,
    string Call,
    string Comment,
    DateTime TimeUtc,
    string Locator = "")
{
    public double Khz => FrequencyHz / 1000;
    public string MhzText => (FrequencyHz / 1e6).ToString("0.0000", CultureInfo.InvariantCulture);
}

/// <summary>Reads the spot lines of DX Spider, AR-Cluster and CC Cluster: the live
/// "DX de" line and the lines of "sh/dx".</summary>
public static partial class DxSpotParser
{
    //   DX de W3LPL-#:   14080.0  K1ABC        RTTY 15 dB 45 BPS CQ           1832Z FN42
    [GeneratedRegex(@"^DX\s+de\s+([A-Z0-9/\-#]+)\s*:?\s*(\d{3,8}(?:\.\d{1,3})?)\s+([A-Z0-9/]+)\s*(.*?)\s*(?:(\d{4})Z)?(?:\s+([A-R]{2}\d{2}(?:[A-X]{2})?))?\s*$",
        RegexOptions.IgnoreCase)]
    private static partial Regex LiveRe();

    //   14074.0  JA1XYZ       4-Dec-2026 1830Z  FT8 -12dB              <W1AW>
    [GeneratedRegex(@"^\s*(\d{3,8}(?:\.\d{1,3})?)\s+([A-Z0-9/]+)\s+(\d{1,2}-[A-Z]{3}-\d{4})\s+(\d{4})Z\s*(.*?)\s*<([A-Z0-9/\-#]+)>\s*$",
        RegexOptions.IgnoreCase)]
    private static partial Regex ShowRe();

    // fldigi's own spots carry the hertz below 100 as [nn] after the mode.
    [GeneratedRegex(@"\[(\d{2})\]")]
    private static partial Regex HertzRe();

    /// <summary>A spot from one line of the cluster, or null. <paramref name="nowUtc"/>
    /// dates the live line's time (a time later than now is yesterday's).</summary>
    public static DxSpot? Parse(string line, DateTime nowUtc)
    {
        line = line.Trim();
        var m = LiveRe().Match(line);
        if (m.Success)
        {
            if (!Khz(m.Groups[2].Value, m.Groups[4].Value, out var hz)) return null;
            var when = nowUtc;
            if (m.Groups[5].Success && Hhmm(m.Groups[5].Value) is { } t)
            {
                when = nowUtc.Date + t;
                if (when > nowUtc.AddMinutes(10)) when = when.AddDays(-1);
            }
            return new DxSpot(Spotter(m.Groups[1].Value), hz, m.Groups[3].Value.ToUpperInvariant(), m.Groups[4].Value.Trim(),
                DateTime.SpecifyKind(when, DateTimeKind.Utc), m.Groups[6].Success ? m.Groups[6].Value.ToUpperInvariant() : "");
        }
        m = ShowRe().Match(line);
        if (m.Success)
        {
            if (!Khz(m.Groups[1].Value, m.Groups[5].Value, out var hz)) return null;
            if (!DateTime.TryParseExact(m.Groups[3].Value, "d-MMM-yyyy", CultureInfo.InvariantCulture, DateTimeStyles.None, out var day)) return null;
            if (Hhmm(m.Groups[4].Value) is not { } t) return null;
            return new DxSpot(Spotter(m.Groups[6].Value), hz, m.Groups[2].Value.ToUpperInvariant(), m.Groups[5].Value.Trim(),
                DateTime.SpecifyKind(day + t, DateTimeKind.Utc));
        }
        return null;
    }

    private static string Spotter(string s) => s.ToUpperInvariant().TrimEnd(':');

    private static bool Khz(string text, string comment, out double hz)
    {
        hz = 0;
        if (!double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var khz)) return false;
        if (khz < 100 || khz > 300_000_000) return false;   // 100 kHz to 300 GHz
        hz = Math.Round(khz * 1000);
        // [nn]: only when the kHz has its one decimal (fldigi's 14070.5 [37] is 14 070 537 Hz).
        if (HertzRe().Match(comment) is { Success: true } h && text.Contains('.') && text.Length - text.IndexOf('.') == 2)
            hz += int.Parse(h.Groups[1].Value, CultureInfo.InvariantCulture);
        return true;
    }

    private static TimeSpan? Hhmm(string s)
    {
        int h = (s[0] - '0') * 10 + (s[1] - '0'), mi = (s[2] - '0') * 10 + (s[3] - '0');
        return h < 24 && mi < 60 ? new TimeSpan(h, mi, 0) : null;
    }
}

/// <summary>The mode of a spot: from its comment, else from where it is in the band.</summary>
public static partial class SpotModes
{
    /// <summary>What was found. <c>Mode</c> is a SimpleDigi mode name to switch to
    /// (empty when none); <c>Label</c> is shown in the list ("FT8?" when only the
    /// frequency says so).</summary>
    public sealed record Guess(SpotKind Kind, string Mode, string Label);

    /// <summary>The mode of a spot. <paramref name="modes"/> are the engine's mode names.</summary>
    public static Guess Classify(string comment, double hz, IReadOnlyCollection<string> modes)
    {
        var c = " " + comment.ToUpperInvariant() + " ";
        // A mode name exactly as SimpleDigi has it: MFSK16, THOR22, MT63-1KL, OLIVIA-8/500.
        foreach (var token in c.Split([' ', ',', ';', '(', ')', '[', ']', '!'], StringSplitOptions.RemoveEmptyEntries))
        {
            var t = token.Trim('.', ':');
            // OLIVIA and CONTESTIA alone are the engine's custom ones: the patterns below choose.
            if (t.Length >= 2 && t is not ("OLIVIA" or "CONTESTIA") && Has(modes, t) is { } exact && !OtherRe().IsMatch(t)) return Found(exact);
        }
        foreach (var (re, make) in Patterns)
        {
            var m = re.Match(c);
            if (!m.Success) continue;
            foreach (var name in make(m))
                if (Has(modes, name) is { } found) return Found(found);
        }
        if (OtherRe().Match(c) is { Success: true } o)
            return new(SpotKind.OtherDigital, "", o.Groups[1].Value.Replace("-", "", StringComparison.Ordinal));
        if (PhoneRe().Match(c) is { Success: true } p) return new(SpotKind.Other, "", p.Groups[1].Value);
        // Nothing named: where it is in the band.
        if (WeakSignalWindow(hz) is { } w) return new(SpotKind.OtherDigital, "", w + "?");
        if (InDataPart(hz)) return new(SpotKind.DataBand, "", "");
        return new(SpotKind.Other, "", "");
    }

    /// <summary>SimpleDigi works CW too, but CW is not a digital mode: it shows only with "everything".</summary>
    private static Guess Found(string mode) =>
        new(string.Equals(mode, "CW", StringComparison.OrdinalIgnoreCase) ? SpotKind.Other : SpotKind.Ours, mode, Shown(mode));

    /// <summary>Whether a spot of this kind shows with the filter.</summary>
    public static bool Shows(SpotKind kind, SpotFilter filter) => filter switch
    {
        SpotFilter.All => true,
        SpotFilter.Digital => kind != SpotKind.Other,
        _ => kind is SpotKind.Ours or SpotKind.DataBand,
    };

    private static string? Has(IReadOnlyCollection<string> modes, string name) =>
        modes.FirstOrDefault(m => string.Equals(m, name, StringComparison.OrdinalIgnoreCase));

    /// <summary>BPSK31 is PSK31 to most people.</summary>
    private static string Shown(string mode) =>
        mode.StartsWith("BPSK", StringComparison.OrdinalIgnoreCase) ? mode[1..] : mode;

    private static string Width(string w) => w.ToUpperInvariant() switch
    {
        "1000" => "1K", "2000" => "2K", var x => x,
    };

    private static readonly (Regex, Func<Match, IEnumerable<string>>)[] Patterns =
    [
        (new(@"\b8PSK[- ]?(125|250|500|1000|1200)(FL|F)?\b"), m => [$"8PSK{m.Groups[1].Value}{m.Groups[2].Value}"]),
        (new(@"\bQPSK[- ]?(31|63|125|250|500)\b"), m => [$"QPSK{m.Groups[1].Value}"]),
        (new(@"\bB?PSK[- ]?(31|63|125|250|500|1000)(F)?\b"), m => [$"BPSK{m.Groups[1].Value}{m.Groups[2].Value}"]),
        (new(@"\b(?:OLIVIA|OL)[- ]?(\d{1,2})[/-](\d{3,4}|1K|2K)\b"), m => [$"OLIVIA-{m.Groups[1].Value}/{Width(m.Groups[2].Value)}"]),
        (new(@"\bOLIVIA\b"), _ => ["OLIVIA-8/500", "OLIVIA"]),
        (new(@"\bCONTESTIA[- ]?(\d{1,2})[/-](\d{3,4}|1K|2K)\b"), m => [$"Cont-{m.Groups[1].Value}/{Width(m.Groups[2].Value)}"]),
        (new(@"\bCONTESTIA\b"), _ => ["CONTESTIA"]),
        (new(@"\bMT-?63[- ]?(500|1K|1000|2K|2000)?([SL])?\b"), m =>
            [$"MT63-{(m.Groups[1].Success ? Width(m.Groups[1].Value) : "1K")}{(m.Groups[2].Success ? m.Groups[2].Value : "L")}"]),
        (new(@"\bMFSK[- ]?(4|8|11|16|22|31|32|64|128)(L)?\b"), m => [$"MFSK{m.Groups[1].Value}{m.Groups[2].Value}"]),
        (new(@"\bMFSK\b"), _ => ["MFSK16"]),
        (new(@"\bTHOR[- ]?(\d{1,3}(?:X\d)?|M)\b"), m => [$"THOR{m.Groups[1].Value}"]),
        (new(@"\bTHOR\b"), _ => ["THOR16"]),
        (new(@"\bDOM(?:INO)?(?:EX|X)?[- ]?(\d{1,2}|M)\b"), m => [$"DOMX{m.Groups[1].Value}", $"DOMEX{m.Groups[1].Value}"]),
        (new(@"\bDOMINO(?:EX)?\b"), _ => ["DOMX11"]),
        (new(@"\b(?:FELD[- ]?HELL|HELLSCHREIBER|HELL)\b"), _ => ["FELDHELL"]),
        (new(@"\bTHROB\b"), _ => ["THROB1"]),
        (new(@"\bSCAMP\w*\b"), _ => ["SCAMPFSK"]),
        (new(@"\bSITOR(?:-?B)?\b"), _ => ["SITORB"]),
        (new(@"\b(RTTY|NAVTEX|FSQ|IFKP|CW)\b"), m => [m.Groups[1].Value]),
        (new(@"\bPSK\b"), _ => ["BPSK31"]),
    ];

    [GeneratedRegex(@"\b(FT-?8|FT-?4|FT2|JS8(?:CALL)?|JT65|JT9|JT4|Q65|FST4W?|WSPR|MSK144|PACKET|APRS|PACTOR|VARA|ARDOP|WINMOR|SSTV|FREEDV|D-?STAR|DMR|C4FM|M17|JTTY)\b")]
    private static partial Regex OtherRe();

    [GeneratedRegex(@"\b(SSB|USB|LSB|AM|FM)\b")]
    private static partial Regex PhoneRe();

    // The dials of FT8, FT4 and JS8 (kHz); their signals are within 3 kHz above.
    private static readonly (double Khz, string Mode)[] WeakSignal =
    [
        (1840, "FT8"), (3573, "FT8"), (5357, "FT8"), (7074, "FT8"), (10136, "FT8"), (14074, "FT8"), (18100, "FT8"),
        (21074, "FT8"), (24915, "FT8"), (28074, "FT8"), (50313, "FT8"), (50323, "FT8"), (144174, "FT8"),
        (3575, "FT4"), (7047.5, "FT4"), (10140, "FT4"), (14080, "FT4"), (18104, "FT4"), (21140, "FT4"), (24919, "FT4"),
        (28180, "FT4"), (50318, "FT4"),
        (3578, "JS8"), (7078, "JS8"), (10130, "JS8"), (14078, "JS8"), (21078, "JS8"), (24922, "JS8"), (28078, "JS8"),
    ];

    /// <summary>The weak-signal mode whose usual frequency this is, or null.</summary>
    public static string? WeakSignalWindow(double hz)
    {
        double khz = hz / 1000;
        foreach (var (dial, mode) in WeakSignal)
            if (khz >= dial && khz <= dial + 3) return mode;
        return null;
    }

    // Where PSK, RTTY, Olivia and the other keyboard modes are usually found (kHz).
    private static readonly (double Lo, double Hi)[] DataParts =
    [
        (1838, 1843), (3570, 3600), (7035, 7045), (7065, 7125), (10130, 10150), (14065, 14112), (18095, 18110),
        (21065, 21110), (24915, 24930), (28065, 28150), (50290, 50330),
    ];

    /// <summary>In the part of an HF band where keyboard digital modes are usually found.</summary>
    public static bool InDataPart(double hz)
    {
        double khz = hz / 1000;
        foreach (var (lo, hi) in DataParts)
            if (khz >= lo && khz <= hi) return true;
        return false;
    }

    /// <summary>The signal's middle on the air. RTTY is spotted on its mark,
    /// the upper tone; the middle is half the shift lower.</summary>
    public static double SignalCentreHz(double spotHz, string mode, double rttyShiftHz = 170) =>
        string.Equals(mode, "RTTY", StringComparison.OrdinalIgnoreCase) ? spotHz - rttyShiftHz / 2 : spotHz;
}
