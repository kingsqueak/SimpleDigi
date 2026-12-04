using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

namespace SimpleDigi.Logbook;

/// <summary>The parts an exchange is made of. <see cref="Text"/> is free text the
/// operator sets (a state, a zone, a name); <see cref="ClassSection"/> is Field
/// Day's class and ARRL/RAC section.</summary>
[Flags]
public enum ExchangePart { None = 0, Rst = 1, Serial = 2, Text = 4, ClassSection = 8 }

/// <summary>When a call worked again counts as a dupe (a contact that scores nothing).</summary>
public enum DupeRule
{
    /// <summary>Once on each band, whatever the mode.</summary>
    PerBand,
    /// <summary>Once on each band in each mode group: CW, phone, digital.</summary>
    PerBandAndMode,
}

/// <summary>One contest SimpleDigi knows: its Cabrillo name, its ADIF CONTEST_ID,
/// what is sent and received, and when a contact is a dupe.</summary>
public sealed record ContestDef(
    string Id, string AdifId, string Name, ExchangePart Sent, ExchangePart Received, DupeRule Dupes, string Hint)
{
    public bool IsOther => Id.Length == 0;
    public bool SendsSerial => Sent.HasFlag(ExchangePart.Serial);
    public bool IsFieldDay => Sent.HasFlag(ExchangePart.ClassSection);
    public override string ToString() => Name;
}

/// <summary>
/// Contest support (S5f): the contests offered, the exchange sent, the dupe
/// check and Field Day's classes and sections. Scoring is left to the contest's
/// own log checker, which reads the Cabrillo file.
/// </summary>
public static partial class Contests
{
    /// <summary>Any contest: the operator types its Cabrillo name and sends what it asks.</summary>
    public static readonly ContestDef Other = new("", "", "Other contest",
        ExchangePart.Rst | ExchangePart.Serial | ExchangePart.Text, ExchangePart.Rst | ExchangePart.Serial | ExchangePart.Text,
        DupeRule.PerBandAndMode,
        "Type the contest's Cabrillo name (from its rules), and what you send besides the report and the number in \"My exchange\".");

    public static readonly IReadOnlyList<ContestDef> All =
    [
        new("ARRL-FD", "ARRL-FIELD-DAY", "ARRL Field Day", ExchangePart.ClassSection, ExchangePart.ClassSection, DupeRule.PerBandAndMode,
            "Send your class and section, as 2A ENY. Each station once a band in each of CW, phone and digital."),
        new("WFD", "WFD", "Winter Field Day", ExchangePart.ClassSection, ExchangePart.ClassSection, DupeRule.PerBandAndMode,
            "Send your class (H home, I indoor, O outdoor, M mobile) and section, as 1H ENY. Each station once a band in each of CW, phone and digital."),
        new("ARRL-RTTY", "ARRL-RTTY", "ARRL RTTY Roundup", ExchangePart.Rst | ExchangePart.Text, ExchangePart.Rst | ExchangePart.Text, DupeRule.PerBand,
            "Send the report and your state or province (\"My exchange\"); stations outside the USA and Canada send a number instead. Each station once a band."),
        new("CQ-WPX-RTTY", "CQ-WPX-RTTY", "CQ WPX RTTY", ExchangePart.Rst | ExchangePart.Serial, ExchangePart.Rst | ExchangePart.Serial, DupeRule.PerBand,
            "Send the report and a number starting at 001. Each station once a band."),
        new("CQ-WW-RTTY", "CQ-WW-RTTY", "CQ WW RTTY DX", ExchangePart.Rst | ExchangePart.Text, ExchangePart.Rst | ExchangePart.Text, DupeRule.PerBand,
            "Send the report and your CQ zone (\"My exchange\"), with your state or province in the USA and Canada, as 05 NY. Each station once a band."),
        new("NAQP-RTTY", "NAQP-RTTY", "NAQP RTTY", ExchangePart.Text, ExchangePart.Text, DupeRule.PerBand,
            "Send your first name and state, province or country (\"My exchange\", as CHRIS NY). Each station once a band."),
        Other,
    ];

