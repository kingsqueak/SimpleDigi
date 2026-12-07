using System.Globalization;
using System.Text;

namespace SimpleDigi.Logbook;

/// <summary>
/// One contact as ADIF fields: names in upper case, in the order they were set
/// or read. Fields this program does not know are kept, so a log read from
/// another program is written back with nothing lost.
/// </summary>
public sealed class AdifRecord
{
    private readonly List<KeyValuePair<string, string>> _fields = [];

    public IReadOnlyList<KeyValuePair<string, string>> Fields => _fields;

    /// <summary>The value of a field, or "" when it is not there.</summary>
    public string this[string name]
    {
        get
        {
            name = name.ToUpperInvariant();
            foreach (var f in _fields) if (f.Key == name) return f.Value;
            return "";
        }
        set => Set(name, value);
    }

    /// <summary>Sets a field; an empty value removes it.</summary>
    public void Set(string name, string? value)
    {
        name = name.ToUpperInvariant();
        int i = _fields.FindIndex(f => f.Key == name);
        if (string.IsNullOrEmpty(value)) { if (i >= 0) _fields.RemoveAt(i); return; }
        if (i >= 0) _fields[i] = new(name, value);
        else _fields.Add(new(name, value));
    }

    public bool Has(string name) => this[name].Length > 0;

    public AdifRecord Clone()
    {
        var r = new AdifRecord();
        r._fields.AddRange(_fields);
        return r;
    }

    // ---- the fields this program reads ----
    public string Call => this["CALL"].ToUpperInvariant();
    public string Band => this["BAND"].ToLowerInvariant();
    public string Mode => this["MODE"].ToUpperInvariant();
    public string Submode => this["SUBMODE"].ToUpperInvariant();
    /// <summary>The submode when there is one, else the mode: what an operator calls it.</summary>
    public string ModeShown => Submode.Length > 0 ? Submode : Mode;

    /// <summary>QSO_DATE and TIME_ON as UTC, or null when they are missing or bad.</summary>
    public DateTime? TimeOn => Adif.ParseDateTime(this["QSO_DATE"], this["TIME_ON"]);

    public double? FreqMhz =>
        double.TryParse(this["FREQ"], NumberStyles.Float, CultureInfo.InvariantCulture, out var f) && f > 0 ? f : null;
}

/// <summary>
/// ADIF's .adi format (adif.org, version 3.1): a header ending in &lt;EOH&gt;,
/// then records of &lt;NAME:length&gt;value fields, each ending in &lt;EOR&gt;.
/// Lengths are counted in bytes of UTF-8, as most loggers write them; plain
/// ASCII, the usual case, is the same either way.
/// </summary>
public static class Adif
{
    public const string Version = "3.1.5";

    /// <summary>The fields written first, in this order; any others follow as they come.</summary>
    private static readonly string[] Order =
    [
        "CALL", "QSO_DATE", "TIME_ON", "QSO_DATE_OFF", "TIME_OFF", "BAND", "FREQ", "MODE", "SUBMODE",
        "RST_SENT", "RST_RCVD", "NAME", "QTH", "GRIDSQUARE", "STATE", "CNTY", "TX_PWR",
        "COUNTRY", "CONT", "CQZ", "ITUZ", "NOTES", "COMMENT", "STATION_CALLSIGN", "MY_GRIDSQUARE",
    ];

    public sealed record ReadResult(string Header, List<AdifRecord> Records, int Skipped);

    public static ReadResult ReadFile(string path) => Read(File.ReadAllBytes(path));

    public static ReadResult Read(string text) => Read(Encoding.UTF8.GetBytes(text));

