using System.Diagnostics;
using System.Net.Sockets;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Logbook;
using SimpleDigi.Online;

namespace SimpleDigi.ViewModels;

/// <summary>
/// The online parts of the log (S5c): QRZ and HamQTH lookups that fill the
/// contact fields, each logged contact sent to the QRZ logbook and eQSL, and
/// WSJT-X's UDP messages for another logger. The settings are in ui.json; the
/// passwords and the API key in the system's keychain, read the first time they
/// are needed and written only by Save in the Online window.
/// </summary>
public sealed partial class MainViewModel
{
    private static readonly HttpClient Http = new() { Timeout = TimeSpan.FromSeconds(20) };
    private static string Agent => "SimpleDigi/" + ProgramVersion;

    private ISecretStore? _secrets;
    private ISecretStore Secrets => _secrets ??= MakeSecretStore();
    private Dictionary<string, string>? _secretCache;
    private QrzLookup? _qrzLookup;
    private HamQthLookup? _hamQthLookup;
    private WsjtxUdp? _udp;

    private const string QrzPasswordKey = "qrz.password";
    private const string QrzApiKeyKey = "qrz.apikey";
    private const string HamQthPasswordKey = "hamqth.password";
    private const string EqslPasswordKey = "eqsl.password";
    private static readonly string[] SecretNames = [QrzPasswordKey, QrzApiKeyKey, HamQthPasswordKey, EqslPasswordKey, ClusterPasswordKey];

    private static ISecretStore MakeSecretStore()
    {
        // Tests and a throwaway settings folder can keep the logins in memory only.
        if (Environment.GetEnvironmentVariable("SIMPLEDIGI_TEST_SECRETS") == "memory") return new MemorySecretStore();
        var s = SecretStore.ForThisSystem();
        return s.Available ? s : new MemorySecretStore();
    }

    // ---- what the Online window edits; kept only by Save ----
    /// <summary>0 none, 1 QRZ, 2 HamQTH.</summary>
    [ObservableProperty] private int _lookupIndex;
    [ObservableProperty] private bool _lookupOnPickOn = true;
    [ObservableProperty] private string _qrzUserText = "";
    [ObservableProperty] private string _qrzPasswordText = "";
    [ObservableProperty] private string _qrzApiKeyText = "";
    [ObservableProperty] private string _hamQthUserText = "";
    [ObservableProperty] private string _hamQthPasswordText = "";
    [ObservableProperty] private bool _qrzUploadOn;
    [ObservableProperty] private bool _eqslUploadOn;
    [ObservableProperty] private string _eqslUserText = "";
    [ObservableProperty] private string _eqslPasswordText = "";
    [ObservableProperty] private string _eqslNicknameText = "";
    [ObservableProperty] private string _eqslMessageText = "";
    [ObservableProperty] private bool _udpLogOn;
    [ObservableProperty] private string _udpHostText = "";
    [ObservableProperty] private string _udpPortText = "";
    /// <summary>The Online window's own message line.</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(OnlineTextIsError))] private string _onlineText = "";
    private bool _onlineError;
    public bool OnlineTextIsError => _onlineError;
    [ObservableProperty] private bool _onlineBusy;

    /// <summary>What the lookup found, under the contact fields.</summary>
    [ObservableProperty] private string _contactLookup = "";
    private string _lookedUpCall = "";

    public string SecretStoreText => _secrets is MemorySecretStore && !OperatingSystem.IsMacOS() && !OperatingSystem.IsWindows()
        ? "Passwords are kept in memory only until SimpleDigi closes: " + SecretStore.ForThisSystem().Problem
        : $"Passwords and the API key are kept in {Secrets.Name}, not in a settings file.";

    private void OnlineSay(string text, bool error = false)
    {
        _onlineError = error;
        OnlineText = text;
        OnPropertyChanged(nameof(OnlineTextIsError));
    }

    /// <summary>The secrets, read from the keychain once.</summary>
    private Dictionary<string, string> SecretValues()
    {
        if (_secretCache != null) return _secretCache;
        var d = new Dictionary<string, string>();
        foreach (var n in SecretNames)
        {
            try { if (Secrets.Get(n) is { } v) d[n] = v; }
            catch (SecretStoreException e) { Notify(e.Message, error: true); }
        }
        return _secretCache = d;
    }

    private string Secret(string name) => SecretValues().GetValueOrDefault(name, "");

