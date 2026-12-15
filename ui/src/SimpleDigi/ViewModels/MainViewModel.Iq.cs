using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Protocol;

namespace SimpleDigi.ViewModels;

/// <summary>
/// Wideband IQ (PROTOCOL.md "Wideband IQ input"): with a TCI source of kind
/// "iq" the engine takes a 9 kHz window out of the radio's IQ stream (moving it
/// never retunes the radio; it goes as far as the stream reaches), the
/// decoder is tuned by its RF frequency, and the waterfall shows the window
/// (stream 1) with an MHz scale. The radio's dial (VFO) and the window's
/// centre are two different things: a transmission moves the dial so that the
/// signal goes out on the decoder's frequency, and the centre stays put.
///
/// The waterfall control draws in "view" frequencies: audio Hz with an audio
/// source, Hz from the window's centre with an IQ source. The Wf* properties
/// are what it is bound to; <see cref="RefreshWaterfall"/> keeps them current.
/// </summary>
public sealed partial class MainViewModel
{
    /// <summary>The source is a TCI server's IQ stream.</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(IsAudioView))] private bool _isIq;
    public bool IsAudioView => !IsIq;
    /// <summary>The window's centre, when known.</summary>
    [ObservableProperty] private double? _centerRfHz;
    /// <summary>How far the centre may go: as far as the radio's IQ stream reaches (0: not known).</summary>
    [ObservableProperty] private double _centerMinHz;
    [ObservableProperty] private double _centerMaxHz;
    [ObservableProperty] private string _centerText = "";
    /// <summary>iq.swap: I and Q are exchanged (a mirrored stream).</summary>
    [ObservableProperty] private bool _iqSwap;
    /// <summary>engine.iqBlanker: the noise blanker on the IQ stream.</summary>
    [ObservableProperty] private bool _iqBlanker;
    /// <summary>The decoder's RF frequency (from the rx event).</summary>
    [ObservableProperty] private double? _rxRfHz;
    [ObservableProperty] private string _rxRfText = "";
    /// <summary>Connect to TCI for its IQ rather than its audio (the UI's choice, kept in ui.json).</summary>
    [ObservableProperty] private bool _tciIq;
    // Connected to a radio program already: the box works at once. Ticked and
    // left for a Connect that never came, the radio's audio stayed in use.
    partial void OnTciIqChanged(bool value)
    {
        if (AudioSource == "tci" && value != IsIq) ConnectTci();
    }
    private double? _trackedRfHz;

    // What the waterfall is bound to.
    [ObservableProperty] private double _wfCarrierHz = 1000;
    [ObservableProperty] private double? _wfTrackedHz;
    [ObservableProperty] private double? _wfTxHz;          // the held transmit frequency (HOLD TX); null: not held
    [ObservableProperty] private double _wfLoHz;
    [ObservableProperty] private double _wfHiHz = 3000;
    [ObservableProperty] private double _wfCenterRfHz;
    [ObservableProperty] private double? _wfDialHz;
    // The part of the window the waterfall shows, Hz from the centre (the UI's own).
    [ObservableProperty] private double _iqViewLoHz = -4500;
    [ObservableProperty] private double _iqViewHiHz = 4500;

    partial void OnViewLoHzChanged(double value) => RefreshWaterfall();
    partial void OnViewHiHzChanged(double value) => RefreshWaterfall();
    partial void OnIqViewLoHzChanged(double value) => RefreshWaterfall();
    partial void OnIqViewHiHzChanged(double value) => RefreshWaterfall();

    private void RefreshWaterfall()
    {
        double c = CenterRfHz ?? 0;
        bool iq = IsIq && c > 0;
        WfCenterRfHz = iq ? c : 0;
        WfLoHz = IsIq ? IqViewLoHz : ViewLoHz;
        WfHiHz = IsIq ? IqViewHiHz : ViewHiHz;
        WfCarrierHz = iq && RxRfHz is { } rf ? rf - c : IsIq ? 0 : CarrierHz;
        WfTrackedHz = iq ? (_trackedRfHz is { } t ? t - c : null) : IsIq ? null : TrackedHz;
        WfTxHz = !TxHold ? null : iq ? (_txHoldRfHz is { } h ? h - c : null) : IsIq ? null : _txHoldHz;
        WfDialHz = iq && RigConnected && RigFrequencyHz > 0 ? RigFrequencyHz - c : null;
        CentreAtStart();
    }

