using System.Collections.ObjectModel;
using System.Globalization;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Logbook;

namespace SimpleDigi.ViewModels;

/// <summary>One contact in the log window's list.</summary>
public sealed class LogRow(AdifRecord record)
{
    private readonly AdifRecord r = record;
    public AdifRecord Record => r;
    public string When => r.TimeOn is { } t ? t.ToString("yyyy-MM-dd HH:mm", CultureInfo.InvariantCulture) : r["QSO_DATE"];
    public string Call => r.Call;
    public string Band => r.Band;
    public string Mode => r.ModeShown;
    public string Freq => r.FreqMhz is { } f ? f.ToString("0.000", CultureInfo.InvariantCulture) : "";
    public string Sent => r["RST_SENT"];
    public string Rcvd => r["RST_RCVD"];
    public string Name => r["NAME"];
    public string Qth => r["QTH"];
    public string Country => r["COUNTRY"];
    /// <summary>Where it was sent: the QRZ logbook, eQSL.</summary>
    public string Online => string.Join(" ", new[]
    {
        SimpleDigi.Online.UploadMarks.SentToQrz(r) ? "QRZ" : "",
        SimpleDigi.Online.UploadMarks.SentToEqsl(r) ? "eQSL" : "",
    }.Where(x => x.Length > 0));
}

/// <summary>
/// The contact being made and the local log (S5a). Everything here is the UI's:
/// the engine only supplies the frequency, the mode's ADIF names and the
/// operator's call. The log is an ADIF file; each logged contact is added to
/// its end at once.
/// </summary>
public sealed partial class MainViewModel
{
    // ---- the contact fields ----
    [ObservableProperty] private string _contactCall = "";
    [ObservableProperty] private string _contactName = "";
    [ObservableProperty] private string _contactQth = "";
    [ObservableProperty] private string _contactLocator = "";
    [ObservableProperty] private string _contactRstSent = "599";
    [ObservableProperty] private string _contactRstRcvd = "599";
    [ObservableProperty] private string _contactState = "";
    [ObservableProperty] private string _contactCounty = "";
    [ObservableProperty] private string _contactPower = "";
    [ObservableProperty] private string _contactNotes = "";
    /// <summary>The frequency typed by the operator, MHz; empty: from the radio.</summary>
    [ObservableProperty] private string _contactFreqText = "";
    [ObservableProperty] private string _contactTimeOnText = "";
    /// <summary>Country, zones, distance and what the log says about this call.</summary>
    [ObservableProperty] private string _contactInfo = "";
    /// <summary>"new", "band", "mode" (new on this band, new mode on this band) or "dupe"; "" with no call.</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContactIsNew), nameof(ContactIsDupe))] private string _contactStatus = "";
    public bool ContactIsNew => ContactStatus == "new";
    public bool ContactIsDupe => ContactStatus == "dupe";
    [ObservableProperty] private string _myLocator = "";
    [ObservableProperty] private string _logText = "";

    private DateTime? _contactTimeOn;
    private ContactLog? _log;
    private CtyDat? _cty;

    public ObservableCollection<LogRow> LogRows { get; } = [];

    private static string ProgramVersion =>
        typeof(MainViewModel).Assembly.GetName().Version?.ToString(3) ?? "0";

    public string LogPath => _settings.LogPath.Length > 0
        ? _settings.LogPath
        : Path.Combine(Path.GetDirectoryName(UiSettings.EngineConfig)!, "logbook.adi");

    private static string CtyUserPath => Path.Combine(Path.GetDirectoryName(UiSettings.EngineConfig)!, "cty.dat");

    /// <summary>The log and the country file, read when first needed.</summary>
    private ContactLog Log
    {
        get
        {
            if (_log != null) return _log;
            try { _log = ContactLog.Open(LogPath, ProgramVersion); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException)
            {
                Notify($"The log {LogPath} could not be read: {e.Message}. Nothing can be logged until it can.", error: true);
                _log = ContactLog.Unreadable(LogPath, e.Message);
            }
            RefreshLogRows();
            return _log;
        }
    }

