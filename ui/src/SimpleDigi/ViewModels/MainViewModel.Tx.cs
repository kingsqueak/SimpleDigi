using System.Collections.ObjectModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Protocol;

namespace SimpleDigi.ViewModels;

/// <summary>
/// Transmit. The engine starts locked; this window opens the lock only when the
/// operator presses Unlock, and nothing here keys the radio without a press of
/// Send, a macro or Tune. Abort is never disabled: the engine obeys it from any
/// client in any state (PROTOCOL.md, "Transmit").
/// </summary>
public sealed partial class MainViewModel
{
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(CanUnlock), nameof(CanSend), nameof(LockText))] private bool _hasTxCapability;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(IsHolder), nameof(CanSend), nameof(LockText), nameof(CanUnlock), nameof(TxLine))] private bool _txLocked = true;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(IsHolder), nameof(CanSend), nameof(LockText), nameof(CanUnlock), nameof(TxLine))] private long? _txHolder;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(OnAir), nameof(TxLine), nameof(CanTune), nameof(IsLive))] private string _txState = "rx";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(OnAir), nameof(PttLost), nameof(TxLine))] private string _ptt = "off";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private long _txQueued;
    [ObservableProperty] private double _txLevelDb = -6;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private string _txReason = "";
    /// <summary>The RF frequency the transmission goes out on, and the dial it moves the radio to (IQ sources).</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private double? _txRfHz;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private double? _txVfoHz;
    [ObservableProperty] private string _txInput = "";
    /// <summary>Set while this window has asked for a transmission that has not ended.</summary>
    [ObservableProperty] private bool _txIsSending;

    public ObservableCollection<MacroButton> Macros { get; } = [];

    public bool IsHolder => !TxLocked && TxHolder != null && TxHolder == ClientId;
    public bool CanUnlock => HasTxCapability && IsControl;
    public bool CanSend => IsHolder;
    public bool CanTune => IsHolder;
    public string LockText => IsHolder ? "Lock" : !TxLocked ? "Held elsewhere" : "Unlock TX";

    /// <summary>On the air, or not known to be off: what the PTT lamp shows.
    /// An unknown <c>ptt</c> word counts as keyed.</summary>
    public bool OnAir => TxState != "rx" || Ptt != "off";
    public bool PttLost => Ptt == "lost";

    public string TxLine
    {
        get
        {
            if (PttLost) return "RADIO STATE UNKNOWN: the connection to the radio was lost while keyed. Check the radio.";
            if (TxLocked) return TxReason.Length > 0 ? $"Locked · last transmission ended: {TxReason}" : "Locked";
            var who = IsHolder ? "this window holds transmit" : $"client {TxHolder} holds transmit";
            var state = TxState switch
            {
                "rx" => Ptt == "off" ? "receiving" : $"receiving, radio {Ptt.Replace('_', ' ')}",
                "starting" => "starting",
                "tx" => $"TRANSMITTING (ptt {Ptt.Replace('_', ' ')})",
                "tune" => "TUNE CARRIER",
                "stopping" => "finishing",
                _ => TxState,
            };
            var q = TxQueued > 0 ? $" · {TxQueued} bytes queued" : "";
            var on = TxState != "rx" && TxRfHz is { } rf ? $" on {SimpleDigi.Protocol.Rf.Mhz(rf)} MHz" : "";
            if (TxState == "starting" && TxVfoHz is { } vfo) on += $", dial to {SimpleDigi.Protocol.Rf.Mhz(vfo)}";
            var why = TxState == "rx" && TxReason is "vfo" or "tx_filter" ? $" · last start refused: {TxReason switch
            {
                "vfo" => "the radio did not take the dial it needed",
                _ => "the signal would fall outside the radio's filter",
            }}" : "";
            return $"{state}{on}{q} · {who}{why}";
        }
    }

    partial void OnClientIdChanged(long? value)
    {
        OnPropertyChanged(nameof(IsHolder));
        OnPropertyChanged(nameof(CanSend));
        OnPropertyChanged(nameof(CanTune));
        OnPropertyChanged(nameof(LockText));
    }

    partial void OnRoleChanged(string value)
    {
        OnPropertyChanged(nameof(CanUnlock));
        OnPropertyChanged(nameof(CanRecord));
        OnPropertyChanged(nameof(CanTxWav));
    }

    private void ApplyTx(JsonObject e)
    {
        if (e["locked"] is { } l) TxLocked = l.GetValue<bool>();
        TxHolder = e["holder"]?.GetValue<long>();
        if (e["state"] is { } s) TxState = s.GetValue<string>();
        if (e["ptt"] is { } p) Ptt = p.GetValue<string>();
        if (e["queued"] is { } q) TxQueued = q.GetValue<long>();
        if (e["levelDb"] is { } lv) TxLevelDb = lv.GetValue<double>();
        TxReason = e["reason"]?.GetValue<string>() ?? "";
        TxRfHz = e["rfHz"]?.GetValue<double>();
        TxVfoHz = e["vfoHz"]?.GetValue<double>();
        if (TxState == "rx" && Ptt == "off") TxIsSending = false;
        LogTx(TxState, Ptt, TxReason, TxRfHz);
        OnPropertyChanged(nameof(CanTune));
        NoteTxForMacros(e);
    }

    [RelayCommand]
    private void ToggleLock()
    {
        OperatorTookOver();
        if (IsHolder) Send("tx.lock");
        else if (TxLocked) Send("tx.unlock");
    }

    /// <summary>Queue the text box and start, or add to a transmission already
    /// running. The engine ends the transmission when the queue is empty.</summary>
    [RelayCommand]
    private void SendInput()
    {
        var text = TxInput;
        if (text.Length == 0) return;
        OperatorTookOver();
        if (Transmit(text)) TxInput = "";
    }

    // ---- typing while transmitting --------------------------------------------
    // As in fldigi: what is in the box goes out when transmit starts (TX,
    // Ctrl+T, or a macro with <TX>), and while this window transmits each
    // word typed follows as soon as it is finished. The word being typed
    // stays in the box and can still be corrected. RX (Ctrl+R) sends what is
    // left and returns to receive.

    /// <summary>This window's transmission is on: typed words go out.</summary>
    public bool IsLive => IsHolder && TxState is "tx" or "starting";

    /// <summary>The box lost its start to the transmitter: the caret goes to the end.</summary>
    public event Action? TxInputTaken;

    partial void OnTxInputChanged(string value)
    {
        // Not from inside the box's own change: it would not see the new text.
        _typingPause?.Cancel();
        if (!IsLive || value.Length == 0) return;
        Avalonia.Threading.Dispatcher.UIThread.Post(SendFinishedWords);
        // A word left unfinished for a second and a half goes out as it is.
        var cts = _typingPause = new CancellationTokenSource();
        _ = Task.Delay(LivePauseMs, cts.Token).ContinueWith(_ => Ui(() =>
        {
            if (cts.IsCancellationRequested || !IsLive || TxInput.Length == 0) return;
            var rest = TxInput;
            TxInput = "";
            InOrder("tx.send", new JsonObject { ["text"] = rest });
        }), TaskContinuationOptions.OnlyOnRanToCompletion);
    }
    public const int LivePauseMs = 1500;
    private CancellationTokenSource? _typingPause;

    private void SendFinishedWords()
    {
        if (!IsLive) return;
        var (send, keep) = SimpleDigi.Macros.LiveText.Split(TxInput);
        if (send.Length == 0) return;
        TxInput = keep;
        TxInputTaken?.Invoke();
        InOrder("tx.send", new JsonObject { ["text"] = send });
    }

    // Transmit commands one after another: text must not overtake text.
    private Task _txOrder = Task.CompletedTask;
    private void InOrder(string cmd, JsonObject fields)
    {
        var c = _conn;
        if (c == null) return;
        _txOrder = _txOrder.ContinueWith(async _ =>
        {
            try
            {
                var r = await c.SendAsync(cmd, fields);
                if (!r.Ok) Ui(() => Notify($"{cmd}: {r.Message ?? r.Error}", error: true));
            }
            catch (ReplyLostException e) { Ui(() => Notify("Transmit: " + e.Message, error: true)); }
        }, TaskScheduler.Default).Unwrap();
    }

    /// <summary>TX, Ctrl+T: start transmitting what is in the box and stay on
    /// the air for what is typed next.</summary>
    [RelayCommand]
    private void StartTx()
    {
        OperatorTookOver();
        if (IsLive) { SendFinishedWords(); return; }
        if (IsHolder && TxState != "rx") return;     // tuning, or finishing: not now
        var text = TxInput;
        if (Transmit(text, stopWhenEmpty: false)) TxInput = "";
    }

    /// <summary>RX, Ctrl+R: send what is left in the box and what is queued,
    /// then return to receive.</summary>
    [RelayCommand]
    private void ReturnToRx()
    {
        OperatorTookOver();
        if (IsLive && TxInput.Length > 0)
        {
            InOrder("tx.send", new JsonObject { ["text"] = TxInput });
            TxInput = "";
        }
        InOrder("tx.stop", new JsonObject { ["afterQueue"] = true });
    }

    private bool Transmit(string text, bool stopWhenEmpty = true)
    {
        if (!IsHolder)
        {
            Notify(TxLocked ? "Transmit is locked: press Unlock TX first" : "Another window holds transmit", error: true);
            return false;
        }
        var c = _conn;
        if (c == null) return false;
        bool start = TxState == "rx";
        _ = Task.Run(async () =>
        {
            try
            {
                if (text.Length > 0)
                {
                    var r = await c.SendAsync("tx.send", new JsonObject { ["text"] = text });
                    if (!r.Ok) { Ui(() => Notify($"Not sent: {r.Message ?? r.Error}", error: true)); return; }
                }
                if (!start) return;
                Ui(() => TxIsSending = true);
                var s = await c.SendAsync("tx.start", new JsonObject { ["stopWhenEmpty"] = stopWhenEmpty });
                if (!s.Ok) Ui(() => { TxIsSending = false; Notify($"Transmit refused: {s.Message ?? s.Error}", error: true); });
            }
            catch (ReplyLostException e) { Ui(() => Notify("Transmit: " + e.Message, error: true)); }
        });
        return true;
    }

    /// <summary>Back to receive after the queued text is sent.</summary>
    [RelayCommand] private void StopAfterQueue() => ReturnToRx();

    /// <summary>Stop now, cleanly: the modem sends its ending, queued text is dropped.</summary>
    [RelayCommand] private void StopNow() { OperatorTookOver(); Send("tx.stop", new JsonObject { ["afterQueue"] = false }); }

    /// <summary>Unkey at once and empty the queue. Never refused, by any role.</summary>
    [RelayCommand]
    private void Abort()
    {
        OperatorTookOver();
        var c = _conn;
        if (c == null) return;
        c.Post("tx.abort");
    }

    [RelayCommand]
    private void ToggleTune()
    {
        OperatorTookOver();
        if (TxState == "tune") Send("tx.tune", new JsonObject { ["on"] = false });
        else if (IsHolder && TxState == "rx") Send("tx.tune", new JsonObject { ["on"] = true });
    }

    private CancellationTokenSource? _levelDebounce;
    partial void OnTxLevelDbChanged(double value)
    {
        if (_applying || !IsHolder) return;
        _levelDebounce?.Cancel();
        var cts = _levelDebounce = new CancellationTokenSource();
        _ = Task.Delay(150, cts.Token).ContinueWith(_ => Ui(() => Send("tx.set", new JsonObject { ["levelDb"] = Math.Round(value, 1) })),
            TaskContinuationOptions.OnlyOnRanToCompletion);
    }

    public void SaveMacros() => _settings.Save();
}