    /// <summary>The contest with this Cabrillo name, else "Other".</summary>
    public static ContestDef Find(string id) =>
        All.FirstOrDefault(c => c.Id.Length > 0 && string.Equals(c.Id, id.Trim(), StringComparison.OrdinalIgnoreCase)) ?? Other;

    /// <summary>The Cabrillo and ADIF mode group: CW, PH (phone), FM, RY (RTTY) or DG (other digital).</summary>
    public static string CabrilloMode(string adifMode)
    {
        var m = adifMode.Trim().ToUpperInvariant();
        return m switch
        {
            "CW" => "CW",
            "SSB" or "USB" or "LSB" or "AM" or "PH" or "DIGITALVOICE" => "PH",
            "FM" => "FM",
            "RTTY" or "RY" => "RY",
            "" => "",
            _ => "DG",
        };
    }

    /// <summary>The mode group a dupe is counted in: CW, phone (PH and FM) or digital (RY and DG).</summary>
    public static string DupeGroup(string adifMode) => CabrilloMode(adifMode) switch
    {
        "PH" or "FM" => "PH",
        "RY" or "DG" => "DG",
        var g => g,
    };

    /// <summary>An earlier contact with this call that makes a new one a dupe: the
    /// same call (as sent: /P is another station in a contest), at or after the
    /// contest's start, on the same band, and in the same mode group when the
    /// contest counts modes apart. Null when it is not a dupe. Contacts with no
    /// band are compared only with others with no band.</summary>
    public static AdifRecord? FindDupe(IEnumerable<AdifRecord> earlier, string call, string band, string adifMode,
                                       DateTime? sinceUtc, DupeRule rule)
    {
        call = Callsign.Clean(call);
        if (call.Length == 0) return null;
        band = band.ToLowerInvariant();
        var group = DupeGroup(adifMode);
        AdifRecord? found = null;
        foreach (var r in earlier)
        {
            if (r.Call != call) continue;
            if (sinceUtc is { } since && (r.TimeOn is not { } t || t < since)) continue;
            if (r.Band != band) continue;
            if (rule == DupeRule.PerBandAndMode && DupeGroup(r.Mode) != group) continue;
            if (found == null || (r.TimeOn ?? DateTime.MinValue) > (found.TimeOn ?? DateTime.MinValue)) found = r;
        }
        return found;
    }

    /// <summary>A serial number as sent: with leading zeros to so many digits, as fldigi's counter.</summary>
    public static string FormatSerial(int n, int digits, bool leadingZeros) =>
        n <= 0 ? "" : leadingZeros ? n.ToString(CultureInfo.InvariantCulture).PadLeft(Math.Clamp(digits, 1, 6), '0')
                                   : n.ToString(CultureInfo.InvariantCulture);

    // ---- Field Day ----

    /// <summary>ARRL and RAC sections, as of 2024 (RAC's GH, ONE, ONN, ONS and TER
    /// replaced ON and NT), and DX for stations outside the USA and Canada.</summary>
    public static readonly IReadOnlySet<string> Sections = new HashSet<string>(StringComparer.Ordinal)
    {
        // Call area 0 to 9
        "CO", "IA", "KS", "MN", "MO", "ND", "NE", "SD",
        "CT", "EMA", "ME", "NH", "RI", "VT", "WMA",
        "ENY", "NLI", "NNJ", "NNY", "SNJ", "WNY",
        "DE", "EPA", "MDC", "WPA",
        "AL", "GA", "KY", "NC", "NFL", "PR", "SC", "SFL", "TN", "VA", "VI", "WCF",
        "AR", "LA", "MS", "NM", "NTX", "OK", "STX", "WTX",
        "EB", "LAX", "ORG", "PAC", "SB", "SCV", "SDG", "SF", "SJV", "SV",
        "AK", "AZ", "EWA", "ID", "MT", "NV", "OR", "UT", "WWA", "WY",
        "MI", "OH", "WV",
        "IL", "IN", "WI",
        // Canada (RAC)
        "AB", "BC", "GH", "MB", "NB", "NL", "NS", "ONE", "ONN", "ONS", "PE", "QC", "SK", "TER",
        "DX",
    };