    /// <summary>Reads every record. A field whose length runs past the end of the
    /// file loses its record, which is counted in Skipped.</summary>
    public static ReadResult Read(byte[] b)
    {
        var records = new List<AdifRecord>();
        int skipped = 0;
        int pos = 0;
        string header = "";
        // The header: everything before <EOH>. ADIF says a file starting with '<' has
        // none, but some programs write header fields first; <EOH> settles it.
        int eoh = FindTag(b, 0, "EOH");
        if (eoh >= 0)
        {
            header = Encoding.UTF8.GetString(b, 0, eoh);
            pos = eoh + 5;
        }
        var cur = new AdifRecord();
        bool bad = false;
        while (pos < b.Length)
        {
            int lt = IndexOf(b, (byte)'<', pos);
            if (lt < 0) break;
            int gt = IndexOf(b, (byte)'>', lt);
            if (gt < 0) break;
            var spec = Encoding.ASCII.GetString(b, lt + 1, gt - lt - 1).Trim();
            pos = gt + 1;
            var parts = spec.Split(':');
            var name = parts[0].Trim().ToUpperInvariant();
            if (name == "EOR")
            {
                if (cur.Fields.Count > 0) { if (bad) skipped++; else records.Add(cur); }
                cur = new AdifRecord();
                bad = false;
                continue;
            }
            if (name == "EOH") { cur = new AdifRecord(); continue; }
            if (parts.Length < 2 || !int.TryParse(parts[1], NumberStyles.None, CultureInfo.InvariantCulture, out int len))
                continue;   // a tag with no length carries no data
            if (len > b.Length - pos) { bad = true; break; }   // not pos + len: that can overflow
            var value = Encoding.UTF8.GetString(b, pos, len);
            pos += len;
            if (name.Length > 0) cur.Set(name, value);
        }
        if (bad) skipped++;
        // A last record with no <EOR> still counts, when it says who was worked.
        else if (cur.Has("CALL")) records.Add(cur);
        return new ReadResult(header, records, skipped);
    }

    public static string Header(string programVersion)
    {
        var sb = new StringBuilder();
        sb.Append("SimpleDigi log\n");
        Field(sb, "ADIF_VER", Version);
        Field(sb, "PROGRAMID", "SimpleDigi");
        Field(sb, "PROGRAMVERSION", programVersion);
        Field(sb, "CREATED_TIMESTAMP", DateTime.UtcNow.ToString("yyyyMMdd HHmmss", CultureInfo.InvariantCulture));
        sb.Append("\n<EOH>\n");
        return sb.ToString();
    }

    /// <summary>One record on one line, ending in &lt;EOR&gt; and a newline.</summary>
    public static string Write(AdifRecord r)
    {
        var sb = new StringBuilder();
        foreach (var name in Order)
        {
            var v = r[name];
            if (v.Length > 0) Field(sb, name, v);
        }
        foreach (var f in r.Fields)
            if (Array.IndexOf(Order, f.Key) < 0) Field(sb, f.Key, f.Value);
        sb.Append("<EOR>\n");
        return sb.ToString();
    }

    private static void Field(StringBuilder sb, string name, string value)
    {
        sb.Append('<').Append(name).Append(':')
          .Append(Encoding.UTF8.GetByteCount(value).ToString(CultureInfo.InvariantCulture))
          .Append('>').Append(value).Append(' ');
    }

    public static string Date(DateTime utc) => utc.ToString("yyyyMMdd", CultureInfo.InvariantCulture);
    public static string Time(DateTime utc) => utc.ToString("HHmmss", CultureInfo.InvariantCulture);
    public static string Freq(double mhz) => mhz.ToString("0.000000", CultureInfo.InvariantCulture);

    /// <summary>ADIF's date (YYYYMMDD) and time (HHMM or HHMMSS) as UTC.</summary>
    public static DateTime? ParseDateTime(string date, string time)
    {
        if (!DateTime.TryParseExact(date, "yyyyMMdd", CultureInfo.InvariantCulture,
                DateTimeStyles.AssumeUniversal | DateTimeStyles.AdjustToUniversal, out var d))
            return null;
        time = time.Trim();
        if (time.Length == 4) time += "00";
        if (time.Length != 6 || !int.TryParse(time, NumberStyles.None, CultureInfo.InvariantCulture, out int t))
            return d;
        int h = t / 10000, m = t / 100 % 100, s = t % 100;
        if (h > 23 || m > 59 || s > 59) return d;
        return d.AddHours(h).AddMinutes(m).AddSeconds(s);
    }

    private static int IndexOf(byte[] b, byte c, int from)
    {
        if (from >= b.Length) return -1;
        return Array.IndexOf(b, c, from);
    }

    /// <summary>The position of &lt;NAME&gt; (any case), or -1.</summary>
    private static int FindTag(byte[] b, int from, string name)
    {
        for (int i = IndexOf(b, (byte)'<', from); i >= 0; i = IndexOf(b, (byte)'<', i + 1))
        {
            if (i + name.Length + 1 >= b.Length) return -1;
            bool match = true;
            for (int k = 0; k < name.Length && match; k++)
                match = char.ToUpperInvariant((char)b[i + 1 + k]) == name[k];
            if (match && b[i + 1 + name.Length] == (byte)'>') return i;
        }
        return -1;
    }
}
