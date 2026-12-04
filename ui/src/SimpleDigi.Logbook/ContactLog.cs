using System.Globalization;
using System.Text;

namespace SimpleDigi.Logbook;

/// <summary>What the log says about a call: how often and where it was worked.</summary>
public sealed record WorkedBefore(int Count, bool OnBand, bool OnBandMode, AdifRecord? Last)
{
    public static readonly WorkedBefore Never = new(0, false, false, null);
}

/// <summary>
/// The local log: one ADIF file, read whole and kept in memory. A logged contact
/// is added to the end of the file at once, so nothing waits for a save; merge
/// and delete write the whole file again (through a temporary file).
/// </summary>
public sealed class ContactLog
{
    private readonly List<AdifRecord> _records = [];
    private readonly Dictionary<string, List<AdifRecord>> _byCall = new(StringComparer.Ordinal);

    public string Path { get; }
    public string ProgramVersion { get; init; } = "0";
    public IReadOnlyList<AdifRecord> Records => _records;
    /// <summary>Records the last read could not take (a field cut short).</summary>
    public int Skipped { get; private set; }

    private ContactLog(string path) => Path = path;

    /// <summary>Opens a log file; one that does not exist yet starts empty and is
    /// made at the first contact.</summary>
    public static ContactLog Open(string path, string programVersion = "0")
    {
        var log = new ContactLog(path) { ProgramVersion = programVersion };
        if (File.Exists(path))
        {
            var r = Adif.ReadFile(path);
            log.Skipped = r.Skipped;
            foreach (var rec in r.Records) log.Index(rec);
        }
        return log;
    }

    /// <summary>Makes a new, empty log file (it replaces any file at that path).</summary>
    public static ContactLog Create(string path, string programVersion = "0")
    {
        var log = new ContactLog(path) { ProgramVersion = programVersion };
        log.WriteAll();
        return log;
    }

    private void Index(AdifRecord r)
    {
        _records.Add(r);
        var key = Callsign.Base(r.Call);
        if (key.Length == 0) return;
        if (!_byCall.TryGetValue(key, out var list)) _byCall[key] = list = [];
        list.Add(r);
    }

