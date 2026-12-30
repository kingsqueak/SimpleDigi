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
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(OnAir), nameof(TxLine), nameof(CanTune), nameof(IsLive), nameof(CanQsy), nameof(QsyToolTip))] private string _txState = "rx";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(OnAir), nameof(PttLost), nameof(TxLine), nameof(CanQsy), nameof(QsyToolTip))] private string _ptt = "off";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private long _txQueued;
    /// <summary>The picture waiting to be sent ("160 × 120 grey"); empty: none.</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private string _txPicture = "";
    [ObservableProperty] private double _txLevelDb = -6;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private string _txReason = "";
    /// <summary>The RF frequency the transmission goes out on, and the dial it moves the radio to (IQ sources).</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private double? _txRfHz;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private double? _txVfoHz;
    [ObservableProperty] private string _txInput = "";
    /// <summary>Set while this window has asked for a transmission that has not ended.</summary>
    [ObservableProperty] private bool _txIsSending;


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
            if (!Connected) return "Not connected to the engine. It unkeys the radio and locks transmit by itself when this window's connection ends.";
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
            if (TxPicture.Length > 0) q += $" · picture {TxPicture} waiting";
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
        if (e.ContainsKey("picture"))
            TxPicture = e["picture"] is JsonObject pic
                ? $"{pic["width"]} × {pic["height"]}{(pic["grey"]?.GetValue<bool>() == true ? " grey" : "")}"
                : "";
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

    /// <summary>The connection whose events are applied; null between connections.</summary>
    private EngineConnection? _eventsFrom;

    /// <summary>The connection to the engine has gone. What the engine was doing
    /// is not known from here, and it does not matter for long: when the holder's
    /// connection ends the engine aborts, empties the queue and locks
    /// (PROTOCOL.md, client_gone). So the window shows it so: locked, receiving;
    /// the line above says not connected. A macro's timer or wait stops.</summary>
    private void ConnectionLostTx()
    {
        TxIsSending = false;
        bool wasHolder = IsHolder;
        TxLocked = true;
        TxHolder = null;
        TxState = "rx";
        Ptt = "off";
        TxQueued = 0;
        if (wasHolder || _committed > 0) DropSentKeepRest();
        _sentOnAir = false;
        _runner?.ConnectionLost();
    }

    [RelayCommand]
    private void ToggleLock()
    {
        OperatorTookOver();
        WithdrawWaiting();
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
    /// <summary>A <c>tx.send</c> of this text was refused: it is the operator's
    /// again, when it is still the last text handed over and none of it has gone
    /// out (the usual case: the transmission ended or is ending). Otherwise it
    /// stays as it is, and leaves the box with the rest when the transmission ends.</summary>
    private void TakeBack(string text)
    {
        int n = text.Length;
        if (n == 0 || n > _committed || n > _sent.Waiting.Length) return;
        if (!_sent.Waiting.EndsWith(text, StringComparison.Ordinal)) return;
        _committed -= n;
        _sent.Unqueue(n);
        TxSentChars = _sent.Done;
    }
    /// <summary>The connection to the engine is gone, and with it what was
    /// queued (the engine empties the queue when its holder goes): what went out
    /// leaves the box, the rest is the operator's again.</summary>
    private void DropSentKeepRest()
    {
        int done = Math.Min(_sent.Done, Math.Min(_committed, TxInput.Length));
        Uncommit();
        if (done > 0) SetBox(TxInput[done..]);
    }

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
                    InOrder("tx.send", new JsonObject { ["text"] = new string('\b', n) }, takeBack: false);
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

    // ---- one chain for every transmit command -------------------------------
    // tx.send, tx.start and tx.stop from this window and from its macros go out
    // one after another, each when the one before has its reply: text never
    // overtakes text, and a tx.stop never reaches the engine ahead of the
    // tx.start it is meant to end (the engine answers tx.start when the
    // transmission has begun). A start and the text it sends are one step, so
    // nothing comes between them. Only tx.abort and Stop go at once.
    private readonly object _txGate = new();
    private Task _txOrder = Task.CompletedTask;

    // Abort, Stop and Lock go at once, ahead of the chain. A start or text
    // still waiting in it when one of them is pressed must not go out after
    // it and key the radio: each press of those counts up, and a step asked
    // for before that is dropped.
    private int _txEpoch;
    private int TxEpoch => Volatile.Read(ref _txEpoch);
    private void WithdrawWaiting() => Interlocked.Increment(ref _txEpoch);

    /// <summary>A transmit command from a macro, in the chain; dropped (not
    /// sent, a refusal) when Abort, Stop or Lock was pressed after it was asked for.</summary>
    private Task<Reply> TxInOrder(EngineConnection c, string cmd, JsonObject? fields)
    {
        int epoch = TxEpoch;
        bool keys = cmd is "tx.send" or "tx.start" || (cmd == "tx.tune" && fields?["on"]?.GetValue<bool>() == true);
        return InTxOrder(async () => keys && TxEpoch != epoch ? Withdrawn() : await c.SendAsync(cmd, fields));
    }
    private static Reply Withdrawn() =>
        new() { Json = new JsonObject { ["ok"] = false, ["error"] = "withdrawn", ["message"] = "not sent: Abort, Stop or Lock was pressed first" } };

    /// <summary>Runs step after every transmit step asked for before it.</summary>
    private Task<T> InTxOrder<T>(Func<Task<T>> step)
    {
        lock (_txGate)
        {
            var t = _txOrder.ContinueWith(_ => step(), TaskScheduler.Default).Unwrap();
            _txOrder = t.ContinueWith(_ => { }, TaskScheduler.Default);   // a failed step does not stop the chain
            return t;
        }
    }

    /// <summary>One transmit command in the chain. A refused tx.send gives its
    /// text back to the operator (<see cref="TakeBack"/>).</summary>
    private void InOrder(string cmd, JsonObject fields, bool takeBack = true)
    {
        var c = _conn;
        if (c == null) { Notify("Not connected to the engine", error: true); return; }
        _ = InTxOrder(async () =>
        {
            try
            {
                var r = await c.SendAsync(cmd, fields);
                if (!r.Ok) Ui(() =>
                {
                    if (cmd == "tx.send" && takeBack && fields["text"]?.GetValue<string>() is { } t) TakeBack(t);
                    Notify($"{cmd}: {r.Message ?? r.Error}", error: true);
                });
            }
            catch (ReplyLostException e) { Ui(() => Notify("Transmit: " + e.Message, error: true)); }
            return true;
        });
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

    /// <param name="first">A step that goes before the text, in the same
    /// chain (a picture); refused, nothing else goes.</param>
    private bool Transmit(string text, bool stopWhenEmpty = true, Func<EngineConnection, Task<Reply>>? first = null)
    {
        if (!IsHolder)
        {
            Notify(TxLocked ? "Transmit is locked: press Unlock TX first" : "Another window holds transmit", error: true);
            return false;
        }
        var c = _conn;
        if (c == null) { Notify("Not connected to the engine", error: true); return false; }
        bool start = TxState == "rx";
        if (start) { _startAsked = DateTime.UtcNow; TxIsSending = true; }
        CommitTail(text.Length);
        int epoch = TxEpoch;
        _ = InTxOrder(async () =>
        {
            try
            {
                if (TxEpoch != epoch)
                {
                    Ui(() => { TakeBack(text); if (start) TxIsSending = false; });
                    return false;
                }
                if (first != null)
                {
                    var f = await first(c);
                    if (!f.Ok)
                    {
                        Ui(() => { TakeBack(text); if (start) TxIsSending = false; Notify($"Not sent: {f.Message ?? f.Error}", error: true); });
                        return false;
                    }
                }
                if (text.Length > 0)
                {
                    var r = await c.SendAsync("tx.send", new JsonObject { ["text"] = text });
                    if (!r.Ok)
                    {
                        Ui(() => { TakeBack(text); if (start) TxIsSending = false; Notify($"Not sent: {r.Message ?? r.Error}", error: true); });
                        return false;
                    }
                }
                if (!start) return true;
                if (TxEpoch != epoch)
                {
                    // Abort or Stop came between the text and the start: no start,
                    // and the text does not wait in the engine for the next one.
                    c.Post("tx.abort");
                    Ui(() => { TxIsSending = false; Uncommit(); });
                    return false;
                }
                var s = await c.SendAsync("tx.start", new JsonObject { ["stopWhenEmpty"] = stopWhenEmpty });
                // busy: a transmission was already starting or running (a second
                // press before its tx event came, a macro's): the text has joined
                // it. Any other refusal or a cancel: the engine dropped the queue,
                // so nothing of the box is with it any more (docs/PROTOCOL.md).
                if (!s.Ok && s.Error != "busy")
                    Ui(() => { TxIsSending = false; Uncommit(); Notify($"Transmit refused: {s.Message ?? s.Error}", error: true); });
                return s.Ok;
            }
            catch (ReplyLostException e) { Ui(() => Notify("Transmit: " + e.Message, error: true)); return false; }
        });
        return true;
    }

    /// <summary>Back to receive after the queued text is sent.</summary>
    [RelayCommand] private void StopAfterQueue() => ReturnToRx();

    /// <summary>Stop now, cleanly: the modem sends its ending, queued text is dropped.</summary>
    [RelayCommand] private void StopNow() { OperatorTookOver(); WithdrawWaiting(); Send("tx.stop", new JsonObject { ["afterQueue"] = false }); }

    /// <summary>Unkey at once and empty the queue. Never refused, by any role.</summary>
    [RelayCommand]
    private void Abort()
    {
        OperatorTookOver();
        WithdrawWaiting();
        var c = _conn;
        if (c == null)
        {
            // Nothing to send it to. The engine ends a transmission by itself
            // when this window's connection ends, and locks transmit.
            Notify("Not connected to the engine: it unkeys the radio and locks transmit by itself when this window's connection ends", error: true);
            return;
        }
        c.Post("tx.abort", onError: r => Ui(() => Notify($"tx.abort: {r.Message ?? r.Error}", error: true)));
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

    // ---- sending a picture (the Send a picture window) -----------------------

    /// <summary>A grey picture goes as one byte a pixel (its red, which is its grey): a third of the message.</summary>
    private static JsonObject PictureFields(int w, int h, byte[] rgb, bool grey)
    {
        byte[] data = rgb;
        if (grey)
        {
            data = new byte[rgb.Length / 3];
            for (int i = 0; i < data.Length; i++) data[i] = rgb[3 * i];
        }
        return new()
        {
            ["width"] = w, ["height"] = h, ["format"] = grey ? "gray8" : "rgb8", ["grey"] = grey, ["data"] = Convert.ToBase64String(data),
        };
    }

    /// <summary>How long the picture takes to send in the mode in use, alone
    /// (the engine times it; nothing is kept or keyed, transmit may be locked).</summary>
    public async Task<(double? Seconds, string? Error)> EstimatePicture(int w, int h, byte[] rgb, bool grey)
    {
        var f = PictureFields(w, h, rgb, grey);
        f["estimate"] = true;
        var r = await Ask("tx.picture", f);
        if (r == null) return (null, "no answer from the engine");
        return r.Ok ? (r.Json["seconds"]?.GetValue<double>(), null) : (null, r.Message ?? r.Error);
    }

    /// <summary>The longest transmission the engine allows (engine.txMaxSeconds).</summary>
    public async Task<int?> TxMaxSeconds()
    {
        var r = await Ask("settings.get", new JsonObject { ["key"] = "engine.txMaxSeconds" });
        return r is { Ok: true } && r.Json["value"] is JsonValue v && v.TryGetValue<double>(out var d) ? (int)d : null;
    }

    public async Task<bool> SetTxMaxSeconds(int seconds)
    {
        var r = await Ask("settings.set", new JsonObject { ["key"] = "engine.txMaxSeconds", ["value"] = seconds });
        if (r is { Ok: true }) return true;
        Notify($"The time limit was not changed: {r?.Message ?? r?.Error ?? "no answer"}", error: true);
        return false;
    }

    /// <summary>Send a picture: received, it is in the queue first, then (FSQ)
    /// its header, then, in MFSK, THOR and IFKP, the text box. Receiving: a
    /// transmission starts and ends when all of it is sent. Transmitting: the
    /// picture goes at the modem's next chance.</summary>
    public bool SendPicture(int w, int h, byte[] rgb, bool grey, SimpleDigi.Protocol.PicturePlan plan, string fsqTo)
    {
        OperatorTookOver();
        if (!IsHolder)
        {
            Notify(TxLocked ? "Transmit is locked: press Unlock TX first" : "Another window holds transmit", error: true);
            return false;
        }
        var fields = PictureFields(w, h, rgb, grey);
        string? header = plan.Family == SimpleDigi.Protocol.PicturePlan.Kind.Fsq ? SimpleDigi.Protocol.PicturePlan.FsqHeader(fsqTo, grey) : null;
        async Task<Reply> First(EngineConnection c)
        {
            var r = await c.SendAsync("tx.picture", fields);
            if (!r.Ok || header == null) return r;
            return await c.SendAsync("tx.send", new JsonObject { ["text"] = header });
        }
        if (TxState == "rx")
        {
            ReleaseStale();
            return Transmit(plan.TextFollows ? Tail : "", stopWhenEmpty: true, first: First);
        }
        var conn = _conn;
        if (conn == null) { Notify("Not connected to the engine", error: true); return false; }
        bool live = IsLive;
        _ = InTxOrder(async () =>
        {
            try
            {
                var r = await First(conn);
                Ui(() => Notify(!r.Ok ? $"Picture not sent: {r.Message ?? r.Error}"
                    : live ? "The picture goes out at the next chance in this transmission"
                    : "The picture waits for the next transmission", error: !r.Ok));
                return r.Ok;
            }
            catch (ReplyLostException e) { Ui(() => Notify("Picture: " + e.Message, error: true)); return false; }
        });
        return true;
    }
}