    [GeneratedRegex(@"^[1-9][0-9]?[A-F]$")] private static partial Regex FdClassRe();
    [GeneratedRegex(@"^[1-9][0-9]?[HIOM]$")] private static partial Regex WfdClassRe();

    /// <summary>Whether a Field Day class looks right for the contest: a number of
    /// transmitters and a letter (A to F for ARRL Field Day; H, I, O or M for Winter Field Day).</summary>
    public static bool IsValidClass(ContestDef c, string cls)
    {
        cls = cls.Trim().ToUpperInvariant();
        return c.Id == "WFD" ? WfdClassRe().IsMatch(cls) : FdClassRe().IsMatch(cls);
    }

    public static bool IsValidSection(string sect) => Sections.Contains(sect.Trim().ToUpperInvariant());

    /// <summary>"2A ENY", as Field Day's exchange is sent and written to STX_STRING.</summary>
    public static string ClassSection(string cls, string sect) =>
        $"{cls.Trim().ToUpperInvariant()} {sect.Trim().ToUpperInvariant()}".Trim();
}

/// <summary>The header of a Cabrillo log: who sent it and in which categories.
/// Kept in ui.json; the values are Cabrillo's own words (SINGLE-OP, LOW, ...).</summary>
public sealed class CabrilloHeader
{
    public string Callsign { get; set; } = "";
    public string Operators { get; set; } = "";
    public string CategoryOperator { get; set; } = "SINGLE-OP";
    public string CategoryAssisted { get; set; } = "NON-ASSISTED";
    public string CategoryBand { get; set; } = "ALL";
    public string CategoryMode { get; set; } = "DIGI";
    public string CategoryPower { get; set; } = "LOW";
    public string CategoryStation { get; set; } = "FIXED";
    public string CategoryTransmitter { get; set; } = "ONE";
    /// <summary>LOCATION: the ARRL section (or DX) in ARRL contests.</summary>
    public string Location { get; set; } = "";
    public string GridLocator { get; set; } = "";
    public string Club { get; set; } = "";
    public string Name { get; set; } = "";
    public string Email { get; set; } = "";
    /// <summary>Up to four lines.</summary>
    public string Address { get; set; } = "";
    public string City { get; set; } = "";
    public string StateProvince { get; set; } = "";
    public string Postcode { get; set; } = "";
    public string Country { get; set; } = "";
    public string Soapbox { get; set; } = "";

    public static readonly string[] Operator = ["SINGLE-OP", "MULTI-OP", "CHECKLOG"];
    public static readonly string[] Assisted = ["NON-ASSISTED", "ASSISTED"];
    public static readonly string[] Band = ["ALL", "160M", "80M", "40M", "20M", "15M", "10M", "6M", "2M", "222", "432"];
    public static readonly string[] Mode = ["DIGI", "RTTY", "MIXED", "CW", "SSB", "FM"];
    public static readonly string[] Power = ["LOW", "QRP", "HIGH"];
    public static readonly string[] Station = ["FIXED", "PORTABLE", "MOBILE", "HOME", "OUTDOOR", "EXPEDITION", "SCHOOL", "ROVER"];
    public static readonly string[] Transmitter = ["ONE", "TWO", "LIMITED", "UNLIMITED", "SWL"];
}

