using System.Collections.ObjectModel;
using System.Globalization;
using System.Text;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SimpleDigi.ViewModels;

/// <summary>One line of the event log: what happened, when, and whether it was a problem.</summary>
public sealed record EventLogRow(DateTime Time, string Text, bool Error)
{
    public string TimeText => Time.ToString("HH:mm:ss", CultureInfo.InvariantCulture);
}

/// <summary>
/// Receive and transmit extras (docs/ENGINE-PLAN.md section 5, S5h): recording
/// the received audio (engine: audio.record), listening to it (engine: the
/// audio monitor, engine.monitor*), writing a transmission to a WAV file
/// instead of the radio (engine: tx.wav), capturing the received text to a
/// file (here), and the event log (here).
/// </summary>
public sealed partial class MainViewModel
{
    // ---- recording the received audio ----

    [ObservableProperty] [NotifyPropertyChangedFor(nameof(RecordText))] private bool _recording;
    [ObservableProperty] private string _recordPath = "";
    private DateTime _recordSince;
    public bool CanRecord => IsControl && _caps.Contains("audio.record");
    public bool CanTxWav => IsControl && _caps.Contains("tx.wav");
    public bool HasMonitor => _caps.Contains("audio.monitor");
    public string RecordText => Recording ? $"● REC {(int)(DateTime.Now - _recordSince).TotalMinutes}:{(DateTime.Now - _recordSince).Seconds:00}" : "";

    private void OnRecordEvent(JsonObject e, bool fresh)
    {
        bool on = e["recording"]?.GetValue<bool>() ?? false;
        var path = e["path"]?.GetValue<string>() ?? "";
        double secs = e["seconds"]?.GetValue<double>() ?? 0;
        if (on && !Recording) _recordSince = DateTime.Now.AddSeconds(-secs);
        Recording = on;
        RecordPath = path;
        if (!fresh) return;
        if (on) LogEvent($"Recording the received audio to {path}");
        else
        {
            var reason = e["reason"]?.GetValue<string>() ?? "";
            var why = reason switch
            {
                "error" => " (stopped: the file could not be written; is the disk full?)",
                "limit" => " (stopped after 24 hours)",
                "engine_exit" => " (the engine stopped)",
                _ => "",
            };
            var text = $"Recording saved: {path}, {FormatSeconds(secs)}{why}";
            if (reason is "error" or "limit") Notify(text, error: true); else Notify(text);
        }
    }

    /// <summary>Starts a recording into path (a save dialog asked already, so a file there is replaced).</summary>
    public void StartRecording(string path)
    {
        RememberAudioFolder(path);
        Send("audio.record", new JsonObject { ["on"] = true, ["path"] = path, ["overwrite"] = true });
    }

    [RelayCommand] private void StopRecording() => Send("audio.record", new JsonObject { ["on"] = false });

    // ---- the audio monitor ----