    public CtyDat? Cty
    {
        get
        {
            if (_cty != null) return _cty;
            try
            {
                if (File.Exists(CtyUserPath)) _cty = CtyDat.Load(CtyUserPath);
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
            if (_cty == null || _cty.EntityCount < 300)
            {
                using var s = typeof(MainViewModel).Assembly.GetManifestResourceStream("cty.dat");
                if (s != null)
                {
                    using var rd = new StreamReader(s, System.Text.Encoding.Latin1);
                    _cty = CtyDat.Parse(rd.ReadToEnd());
                }
            }
            return _cty;
        }
    }

    public string CtyVersionText => Cty is { Version.Length: 8 } c
        ? $"Country file of {c.Version[..4]}-{c.Version[4..6]}-{c.Version[6..]} ({c.EntityCount} countries)"
        : "No country file";

    partial void OnContactCallChanged(string value)
    {
        var up = value.ToUpperInvariant();
        if (up != value) { ContactCall = up; return; }
        if (_lookedUpCall.Length > 0 && Callsign.Clean(up) != _lookedUpCall) ClearLookup();
        if (up.Trim().Length > 0 && _contactTimeOn == null)
        {
            _contactTimeOn = DateTime.UtcNow;
            ContactTimeOnText = _contactTimeOn.Value.ToString("HH:mm", CultureInfo.InvariantCulture);
        }
        RefreshContactInfo();
    }

    partial void OnContactLocatorChanged(string value) => RefreshContactInfo();

    partial void OnMyLocatorChanged(string value)
    {
        _settings.MyLocator = value.Trim();
        _settings.Save();
        PushStation("engine.locator", _settings.MyLocator);
        RefreshContactInfo();
    }

    /// <summary>The contact's frequency in MHz: as typed, else the decoder's frequency
    /// on the air (IQ), else the radio's dial with the carrier added (subtracted on
    /// lower sideband). Null when no radio reports a dial.</summary>
    public double? ContactFreqMhz()
    {
        if (double.TryParse(ContactFreqText.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out var typed) && typed > 0)
            return typed > 1e5 ? typed / 1e6 : typed;
        if (IsIq && RxRfHz is { } rf) return rf / 1e6;
        if (RigConnected && RigFrequencyHz > 0)
        {
            bool lsb = RigModulation.StartsWith("lsb", StringComparison.OrdinalIgnoreCase)
                    || RigModulation.StartsWith("digl", StringComparison.OrdinalIgnoreCase);
            return (RigFrequencyHz + (lsb ? -CarrierHz : CarrierHz)) / 1e6;
        }
        return null;
    }

    private ModeInfo? CurrentMode => Modes.FirstOrDefault(m => string.Equals(m.Name, ModeName, StringComparison.OrdinalIgnoreCase));

    private string CurrentAdifShown => CurrentMode is { } m ? (m.AdifSubmode.Length > 0 ? m.AdifSubmode : m.AdifMode) : "";

    public void RefreshContactInfo()
    {
        var call = Callsign.Clean(ContactCall);
        if (call.Length == 0) { ContactInfo = ""; ContactStatus = ""; return; }
        var parts = new List<string>();
        var c = Cty?.Lookup(call);
        if (c != null) parts.Add($"{c.Name} · {c.Continent} · CQ {c.CqZone} · ITU {c.ItuZone}");
        // Distance and bearing: to their locator, else to the middle of their country.
        if (Locator.Centre(MyLocator) is { } me)
        {
            var theirs = Locator.Centre(ContactLocator);
            (double, double)? them = theirs ?? (c != null ? (c.Lat, c.Lon) : null);
            if (them is { } t)
            {
                var (km, deg) = Locator.Path(me, t);
                parts.Add(theirs != null ? $"{km:N0} km at {deg:0}°" : $"about {km:N0} km at {deg:0}° (middle of the country)");
            }
        }
        var band = ContactFreqMhz() is { } f ? Bands.Of(f) : "";
        var mode = CurrentAdifShown;
        var w = Log.Worked(call, band, mode);
        if (ContestOn)
        {
            var cp = new List<string>();
            ContestInfo(call, band, cp);
            parts.AddRange(cp);
            if (w.Count > 0) parts.Add($"worked {w.Count}× before");
            ContactInfo = string.Join("  ·  ", parts);
            return;
        }
        if (w.Count == 0)
        {
            parts.Add("not in the log");
            ContactStatus = "new";
        }
        else
        {
            var last = w.Last!;
            var when = last.TimeOn is { } lt ? lt.ToString("yyyy-MM-dd", CultureInfo.InvariantCulture) : "";
            parts.Add($"worked {w.Count}× · last {when} {last.Band} {last.ModeShown}".TrimEnd());
            ContactStatus = w.OnBandMode ? "dupe" : w.OnBand ? "mode" : "band";
            if (w.OnBandMode) parts.Add($"already on {band} {mode}");
            else if (band.Length > 0) parts.Add(w.OnBand ? $"new mode on {band}" : $"new on {band}");
        }
        ContactInfo = string.Join("  ·  ", parts);
    }

    /// <summary>A word picked from the received text goes into a field.</summary>
    public void PickWord(string field, string word)
    {
        word = word.Trim().Trim('.', ',', ':', ';', '!', '?', '"', '\'', '(', ')');
        if (word.Length == 0) return;
        switch (field)
        {
            case "call": ContactCall = Callsign.Clean(word); LookUpPicked(); break;
            case "name": ContactName = Capitalise(word); break;
            case "qth": ContactQth = ContactQth.Length > 0 && ContactQth.EndsWith(' ') ? ContactQth + Capitalise(word) : Capitalise(word); break;
            case "locator": ContactLocator = Locator.Normalise(word); break;
            case "rst": ContactRstRcvd = word; break;
            case "auto":
                if (Callsign.LooksLikeCall(word)) { ContactCall = Callsign.Clean(word); LookUpPicked(); }
                else if (Locator.IsValid(word)) ContactLocator = Locator.Normalise(word);
                break;
        }
    }

    private static string Capitalise(string w) =>
        w.Length == 0 ? w : char.ToUpperInvariant(w[0]) + w[1..].ToLowerInvariant();

    [RelayCommand]
    private void ClearContact()
    {
        ContactCall = ContactName = ContactQth = ContactLocator = "";
        ContactState = ContactCounty = ContactNotes = ContactFreqText = "";
        ContactRstSent = ContactRstRcvd = "599";
        _contactTimeOn = null;
        ContactTimeOnText = "";
        ContactInfo = "";
        ContactStatus = "";
        ClearContestFields();
        ClearLookup();
    }

    [RelayCommand]
    private Task LogContact() => LogContactAt(null);

    /// <summary>Logs the contact. <paramref name="counterAtTag"/>: the contest counter
    /// as a macro's &lt;LOG&gt; found it (the number this contact was given).</summary>
    public async Task LogContactAt(int? counterAtTag)
    {
        var call = Callsign.Clean(ContactCall);
        if (call.Length == 0) { Notify("Type the call first", error: true); return; }
        var now = DateTime.UtcNow;
        var on = _contactTimeOn ?? now;
        if (ContactTimeOnText.Trim() is { Length: > 0 } typed
            && DateTime.TryParseExact(typed, ["HH:mm", "HHmm", "HH:mm:ss"], CultureInfo.InvariantCulture, DateTimeStyles.None, out var tt))
        {
            // The time typed is UTC today, or yesterday when that would be in the future.
            var d = now.Date + tt.TimeOfDay;
            on = DateTime.SpecifyKind(d > now ? d.AddDays(-1) : d, DateTimeKind.Utc);
        }
        var mode = CurrentMode;
        var input = new ContactInput
        {
            Call = call, Name = ContactName, Qth = ContactQth, Locator = ContactLocator,
            RstSent = ContactRstSent, RstRcvd = ContactRstRcvd, State = ContactState, County = ContactCounty,
            Power = ContactPower, Notes = ContactNotes, TimeOnUtc = on, TimeOffUtc = now,
            FreqMhz = ContactFreqMhz(), AdifMode = mode?.AdifMode ?? "", AdifSubmode = mode?.AdifSubmode ?? "",
            MyLocator = MyLocator, Country = Cty?.Lookup(call),
            StationCallsign = await OperatorCall(),
        };
        var rec = input.ToRecord();
        if (!rec.Has("MODE")) { Notify("The mode is not known yet: is the engine connected?", error: true); return; }
        bool dupe = ContestOn && ContactIsDupe;
        var serial = AddContestFields(rec, counterAtTag);
        RetryLog();
        try
        {
            Log.Add(rec);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            Notify($"Not logged: {e.Message}", error: true);
            return;
        }
        LogRows.Insert(0, new LogRow(rec));
        LogText = LogSummary();
        var where = rec.Has("BAND") ? $" on {rec.Band}" : " (no frequency: no radio)";
        Notify($"Logged {call}{where} {rec.ModeShown}" + (dupe ? " (a dupe in this contest)" : "")
               + (rec.Has("STX") ? $", number {rec["STX"]}" : ""));
        StepSerialAfterLog(serial);
        ClearContact();
        _ = SendLogged(rec);   // uploads run on; a macro or the next contact does not wait for them
        ReportLogged(rec);
    }

    /// <summary>The operator's call, from the engine's settings (fldigi's MYCALL).</summary>
    private async Task<string> OperatorCall()
    {
        var c = _conn;
        if (c == null) return "";
        try
        {
            var r = await c.SendAsync("settings.get", new JsonObject { ["key"] = "modem.myCall" });
            return r.Ok ? r.Json["value"]?.GetValue<string>() ?? "" : "";
        }
        catch (Exception) { return ""; }
    }

    // ---- the log window ----

    private string LogSummary() => Log.Problem != null
        ? $"{LogPath} could not be read: nothing can be logged"
        : $"{Log.Records.Count} contacts in {LogPath}" + (Log.Skipped > 0 ? $" ({Log.Skipped} could not be read)" : "");

    // A log that could not be read is tried again: the file may be free now.
    private void RetryLog()
    {
        if (_log?.Problem != null) _log = null;
    }

    public void RefreshLogRows()
    {
        if (_log == null) return;
        LogRows.Clear();
        for (int i = _log.Records.Count - 1; i >= 0; i--) LogRows.Add(new LogRow(_log.Records[i]));
        LogText = LogSummary();
    }

    /// <summary>The log window opens: read the log if it has not been.</summary>
    public void EnsureLog()
    {
        RetryLog();
        _ = Log;
        LogText = LogSummary();
    }

    private void UseLog(string path, ContactLog log)
    {
        _settings.LogPath = path;
        _settings.Save();
        _log = log;
        OnPropertyChanged(nameof(LogPath));
        RefreshLogRows();
        RefreshContactInfo();
    }

    public void NewLog(string path)
    {
        try { UseLog(path, ContactLog.Create(path, ProgramVersion)); Notify($"New log {path}"); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify($"Could not make {path}: {e.Message}", error: true); }
    }

    public void OpenLog(string path)
    {
        try { UseLog(path, ContactLog.Open(path, ProgramVersion)); Notify($"Opened {path}"); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify($"Could not open {path}: {e.Message}", error: true); }
    }

    public void MergeLog(string path)
    {
        try
        {
            var m = Log.Merge(path);
            RefreshLogRows();
            RefreshContactInfo();
            Notify($"Merged {Path.GetFileName(path)}: {m.Added} added, {m.Duplicates} already in the log" +
                   (m.Skipped > 0 ? $", {m.Skipped} could not be read" : ""));
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify($"Could not merge {path}: {e.Message}", error: true); }
    }

    public void ExportLog(string path, string kind, IReadOnlyCollection<LogRow>? only)
    {
        var recs = (only is { Count: > 0 } ? only.Select(r => r.Record) : Log.Records).OrderBy(r => r.TimeOn ?? DateTime.MinValue).ToList();
        try
        {
            switch (kind)
            {
                case "csv": ContactLog.ExportCsv(path, recs); break;
                case "text": ContactLog.ExportText(path, recs); break;
                default: ContactLog.ExportAdif(path, recs, ProgramVersion); break;
            }
            Notify($"Exported {recs.Count} contacts to {path}");
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify($"Could not write {path}: {e.Message}", error: true); }
    }

    public void DeleteFromLog(IReadOnlyCollection<LogRow> rows)
    {
        try
        {
            Log.Remove(rows.Select(r => r.Record));
            RefreshLogRows();
            RefreshContactInfo();
            Notify($"Deleted {rows.Count} contact{(rows.Count == 1 ? "" : "s")}");
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify($"Could not write the log: {e.Message}", error: true); }
    }

    public const string CtyUrl = "https://www.country-files.com/cty/cty.dat";

    /// <summary>Fetches the newest country file from country-files.com (at the user's
    /// click only) and keeps it beside the settings.</summary>
    public async Task UpdateCountryFile()
    {
        try
        {
            using var http = new HttpClient { Timeout = TimeSpan.FromSeconds(30) };
            http.DefaultRequestHeaders.UserAgent.ParseAdd("SimpleDigi/" + ProgramVersion);
            var text = await http.GetStringAsync(CtyUrl);
            var cty = CtyDat.Parse(text);
            if (cty.EntityCount < 300) { Notify("The country file downloaded does not look right; the old one is kept", error: true); return; }
            Directory.CreateDirectory(Path.GetDirectoryName(CtyUserPath)!);
            var tmp = CtyUserPath + ".tmp";
            await File.WriteAllTextAsync(tmp, text, System.Text.Encoding.Latin1);
            File.Move(tmp, CtyUserPath, overwrite: true);
            _cty = cty;
            OnPropertyChanged(nameof(CtyVersionText));
            RefreshContactInfo();
            Notify(CtyVersionText);
        }
        catch (Exception e) when (e is HttpRequestException or TaskCanceledException or IOException or UnauthorizedAccessException)
        {
            Notify($"The country file could not be fetched: {e.Message}", error: true);
        }
    }
}