/// <summary>
/// Writes a Cabrillo 3.0 log, the file contest sponsors take. One QSO line a
/// contact, oldest first: frequency in kHz (a band name from 50 MHz up), mode
/// (CW, PH, FM, RY, DG), date, time, my call, what I sent, their call, what they
/// sent. The exchange is made of the contest's parts, read from the contact's
/// ADIF fields: RST_SENT/RST_RCVD, STX/SRX, STX_STRING/SRX_STRING, and for Field
/// Day STX_STRING ("2A ENY") and CLASS with ARRL_SECT.
/// </summary>
public static class Cabrillo
{
    public static string Write(ContestDef contest, string contestName, CabrilloHeader h, IEnumerable<AdifRecord> contacts,
                               string createdBy, string myCallFallback)
    {
        var sb = new StringBuilder();
        void Line(string tag, string value) => sb.Append(tag).Append(": ").Append(Clean(value)).Append("\r\n");
        var call = (h.Callsign.Trim().Length > 0 ? h.Callsign : myCallFallback).Trim().ToUpperInvariant();
        Line("START-OF-LOG", "3.0");
        Line("CREATED-BY", createdBy);
        Line("CONTEST", contestName.Trim().ToUpperInvariant());
        Line("CALLSIGN", call);
        if (h.Location.Trim().Length > 0) Line("LOCATION", h.Location.Trim().ToUpperInvariant());
        Line("CATEGORY-OPERATOR", h.CategoryOperator);
        Line("CATEGORY-ASSISTED", h.CategoryAssisted);
        Line("CATEGORY-BAND", h.CategoryBand);
        Line("CATEGORY-MODE", h.CategoryMode);
        Line("CATEGORY-POWER", h.CategoryPower);
        Line("CATEGORY-STATION", h.CategoryStation);
        Line("CATEGORY-TRANSMITTER", h.CategoryTransmitter);
        if (h.GridLocator.Trim().Length > 0) Line("GRID-LOCATOR", h.GridLocator.Trim());
        Line("CLAIMED-SCORE", "");
        if (h.Club.Trim().Length > 0) Line("CLUB", h.Club.Trim());
        Line("OPERATORS", h.Operators.Trim().Length > 0 ? h.Operators.Trim().ToUpperInvariant() : call);
        if (h.Name.Trim().Length > 0) Line("NAME", h.Name.Trim());
        if (h.Email.Trim().Length > 0) Line("EMAIL", h.Email.Trim());
        foreach (var a in h.Address.Split('\n').Select(x => x.Trim()).Where(x => x.Length > 0).Take(4)) Line("ADDRESS", a);
        if (h.City.Trim().Length > 0) Line("ADDRESS-CITY", h.City.Trim());
        if (h.StateProvince.Trim().Length > 0) Line("ADDRESS-STATE-PROVINCE", h.StateProvince.Trim());
        if (h.Postcode.Trim().Length > 0) Line("ADDRESS-POSTALCODE", h.Postcode.Trim());
        if (h.Country.Trim().Length > 0) Line("ADDRESS-COUNTRY", h.Country.Trim());
        foreach (var s in h.Soapbox.Split('\n').Select(x => x.Trim()).Where(x => x.Length > 0)) Line("SOAPBOX", s);
        foreach (var r in contacts.OrderBy(r => r.TimeOn ?? DateTime.MinValue))
            sb.Append(QsoLine(contest, r, call)).Append("\r\n");
        sb.Append("END-OF-LOG:\r\n");
        return sb.ToString();
    }