    [ObservableProperty] private bool _monitorOn;
    [ObservableProperty] private double _monitorLevelDb = -12;
    [ObservableProperty] private string? _monitorOutput;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(HasMonitorError))] private string _monitorError = "";
    public bool HasMonitorError => MonitorError.Length > 0;
    private string _monitorOutputName = DefaultDevice;

    /// <summary>The list of outputs was filled again (or the engine named another): show the engine's choice.</summary>
    private void RestoreMonitorOutput()
    {
        bool was = _applying;
        _applying = true;
        try
        {
            if (!SoundOutputs.Contains(_monitorOutputName)) SoundOutputs.Add(_monitorOutputName);
            MonitorOutput = _monitorOutputName;
        }
        finally { _applying = was; }
    }

    private void OnMonitorEvent(JsonObject e, bool fresh)
    {
        bool wasError = MonitorError.Length > 0;
        bool was = _applying;
        _applying = true;
        try
        {
            MonitorOn = e["on"]?.GetValue<bool>() ?? false;
            if (e["levelDb"] is { } lv) MonitorLevelDb = lv.GetValue<double>();
            var output = e["output"]?.GetValue<string>() ?? "";
            _monitorOutputName = output == "" ? DefaultDevice : output;
            RestoreMonitorOutput();
        }
        finally { _applying = was; }
        MonitorError = MonitorOn ? e["error"]?.GetValue<string>() ?? "" : "";
        if (MonitorError.Length > 0 && (!wasError || !fresh)) Notify("Cannot play the received audio: " + MonitorError, error: true);
    }

    partial void OnMonitorOnChanged(bool value)
    {
        if (_applying) return;
        Send("settings.set", new JsonObject { ["key"] = "engine.monitor", ["value"] = value });
    }

    partial void OnMonitorOutputChanged(string? value)
    {
        if (_applying || value == null) return;
        Send("settings.set", new JsonObject { ["key"] = "engine.monitorOutput", ["value"] = value == DefaultDevice ? "" : value });
    }

    private CancellationTokenSource? _monitorDebounce;
    partial void OnMonitorLevelDbChanged(double value)
    {
        if (_applying) return;
        _monitorDebounce?.Cancel();
        var cts = _monitorDebounce = new CancellationTokenSource();
        _ = Task.Delay(150, cts.Token).ContinueWith(_ => Ui(() =>
                Send("settings.set", new JsonObject { ["key"] = "engine.monitorLevelDb", ["value"] = Math.Round(value, 1) })),
            TaskContinuationOptions.OnlyOnRanToCompletion);
    }

    // ---- a transmission to a WAV file instead of the radio ----

    /// <summary>The text box, in the mode and at the carrier in use, written by
    /// the engine to path. Nothing is keyed. A file there is replaced (the save
    /// dialog asked).</summary>
    public async Task TxToWav(string path)
    {
        var text = TxInput;
        if (text.Trim().Length == 0) { Notify("Type the text to put in the file in the transmit box first", error: true); return; }
        RememberAudioFolder(path);
        Notify("Writing " + Path.GetFileName(path) + "…");
        var r = await Ask("tx.wav", new JsonObject { ["text"] = text, ["path"] = path, ["overwrite"] = true });
        if (r == null) { Notify("Not connected to the engine", error: true); return; }
        if (!r.Ok) { Notify($"Transmit to a file: not written: {r.Message ?? r.Error}", error: true); return; }
        var secs = r.Json["seconds"]?.GetValue<double>() ?? 0;
        var msg = $"Written {path}: {ModeName}, {FormatSeconds(secs)} at {r.Json["sampleRate"]} Hz";
        Notify(msg);
    }

    public string AudioFolder => _settings.LastAudioFolder;

    private void RememberAudioFolder(string path)
    {
        var dir = Path.GetDirectoryName(path);
        if (string.IsNullOrEmpty(dir) || dir == _settings.LastAudioFolder) return;
        _settings.LastAudioFolder = dir;
        _settings.Save();
    }

    private static string FormatSeconds(double s) =>
        s < 60 ? $"{s:0.0} s" : $"{(int)(s / 60)} min {(int)s % 60:00} s";

    // ---- text capture: received text appended to a file ----

    [ObservableProperty] private bool _captureOn;
    [ObservableProperty] private string _capturePath = "";
    private StreamWriter? _capture;
    private string _captureWhere = "";
    private double _captureRf;
    private DateTime _captureLast;

    private void LoadCapture()
    {
        CapturePath = _settings.CapturePath;
        if (_settings.CaptureOn && CapturePath.Length > 0) StartCapture(CapturePath);
    }

    /// <summary>Starts appending received text to path; a header line marks each start.</summary>
    public void StartCapture(string path)
    {
        StopCapture(save: false);
        try
        {
            var dir = Path.GetDirectoryName(path);
            if (!string.IsNullOrEmpty(dir)) Directory.CreateDirectory(dir);
            _capture = new StreamWriter(new FileStream(path, FileMode.Append, FileAccess.Write, FileShare.Read), new UTF8Encoding(false)) { AutoFlush = true };
        }
        catch (Exception e)
        {
            Notify("Text capture: cannot write " + path + ": " + e.Message, error: true);
            CaptureOn = false;
            return;
        }
        CapturePath = path;
        _captureWhere = "";
        _settings.CapturePath = path;
        _settings.CaptureOn = true;
        _settings.Save();
        CaptureOn = true;
        LogEvent("Capturing the received text to " + path);
    }

    [RelayCommand]
    private void StopCapture() => StopCapture(save: true);

    private void StopCapture(bool save)
    {
        if (_capture != null)
        {
            try { _capture.Dispose(); } catch (IOException) { }
            _capture = null;
            LogEvent("Text capture stopped: " + CapturePath);
        }
        CaptureOn = false;
        if (save) { _settings.CaptureOn = false; _settings.Save(); }
    }

    /// <summary>Decoder 0's received text, as it arrives. A line names the time
    /// (UTC), the frequency and the mode whenever one of them changes, or after
    /// five quiet minutes.</summary>
    private void CaptureText(string text, double? rfHz)
    {
        if (_capture == null) return;
        try
        {
            var now = DateTime.UtcNow;
            double rf = rfHz ?? 0;
            bool moved = Math.Abs(rf - _captureRf) > 250;
            if (_captureWhere != ModeName || moved || (now - _captureLast).TotalMinutes > 5)
            {
                var freq = rf > 0 ? $"  {SimpleDigi.Protocol.Rf.Mhz(rf)} MHz" : "";
                _capture.Write($"\n--- {now:yyyy-MM-dd HH:mm:ss}Z{freq}  {ModeName} ---\n");
                _captureWhere = ModeName;
                _captureRf = rf;
            }
            _captureLast = now;
            _capture.Write(text.Replace("\r\n", "\n").Replace('\r', '\n'));
        }
        catch (Exception e)
        {
            Notify("Text capture stopped: " + e.Message, error: true);
            StopCapture(save: false);
        }
    }

    // ---- the event log ----

    /// <summary>What happened, newest last: notices and errors, the connection,
    /// the audio source, the radio, transmissions, recordings.</summary>
    public ObservableCollection<EventLogRow> EventLog { get; } = [];
    /// <summary>EventLog as the window shows it (everything, or the problems only).</summary>
    public ObservableCollection<EventLogRow> EventLogShown { get; } = [];
    [ObservableProperty] private bool _eventLogErrorsOnly;
    private const int EventLogMax = 2000;
    /// <summary>The engine's own log file, when this window started the engine.</summary>
    public string? EngineLogPath => _child != null ? Path.Combine(Path.GetDirectoryName(UiSettings.EngineConfig)!, "engine.log") : null;

    public void LogEvent(string text, bool error = false)
    {
        if (text.Length == 0) return;
        if (EventLog.Count > 0 && EventLog[^1].Text == text && (DateTime.Now - EventLog[^1].Time).TotalSeconds < 2) return;   // the same thing twice at once
        var row = new EventLogRow(DateTime.Now, text, error);
        EventLog.Add(row);
        if (!EventLogErrorsOnly || error) EventLogShown.Add(row);
        if (EventLog.Count > EventLogMax)
        {
            var old = EventLog[0];
            EventLog.RemoveAt(0);
            if (EventLogShown.Count > 0 && ReferenceEquals(EventLogShown[0], old)) EventLogShown.RemoveAt(0);
        }
    }

    partial void OnEventLogErrorsOnlyChanged(bool value)
    {
        EventLogShown.Clear();
        foreach (var r in EventLog) if (!value || r.Error) EventLogShown.Add(r);
    }

    [RelayCommand]
    private void ClearEventLog()
    {
        EventLog.Clear();
        EventLogShown.Clear();
    }

    public string EventLogText() =>
        string.Join(Environment.NewLine, EventLogShown.Select(r => $"{r.Time:yyyy-MM-dd HH:mm:ss}  {(r.Error ? "PROBLEM  " : "")}{r.Text}"));

    // What changed, for the log: the last audio source, radio and transmit states seen.
    private string _lastAudio = "", _lastRig = "", _lastTx = "";

    private void LogAudio(string source, string state, string detail)
    {
        var now = source + "|" + state + "|" + detail;
        if (now == _lastAudio) return;
        _lastAudio = now;
        if (source == "none") { LogEvent("Audio source closed"); return; }
        var what = source switch { "tci" => "TCI " + detail, "wav" => "the file " + detail, "soundcard" => "Sound card " + detail, _ => source };
        LogEvent($"Audio: {what}, {state}", error: state == "error");
    }

    private void LogRig(bool connected, string device)
    {
        var now = connected ? device : "";
        if (now == _lastRig) return;
        bool was = _lastRig.Length > 0;
        _lastRig = now;
        if (connected) LogEvent("Radio connected: " + device);
        else if (was) LogEvent("Radio disconnected");
    }

    private void LogTx(string state, string ptt, string reason, double? rfHz)
    {
        var now = state + "|" + ptt;
        if (now == _lastTx) return;
        var before = _lastTx;
        _lastTx = now;
        if (ptt == "lost") { LogEvent("The connection to the radio was lost while it was keyed: check the radio", error: true); return; }
        if (state == "tx" && !before.StartsWith("tx|", StringComparison.Ordinal))
            LogEvent("Transmitting" + (rfHz is { } rf ? $" on {SimpleDigi.Protocol.Rf.Mhz(rf)} MHz" : "") + $" in {ModeName}");
        else if (state == "tune" && !before.StartsWith("tune|", StringComparison.Ordinal))
            LogEvent("Tune carrier on");
        else if (state == "rx" && ptt == "off" && before.Length > 0 && !before.StartsWith("rx|", StringComparison.Ordinal))
        {
            bool problem = reason is "timeout" or "radio" or "vfo" or "tx_filter" or "failed" or "client_gone";
            LogEvent("Back to receive" + (reason.Length > 0 ? $" ({TxReasonText(reason)})" : ""), problem);
        }
    }

    private static string TxReasonText(string reason) => reason switch
    {
        "done" => "all sent",
        "stopped" => "stopped",
        "aborted" => "aborted",
        "timeout" => "the time limit was reached",
        "radio" => "the radio stopped taking audio or went away",
        "vfo" => "the radio did not take the dial it needed",
        "tx_filter" => "the signal would fall outside the radio's filter",
        "locked" => "transmit was locked",
        "client_gone" => "the window that held transmit went away",
        "failed" => "it could not begin",
        "engine_exit" => "the engine stopped",
        _ => reason,
    };
}
