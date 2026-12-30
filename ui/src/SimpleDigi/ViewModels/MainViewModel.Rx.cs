using System.Collections.ObjectModel;
using System.Globalization;
using System.Text.Json.Nodes;
using Avalonia.Threading;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SimpleDigi.ViewModels;

/// <summary>Mode, receive controls, status, audio source, rig, signals.</summary>
public sealed partial class MainViewModel
{
    // ---- modes ----
    public ObservableCollection<ModeInfo> Modes { get; } = [];
    /// <summary>One-click chips: the modes used last.</summary>
    public ObservableCollection<string> RecentModes { get; } = [];
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ModeButtonText))] private ModeInfo? _selectedMode;
    /// <summary>On the mode button: the mode in use.</summary>
    public string ModeButtonText => SelectedMode?.Display ?? (ModeName.Length > 0 ? ModeName : "Mode");
    [ObservableProperty] private string _modeName = "";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(BandwidthText))] private double _bandwidthHz;
    [ObservableProperty] private int _sampleRate;
    public string BandwidthText => BandwidthHz > 0 ? $"{BandwidthHz:0.##} Hz wide" : "";
    /// <summary>The signal's middle above the carrier (JTTY: the carrier is its lowest tone).</summary>
    [ObservableProperty] private double _signalCentreHz;

    private void SetModes(List<ModeInfo> list)
    {
        Modes.Clear();
        foreach (var m in list) Modes.Add(m);
        RecentModes.Clear();
        foreach (var r in _settings.RecentModes)
            if (Find(r) is { } m && RecentModes.Count < 5) RecentModes.Add(m.Name);
        bool was = _applying;
        _applying = true;
        try { SelectedMode = Find(ModeName); }
        finally { _applying = was; }
    }

    private ModeInfo? Find(string name) =>
        Modes.FirstOrDefault(m => string.Equals(m.Name, name, StringComparison.OrdinalIgnoreCase));

    partial void OnSelectedModeChanged(ModeInfo? value)
    {
        if (_applying || value == null || string.Equals(value.Name, ModeName, StringComparison.OrdinalIgnoreCase)) return;
        SetMode(value.Name);
    }

    [RelayCommand]
    private void SetMode(string name)
    {
        OperatorMoved();
        Send("mode.set", new JsonObject { ["mode"] = name });
    }

    private void ApplyMode(JsonObject e)
    {
        string was = ModeName;
        ModeName = e["mode"]?.GetValue<string>() ?? "";
        // A mode that is drawn, not printed (Hell, weather fax), shows the
        // Picture tab; leaving it goes back to the text. Only on a change, so
        // the operator's own choice of tab stays.
        if (!string.Equals(was, ModeName, StringComparison.OrdinalIgnoreCase))
        {
            bool drawn = SimpleDigi.Protocol.ModeKinds.IsDrawn(ModeName);
            if (drawn) RxTab = 2;
            else if (RxTab == 2 && SimpleDigi.Protocol.ModeKinds.IsDrawn(was)) RxTab = 0;
        }
        BandwidthHz = e["bandwidthHz"]?.GetValue<double>() ?? 0;
        SignalCentreHz = e["signalCentreHz"]?.GetValue<double>() ?? 0;
        SampleRate = e["sampleRate"]?.GetValue<int>() ?? 0;
        SelectedMode = Find(ModeName);
        OnPropertyChanged(nameof(ScopeVisible));
        OnPropertyChanged(nameof(ModeHasScope));
        OnPropertyChanged(nameof(ModeFamily));
        ScopeStream();
        CwWpm = "";
        Channels.Clear();
        // Keep the recent list: this mode first, six at most.
        if (ModeName.Length > 0 && Find(ModeName) is { } m)
        {
            _settings.RecentModes.RemoveAll(x => string.Equals(x, m.Name, StringComparison.OrdinalIgnoreCase));
            _settings.RecentModes.Insert(0, m.Name);
            if (_settings.RecentModes.Count > 8) _settings.RecentModes.RemoveRange(8, _settings.RecentModes.Count - 8);
            if (!RecentModes.Contains(m.Name))
            {
                RecentModes.Insert(0, m.Name);
                if (RecentModes.Count > 5) RecentModes.RemoveAt(RecentModes.Count - 1);
            }
        }
    }

    // ---- receive controls ----
    [ObservableProperty] private double _carrierHz = 1000;
    [ObservableProperty] private string _carrierText = "1000";
    [ObservableProperty] private bool _afc;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(SignalPresent))] private bool _squelch;
    [ObservableProperty] private double _squelchLevel;
    [ObservableProperty] private bool _reverse;
    /// <summary>HOLD TX: the transmit frequency stays where it was when pressed;
    /// AFC, clicks and searches move only the receiver (the engine's txLock).</summary>
    [ObservableProperty] private bool _txHold;
    private double? _txHoldHz, _txHoldRfHz;   // where it is held: the audio carrier; on the air

    private void ApplyRx(JsonObject e)
    {
        TxHold = e["txLock"]?.GetValue<bool>() ?? false;
        _txHoldHz = e["txCarrierHz"]?.GetValue<double>();
        _txHoldRfHz = e["txRfHz"]?.GetValue<double>();
        if (e["carrierHz"] is { } c) { CarrierHz = c.GetValue<double>(); CarrierText = CarrierHz.ToString("0", CultureInfo.InvariantCulture); }
        if (e["afc"] is { } a) Afc = a.GetValue<bool>();
        if (e["squelch"] is { } s) Squelch = s.GetValue<bool>();
        if (e["squelchLevel"] is { } l) SquelchLevel = l.GetValue<double>();
        if (e["reverse"] is { } r) Reverse = r.GetValue<bool>();
        ApplyIqRx(e);
    }

    private void RxSet(string key, JsonNode value)
    {
        if (_applying) return;
        Send("rx.set", new JsonObject { [key] = value });
    }

    partial void OnAfcChanged(bool value) => RxSet("afc", value);
    partial void OnSquelchChanged(bool value) => RxSet("squelch", value);
    partial void OnReverseChanged(bool value) => RxSet("reverse", value);
    partial void OnTxHoldChanged(bool value)
    {
        if (_applying) return;
        _ = HoldTx(value);
    }

    private async Task HoldTx(bool on)
    {
        var r = await Ask("rx.set", new JsonObject { ["txLock"] = on });
        if (r is { Ok: true }) return;
        // Refused (no IQ window yet, an engine without it): the button shows what is in force.
        Notify(r == null ? "HOLD TX: no answer from the engine" : $"HOLD TX: {r.Message ?? r.Error}", error: true);
        bool was = _applying;
        _applying = true;
        try { TxHold = !on; }
        finally { _applying = was; }
    }

    private CancellationTokenSource? _sqlDebounce;
    partial void OnSquelchLevelChanged(double value)
    {
        if (_applying) return;
        // A slider sends a stream of values: send the last one only.
        _sqlDebounce?.Cancel();
        var cts = _sqlDebounce = new CancellationTokenSource();
        _ = Task.Delay(80, cts.Token).ContinueWith(_ => Ui(() => RxSet("squelchLevel", Math.Round(value, 1))),
            TaskContinuationOptions.OnlyOnRanToCompletion);
    }

    /// <summary>Click to tune (the waterfall), the browser and the carrier box.</summary>
    public void TuneTo(double hz, bool snap = false)
    {
        OperatorMoved();
        hz = Math.Clamp(Math.Round(hz), 0, 4000);
        var f = new JsonObject { ["carrierHz"] = hz };
        if (snap) f["snap"] = true;
        Send("rx.set", f);
    }

    /// <summary>The next signal below or above the carrier (rx.search): PSK,
    /// RTTY and SCAMP look for one; the other modes stay where they are.</summary>
    [RelayCommand]
    private Task SearchDown() => Search("down");

    [RelayCommand]
    private Task SearchUp() => Search("up");

    private async Task Search(string direction)
    {
        OperatorMoved();
        var r = await Ask("rx.search", new JsonObject { ["direction"] = direction });
        if (r == null) return;
        if (!r.Ok) Notify($"rx.search: {r.Message ?? r.Error}", error: true);
        else if (r.Json["moved"]?.GetValue<bool>() != true)
            Notify(direction == "up" ? "No signal found above" : "No signal found below");
    }

    [RelayCommand]
    private void CommitCarrier()
    {
        if (double.TryParse(CarrierText, NumberStyles.Float, CultureInfo.InvariantCulture, out var hz)) TuneTo(hz);
        else CarrierText = CarrierHz.ToString("0", CultureInfo.InvariantCulture);
    }

    // ---- the tuning scope ----
    /// <summary>The operator wants the scope (the Scope button).</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(ScopeVisible))] private bool _showScope = true;
    /// <summary>The scope is on screen: wanted, and the mode has one.</summary>
    public bool ScopeVisible => ShowScope && SimpleDigi.Protocol.ModeKinds.HasScope(ModeName);
    /// <summary>The mode has a scope at all: the Scope button is offered.</summary>
    public bool ModeHasScope => SimpleDigi.Protocol.ModeKinds.HasScope(ModeName);
    public string ModeFamily => SimpleDigi.Protocol.ModeFamilies.Of(ModeName);
    /// <summary>The modem's signal quality says a signal is there (as Follow reads it).</summary>
    public bool SignalPresent => Squelch ? SquelchOpen : Metric >= FollowPresentMetric;
    private bool _scopeAsked;
    /// <summary>Scope frames are asked for only while the scope shows: they come many times a second.</summary>
    private void ScopeStream()
    {
        if (_scopeAsked == ScopeVisible || !Connected) return;
        _scopeAsked = ScopeVisible;
        Send("stream.set", new JsonObject { ["scope"] = new JsonObject { ["enabled"] = ScopeVisible } });
    }
    partial void OnShowScopeChanged(bool value) => ScopeStream();

    // ---- what the modem reports ----
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(SignalPresent))] private double _metric;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(SignalPresent))] private bool _squelchOpen;
    [ObservableProperty] private double? _trackedHz;
    [ObservableProperty] private string _trackedText = "";
    [ObservableProperty] private string _s1 = "";
    [ObservableProperty] private string _s2 = "";
    [ObservableProperty] private string _statusMain = "";
    [ObservableProperty] private string _cwWpm = "";
    private DateTime? _s1Until, _s2Until, _mainUntil;

    private void ApplyMetric(JsonObject e)
    {
        Metric = e["value"]?.GetValue<double>() ?? 0;
        SquelchOpen = e["squelchOpen"]?.GetValue<bool>() ?? false;
        NoteSquelch();
    }

    private void ApplyFrequency(JsonObject e)
    {
        TrackedHz = e["audioHz"]?.GetValue<double>();
        var rf = e["rfHz"]?.GetValue<double>();
        TrackedText = TrackedHz is { } a
            ? $"{a:0.0} Hz" + (rf is { } r ? $"  ·  {r / 1e6:0.000000} MHz" : "")
            : "";
        ApplyIqFrequency(e);
    }

    private void ApplyStatus(string? slot, JsonObject e)
    {
        var text = e["text"]?.GetValue<string>() ?? "";
        double timeout = e["timeoutS"]?.GetValue<double>() ?? 0;
        DateTime? until = timeout > 0 ? DateTime.Now.AddSeconds(timeout) : null;
        switch (slot)
        {
            case "s1": S1 = text; _s1Until = until; break;
            case "s2": S2 = text; _s2Until = until; break;
            case "main": StatusMain = text; _mainUntil = until; break;
        }
        if (until != null) StartClock();   // starts the clock that clears it
    }

    // ---- audio source ----
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(IsSoundCard), nameof(CanQsy), nameof(QsyToolTip))] private string _audioSource = "none";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(AudioRunning), nameof(IsSoundCard), nameof(CanQsy), nameof(QsyToolTip))] private string _audioState = "closed";
    [ObservableProperty] private string _audioText = "No audio";
    [ObservableProperty] private string _audioTooltip = "No audio";
    [ObservableProperty] private double _gainDb;
    [ObservableProperty] private double _levelDb = -120;       // post-gain peak, what the modem gets
    [ObservableProperty] private double _rmsDb = -120;
    [ObservableProperty] private bool _clipping;
    [ObservableProperty] private string _levelText = "";
    [ObservableProperty] private string _sourceWarning = "";
    public bool AudioRunning => AudioState == "running";

    [ObservableProperty] private string _tciHost;
    [ObservableProperty] private string _tciPort;
    [ObservableProperty] private int _tciReceiver;
    [ObservableProperty] private bool _wavFast;
    [ObservableProperty] private bool _wavLoop;

    private void ApplyAudio(JsonObject e)
    {
        AudioSource = e["source"]?.GetValue<string>() ?? "none";
        AudioState = e["state"]?.GetValue<string>() ?? "closed";
        var detail = e["detail"]?.GetValue<string>() ?? "";
        if (e["gainDb"] is { } g) { bool was = _applying; _applying = true; try { GainDb = g.GetValue<double>(); } finally { _applying = was; } }
        var what = AudioSource switch
        {
            "tci" when e["kind"]?.GetValue<string>() == "iq" => "TCI IQ " + detail,
            "tci" => "TCI " + detail,
            "wav" => Path.GetFileName(detail),
            "soundcard" => "Sound card",
            _ => "No audio",
        };
        AudioText = AudioSource == "none" ? "No audio" : $"{what} · {AudioState}";
        AudioTooltip = AudioSource == "none" ? "No audio" : (detail.Length > 0 ? $"{AudioText} — {detail}" : AudioText);
        LogAudio(AudioSource, AudioState, detail);
        OnSoundCardAudioState(AudioSource == "soundcard" && AudioState == "running");
        if (AudioSource != "soundcard" || AudioState != "running") QsyUndoSummary = "";
        if (AudioState != "running") { LevelDb = -120; RmsDb = -120; LevelText = ""; Clipping = false; SourceWarning = ""; }
        ApplyIqAudio(e);
        PushRigRuntime();
        TryPendingSpot();
    }

    private void ApplyLevel(JsonObject e)
    {
        LevelDb = Math.Max(-120, e["postPeakDbfs"]?.GetValue<double>() ?? -120);
        RmsDb = Math.Max(-120, e["postRmsDbfs"]?.GetValue<double>() ?? -120);
        Clipping = e["postClipping"]?.GetValue<bool>() ?? false;
        LevelText = $"{LevelDb:0} dBFS";
        double srcPeak = e["peakDbfs"]?.GetValue<double>() ?? -120;
        bool srcClip = e["clipping"]?.GetValue<bool>() ?? false;
        // PROTOCOL.md, audio.level: over 0 dBFS can be recovered with the gain;
        // flattened at exactly 0 cannot, and needs the level lowered at the radio.
        SourceWarning = !srcClip ? ""
            : srcPeak > 0.05 ? "The source runs over full scale: lower the gain here"
            : "The source is clipped before it reaches the engine: lower the level at the radio";
    }

    private CancellationTokenSource? _gainDebounce;
    partial void OnGainDbChanged(double value)
    {
        if (_applying) return;
        _gainDebounce?.Cancel();
        var cts = _gainDebounce = new CancellationTokenSource();
        _ = Task.Delay(120, cts.Token).ContinueWith(_ => Ui(() => Send("audio.set", new JsonObject { ["gainDb"] = Math.Round(value, 1) })),
            TaskContinuationOptions.OnlyOnRanToCompletion);
    }

    [RelayCommand]
    private void ConnectTci()
    {
        if (!int.TryParse(TciPort, out var port) || port is < 1 or > 65535) { Notify("TCI port: a number from 1 to 65535", error: true); return; }
        _settings.TciHost = TciHost.Trim();
        _settings.TciPort = port;
        _settings.TciReceiver = TciReceiver;
        _settings.TciIq = TciIq;
        _settings.Save();
        Send("audio.open", new JsonObject
        {
            ["source"] = "tci", ["host"] = _settings.TciHost, ["port"] = port, ["receiver"] = TciReceiver,
            ["kind"] = TciIq ? "iq" : "audio",
        });
    }

    public void OpenWav(string path)
    {
        _settings.WavFast = WavFast;
        _settings.WavLoop = WavLoop;
        _settings.Save();
        Send("audio.open", new JsonObject
        {
            ["source"] = "wav", ["path"] = path, ["pace"] = WavFast ? "fast" : "realtime", ["loop"] = WavLoop,
        });
    }

    [RelayCommand] private void CloseAudio() => Send("audio.close");

    // ---- rig ----
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(CanQsy), nameof(QsyToolTip))] private bool _rigConnected;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(CanQsy), nameof(QsyToolTip))] private double _rigFrequencyHz;
    [ObservableProperty] private string _rigFrequencyText = "";
    [ObservableProperty] private string _rigModulation = "";
    [ObservableProperty] private string _rigText = "No radio";
    [ObservableProperty] private string _rigProtocol = "";
    [ObservableProperty] private string _rigState = "off";
    [ObservableProperty] private string _rigDevice = "";
    [ObservableProperty] private bool _rigTransmitting;
    [ObservableProperty] private string _filterWarning = "";
    /// <summary>The radio did not follow the last rig.set (its VFO may be locked).</summary>
    [ObservableProperty] private string _rigWarning = "";
    /// <summary>The carrier (audio source) is where the radio's filters would not let it out.</summary>
    [ObservableProperty] private string _txFilterWarning = "";
    private (int Lo, int Hi)? _rxFilter, _txFilter;

    partial void OnCarrierHzChanged(double value) => RefreshTxFilterWarning();
    partial void OnBandwidthHzChanged(double value) => RefreshTxFilterWarning();
    partial void OnIsIqChanged(bool value) => RefreshTxFilterWarning();
    partial void OnAudioSourceChanged(string value) => RefreshTxFilterWarning();

    /// <summary>What the engine checks before a transmission (PROTOCOL.md "The
    /// receive filter"): the signal must fit where the radio's receive and
    /// transmit filters both pass. With an IQ source the engine places the
    /// tone itself, so only an audio source's carrier is shown here.</summary>
    private void RefreshTxFilterWarning()
    {
        string w = "";
        if (!IsIq && RigConnected && (_rxFilter ?? _txFilter) is not null)
        {
            int lo = int.MinValue, hi = int.MaxValue;
            foreach (var f in new[] { _rxFilter, _txFilter })
                if (f is { } v) { lo = Math.Max(lo, Math.Min(Math.Abs(v.Lo), Math.Abs(v.Hi))); hi = Math.Min(hi, Math.Max(Math.Abs(v.Lo), Math.Abs(v.Hi))); }
            double mid = CarrierHz + SignalCentreHz;
            if (mid - BandwidthHz / 2 < lo || mid + BandwidthHz / 2 > hi)
                w = $"The carrier at {CarrierHz:0} Hz is outside the radio's filter ({lo} to {hi} Hz): it cannot be transmitted there. Move it inside, or widen the filter on the radio.";
        }
        // A sound card: the radio's filters are not known. Most SSB transmit
        // filters pass about 300 to 2700 Hz; outside that the signal is weak or cut.
        else if (AudioSource == "soundcard" && !IsIq && (CarrierHz + SignalCentreHz - BandwidthHz / 2 < 300 || CarrierHz + SignalCentreHz + BandwidthHz / 2 > 2700))
            w = $"The carrier at {CarrierHz:0} Hz may be outside the radio's transmit filter (usually about 300 to 2700 Hz): move it towards the middle of the waterfall.";
        TxFilterWarning = w;
    }

    private void PushRigRuntime() =>
        _settingsVm?.UpdateRigRuntime(AudioSource, AudioState, RigConnected, RigProtocol, RigState, RigDevice,
            RigFrequencyHz, RigModulation, RigTransmitting, RigWarning);

    private void ApplyRig(JsonObject e)
    {
        RigConnected = e["connected"]?.GetValue<bool>() ?? false;
        RigFrequencyHz = e["frequencyHz"]?.GetValue<double>() ?? 0;
        RigModulation = e["modulation"]?.GetValue<string>() ?? "";
        RigTransmitting = e["transmitting"]?.GetValue<bool>() ?? false;
        RigProtocol = e["protocol"]?.GetValue<string>() ?? "";
        RigDevice = e["device"]?.GetValue<string>() ?? "";
        RigState = e["state"]?.GetValue<string>() ?? (RigConnected ? "connected" : "off");
        // The receive filter the engine asked the radio for, and the radio kept narrower.
        FilterWarning = RigConnected ? e["filterWarning"]?.GetValue<string>() ?? "" : "";
        // Show rig warnings even when disconnected (e.g. rigctld or flrig not answering).
        RigWarning = e["rigWarning"]?.GetValue<string>() ?? "";
        int rl = e["filterLoHz"]?.GetValue<int>() ?? 0, rh = e["filterHiHz"]?.GetValue<int>() ?? 0;
        _rxFilter = rl != 0 || rh != 0 ? (rl, rh) : null;
        _txFilter = e["txFilterLoHz"] is { } tl && e["txFilterHiHz"] is { } th ? (tl.GetValue<int>(), th.GetValue<int>()) : null;
        RefreshTxFilterWarning();
        RigFrequencyText = RigConnected && RigFrequencyHz > 0 ? (RigFrequencyHz / 1e6).ToString("0.000000", CultureInfo.InvariantCulture) : "";
        RigText = RigConnected ? (RigDevice.Length > 0 ? RigDevice : "radio") : "No radio";
        LogRig(RigConnected, RigText);
        PushRigRuntime();
        RefreshWaterfall();
    }

    // ---- sound-card QSY ----
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(QsyToolTip))] private int _sweetSpotHz = 1500;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(QsyToolTip))] private string _qsyUndoSummary = "";

    public bool IsSoundCard => SimpleDigi.Protocol.QsyState.IsSoundCard(AudioSource, AudioState);
    public bool CanQsy => SimpleDigi.Protocol.QsyState.CanQsy(AudioSource, AudioState, RigConnected, RigFrequencyHz, IsControl, OnAir);
    public string QsyToolTip => SimpleDigi.Protocol.QsyState.ToolTip(IsControl, OnAir, RigConnected, RigFrequencyHz, SweetSpotHz, QsyUndoSummary);

    [RelayCommand] private Task Qsy() => RunQsy(undo: false);
    [RelayCommand] private Task QsyUndo() => RunQsy(undo: true);

    private async Task RunQsy(bool undo)
    {
        if (!CanQsy) return;
        string prevSummary = $"{SimpleDigi.Protocol.Rf.Mhz(RigFrequencyHz)} MHz / {Math.Round(TrackedHz ?? CarrierHz):0} Hz";
        OperatorMoved();
        var r = await Ask("rig.qsy", undo ? new JsonObject { ["undo"] = true } : null);
        if (r == null) return;
        if (!r.Ok)
        {
            Notify($"QSY: {r.Message ?? r.Error}", error: true);
            return;
        }
        bool moved = r.Json["moved"]?.GetValue<bool>() ?? false;
        bool canUndo = r.Json["canUndo"]?.GetValue<bool>() ?? false;
        double freq = r.Json["frequencyHz"]?.GetValue<double>() ?? 0;
        double car = r.Json["carrierHz"]?.GetValue<double>() ?? SweetSpotHz;
        if (!moved)
        {
            Notify($"Already at the sweet spot ({car:0} Hz)");
            return;
        }
        QsyUndoSummary = canUndo ? prevSummary : "";
        Notify(undo
            ? $"QSY returned: dial {SimpleDigi.Protocol.Rf.Mhz(freq)} MHz, carrier {car:0} Hz"
            : $"QSY: dial {SimpleDigi.Protocol.Rf.Mhz(freq)} MHz, carrier {car:0} Hz (right-click QSY to return)");
    }

    /// <summary>The dial: MHz as typed (14.070 or 14070000 both work).</summary>
    [RelayCommand]
    private void CommitRigFrequency()
    {
        if (!SimpleDigi.Protocol.Rf.TryParse(RigFrequencyText, out var hz)) { Notify("Dial: a frequency in MHz (14.070) or Hz", error: true); return; }
        Send("rig.set", new JsonObject { ["frequencyHz"] = Math.Round(hz) });
    }

    // ---- the waterfall's view (the UI's own) ----
    [ObservableProperty] private double _viewLoHz;
    [ObservableProperty] private double _viewHiHz;
    [ObservableProperty] private double _waterfallRangeDb;

    [RelayCommand]
    private void SetSpan(string span)
    {
        var p = span.Split('-');
        ViewLoHz = double.Parse(p[0], CultureInfo.InvariantCulture);
        ViewHiHz = double.Parse(p[1], CultureInfo.InvariantCulture);
    }

    // ---- multi-signal browser ----
    public ObservableCollection<ChannelRow> Channels { get; } = [];

    /// <summary>The browser's Clear button: every row goes. A station still
    /// sending gets a new row with its next text (the engine's scanners are
    /// not told: they keep their channels).</summary>
    [RelayCommand]
    private void ClearBrowser() => Channels.Clear();

    private void OnChannelText(JsonObject e)
    {
        int ch = e["channel"]?.GetValue<int>() ?? 0;
        double hz = e["audioHz"]?.GetValue<double>() ?? 0;
        // With an IQ source the browser covers the whole window: rows go by
        // their frequency on the air (the audio frequency is counted from the
        // decoder's channel, which moves with every click).
        double? rf = IsIq ? e["rfHz"]?.GetValue<double>() : null;
        var row = Channels.FirstOrDefault(r => r.Channel == ch);
        if (row == null)
        {
            row = new ChannelRow { Channel = ch, AudioHz = hz, RfHz = rf, FormWords = ModeName == "CW" };
            int i = 0;
            while (i < Channels.Count && Channels[i].SortHz < row.SortHz) i++;
            Channels.Insert(i, row);
        }
        row.AudioHz = hz;
        row.RfHz = rf;
        row.Append(e["text"]?.GetValue<string>() ?? "");
    }

    /// <summary>Click a browser row: tune the decoder to it.</summary>
    public void TuneToChannel(ChannelRow r)
    {
        if (IsIq && r.RfHz is { } rf) TuneRf(rf);
        else TuneAudio(r.AudioHz);
    }

    // The browser's own squelch: how strong a signal must be to get a row.
    // PSK, RTTY and CW each have one (settings modem.VIEWER_psksquelch,
    // modem.VIEWER_rttysquelch and modem.VIEWER_cwsquelch); JTTY lists
    // whatever it decodes.
    private double _pskBrowserSql = -3.0, _rttyBrowserSql = -12.0, _cwBrowserSql = 12.0;
    private string BrowserSquelchKey => ModeName == "RTTY" ? "modem.VIEWER_rttysquelch"
        : ModeName == "CW" ? "modem.VIEWER_cwsquelch"
        : SimpleDigi.Protocol.ModeFamilies.Of(ModeName) is "BPSK" or "QPSK" or "PSK-R" ? "modem.VIEWER_psksquelch" : "";
    public bool HasBrowserSquelch => BrowserSquelchKey.Length > 0;
    public double BrowserSquelchMin => ModeName == "RTTY" ? -12 : ModeName == "CW" ? 3 : -3;
    public double BrowserSquelchMax => ModeName == "CW" ? 40 : 20;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(BrowserSquelchText))] private double _browserSquelch = 3.0;
    public string BrowserSquelchText => BrowserSquelch.ToString("0.0", CultureInfo.InvariantCulture);

    /// <summary>The mode changed, or one of the two settings did: the slider shows the mode's own.</summary>
    private void ShowBrowserSquelch()
    {
        bool was = _applying;
        _applying = true;   // the slider's new range may move its value: that is not the operator
        try
        {
            OnPropertyChanged(nameof(HasBrowserSquelch));
            // the wider range first, so neither end cuts the other off on the way
            if (ModeName == "CW") { OnPropertyChanged(nameof(BrowserSquelchMax)); OnPropertyChanged(nameof(BrowserSquelchMin)); }
            else { OnPropertyChanged(nameof(BrowserSquelchMin)); OnPropertyChanged(nameof(BrowserSquelchMax)); }
            BrowserSquelch = ModeName == "RTTY" ? _rttyBrowserSql : ModeName == "CW" ? _cwBrowserSql : _pskBrowserSql;
        }
        finally { _applying = was; }
    }
    partial void OnModeNameChanged(string value) { ShowBrowserSquelch(); RttyInverted = false; HideIdleText(); }

    // ---- idle text: DominoEX's and THOR's secondary text ----
    // It arrives alongside what the station types; mixed into the received
    // text it would break that up, so it has a line of its own under it,
    // shown while it arrives and hidden after a while without any.

    private readonly IdleLine _idle = new();
    private DispatcherTimer? _idleTimer;
    /// <summary>How long the idle line stays after its last character.</summary>
    public static readonly TimeSpan IdleTextHold = TimeSpan.FromSeconds(30);

    [ObservableProperty] private string _idleText = "";
    [ObservableProperty] private bool _idleTextShown;
    [ObservableProperty] private string _idleTextLabel = "Idle text";

    private void ShowIdleText(string s)
    {
        _idle.Add(s, OnAir);
        IdleText = _idle.Text;
        IdleTextLabel = _idle.Ours ? "Your idle text" : "Idle text";
        IdleTextShown = IdleText.Trim().Length > 0;
        _idleTimer ??= new DispatcherTimer(IdleTextHold, DispatcherPriority.Background, (_, _) => HideIdleText());
        _idleTimer.Stop();
        _idleTimer.Start();
    }

    private void HideIdleText()
    {
        _idleTimer?.Stop();
        _idle.Clear();
        IdleText = "";
        IdleTextShown = false;
    }

    /// <summary>RTTY: the signal tuned in is upside down (the engine's
    /// rx.inverted): the scope says so, since it looks tuned either way.</summary>
    [ObservableProperty] private bool _rttyInverted;

    private void NoteBrowserSetting(string key, JsonNode? v)
    {
        if (key == "modem.VIEWER_psksquelch") _pskBrowserSql = v?.GetValue<double>() ?? -3.0;
        else if (key == "modem.VIEWER_rttysquelch") _rttyBrowserSql = v?.GetValue<double>() ?? -12.0;
        else if (key == "modem.VIEWER_cwsquelch") _cwBrowserSql = v?.GetValue<double>() ?? 12.0;
        else return;
        if (_browserSqlDebounce is null or { IsCancellationRequested: true }) ShowBrowserSquelch();   // not while the slider is being dragged
    }

    private async Task LoadBrowserSettings()
    {
        foreach (var key in new[] { "modem.VIEWER_psksquelch", "modem.VIEWER_rttysquelch", "modem.VIEWER_cwsquelch" })
        {
            var r = await Ask("settings.get", new JsonObject { ["key"] = key });
            if (r is { Ok: true }) Ui(() => NoteBrowserSetting(key, r.Json["value"]));
        }
    }

    private CancellationTokenSource? _browserSqlDebounce;
    partial void OnBrowserSquelchChanged(double value)
    {
        if (_applying || !HasBrowserSquelch) return;
        string key = BrowserSquelchKey;
        double v = Math.Round(value * 2) / 2;
        if (key.EndsWith("rttysquelch")) _rttyBrowserSql = v; else if (key.EndsWith("cwsquelch")) _cwBrowserSql = v; else _pskBrowserSql = v;
        // A slider sends a stream of values: send the last one only.
        _browserSqlDebounce?.Cancel();
        var cts = _browserSqlDebounce = new CancellationTokenSource();
        _ = Task.Delay(120, cts.Token).ContinueWith(_ => Ui(() =>
            {
                cts.Cancel();
                Send("settings.set", new JsonObject { ["key"] = key, ["value"] = v });
            }), TaskContinuationOptions.OnlyOnRanToCompletion);
    }

    private void OnChannelClear(JsonObject e)
    {
        int ch = e["channel"]?.GetValue<int>() ?? 0;
        var row = Channels.FirstOrDefault(r => r.Channel == ch);
        if (row != null) Channels.Remove(row);
    }

    // ---- signals named by SigID and RSID ----
    public ObservableCollection<SignalTag> Tags { get; } = [];
    [ObservableProperty] private SignalTag? _rsidPrompt;
    private DateTime _rsidUntil;

    private void OnSigid(JsonObject e)
    {
        var tag = new SignalTag("sigid", e["mode"]?.GetValue<string>() ?? "", e["label"]?.GetValue<string>() ?? "",
            e["audioHz"]?.GetValue<double>() ?? 0, e["rfHz"]?.GetValue<double>(), (int)(e["confidence"]?.GetValue<double>() ?? 0), DateTime.Now, IsIq);
        AddTag(tag);
        TryFollow();
    }

    /// <summary>A station's text from a decoder the engine runs on its own:
    /// source "sigid" (<c>rx.sigidText</c>) or "rsid" (<c>rx.rsidText</c>).</summary>
    private void OnStationText(JsonObject e, string source)
    {
        int station = e["station"]?.GetValue<int>() ?? 0;
        var text = e["text"]?.GetValue<string>() ?? "";
        if (station <= 0 || text.Length == 0) return;
        var mode = e["mode"]?.GetValue<string>() ?? "";
        var heard = new SignalTag(source, mode, mode, e["audioHz"]?.GetValue<double>() ?? 0, e["rfHz"]?.GetValue<double>(), source == "rsid" ? 100 : 0, DateTime.Now, IsIq);
        HeardList.Text(Tags, station, heard, text, WidthOf);
    }

    private void OnStationTextEnd(JsonObject e) => HeardList.End(Tags, e["station"]?.GetValue<int>() ?? 0);

    private double WidthOf(string mode) => Find(mode)?.BandwidthHz ?? 0;

    private void OnRsid(JsonObject e)
    {
        var mode = e["mode"]?.GetValue<string>() ?? "";
        var tag = new SignalTag("rsid", mode, mode, e["audioHz"]?.GetValue<double>() ?? 0, e["rfHz"]?.GetValue<double>(), 100, DateTime.Now, IsIq);
        AddTag(tag);
        bool eot = e["endOfTransmission"]?.GetValue<bool>() ?? false;
        string where = tag.HzText;
        LogEvent($"RSID heard: {mode} at {where}");
        // The engine changes nothing on an RSID: the switch, or the offer, is ours.
        bool keep = e["keepFrequency"]?.GetValue<bool>() ?? false;
        bool asked = e["switchRequested"]?.GetValue<bool>() == true && !eot;
        bool here = asked && Find(mode) != null
                    && SimpleDigi.Protocol.RsidRule.SwitchesAtOnce(tag.AudioHz, CarrierHz, _rsidNearHz, IsControl, OnAir || TxState != "rx");
        if (here)
        {
            // The station being worked changed mode: follow it.
            var m = Find(mode)!;
            bool other = !string.Equals(m.Name, ModeName, StringComparison.OrdinalIgnoreCase);
            if (other) Send("mode.set", new JsonObject { ["mode"] = m.Name });
            if (!keep) Send("rx.set", new JsonObject { ["carrierHz"] = Math.Clamp(Math.Round(tag.AudioHz), 0, 4000) });
            OperatorMoved();
            RsidPrompt = null;
            TextArrived?.Invoke($"\n[RxID: {mode} at {where}" + (other ? ", switched]" : "]") + "\n", TextKind.Gap);
            return;
        }
        TextArrived?.Invoke($"\n[RxID: {mode} at {where}" + (eot ? ", end of transmission]" : "]") + "\n", TextKind.Gap);
        if (asked)
        {
            RsidPrompt = tag;
            _rsidPromptKeeps = keep;
            _rsidUntil = DateTime.Now.AddSeconds(30);
            StartClock();
        }
    }
    private bool _rsidPromptKeeps;      // the offer on show changes the mode only

    private void AddTag(SignalTag tag) => HeardList.Add(Tags, tag, WidthOf);

    /// <summary>Tune to a named signal in its mode.</summary>
    [RelayCommand]
    public void GoToTag(SignalTag? tag)
    {
        if (tag == null) return;
        if (Find(tag.Mode) is { } m && !string.Equals(m.Name, ModeName, StringComparison.OrdinalIgnoreCase)) SetMode(m.Name);
        if (tag == RsidPrompt && _rsidPromptKeeps) { RsidPrompt = null; return; }   // "keep my frequency"
        if (IsIq && tag.RfHz is { } rf) TuneRf(rf);
        else TuneAudio(tag.AudioHz);
        if (tag == RsidPrompt) RsidPrompt = null;
    }

    [RelayCommand] private void DismissRsid() => RsidPrompt = null;
}