    /// <summary>Adds a contact to the log and to the end of its file.</summary>
    public void Add(AdifRecord r)
    {
        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(System.IO.Path.GetFullPath(Path))!);
        if (!File.Exists(Path) || new FileInfo(Path).Length == 0)
            File.WriteAllText(Path, Adif.Header(ProgramVersion), new UTF8Encoding(false));
        else if (!EndsWithNewline(Path))
            File.AppendAllText(Path, "\n", new UTF8Encoding(false));
        File.AppendAllText(Path, Adif.Write(r), new UTF8Encoding(false));
        Index(r);
    }

    /// <summary>Removes contacts and writes the file again.</summary>
    public void Remove(IEnumerable<AdifRecord> gone)
    {
        var set = gone.ToHashSet();
        if (set.Count == 0) return;
        var keep = _records.Where(r => !set.Contains(r)).ToList();
        Rebuild(keep);
        WriteAll();
    }

    /// <summary>Writes the whole file again, after contacts in it were changed
    /// (an upload marked on them).</summary>
    public void Save() => WriteAll();

    public sealed record MergeResult(int Added, int Duplicates, int Skipped);

    /// <summary>Adds the contacts of another ADIF file that are not already in this
    /// log (same call, band, mode and day, starting within two minutes).</summary>
    public MergeResult Merge(string otherPath)
    {
        var r = Adif.ReadFile(otherPath);
        int added = 0, dup = 0;
        var all = _records.ToList();
        foreach (var rec in r.Records)
        {
            if (IsDuplicate(rec)) { dup++; continue; }
            all.Add(rec);
            Index(rec);   // so a second copy in the same file is found too
            added++;
        }
        Rebuild(all.OrderBy(x => x.TimeOn ?? DateTime.MinValue).ToList());
        if (added > 0) WriteAll();
        return new MergeResult(added, dup, r.Skipped);
    }

    public bool IsDuplicate(AdifRecord rec)
    {
        if (!_byCall.TryGetValue(Callsign.Base(rec.Call), out var list)) return false;
        var t = rec.TimeOn;
        foreach (var o in list)
        {
            if (o.Call != rec.Call || o.Band != rec.Band || o.ModeShown != rec.ModeShown) continue;
            if (t is { } a && o.TimeOn is { } b && Math.Abs((a - b).TotalMinutes) <= 2) return true;
            if (t == null && o.TimeOn == null) return true;
        }
        return false;
    }

    /// <summary>The call worked before: any band, this band, this band and mode.
    /// A call worked from or at a portable location counts as the same call.</summary>
    public WorkedBefore Worked(string call, string band, string mode)
    {
        if (!_byCall.TryGetValue(Callsign.Base(call), out var list) || list.Count == 0) return WorkedBefore.Never;
        band = band.ToLowerInvariant();
        mode = mode.ToUpperInvariant();
        bool onBand = band.Length > 0 && list.Any(r => r.Band == band);
        bool onBandMode = onBand && list.Any(r => r.Band == band && r.ModeShown == mode);
        var last = list.MaxBy(r => r.TimeOn ?? DateTime.MinValue);
        return new WorkedBefore(list.Count, onBand, onBandMode, last);
    }

    /// <summary>The contacts with this call, or with it worked from or at another
    /// place (/P, a prefix): the same base call.</summary>
    public IReadOnlyList<AdifRecord> WithCall(string call) =>
        _byCall.TryGetValue(Callsign.Base(call), out var list) ? list : [];

    private void Rebuild(List<AdifRecord> records)
    {
        _records.Clear();
        _byCall.Clear();
        foreach (var r in records) Index(r);
    }

    private void WriteAll()
    {
        var full = System.IO.Path.GetFullPath(Path);
        Directory.CreateDirectory(System.IO.Path.GetDirectoryName(full)!);
        var tmp = full + ".tmp";
        using (var w = new StreamWriter(tmp, false, new UTF8Encoding(false)))
        {
            w.Write(Adif.Header(ProgramVersion));
            foreach (var r in _records) w.Write(Adif.Write(r));
        }
        File.Move(tmp, full, overwrite: true);
    }

    private static bool EndsWithNewline(string path)
    {
        using var f = File.OpenRead(path);
        if (f.Length == 0) return true;
        f.Seek(-1, SeekOrigin.End);
        return f.ReadByte() == '\n';
    }

    // ---- export ----

    /// <summary>Writes the contacts as an ADIF file of their own.</summary>
    public static void ExportAdif(string path, IEnumerable<AdifRecord> records, string programVersion)
    {
        using var w = new StreamWriter(path, false, new UTF8Encoding(false));
        w.Write(Adif.Header(programVersion));
        foreach (var r in records) w.Write(Adif.Write(r));
    }

    private static readonly (string head, string field)[] Columns =
    [
        ("Date", "QSO_DATE"), ("On", "TIME_ON"), ("Off", "TIME_OFF"), ("Call", "CALL"), ("Band", "BAND"),
        ("Freq", "FREQ"), ("Mode", "MODE"), ("Submode", "SUBMODE"), ("Sent", "RST_SENT"), ("Rcvd", "RST_RCVD"),
        ("Name", "NAME"), ("QTH", "QTH"), ("Locator", "GRIDSQUARE"), ("State", "STATE"), ("County", "CNTY"),
        ("Power", "TX_PWR"), ("Country", "COUNTRY"), ("Notes", "NOTES"),
    ];

    /// <summary>A comma-separated file with a heading line (RFC 4180 quoting).</summary>
    public static void ExportCsv(string path, IEnumerable<AdifRecord> records)
    {
        var sb = new StringBuilder();
        sb.AppendJoin(',', Columns.Select(c => c.head)).Append("\r\n");
        foreach (var r in records)
            sb.AppendJoin(',', Columns.Select(c => Csv(Shown(r, c.field)))).Append("\r\n");
        File.WriteAllText(path, sb.ToString(), new UTF8Encoding(false));
    }

    /// <summary>A plain text table, for reading or printing.</summary>
    public static void ExportText(string path, IEnumerable<AdifRecord> records)
    {
        var rows = records.Select(r => Columns.Select(c => Shown(r, c.field)).ToArray()).ToList();
        var width = Columns.Select((c, i) => Math.Max(c.head.Length, rows.Count == 0 ? 0 : rows.Max(x => x[i].Length))).ToArray();
        var sb = new StringBuilder();
        sb.AppendJoin("  ", Columns.Select((c, i) => c.head.PadRight(width[i]))).Append('\n');
        foreach (var row in rows)
            sb.AppendJoin("  ", row.Select((v, i) => v.PadRight(width[i]))).Append('\n');
        File.WriteAllText(path, sb.ToString().Replace(" \n", "\n"), new UTF8Encoding(false));
    }

    private static string Shown(AdifRecord r, string field)
    {
        var v = r[field].Replace("\r", " ").Replace("\n", " ");
        if (field is "QSO_DATE" && v.Length == 8) return $"{v[..4]}-{v[4..6]}-{v[6..]}";
        if (field is "TIME_ON" or "TIME_OFF" && v.Length >= 4) return $"{v[..2]}:{v[2..4]}";
        return v;
    }

    private static string Csv(string v) =>
        v.IndexOfAny([',', '"', '\n', '\r']) >= 0 ? "\"" + v.Replace("\"", "\"\"") + "\"" : v;
}