    // Once, when the program has started and the radio's dial and the window
    // are both known: the window is put on the dial, the decoder on the dial,
    // and the whole window shown. So every start looks the same, with the
    // dial and the tuning mark in the middle, wherever they were left.
    // In two steps: the decoder is tuned only when the window has arrived on
    // the dial. Tuned before that, it is placed in the old window and ends up
    // at the edge of the new one.
    private int _centreStep;                // 0: not begun, 1: the window is on its way, 2: done
    private double _centreDial;
    private void CentreAtStart()
    {
        if (_centreStep == 2 || !IsIq || !IsControl || CenterRfHz is not > 0 || !RigConnected || RigFrequencyHz <= 0) return;
        if (TxState != "rx") { _centreStep = 2; return; }   // on the air (another window): nothing is moved
        if (_centreStep == 0)
        {
            _centreStep = 1;
            _centreDial = Math.Round(CenterMaxHz > CenterMinHz ? Math.Clamp(RigFrequencyHz, CenterMinHz, CenterMaxHz) : RigFrequencyHz);
            IqViewLoHz = -4500;
            IqViewHiHz = 4500;
            if (Math.Abs(CenterRfHz.Value - _centreDial) >= 1) { Send("rig.set", new JsonObject { ["centerRfHz"] = _centreDial }); return; }
        }
        if (Math.Abs(CenterRfHz.Value - _centreDial) >= 1) return;   // not there yet
        _centreStep = 2;
        if (RxRfHz is not { } rf || Math.Abs(rf - _centreDial) >= 1) Send("rx.set", new JsonObject { ["rfHz"] = _centreDial });
    }

    /// <summary>The audio event's IQ fields.</summary>
    private void ApplyIqAudio(JsonObject e)
    {
        bool iq = AudioSource == "tci" && e["kind"]?.GetValue<string>() == "iq";
        if (iq != IsIq) { IsIq = iq; SpectrumCleared?.Invoke(); }
        CenterRfHz = iq ? e["centerRfHz"]?.GetValue<double>() : null;
        CenterText = CenterRfHz is { } c ? Rf.Mhz(c) : "";
        CenterMinHz = iq ? e["centerMinHz"]?.GetValue<double>() ?? 0 : 0;
        CenterMaxHz = iq ? e["centerMaxHz"]?.GetValue<double>() ?? 0 : 0;
        if (e["iqSwap"] is { } s) IqSwap = s.GetValue<bool>();
        else if (!iq) IqSwap = false;
        RefreshWaterfall();
    }

    /// <summary>The rx event's RF frequency (IQ sources: the decoder's place in the window).</summary>
    private void ApplyIqRx(JsonObject e)
    {
        if (e["rfHz"] is { } r) RxRfHz = r.GetValue<double>();
        else if (e["carrierHz"] != null) RxRfHz = null;
        RxRfText = RxRfHz is { } f ? Rf.Mhz(f) : "";
        RefreshWaterfall();
    }

    private void ApplyIqFrequency(JsonObject e)
    {
        _trackedRfHz = e["rfHz"]?.GetValue<double>();
        RefreshWaterfall();
    }

    partial void OnIqSwapChanged(bool value)
    {
        if (_applying || !IsIq) return;
        Send("audio.set", new JsonObject { ["iqSwap"] = value });
    }

    partial void OnIqBlankerChanged(bool value)
    {
        if (_applying) return;
        Send("settings.set", new JsonObject { ["key"] = "engine.iqBlanker", ["value"] = value });
    }

    /// <summary>The noise blanker's setting, read after each snapshot.</summary>
    private async Task ReadIqBlanker(EngineConnection c)
    {
        try
        {
            var r = await c.SendAsync("settings.get", new JsonObject { ["key"] = "engine.iqBlanker" });
            if (!r.Ok) return;
            bool on = r.Json["value"]?.GetValue<bool>() ?? false;
            Ui(() =>
            {
                _applying = true;
                try { IqBlanker = on; }
                finally { _applying = false; }
            });
        }
        catch (ReplyLostException) { }
    }

