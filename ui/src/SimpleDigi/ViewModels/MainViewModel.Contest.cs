using System.Globalization;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Logbook;

namespace SimpleDigi.ViewModels;

/// <summary>
/// Contests (S5f), all in the UI: the contest chosen and the exchange sent (the
/// Contest window, ui.json), the exchange received for the contact being made
/// (the contact bar's second row), the contest's dupe check, the contest's ADIF
/// fields on each logged contact, the serial number stepped after each one, and
/// the Cabrillo file for the contest's sponsor. The macro tags &lt;CNTR&gt;,
/// &lt;XOUT&gt;, &lt;XIN&gt;, &lt;CLASS&gt;, &lt;SECTION&gt;... read the same values.
/// </summary>
public sealed partial class MainViewModel
{
    public IReadOnlyList<ContestDef> ContestList => Contests.All;
    public IReadOnlyList<string> CabOperatorList => CabrilloHeader.Operator;
    public IReadOnlyList<string> CabAssistedList => CabrilloHeader.Assisted;
    public IReadOnlyList<string> CabBandList => CabrilloHeader.Band;
    public IReadOnlyList<string> CabModeList => CabrilloHeader.Mode;
    public IReadOnlyList<string> CabPowerList => CabrilloHeader.Power;
    public IReadOnlyList<string> CabStationList => CabrilloHeader.Station;
    public IReadOnlyList<string> CabTransmitterList => CabrilloHeader.Transmitter;
    /// <summary>The Cabrillo header, edited in place in the Contest window and saved with ui.json.</summary>
    public CabrilloHeader CabHeader => _settings.Cabrillo;