    /// <summary>The Online window opens: show what is kept.</summary>
    public void LoadOnline()
    {
        var s = _settings;
        LookupIndex = s.LookupService switch { "qrz" => 1, "hamqth" => 2, _ => 0 };
        LookupOnPickOn = s.LookupOnPick;
        QrzUserText = s.QrzUser;
        HamQthUserText = s.HamQthUser;
        QrzUploadOn = s.QrzUpload;
        EqslUploadOn = s.EqslUpload;
        EqslUserText = s.EqslUser;
        EqslNicknameText = s.EqslNickname;
        EqslMessageText = s.EqslMessage;
        UdpLogOn = s.UdpLog;
        UdpHostText = s.UdpHost;
        UdpPortText = s.UdpPort.ToString(System.Globalization.CultureInfo.InvariantCulture);
        QrzPasswordText = Secret(QrzPasswordKey);
        QrzApiKeyText = Secret(QrzApiKeyKey);
        HamQthPasswordText = Secret(HamQthPasswordKey);
        EqslPasswordText = Secret(EqslPasswordKey);
        OnPropertyChanged(nameof(SecretStoreText));
        _ = SyncStation();   // the radio's description, fresh from the engine
        OnlineSay("");
    }

    [RelayCommand]
    private void SaveOnline()
    {
        if (!int.TryParse(UdpPortText.Trim(), out var port) || port is < 1 or > 65535)
        {
            OnlineSay("The UDP port must be a number from 1 to 65535 (WSJT-X's is 2237)", true);
            return;
        }
        if (QrzUploadOn && QrzApiKeyText.Trim().Length == 0) { OnlineSay("Sending to the QRZ logbook needs its API key", true); return; }
        if (EqslUploadOn && (EqslUserText.Trim().Length == 0 || EqslPasswordText.Length == 0)) { OnlineSay("Sending to eQSL needs the eQSL user and password", true); return; }
        var s = _settings;
        s.LookupService = LookupIndex switch { 1 => "qrz", 2 => "hamqth", _ => "none" };
        s.LookupOnPick = LookupOnPickOn;
        s.QrzUser = QrzUserText.Trim();
        s.HamQthUser = HamQthUserText.Trim();
        s.QrzUpload = QrzUploadOn;
        s.EqslUpload = EqslUploadOn;
        s.EqslUser = EqslUserText.Trim().ToUpperInvariant();
        s.EqslNickname = EqslNicknameText.Trim();
        s.EqslMessage = EqslMessageText.Trim();
        s.UdpLog = UdpLogOn;
        s.UdpHost = UdpHostText.Trim().Length > 0 ? UdpHostText.Trim() : "127.0.0.1";
        s.UdpPort = port;
        s.Save();
        PushStation("engine.rig", StationRigText.Trim());
        var want = new Dictionary<string, string>
        {
            [QrzPasswordKey] = QrzPasswordText, [QrzApiKeyKey] = QrzApiKeyText.Trim(),
            [HamQthPasswordKey] = HamQthPasswordText, [EqslPasswordKey] = EqslPasswordText,
        };
        var cache = SecretValues();
        try
        {
            foreach (var (k, v) in want)
            {
                if (cache.GetValueOrDefault(k, "") == v) continue;
                Secrets.Set(k, v);
                if (v.Length > 0) cache[k] = v; else cache.Remove(k);
            }
        }
        catch (SecretStoreException e) { OnlineSay(e.Message, true); return; }
        OnPropertyChanged(nameof(CanLookUp));
        var on = new List<string>();
        if (s.LookupService != "none") on.Add($"look up with {(s.LookupService == "qrz" ? "QRZ" : "HamQTH")}");
        if (s.QrzUpload) on.Add("send to the QRZ logbook");
        if (s.EqslUpload) on.Add("send to eQSL");
        if (s.UdpLog) on.Add($"UDP to {s.UdpHost}:{s.UdpPort}");
        if (PskReporterOn) on.Add("report to PSK Reporter");
        OnlineSay("Saved" + (on.Count > 0 ? ": " + string.Join(", ", on) : "; nothing is sent online") + ".");
    }