    /// <summary>One "QSO:" line, columns padded as the Cabrillo specification shows them.</summary>
    public static string QsoLine(ContestDef contest, AdifRecord r, string myCall)
    {
        var t = r.TimeOn ?? DateTime.MinValue;
        var sent = Exchange(contest.Sent, r["RST_SENT"], r["STX"], SentText(r), r["STX_STRING"], "");
        var rcvd = Exchange(contest.Received, r["RST_RCVD"], r["SRX"], r["SRX_STRING"], r["CLASS"], r["ARRL_SECT"]);
        var sb = new StringBuilder("QSO: ");
        sb.Append(Freq(r).PadLeft(5)).Append(' ');
        sb.Append(Contests.CabrilloMode(r.Mode).PadRight(2)).Append(' ');
        sb.Append(t.ToString("yyyy-MM-dd HHmm", CultureInfo.InvariantCulture)).Append(' ');
        sb.Append(myCall.PadRight(13)).Append(' ');
        sb.Append(sent.PadRight(Math.Max(sent.Length, 10))).Append(' ');
        sb.Append(r.Call.PadRight(13)).Append(' ');
        sb.Append(rcvd);
        return sb.ToString().TrimEnd();
    }

    // What was sent besides the report and the number. A macro's <XBEG>...<XEND>
    // often holds them too ("599 007 NY"): those leading words are taken off.
    private static string SentText(AdifRecord r)
    {
        var words = r["STX_STRING"].Split(' ', StringSplitOptions.RemoveEmptyEntries).ToList();
        int.TryParse(r["STX"], NumberStyles.None, CultureInfo.InvariantCulture, out var stx);
        var rst = r["RST_SENT"].Trim();
        while (words.Count > 0 && ((rst.Length > 0 && words[0] == rst)
               || (stx > 0 && int.TryParse(words[0], NumberStyles.None, CultureInfo.InvariantCulture, out var n) && n == stx)))
            words.RemoveAt(0);
        return string.Join(" ", words);
    }

    // The exchange's parts, in the order contests send them: report, number, text.
    // For Field Day the sent class and section are one string ("2A ENY"); the
    // received ones are two fields.
    private static string Exchange(ExchangePart parts, string rst, string serial, string text, string cls, string sect)
    {
        var p = new List<string>();
        if (parts.HasFlag(ExchangePart.Rst)) p.Add(rst.Trim().Length > 0 ? rst.Trim() : "599");
        if (parts.HasFlag(ExchangePart.Serial)) p.Add(serial.Trim().Length > 0 ? serial.Trim() : "0");
        if (parts.HasFlag(ExchangePart.Text) && text.Trim().Length > 0) p.Add(text.Trim());
        if (parts.HasFlag(ExchangePart.ClassSection)) p.Add(Contests.ClassSection(cls, sect));
        return Clean(string.Join(" ", p.Where(x => x.Length > 0))).ToUpperInvariant();
    }

    // Cabrillo is plain ASCII on one line: no line breaks, runs of spaces made one.
    private static string Clean(string s)
    {
        var sb = new StringBuilder(s.Length);
        foreach (var ch in s.Replace('\r', ' ').Replace('\n', ' ').Replace('\t', ' '))
            if (ch >= ' ' && ch < 127) sb.Append(ch);
        return Regex.Replace(sb.ToString(), " {2,}", " ").Trim();
    }

    /// <summary>The frequency in kHz below 30 MHz; from 50 MHz up the band as
    /// Cabrillo names it (50, 144, 432, 1.2G...). With no frequency, the bottom of the band.</summary>
    public static string Freq(AdifRecord r)
    {
        if (r.FreqMhz is { } f && f > 0 && f < 30)
            return Math.Round(f * 1000).ToString(CultureInfo.InvariantCulture);
        var band = r.Band.Length > 0 ? r.Band : r.FreqMhz is { } g ? Bands.Of(g) : "";
        return band switch
        {
            "160m" => "1800", "80m" => "3500", "60m" => "5330", "40m" => "7000", "30m" => "10100", "20m" => "14000",
            "17m" => "18068", "15m" => "21000", "12m" => "24890", "10m" => "28000",
            "6m" => "50", "4m" => "70", "2m" => "144", "1.25m" => "222", "70cm" => "432", "33cm" => "902",
            "23cm" => "1.2G", "13cm" => "2.3G", "9cm" => "3.4G", "6cm" => "5.7G", "3cm" => "10G",
            _ => "0",
        };
    }
}
