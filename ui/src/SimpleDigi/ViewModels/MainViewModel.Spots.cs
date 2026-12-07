using System.Diagnostics;
using System.Globalization;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SimpleDigi.Logbook;

namespace SimpleDigi.ViewModels;

/// <summary>
/// Calls the engine spots in the received text (rx.message, protocol "spot"),
/// alerts (a sound and a highlight on your call, a call you watch for, a new
/// station calling CQ, or a pattern), and PSK Reporter, which the engine runs
/// (engine.pskReporter; docs/PROTOCOL.md "Spotted callsigns").
/// </summary>
public partial class MainViewModel
{
    /// <summary>A spotted call to mark in the receive pane: (call, alert).</summary>
    public event Action<string, bool>? CallSpotted;
    /// <summary>What an alert matched, to highlight in the receive pane.</summary>
    public event Action<string>? AlertMatched;

    // ---- alerts (ui.json; the Alerts window) ----
    [ObservableProperty] private bool _alertMyCallOn;
    [ObservableProperty] private string _alertCallsText = "";
    [ObservableProperty] private bool _alertNewCqOn;
    [ObservableProperty] private string _alertPatternsText = "";
    [ObservableProperty] private bool _alertSoundOn;
    [ObservableProperty] private string _alertPatternsProblem = "";

    private HashSet<string> _watched = [];
    private readonly TextAlerts _textAlerts = new();
    private readonly Dictionary<string, DateTime> _alerted = [];

    private void LoadAlerts()
    {
        var s = _settings;
#pragma warning disable MVVMTK0034
        _alertMyCallOn = s.AlertMyCall;
        _alertCallsText = s.AlertCalls;
        _alertNewCqOn = s.AlertNewCq;
        _alertPatternsText = s.AlertPatterns;
        _alertSoundOn = s.AlertSound;
#pragma warning restore MVVMTK0034
        BuildAlerts();
    }

    partial void OnAlertMyCallOnChanged(bool value) { _settings.AlertMyCall = value; _settings.Save(); }
    partial void OnAlertNewCqOnChanged(bool value) { _settings.AlertNewCq = value; _settings.Save(); }
    partial void OnAlertSoundOnChanged(bool value) { _settings.AlertSound = value; _settings.Save(); }
    partial void OnAlertCallsTextChanged(string value) { _settings.AlertCalls = value.Trim(); _settings.Save(); BuildAlerts(); }
    partial void OnAlertPatternsTextChanged(string value) { _settings.AlertPatterns = value; _settings.Save(); BuildAlerts(); }

    private void BuildAlerts()
    {
        _watched = AlertCallsText.Split([' ', ',', ';', '\n', '\r', '\t'], StringSplitOptions.RemoveEmptyEntries)
            .Select(Callsign.Base).Where(c => c.Length > 0).ToHashSet();
        _textAlerts.SetPatterns(AlertPatternsText);
        var bad = _textAlerts.BadPatterns;
        AlertPatternsProblem = bad.Count == 0 ? "" : $"Not a pattern, matched as plain text: {string.Join(", ", bad)}";
    }

    /// <summary>A call the engine spotted on decoder 0.</summary>
    private void OnSpot(JsonObject e)
    {
        var f = e["fields"] as JsonObject;
        var call = f?["call"]?.GetValue<string>() ?? "";
        if (call.Length == 0) return;
        var after = f?["after"]?.GetValue<string>() ?? "";
        string? why = null;
        if (_watched.Contains(Callsign.Base(call)))
            why = $"{call} is on the air" + (e["rfHz"]?.GetValue<double>() is double rf and > 0 ? $" ({rf / 1e6:0.000} MHz)" : "");
        else if (AlertNewCqOn && after == "cq" && f?["confirmed"]?.GetValue<string>() == "0" && Log.Worked(call, "", "").Count == 0)
            why = $"{call} calls CQ, not in your log";
        CallSpotted?.Invoke(call, why != null);
        if (why != null) RaiseAlert("call " + Callsign.Base(call), why);
    }

    /// <summary>Received text of decoder 0: your call and the patterns.</summary>
    private void CheckTextAlerts(string text)
    {
        _textAlerts.MyCall = _engMyCall;
        _textAlerts.MyCallOn = AlertMyCallOn;
        foreach (var hit in _textAlerts.Add(text))
        {
            RaiseAlert(hit.Key, hit.Message);
            AlertMatched?.Invoke(hit.Matched);
        }
    }

    private void RaiseAlert(string key, string text)
    {
        var now = DateTime.Now;
        if (_alerted.TryGetValue(key, out var last) && now - last < TimeSpan.FromMinutes(2)) return;   // once in two minutes, each
        _alerted[key] = now;
        Notify("\U0001F514 " + text);
        if (AlertSoundOn) PlayAlertSound();
    }