    /// <summary>Brings the logins over from TCIdigi's or fldigi's files into the
    /// window's fields; Save then puts them in the keychain.</summary>
    [RelayCommand]
    private void ImportOldLogins()
    {
        var o = OldLogins.Find();
        if (!o.Any) { OnlineSay("No QRZ or eQSL logins found in TCIdigi's or fldigi's settings"); return; }
        var took = new List<string>();
        if (o.QrzUser.Length > 0) { QrzUserText = o.QrzUser; took.Add("QRZ user"); }
        if (o.QrzPassword.Length > 0) { QrzPasswordText = o.QrzPassword; took.Add("QRZ password"); }
        if (o.QrzApiKey.Length > 0) { QrzApiKeyText = o.QrzApiKey; QrzUploadOn = true; took.Add("QRZ logbook API key"); }
        if (o.QrzUser.Length > 0 && o.QrzPassword.Length > 0 && LookupIndex == 0) LookupIndex = 1;
        if (o.EqslUser.Length > 0) { EqslUserText = o.EqslUser; took.Add("eQSL user"); }
        if (o.EqslPassword.Length > 0) { EqslPasswordText = o.EqslPassword; took.Add("eQSL password"); }
        if (o.EqslNickname.Length > 0) { EqslNicknameText = o.EqslNickname; took.Add("eQSL nickname"); }
        if (o.EqslMessage.Length > 0) { EqslMessageText = o.EqslMessage; took.Add("eQSL message"); }
        if (o.EqslWhenLogged is { } w) EqslUploadOn = w && o.EqslPassword.Length > 0;
        OnlineSay($"Took {string.Join(", ", took)} from {string.Join(" and ", o.From.Select(Path.GetFileName).Distinct())}. " +
                  $"Press Save to keep them in {Secrets.Name}; the old files are not changed.");
    }

    /// <summary>Tries the QRZ logbook key: which logbook it is and how many contacts it holds.</summary>
    [RelayCommand]
    private async Task TestQrzLogbook()
    {
        OnlineBusy = true;
        try
        {
            var r = await new QrzLogbook(Http) { ApiKey = QrzApiKeyText, Agent = Agent }.StatusAsync();
            OnlineSay(r.Message, !r.Ok);
        }
        finally { OnlineBusy = false; }
    }

    /// <summary>Tries the lookup chosen with the login typed, on the operator's own call.</summary>
    [RelayCommand]
    private async Task TestLookup()
    {
        XmlLookup? l = LookupIndex switch
        {
            1 => new QrzLookup(Http) { Agent = Agent },
            2 => new HamQthLookup(Http) { Agent = Agent },
            _ => null,
        };
        if (l == null) { OnlineSay("Choose QRZ or HamQTH first", true); return; }
        l.SetLogin(LookupIndex == 1 ? QrzUserText : HamQthUserText, LookupIndex == 1 ? QrzPasswordText : HamQthPasswordText);
        var call = await OperatorCall();
        if (call.Length == 0) call = LookupIndex == 1 ? QrzUserText : HamQthUserText;
        OnlineBusy = true;
        try
        {
            var r = await l.LookupAsync(call);
            OnlineSay(r.Found ? $"{l.Name} works: {Describe(r.Info!)}" : r.Error, !r.Found);
        }
        finally { OnlineBusy = false; }
    }

    // ---- lookups ----

    public bool CanLookUp => _settings.LookupService is "qrz" or "hamqth";

    private XmlLookup? CurrentLookup()
    {
        switch (_settings.LookupService)
        {
            case "qrz":
                _qrzLookup ??= new QrzLookup(Http) { Agent = Agent };
                _qrzLookup.SetLogin(_settings.QrzUser, Secret(QrzPasswordKey));
                return _qrzLookup;
            case "hamqth":
                _hamQthLookup ??= new HamQthLookup(Http) { Agent = Agent };
                _hamQthLookup.SetLogin(_settings.HamQthUser, Secret(HamQthPasswordKey));
                return _hamQthLookup;
            default: return null;
        }
    }

    private static string Describe(CallInfo i)
    {
        var where = string.Join(", ", new[] { i.Qth, i.State }.Where(x => x.Length > 0));
        var parts = new[] { i.FullName, where, i.Country, i.Locator }.Where(x => x.Length > 0);
        return $"{i.Call}: " + string.Join(" · ", parts) + (i.Note.Length > 0 ? $"  ({i.Note})" : "");
    }

