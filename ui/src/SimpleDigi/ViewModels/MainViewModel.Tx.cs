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
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(OnAir), nameof(TxLine), nameof(CanTune))] private string _txState = "rx";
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

    private bool Transmit(string text)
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
                var r = await c.SendAsync("tx.send", new JsonObject { ["text"] = text });
                if (!r.Ok) { Ui(() => Notify($"Not sent: {r.Message ?? r.Error}", error: true)); return; }
                if (!start) return;
                Ui(() => TxIsSending = true);
                var s = await c.SendAsync("tx.start", new JsonObject { ["stopWhenEmpty"] = true });
                if (!s.Ok) Ui(() => { TxIsSending = false; Notify($"Transmit refused: {s.Message ?? s.Error}", error: true); });
            }
            catch (ReplyLostException e) { Ui(() => Notify("Transmit: " + e.Message, error: true)); }
        });
        return true;
    }

    /// <summary>Back to receive after the queued text is sent.</summary>
    [RelayCommand] private void StopAfterQueue() { OperatorTookOver(); Send("tx.stop", new JsonObject { ["afterQueue"] = true }); }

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