    /// <summary>A click or the wheel on the waterfall, in view frequencies.
    /// snap: the decoder looks near there for a signal and moves onto it
    /// (PSK; a click without Shift).</summary>
    public void TuneView(double viewHz, bool snap)
    {
        if (!IsIq) { TuneTo(viewHz, snap); return; }
        if (CenterRfHz is not { } c) { Notify("The window's centre is not known yet", error: true); return; }
        TuneRf(c + viewHz, snap);
    }

    /// <summary>Tune the decoder to an RF frequency inside the window.</summary>
    public void TuneRf(double rfHz, bool snap = false)
    {
        OperatorMoved();
        var f = new JsonObject { ["rfHz"] = Math.Round(rfHz, 1) };
        if (snap) f["snap"] = true;
        Send("rx.set", f);
    }

    /// <summary>An audio frequency of the decoder's channel (the signal
    /// browser, a tag without an RF frequency): with an IQ source it is
    /// turned into RF by the channel's dial (the decoder's RF less its carrier).</summary>
    public void TuneAudio(double audioHz)
    {
        if (IsIq && RxRfHz is { } rf) TuneRf(rf - CarrierHz + audioHz);
        else TuneTo(audioHz);
    }

    /// <summary>Move the window's centre inside the radio's IQ stream (no
    /// command to the radio). The engine refuses while transmitting.</summary>
    public void SetCenter(double rfHz)
    {
        if (!IsIq) return;
        if (CenterMaxHz > CenterMinHz && (rfHz < CenterMinHz || rfHz > CenterMaxHz))
        {
            rfHz = Math.Clamp(rfHz, CenterMinHz, CenterMaxHz);
            Notify($"The window goes from {Rf.Mhz(CenterMinHz)} to {Rf.Mhz(CenterMaxHz)} MHz, as far as the radio's IQ stream reaches: tune the radio to go further");
            CenterText = Rf.Mhz(rfHz);
        }
        Send("rig.set", new JsonObject { ["centerRfHz"] = Math.Round(rfHz) });
    }

    [RelayCommand]
    private void CommitCenter()
    {
        if (Rf.TryParse(CenterText, out var hz)) SetCenter(hz);
        else { Notify("Centre: a frequency in MHz (14.074) or Hz", error: true); CenterText = CenterRfHz is { } c ? Rf.Mhz(c) : ""; }
    }

    [RelayCommand]
    private void CommitRxRf()
    {
        if (Rf.TryParse(RxRfText, out var hz)) TuneRf(hz);
        else { Notify("Frequency: MHz (14.0715) or Hz", error: true); RxRfText = RxRfHz is { } f ? Rf.Mhz(f) : ""; }
    }

    /// <summary>The "Zoom" chip: 2 kHz, then 1 kHz, then 500 Hz around the
    /// decoder's frequency (in view frequencies), then 2 kHz again.</summary>
    public void ZoomAroundCarrier()
    {
        double width = ZoomSteps.Next((IsIq ? IqViewHiHz - IqViewLoHz : ViewHiHz - ViewLoHz));
        if (IsIq)
        {
            double lo = Math.Clamp(WfCarrierHz - width / 2, -4500, 4500 - width);
            IqViewLoHz = lo;
            IqViewHiHz = lo + width;
        }
        else
        {
            double lo = Math.Clamp(CarrierHz - width / 2, 0, 4000 - width);
            ViewLoHz = lo;
            ViewHiHz = lo + width;
        }
    }

    [RelayCommand]
    private void SetIqSpan(string span)
    {
        double half = span == "window" ? 4500 : 2000;
        double mid = span == "window" ? 0 : Math.Clamp(WfCarrierHz, -4500 + half, 4500 - half);
        IqViewLoHz = mid - half;
        IqViewHiHz = mid + half;
    }

    /// <summary>The waterfall draws one kind of row: the window's with an IQ source, the audio's otherwise.</summary>
    private bool WantsRow(SpectrumRow s) => s.IsWideband == IsIq;
}