    // ---- the contest (ui.json) ----
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContestSummary))] private bool _contestOn;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContestSummary), nameof(ContestIsOther), nameof(ContestShowsSerial),
        nameof(ContestShowsText), nameof(ContestShowsClassSection), nameof(ContestShowsRst), nameof(ContestHint))]
    private ContestDef _contest = Contests.Other;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContestSummary))] private string _contestOtherName = "";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContestSummary))] private string _contestMyExchange = "";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContestSummary), nameof(ContestProblem))] private string _contestMyClass = "";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContestSummary), nameof(ContestProblem))] private string _contestMySection = "";
    [ObservableProperty] private int _contestStartNumber = 1;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContestSummary))] private int _contestDigits = 3;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContestSummary))] private bool _contestLeadingZeros = true;
    [ObservableProperty] private string _contestStartText = "";

    // ---- the exchange received, for the contact being made ----
    [ObservableProperty] private string _contactSerialRcvd = "";
    [ObservableProperty] private string _contactExchRcvd = "";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContactContestProblem))] private string _contactClass = "";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ContactContestProblem))] private string _contactSection = "";

    /// <summary>The number and exchange a macro sent this contact (&lt;CNTR&gt;,
    /// &lt;XBEG&gt;...&lt;XEND&gt;), logged as what was sent.</summary>
    private int? _contactSerialSent;
    private string? _contactExchangeSent;

    public bool ContestIsOther => Contest.IsOther;
    public bool ContestShowsSerial => Contest.Received.HasFlag(ExchangePart.Serial);
    public bool ContestShowsText => Contest.Received.HasFlag(ExchangePart.Text);
    public bool ContestShowsClassSection => Contest.Received.HasFlag(ExchangePart.ClassSection);
    public bool ContestShowsRst => Contest.Sent.HasFlag(ExchangePart.Rst);
    public string ContestHint => Contest.Hint;

    /// <summary>The contest's Cabrillo name, and its ADIF CONTEST_ID.</summary>
    private string ContestName => Contest.IsOther ? ContestOtherName.Trim().ToUpperInvariant() : Contest.Id;
    private string ContestAdifId => Contest.IsOther ? ContestName : Contest.AdifId;

    /// <summary>What the contact bar says: the contest and what you send now.</summary>
    public string ContestSummary
    {
        get
        {
            if (!ContestOn) return "";
            var name = Contest.IsOther ? (ContestName.Length > 0 ? ContestName : "Contest (name not set)") : Contest.Name;
            return $"{name} · you send {SentExchangeText()}";
        }
    }

    /// <summary>The exchange you send, as the contact bar shows it: "599 007 NY", "2A ENY".</summary>
    private string SentExchangeText()
    {
        var p = new List<string>();
        if (Contest.Sent.HasFlag(ExchangePart.Rst)) p.Add(ContactRstSent.Trim().Length > 0 ? ContactRstSent.Trim() : "599");
        if (Contest.Sent.HasFlag(ExchangePart.Serial)) p.Add(Contests.FormatSerial(ContestCounter, ContestDigits, ContestLeadingZeros) is { Length: > 0 } n ? n : "(counter at 0)");
        if (Contest.Sent.HasFlag(ExchangePart.Text) && ContestMyExchange.Trim().Length > 0) p.Add(ContestMyExchange.Trim().ToUpperInvariant());
        if (Contest.Sent.HasFlag(ExchangePart.ClassSection)) p.Add(Contests.ClassSection(ContestMyClass, ContestMySection) is { Length: > 0 } cs ? cs : "(class and section not set)");
        return string.Join(" ", p);
    }

    /// <summary>A hint when your own Field Day class or section looks wrong.</summary>
    public string ContestProblem
    {
        get
        {
            if (!Contest.IsFieldDay) return "";
            var w = new List<string>();
            if (ContestMyClass.Trim().Length > 0 && !Contests.IsValidClass(Contest, ContestMyClass))
                w.Add(Contest.Id == "WFD" ? $"\"{ContestMyClass.Trim()}\" is not a Winter Field Day class: a number and H, I, O or M, as 1H"
                                          : $"\"{ContestMyClass.Trim()}\" is not a Field Day class: a number and a letter A to F, as 2A");
            if (ContestMySection.Trim().Length > 0 && !Contests.IsValidSection(ContestMySection))
                w.Add($"\"{ContestMySection.Trim().ToUpperInvariant()}\" is not an ARRL or RAC section (DX outside the USA and Canada)");
            return string.Join(". ", w);
        }
    }

    /// <summary>A hint when the class or section received looks wrong.</summary>
    public string ContactContestProblem
    {
        get
        {
            if (!ContestOn || !Contest.IsFieldDay) return "";
            var w = new List<string>();
            if (ContactClass.Trim().Length > 0 && !Contests.IsValidClass(Contest, ContactClass)) w.Add($"class {ContactClass.Trim().ToUpperInvariant()}?");
            if (ContactSection.Trim().Length > 0 && !Contests.IsValidSection(ContactSection)) w.Add($"section {ContactSection.Trim().ToUpperInvariant()}?");
            return w.Count == 0 ? "" : "Check " + string.Join(", ", w);
        }
    }

    private void LoadContest()
    {
        var s = _settings;
#pragma warning disable MVVMTK0034
        _contestOn = s.ContestOn;
        _contest = Contests.All.FirstOrDefault(c => c.Id == s.ContestId) ?? Contests.Other;
        _contestOtherName = s.ContestOtherName;
        _contestMyExchange = s.ContestMyExchange;
        _contestMyClass = s.ContestMyClass;
        _contestMySection = s.ContestMySection;
        _contestStartNumber = s.ContestStart;
        _contestDigits = s.ContestDigits;
        _contestLeadingZeros = s.ContestLeadingZeros;
#pragma warning restore MVVMTK0034
        ContestStartText = StartText();
    }

    private string StartText() => _settings.ContestStartUtc is { } t
        ? $"This contest began {t.ToString("yyyy-MM-dd HH:mm", CultureInfo.InvariantCulture)} UTC: contacts before then are not dupes and are not in its Cabrillo file."
        : "No start set: every contact in the log counts for dupes. Press \"Start the contest\" when it begins.";

    partial void OnContestOnChanged(bool value) { _settings.ContestOn = value; _settings.Save(); RefreshContactInfo(); SyncJttyExchange(); }

    /// <summary>JTTY packs exchanges by WSJT-X's profile for the contest
    /// (PROTOCOL.md "Transmitting JTTY"): ARRL Field Day and RTTY Roundup have
    /// one; any other contest, or none, is "None".</summary>
    private void SyncJttyExchange()
    {
        int profile = !ContestOn ? 0 : Contest.Id switch { "ARRL-FD" => 1, "ARRL-RTTY" => 2, _ => 0 };
        Send("settings.set", new JsonObject { ["key"] = "modem.jtty_exchange", ["value"] = profile });
    }
    partial void OnContestChanged(ContestDef value)
    {
        // A drop-down may set no selection for a moment.
        if (value is null) { Contest = Contests.Other; return; }
        _settings.ContestId = value.Id;
        _settings.Save();
        OnPropertyChanged(nameof(ContestProblem));
        RefreshContactInfo();
        SyncJttyExchange();
    }
    partial void OnContestOtherNameChanged(string value) { _settings.ContestOtherName = value.Trim(); _settings.Save(); }
    partial void OnContestMyExchangeChanged(string value) { _settings.ContestMyExchange = value.Trim(); _settings.Save(); }
    partial void OnContestMyClassChanged(string value) { _settings.ContestMyClass = value.Trim().ToUpperInvariant(); _settings.Save(); }
    partial void OnContestMySectionChanged(string value) { _settings.ContestMySection = value.Trim().ToUpperInvariant(); _settings.Save(); }
    partial void OnContestStartNumberChanged(int value) { _settings.ContestStart = Math.Max(0, value); _settings.Save(); }
    partial void OnContestDigitsChanged(int value) { _settings.ContestDigits = Math.Clamp(value, 1, 6); _settings.Save(); }
    partial void OnContestLeadingZerosChanged(bool value) { _settings.ContestLeadingZeros = value; _settings.Save(); }
    partial void OnContestCounterChanged(int value)
    {
        _settings.ContestCounter = Math.Max(0, value);
        _settings.Save();
        OnPropertyChanged(nameof(ContestSummary));
    }
    partial void OnContactRstSentChanged(string value) => OnPropertyChanged(nameof(ContestSummary));

    /// <summary>The contest begins now: dupes count from here, and the number starts again.</summary>
    [RelayCommand]
    private void StartContest()
    {
        _settings.ContestStartUtc = DateTime.UtcNow;
        _settings.Save();
        ContestStartText = StartText();
        ContestCounter = Math.Max(0, _settings.ContestStart);
        if (!ContestOn) ContestOn = true;
        RefreshContactInfo();
        Notify($"Contest started; the next number is {Contests.FormatSerial(ContestCounter, ContestDigits, ContestLeadingZeros)}");
    }

    /// <summary>The contact bar's line for the contest: a dupe or not, and when it was worked.</summary>
    private void ContestInfo(string call, string band, List<string> parts)
    {
        var d = Contests.FindDupe(Log.WithCall(call), call, band, CurrentMode?.AdifMode ?? "", _settings.ContestStartUtc, Contest.Dupes);
        if (d != null)
        {
            var when = d.TimeOn is { } t ? t.ToString("HH:mm", CultureInfo.InvariantCulture) : "";
            var where = Contest.Dupes == DupeRule.PerBand ? d.Band : $"{d.Band} {Contests.DupeGroup(d.Mode)}";
            parts.Insert(0, $"DUPE: worked {when} on {where} in this contest".Replace("  ", " "));
            ContactStatus = "dupe";
        }
        else
        {
            parts.Insert(0, "new in this contest");
            ContactStatus = "new";
        }
    }

    private void ClearContestFields()
    {
        ContactSerialRcvd = ContactExchRcvd = ContactClass = ContactSection = "";
        _contactSerialSent = null;
        _contactExchangeSent = null;
    }

    /// <summary>A macro sent this contact a number or an exchange.</summary>
    private void NoteExchangeSent(int? serial, string? exchange)
    {
        if (serial != null) _contactSerialSent = serial;
        if (exchange != null) _contactExchangeSent = exchange;
    }

    /// <summary>The contest's fields on a contact being logged. The number sent is
    /// the one a macro sent, else the counter as &lt;LOG&gt; found it, else the
    /// counter now. Returns that number, to step the counter on from it.</summary>
    private int? AddContestFields(AdifRecord rec, int? counterAtTag)
    {
        if (!ContestOn) return null;
        rec["CONTEST_ID"] = ContestAdifId;
        int? serial = null;
        if (Contest.SendsSerial)
        {
            serial = _contactSerialSent ?? counterAtTag ?? ContestCounter;
            if (serial > 0) rec["STX"] = serial.Value.ToString(CultureInfo.InvariantCulture);
        }
        if (Contest.IsFieldDay)
        {
            rec["STX_STRING"] = Contests.ClassSection(ContestMyClass, ContestMySection);
            rec["MY_ARRL_SECT"] = ContestMySection.Trim().ToUpperInvariant();
            rec["CLASS"] = ContactClass.Trim().ToUpperInvariant();
            rec["ARRL_SECT"] = ContactSection.Trim().ToUpperInvariant();
        }
        else
        {
            var sent = _contactExchangeSent ?? ContestMyExchange;
            if (sent.Trim().Length > 0) rec["STX_STRING"] = sent.Trim().ToUpperInvariant();
        }
        if (ContactSerialRcvd.Trim().Length > 0) rec["SRX"] = ContactSerialRcvd.Trim();
        if (ContactExchRcvd.Trim().Length > 0) rec["SRX_STRING"] = ContactExchRcvd.Trim().ToUpperInvariant();
        return serial;
    }

    /// <summary>After a contact is logged with a number: the next contact gets the
    /// next number, unless a macro (&lt;INCR&gt;) has stepped it already.</summary>
    private void StepSerialAfterLog(int? serial)
    {
        if (serial is { } n && n > 0 && ContestCounter == n) ContestCounter = n + 1;
    }

    // ---- Cabrillo ----

    /// <summary>The contacts of this contest: its CONTEST_ID, from its start.</summary>
    public List<AdifRecord> ContestContacts()
    {
        var id = ContestAdifId;
        var since = _settings.ContestStartUtc;
        return Log.Records.Where(r => string.Equals(r["CONTEST_ID"], id, StringComparison.OrdinalIgnoreCase)
                                      && (since == null || (r.TimeOn is { } t && t >= since))).ToList();
    }

    /// <summary>A file name to offer: "ARRL-FD-2026-K1ABC.log".</summary>
    public string CabrilloFileName()
    {
        var call = (CabHeader.Callsign.Trim().Length > 0 ? CabHeader.Callsign : _engMyCall).Trim().ToUpperInvariant().Replace('/', '-');
        var name = ContestName.Length > 0 ? ContestName : "CONTEST";
        return $"{name}-{DateTime.UtcNow.Year}{(call.Length > 0 ? "-" + call : "")}.log";
    }

    /// <summary>Writes the Cabrillo file: the contacts given (those selected in the
    /// Log window), else this contest's.</summary>
    public void ExportCabrillo(string path, IReadOnlyCollection<LogRow>? only)
    {
        _settings.Save();   // the header as edited
        if (ContestName.Length == 0) { Notify("Type the contest's Cabrillo name first (Contest window)", error: true); return; }
        var recs = only is { Count: > 0 } ? only.Select(r => r.Record).ToList() : ContestContacts();
        if (recs.Count == 0)
        {
            Notify($"No contacts for {ContestName}" + (_settings.ContestStartUtc != null ? " since the contest began" : "") +
                   ": contacts are counted in a contest when they are logged with contest mode on", error: true);
            return;
        }
        try
        {
            var text = SimpleDigi.Logbook.Cabrillo.Write(Contest, ContestName, _settings.Cabrillo, recs, $"SimpleDigi {ProgramVersion}", _engMyCall);
            File.WriteAllText(path, text, new System.Text.UTF8Encoding(false));
            Notify($"Wrote {recs.Count} contacts for {ContestName} to {path}");
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify($"Could not write {path}: {e.Message}", error: true); }
    }

    public void SaveContestHeader() => _settings.Save();
}