    /// <summary>The system's own alert sound, played by the system's own player.</summary>
    private static void PlayAlertSound()
    {
        static void Run(string file, string args)
        {
            using var p = Process.Start(new ProcessStartInfo(file, args) { UseShellExecute = false, CreateNoWindow = true });
        }
        try
        {
            if (OperatingSystem.IsMacOS()) Run("afplay", "/System/Library/Sounds/Glass.aiff");
            else if (OperatingSystem.IsWindows()) Run("powershell", "-NoProfile -Command \"[System.Media.SystemSounds]::Exclamation.Play(); Start-Sleep -Milliseconds 800\"");
            else
            {
                try { Run("canberra-gtk-play", "--id=message"); }
                catch (System.ComponentModel.Win32Exception) { Run("paplay", "/usr/share/sounds/freedesktop/stereo/message.oga"); }
            }
        }
        catch (Exception e) when (e is System.ComponentModel.Win32Exception or InvalidOperationException) { }
    }

    // ---- PSK Reporter (the engine's) ----
    [ObservableProperty] private bool _pskReporterOn;
    /// <summary>The calls read in the signal browser are reported too (engine.pskReporterBrowser).</summary>
    [ObservableProperty] private bool _pskReporterBrowserOn;
    [ObservableProperty] private string _pskReporterText = "";
    [ObservableProperty] private string _stationRigText = "";
    private bool _pskReady;

    partial void OnPskReporterOnChanged(bool value)
    {
        if (_applying) return;
        Send("settings.set", new JsonObject { ["key"] = "engine.pskReporter", ["value"] = value });
    }

    partial void OnPskReporterBrowserOnChanged(bool value)
    {
        if (_applying) return;
        Send("settings.set", new JsonObject { ["key"] = "engine.pskReporterBrowser", ["value"] = value });
    }

    private void OnPskReporter(JsonObject e)
    {
        bool on = e["enabled"]?.GetValue<bool>() ?? false;
        _pskReady = e["ready"]?.GetValue<bool>() ?? false;
        PskReporterOn = on;   // _applying is set by OnEvent
        PskReporterBrowserOn = e["browser"]?.GetValue<bool>() ?? false;
        var problem = e["problem"]?.GetValue<string>() ?? "";
        var error = e["error"]?.GetValue<string>() ?? "";
        var sent = e["sent"]?.GetValue<double>() ?? 0;
        var queued = e["queued"]?.GetValue<double>() ?? 0;
        string when = e["lastSendMs"]?.GetValue<double>() is double ms and > 0
            ? " (last at " + DateTimeOffset.FromUnixTimeMilliseconds((long)ms).ToLocalTime().ToString("HH:mm", CultureInfo.InvariantCulture) + ")" : "";
        PskReporterText = !on ? "Not reporting."
            : problem.Length > 0 ? "Not reporting: " + problem
            : $"Reporting: {sent:0} sent{when}, {queued:0} waiting." + (error.Length > 0 ? " Last send failed: " + error : "");
    }

    /// <summary>A logged contact goes to PSK Reporter too, with its locator, as fldigi's "report QSOs".</summary>
    private void ReportLogged(AdifRecord rec)
    {
        if (!_pskReady) return;
        if (!double.TryParse(rec["FREQ"], NumberStyles.Float, CultureInfo.InvariantCulture, out var mhz) || mhz <= 0) return;
        var f = new JsonObject
        {
            ["call"] = rec.Call, ["rfHz"] = Math.Round(mhz * 1e6), ["mode"] = rec.ModeShown, ["source"] = "log",
        };
        if (rec["GRIDSQUARE"] is { Length: > 0 } grid) f["locator"] = grid;
        if (rec.TimeOn is { } t) f["timeMs"] = (double)new DateTimeOffset(DateTime.SpecifyKind(t, DateTimeKind.Utc)).ToUnixTimeMilliseconds();
        _ = Ask("spot.report", f);   // a repeat within 30 minutes is refused by the engine, and that is fine
    }

    // ---- the station's locator, antenna and radio: the engine's too, for PSK Reporter ----

    private void PushStation(string key, string value)
    {
        if (_conn == null || _applying) return;
        if (key == "engine.locator" && value.Length > 0 && !Locator.IsValid(value)) return;
        Send("settings.set", new JsonObject { ["key"] = key, ["value"] = value });
    }

    /// <summary>After connecting: the window's locator and antenna go to the
    /// engine, or the engine's come here when the window has none.</summary>
    private async Task SyncStation()
    {
        foreach (var (key, mine) in new[] { ("engine.locator", MyLocator), ("engine.antenna", MyAntenna), ("engine.rig", "") })
        {
            var r = await Ask("settings.get", new JsonObject { ["key"] = key });
            if (r is not { Ok: true }) continue;
            var theirs = r.Json["value"]?.GetValue<string>() ?? "";
            Ui(() =>
            {
                if (key == "engine.rig") { StationRigText = theirs; return; }
                if (mine.Length > 0 && mine != theirs) PushStation(key, mine);
                else if (mine.Length == 0 && theirs.Length > 0)
                {
                    if (key == "engine.locator") MyLocator = theirs; else MyAntenna = theirs;
                }
            });
        }
    }

    private void NoteSpotSetting(string key, JsonNode? v)
    {
        if (key == "engine.rig") StationRigText = v?.GetValue<string>() ?? "";
    }
}