    /// <summary>Looks the call up and fills the fields still empty; what the
    /// operator typed or picked from the text is kept.</summary>
    [RelayCommand]
    private async Task LookUpContact()
    {
        var call = Callsign.Clean(ContactCall);
        if (call.Length == 0) { Notify("Type the call first", error: true); return; }
        var l = CurrentLookup();
        if (l == null) { Notify("Choose a lookup (QRZ or HamQTH) in the Log window, Online…", error: true); return; }
        ContactLookup = $"Looking {call} up on {l.Name}…";
        _lookedUpCall = call;
        var r = await l.LookupAsync(call);
        if (Callsign.Clean(ContactCall) != call) return;   // the call changed meanwhile
        if (!r.Found) { ContactLookup = r.Error; return; }
        var i = r.Info!;
        if (ContactName.Trim().Length == 0 && i.Name.Length > 0) ContactName = i.Name;
        if (ContactQth.Trim().Length == 0 && i.Qth.Length > 0) ContactQth = i.Qth;
        if (ContactLocator.Trim().Length == 0 && Locator.IsValid(i.Locator)) ContactLocator = Locator.Normalise(i.Locator);
        if (ContactState.Trim().Length == 0 && i.State.Length > 0 && i.State.Length <= 3) ContactState = i.State.ToUpperInvariant();
        if (ContactCounty.Trim().Length == 0 && i.County.Length > 0) ContactCounty = i.County;
        ContactLookup = $"{i.Source}: {Describe(i)}";
    }

    /// <summary>Opens the call's page on QRZ.com in the web browser.</summary>
    [RelayCommand]
    private void OpenQrzPage()
    {
        var call = Callsign.Clean(ContactCall);
        var url = call.Length > 0 ? $"https://www.qrz.com/db/{Uri.EscapeDataString(call)}" : "https://www.qrz.com/";
        try { Process.Start(new ProcessStartInfo(url) { UseShellExecute = true }); }
        catch (Exception e) when (e is System.ComponentModel.Win32Exception or InvalidOperationException) { Notify($"Could not open a web browser: {e.Message}", error: true); }
    }

    /// <summary>A call picked from the received text is looked up when that is on.</summary>
    private void LookUpPicked()
    {
        if (CanLookUp && _settings.LookupOnPick && Callsign.Clean(ContactCall) is { Length: > 0 } c && c != _lookedUpCall)
            _ = LookUpContact();
    }

    private void ClearLookup()
    {
        ContactLookup = "";
        _lookedUpCall = "";
    }

    // ---- sending a logged contact ----

    private string? _eqslPending;
    private (AdifRecord Rec, DateTime At)? _lastLogged;

    /// <summary>&lt;EQSL&gt; in a macro: the contact being made goes to eQSL when it is
    /// logged; with none being made, the one logged in the last two minutes goes now.</summary>
    public async Task<bool> SendEqslFromMacro(string message)
    {
        if (Callsign.Clean(ContactCall).Length > 0) { _eqslPending = message; return true; }
        if (_lastLogged is { } l && DateTime.UtcNow - l.At < TimeSpan.FromMinutes(2) && !UploadMarks.SentToEqsl(l.Rec))
        {
            var r = await SendToEqsl(l.Rec, message);
            FinishSend(l.Rec, [r.Ok ? (r.Duplicate ? "eQSL already had it" : "eQSL ✓") : r.Message], !r.Ok, r.Ok);
            return true;
        }
        Notify("Macro <EQSL>: no contact to send", error: true);
        return false;
    }

    /// <summary>After a contact is logged: UDP, the QRZ logbook and eQSL, as set.
    /// Each result is shown; an upload that worked is marked in the log.</summary>
    private async Task SendLogged(AdifRecord rec)
    {
        // Run without being awaited: nothing may escape it unseen.
        try { await SendLoggedCore(rec); }
        catch (Exception e) { Notify($"{rec.Call} was logged, but sending it online failed: {e.Message}", error: true); }
    }

    private async Task SendLoggedCore(AdifRecord rec)
    {
        var eqslMessage = _eqslPending;
        _eqslPending = null;
        _lastLogged = (rec, DateTime.UtcNow);
        var s = _settings;
        if (!s.UdpLog && !s.QrzUpload && !s.EqslUpload && eqslMessage == null) return;
        var parts = new List<string>();
        bool error = false, marked = false;
        if (s.UdpLog)
        {
            try
            {
                _udp ??= new WsjtxUdp { ProgramVersion = ProgramVersion };
                await _udp.SendLoggedAsync(s.UdpHost, s.UdpPort, rec);
                parts.Add($"UDP to {s.UdpHost}:{s.UdpPort}");
            }
            catch (Exception e) when (e is SocketException or ArgumentException or InvalidOperationException)
            {
                parts.Add($"UDP not sent: {e.Message}");
                error = true;
            }
        }
        if (s.QrzUpload)
        {
            var r = await new QrzLogbook(Http) { ApiKey = Secret(QrzApiKeyKey), Agent = Agent }.InsertAsync(rec);
            if (r.Ok) { UploadMarks.MarkQrz(rec, DateTime.UtcNow); marked = true; }
            parts.Add(r.Ok ? (r.Duplicate ? "QRZ logbook already had it" : "QRZ logbook ✓") : r.Message);
            error |= !r.Ok;
        }
        if (s.EqslUpload || eqslMessage != null)
        {
            var r = await SendToEqsl(rec, eqslMessage);
            marked |= r.Ok;
            parts.Add(r.Ok ? (r.Duplicate ? "eQSL already had it" : "eQSL ✓") : r.Message);
            error |= !r.Ok;
        }
        FinishSend(rec, parts, error, marked);
    }