/// <summary>Builds the record of a contact from what the operator typed and what
/// the radio and the engine say, as one place every caller uses.</summary>
public sealed class ContactInput
{
    public string Call { get; set; } = "";
    public string Name { get; set; } = "";
    public string Qth { get; set; } = "";
    public string Locator { get; set; } = "";
    public string RstSent { get; set; } = "";
    public string RstRcvd { get; set; } = "";
    public string State { get; set; } = "";
    public string County { get; set; } = "";
    public string Power { get; set; } = "";
    public string Notes { get; set; } = "";
    public DateTime TimeOnUtc { get; set; }
    public DateTime TimeOffUtc { get; set; }
    public double? FreqMhz { get; set; }
    public string AdifMode { get; set; } = "";
    public string AdifSubmode { get; set; } = "";
    public string StationCallsign { get; set; } = "";
    public string MyLocator { get; set; } = "";
    public Country? Country { get; set; }

    public AdifRecord ToRecord()
    {
        var r = new AdifRecord();
        r["CALL"] = Callsign.Clean(Call);
        var on = TimeOnUtc == default ? TimeOffUtc : TimeOnUtc;
        if (on > TimeOffUtc) on = TimeOffUtc;
        r["QSO_DATE"] = Adif.Date(on);
        r["TIME_ON"] = Adif.Time(on);
        r["QSO_DATE_OFF"] = Adif.Date(TimeOffUtc);
        r["TIME_OFF"] = Adif.Time(TimeOffUtc);
        if (FreqMhz is { } f && f > 0)
        {
            r["FREQ"] = Adif.Freq(f);
            r["BAND"] = Bands.Of(f);
        }
        r["MODE"] = AdifMode.ToUpperInvariant();
        r["SUBMODE"] = AdifSubmode.ToUpperInvariant();
        r["RST_SENT"] = RstSent.Trim();
        r["RST_RCVD"] = RstRcvd.Trim();
        r["NAME"] = Name.Trim();
        r["QTH"] = Qth.Trim();
        r["GRIDSQUARE"] = SimpleDigi.Logbook.Locator.IsValid(Locator) ? SimpleDigi.Logbook.Locator.Normalise(Locator) : "";
        r["STATE"] = State.Trim().ToUpperInvariant();
        r["CNTY"] = County.Trim();
        r["TX_PWR"] = Power.Trim();
        if (Country is { } c)
        {
            r["COUNTRY"] = c.Name;
            r["CONT"] = c.Continent;
            r["CQZ"] = c.CqZone > 0 ? c.CqZone.ToString(CultureInfo.InvariantCulture) : "";
            r["ITUZ"] = c.ItuZone > 0 ? c.ItuZone.ToString(CultureInfo.InvariantCulture) : "";
        }
        r["NOTES"] = Notes.Trim();
        r["STATION_CALLSIGN"] = Callsign.Clean(StationCallsign);
        r["MY_GRIDSQUARE"] = SimpleDigi.Logbook.Locator.IsValid(MyLocator) ? SimpleDigi.Logbook.Locator.Normalise(MyLocator) : "";
        return r;
    }
}
