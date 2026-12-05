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
        // The text sent stays in the box, greyed, until the transmission is over.
        bool onAir = TxState != "rx" || Ptt != "off";
        if (_sentOnAir && !onAir) ClearSent();
        _sentOnAir = onAir;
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
        ReleaseStale();
        var text = Tail;
        if (text.Length == 0) return;
        OperatorTookOver();
        Transmit(text);
    }

    // ---- the text sent, kept in the box ----------------------------------------
    // As in fldigi: what is typed stays in the box for the whole transmission.
    // Its first _committed characters have gone to the transmitter and can no
    // longer be edited; of those, the ones already on the air are greyed
    // (TxSentChars). Backspacing over them sends backspaces. The box loses
    // them when the transmission ends.
    private readonly SimpleDigi.Macros.SentProgress _sent = new();
    private bool _sentOnAir;
    private int _committed;
    private bool _boxOurs;                  // the box is being rewritten here, not typed in
    private DateTime _startAsked;           // a transmission was asked for: it may not be on the air yet
    /// <summary>Characters at the start of the box that have been sent: drawn greyed.</summary>
    [ObservableProperty] private int _txSentChars;
    /// <summary>Characters at the start of the box that have gone to the transmitter.</summary>
    public int TxCommittedChars => _committed;

    /// <summary>What of the box has not gone to the transmitter yet.</summary>
    private string Tail => TxInput[Math.Min(_committed, TxInput.Length)..];
    private bool Engaged => _sentOnAir || TxState != "rx" || DateTime.UtcNow - _startAsked < TimeSpan.FromSeconds(5);

    private void SetBox(string text)
    {
        _boxOurs = true;
        try { TxInput = text; } finally { _boxOurs = false; }
        TxInputTaken?.Invoke();
    }
    /// <summary>The next n characters of the box have gone to the transmitter.</summary>
    private void CommitTail(int n)
    {
        if (n <= 0) return;
        _sent.Queue(TxInput.Substring(_committed, n));
        _committed += n;
        TxSentChars = _sent.Done;
    }
    /// <summary>Text sent from elsewhere (a macro): it goes into the box after
    /// what was sent before it, ahead of what is still being typed.</summary>
    private void NoteQueued(string text)
    {
        if (text.Length == 0) return;
        int at = Math.Min(_committed, TxInput.Length);
        if (TxState == "rx") _startAsked = DateTime.UtcNow;   // a macro's text, ahead of its tx.start
        _sent.Queue(text);
        _committed = at + text.Length;
        SetBox(TxInput.Insert(at, text));
        TxSentChars = _sent.Done;
    }
    private void NoteEchoed(string text) { if (_sent.Waiting.Length > 0 && _sent.Echo(text)) TxSentChars = _sent.Done; }
    /// <summary>The transmission is over: what was sent leaves the box.</summary>
    private void ClearSent()
    {
        var rest = Tail;
        Uncommit();
        if (rest != TxInput) SetBox(rest);
    }
    /// <summary>Text marked as sent by a transmission that never came on the air is the operator's again.</summary>
    private void ReleaseStale() { if (_committed > 0 && !Engaged) Uncommit(); }
    /// <summary>Nothing of the box is with the transmitter (it refused): the text stays, to be sent again.</summary>
    private void Uncommit() { _committed = 0; _sent.Clear(); TxSentChars = 0; }

    // ---- typing while transmitting --------------------------------------------
    // As in fldigi: what is in the box goes out when transmit starts (TX,
    // Ctrl+T, or a macro with <TX>), and while this window transmits each
    // word typed follows as soon as it is finished. The word being typed
    // stays in the box and can still be corrected. RX (Ctrl+R) sends what is
    // left and returns to receive.

    /// <summary>This window's transmission is on: typed words go out.</summary>
    public bool IsLive => IsHolder && TxState is "tx" or "starting";

    /// <summary>The box was rewritten here (text put in, sent text taken out): the caret goes to the end.</summary>
    public event Action? TxInputTaken;

    partial void OnTxInputChanged(string? oldValue, string newValue)
    {
        _typingPause?.Cancel();
        if (!_boxOurs && _committed > 0)
        {
            var before = oldValue ?? "";
            var (kind, n) = SimpleDigi.Macros.LiveText.Edit(before, newValue, _committed);
            if (kind != SimpleDigi.Macros.LiveText.EditKind.Free)
            {
                if (!Engaged) Uncommit();                 // nothing is being sent: the text is the operator's again
                else if (kind == SimpleDigi.Macros.LiveText.EditKind.Backspace && IsLive)
                {
                    // Over text already sent: the correction goes out as backspaces.
                    _committed -= n;
                    _sent.Unqueue(n);
                    TxSentChars = _sent.Done;
                    InOrder("tx.send", new JsonObject { ["text"] = new string('\b', n) });
                }
                else
                {
                    // What is with the transmitter cannot be changed: put it back.
                    Avalonia.Threading.Dispatcher.UIThread.Post(() => SetBox(before));
                    return;
                }
            }
        }
        // Not from inside the box's own change: it would not see the new text.
        if (!IsLive || Tail.Length == 0) return;
        Avalonia.Threading.Dispatcher.UIThread.Post(SendFinishedWords);
        // A word left unfinished for a second and a half goes out as it is.
        var cts = _typingPause = new CancellationTokenSource();
        _ = Task.Delay(LivePauseMs, cts.Token).ContinueWith(_ => Ui(() =>
        {
            if (cts.IsCancellationRequested || !IsLive || Tail.Length == 0) return;
            var rest = Tail;
            CommitTail(rest.Length);
            InOrder("tx.send", new JsonObject { ["text"] = rest });
        }), TaskContinuationOptions.OnlyOnRanToCompletion);
    }
    public const int LivePauseMs = 1500;
    private CancellationTokenSource? _typingPause;

    private void SendFinishedWords()
    {
        if (!IsLive) return;
        var (send, _) = SimpleDigi.Macros.LiveText.Split(Tail);
        if (send.Length == 0) return;
        CommitTail(send.Length);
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
        ReleaseStale();
        Transmit(Tail, stopWhenEmpty: false);
    }

    /// <summary>RX, Ctrl+R: send what is left in the box and what is queued,
    /// then return to receive.</summary>
    [RelayCommand]
    private void ReturnToRx()
    {
        OperatorTookOver();
        if (IsLive && Tail.Length > 0)
        {
            var rest = Tail;
            CommitTail(rest.Length);
            InOrder("tx.send", new JsonObject { ["text"] = rest });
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
        if (start) _startAsked = DateTime.UtcNow;
        CommitTail(text.Length);
        _ = Task.Run(async () =>
        {
            try
            {
                if (text.Length > 0)
                {
                    var r = await c.SendAsync("tx.send", new JsonObject { ["text"] = text });
                    if (!r.Ok) { Ui(() => { if (start) Uncommit(); Notify($"Not sent: {r.Message ?? r.Error}", error: true); }); return; }
                }
                if (!start) return;
                Ui(() => TxIsSending = true);
                var s = await c.SendAsync("tx.start", new JsonObject { ["stopWhenEmpty"] = stopWhenEmpty });
                if (!s.Ok) Ui(() => { TxIsSending = false; Uncommit(); Notify($"Transmit refused: {s.Message ?? s.Error}", error: true); });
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