    private async Task<UploadResult> SendToEqsl(AdifRecord rec, string? message)
    {
        var e = new EqslUpload(Http)
        {
            User = _settings.EqslUser, Password = Secret(EqslPasswordKey), Nickname = _settings.EqslNickname,
            Message = message is { Length: > 0 } m ? m : _settings.EqslMessage, Agent = Agent,
        };
        var r = await e.UploadAsync(rec);
        if (r.Ok) UploadMarks.MarkEqsl(rec, DateTime.UtcNow);
        return r;
    }

    private void FinishSend(AdifRecord rec, List<string> parts, bool error, bool marked)
    {
        if (marked) SaveMarks([rec]);
        if (parts.Count > 0) Notify($"{rec.Call}: " + string.Join(" · ", parts), error);
    }

    /// <summary>Writes the log again with the uploads marked, and shows them.</summary>
    private void SaveMarks(IReadOnlyCollection<AdifRecord> recs)
    {
        if (_log == null || !recs.Any(r => _log.Records.Contains(r))) return;   // another log was opened meanwhile
        try { _log.Save(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify($"The log could not be written: {e.Message}", error: true); return; }
        // The save may have taken in another window's contacts: show those too.
        if (LogRows.Count != _log.Records.Count) { RefreshLogRows(); return; }
        for (int i = 0; i < LogRows.Count; i++)
            if (recs.Contains(LogRows[i].Record)) LogRows[i] = new LogRow(LogRows[i].Record);
    }

    /// <summary>The Log window's "Send online": each chosen contact goes to the
    /// QRZ logbook and eQSL (those with a login), unless already sent there.</summary>
    public async Task SendSelected(IReadOnlyCollection<LogRow> rows)
    {
        if (rows.Count == 0) { Notify("Choose the contacts to send first", error: true); return; }
        bool qrz = Secret(QrzApiKeyKey).Length > 0, eqsl = _settings.EqslUser.Length > 0 && Secret(EqslPasswordKey).Length > 0;
        if (!qrz && !eqsl) { Notify("Set the QRZ logbook's API key or the eQSL login first (Online…)", error: true); return; }
        int sentQ = 0, sentE = 0, failed = 0, already = 0;
        string lastError = "";
        var changed = new List<AdifRecord>();
        var log = new QrzLogbook(Http) { ApiKey = Secret(QrzApiKeyKey), Agent = Agent };
        int n = 0;
        foreach (var rec in rows.Select(r => r.Record).OrderBy(r => r.TimeOn ?? DateTime.MinValue))
        {
            Notify($"Sending {++n} of {rows.Count}: {rec.Call}…");
            if ((!qrz || UploadMarks.SentToQrz(rec)) && (!eqsl || UploadMarks.SentToEqsl(rec))) { already++; continue; }
            if (qrz && !UploadMarks.SentToQrz(rec))
            {
                var r = await log.InsertAsync(rec);
                if (r.Ok) { UploadMarks.MarkQrz(rec, DateTime.UtcNow); sentQ++; changed.Add(rec); }
                else { failed++; lastError = r.Message; }
            }
            if (eqsl && !UploadMarks.SentToEqsl(rec))
            {
                var r = await SendToEqsl(rec, null);
                if (r.Ok) { sentE++; changed.Add(rec); }
                else { failed++; lastError = r.Message; }
            }
        }
        SaveMarks(changed);
        var said = new List<string>();
        if (qrz) said.Add($"{sentQ} to the QRZ logbook");
        if (eqsl) said.Add($"{sentE} to eQSL");
        Notify("Sent " + string.Join(", ", said) + (already > 0 ? $"; {already} had been sent already" : "") +
               (failed > 0 ? $"; {failed} failed: {lastError}" : ""), failed > 0);
    }
}
