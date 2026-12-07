using System.Globalization;
using System.Text.Json.Nodes;

namespace SimpleDigi.Macros;

/// <summary>An engine reply as the runner needs it.</summary>
public sealed record MacroReply(bool Ok, string? Error, string? Message, JsonObject Json)
{
    public string Why => Message ?? Error ?? "failed";
}

/// <summary>What the macro runner needs from the program around it: the engine,
/// the transmit state it reports, and the parts of the window a macro changes.</summary>
public interface IMacroHost
{
    /// <summary>One engine command; the reply. Throws when the connection is lost.</summary>
    Task<MacroReply> CommandAsync(string cmd, JsonObject? fields = null);
    /// <summary>This window holds transmit and it is unlocked.</summary>
    bool CanTransmit { get; }
    /// <summary>The engine's transmit state: rx, starting, tx, tune, stopping.</summary>
    string TxState { get; }
    /// <summary>The transmission the engine last reported.</summary>
    long? TxId { get; }
    /// <summary>The macro worked out with what the window shows now.</summary>
    MacroPlan Expand(string text, bool skipSked);
    /// <summary>The decoder's mode and carrier now (for &lt;PUSH&gt;).</summary>
    string Mode { get; }
    double CarrierHz { get; }
    /// <summary>A receive switch now (AFC, squelch, reverse, RSID), for a toggle.</summary>
    bool Switch(MacroActionKind kind);
    /// <summary>fldigi's "home" carrier for the mode (&lt;GOHOME&gt;).</summary>
    double HomeHz { get; }

    void AppendToTxBox(string text);
    /// <summary>What waits in the transmit box, taken out of it: a macro that
    /// transmits sends it ahead of its own text, as fldigi sends its transmit
    /// text from the top.</summary>
    string TakeTxBox() => "";
    void ClearTxBox();
    void ClearRx();
    void ClearQso();
    void FillFromGet(string name, string qth, string locator);
    void SetCounter(int value);
    Task<bool> LogContact(string note);
    /// <summary>&lt;LOG&gt; with the contest counter as it was at the tag.</summary>
    Task<bool> LogContact(string note, int counterAtTag) => LogContact(note);
    /// <summary>What the macro sends as a contest exchange: its serial number
    /// (&lt;CNTR&gt;, &lt;SERNO&gt;) and the text between &lt;XBEG&gt; and &lt;XEND&gt;,
    /// kept for the contact's log entry. Called only when the macro sends either.</summary>
    void ExchangeSent(int? serial, string? exchange) { }
    /// <summary>&lt;EQSL&gt;: the contact being made, or the one just logged, goes to eQSL
    /// with this card message ("" for the usual one).</summary>
    Task<bool> SendEqsl(string message) => Task.FromResult(true);
    void Notify(string text, bool error = false);
}

/// <summary>
/// Runs macros: a plan's actions become engine commands, in fldigi's order. The
/// actions first; then the text: into the transmit box when the macro does not
/// transmit, after what is being sent when a transmission is on, or a new
/// transmission (after &lt;WAIT:&gt; and &lt;TUNE:&gt;, with &lt;IDLE:&gt; at its
/// start); then, when that transmission has ended, the &lt;@...&gt; actions and
/// &lt;TIMER:&gt;.
///
/// Nothing keys the radio unless this window holds transmit. A timer, a
/// &lt;SKED:&gt;, a wait or an idle in progress ends with <see cref="Cancel"/>
/// (the operator pressed Abort, Stop, RX, Lock, Send or another macro), and none
/// carries on after a transmission that did not end normally.
/// </summary>
public sealed class MacroRunner(IMacroHost host)
{
    private readonly object _gate = new();
    private CancellationTokenSource _cts = new();
    private readonly List<AfterTx> _after = [];
    private readonly Stack<(string mode, double hz, bool hasMode, bool hasHz)> _stack = new();
    private string _pending = "";

    /// <summary>What is waiting to happen ("CQ again in 23 s"), for the window; "" when nothing.</summary>
    public string Pending
    {
        get { lock (_gate) return _pending; }
        private set { lock (_gate) { if (_pending == value) return; _pending = value; } PendingChanged?.Invoke(); }
    }
    public event Action? PendingChanged;

    // The actions a transmission's end waits for, and the timer after them.
    private sealed record AfterTx(long TxId, string Label, string Text, List<MacroAction> Actions, int TimerSeconds, CancellationToken Token);

    /// <summary>Stops whatever a macro has waiting: a timer, a &lt;SKED:&gt;, a wait,
    /// an idle. Actions waiting for a transmission's end that put settings back
    /// (&lt;@TXRSID:off&gt;, &lt;@MODEM:&gt;) still run; keying ones do not.</summary>
    public void Cancel()
    {
        CancellationTokenSource old;
        lock (_gate) { old = _cts; _cts = new CancellationTokenSource(); }
        // Not disposed: a tune or an idle that this ends still has its stop to
        // send, and waits on the token's state to do so. (It holds no timer.)
        old.Cancel();
        Pending = "";
    }

    /// <summary>The connection to the engine is gone. Whatever waited stops, and
    /// so do the actions waiting for a transmission's end: an engine started
    /// anew numbers its transmissions from 1 again, and they would run after
    /// another one.</summary>
    public void ConnectionLost()
    {
        Cancel();
        lock (_gate) _after.Clear();
    }

    // Longest waits a macro may ask for. The engine ends a tune after at most
    // 120 s and a transmission after at most 1,800 s whatever is asked; a
    // number past these only made TimeSpan throw.
    public const double MaxTuneSeconds = 120, MaxIdleSeconds = 1800, MaxWaitSeconds = 86400;
    private static TimeSpan Seconds(double s, double max) => TimeSpan.FromSeconds(double.IsNaN(s) ? 0 : Math.Clamp(s, 0, max));

    private CancellationToken Token { get { lock (_gate) return _cts.Token; } }

    /// <summary>The operator pressed a macro.</summary>
    public Task Press(string label, string text)
    {
        Cancel();
        return Run(label, text, skipSked: false, Token);
    }

    /// <summary>Every <c>tx</c> event: a transmission that has ended lets its
    /// &lt;@...&gt; actions and its timer go.</summary>
    public void TxChanged(string state, long? txId, string reason)
    {
        if (state != "rx" || txId == null) return;
        List<AfterTx> due;
        lock (_gate)
        {
            due = _after.Where(a => a.TxId == txId).ToList();
            _after.RemoveAll(a => a.TxId == txId);
        }
        foreach (var a in due) _ = Finished(a, reason);
    }

    private async Task Run(string label, string text, bool skipSked, CancellationToken ct)
    {
        MacroPlan p;
        try { p = host.Expand(text, skipSked); }
        catch (Exception e) { host.Notify($"{label}: {e.Message}", error: true); return; }
        foreach (var w in p.Warnings) host.Notify($"{label}: {w}", error: true);
        if (p.Skipped.Count > 0)
            host.Notify($"{label}: left out {string.Join(", ", p.Skipped.Select(s => s.Text).Distinct())} (not in SimpleDigi yet)");

        if (p.SkedAtUtc is { } at)
        {
            // fldigi runs the whole macro at that time, its <SKED:> left out then.
            await Countdown(at, t => $"{label} at {at:HH:mm:ss}Z, in {t}", ct);
            if (ct.IsCancellationRequested) return;
            await Run(label, text, skipSked: true, ct);
            return;
        }

        host.SetCounter(p.Counter);
        if (p.SerialSent != null || p.SavedExchange != null) host.ExchangeSent(p.SerialSent, p.SavedExchange);
        if (p.Get) { host.FillFromGet(p.GetName, p.GetQth, p.GetLocator); return; }

        bool transmits = p.StartTx || p.ToggleTxRx || p.TuneSeconds > 0;
        foreach (var a in p.Now)
        {
            if (ct.IsCancellationRequested) return;
            if (!await Do(a, label, ct) && transmits)
            {
                host.Notify($"{label}: not transmitted, because that did not work", error: true);
                return;
            }
        }

        // A transmission that is ending takes no more text (the engine refuses
        // it): the macro waits for its end, then sends its text as a new one.
        if (host.TxState == "stopping" && !await Until(() => host.TxState != "stopping", TimeSpan.FromSeconds(15), ct))
        {
            if (!ct.IsCancellationRequested) host.Notify($"{label}: not sent: the transmission did not end", error: true);
            return;
        }
        bool on = host.TxState != "rx";
        if ((on || p.StartTx || p.ToggleTxRx) && host.CanTransmit)
        {
            var ahead = host.TakeTxBox();
            if (ahead.Length > 0) p.Text = ahead + p.Text;
        }
        long? started = null;
        if (p.ToggleTxRx && on)
        {
            if (p.Text.Length > 0 && !await Send(label, p.Text)) return;
            await Command(label, "tx.stop", new JsonObject { ["afterQueue"] = true });
            started = host.TxId;
        }
        else if (on && !p.ToggleTxRx)
        {
            // Added to what is being sent, as fldigi adds it to its transmit text.
            if (p.Text.Length > 0 && !await Send(label, p.Text)) return;
            if (p.ReturnToRx) await Command(label, "tx.stop", new JsonObject { ["afterQueue"] = true });
            started = host.TxId;
        }
        else if (transmits)
        {
            started = await Key(label, p, ct);
            if (started == null) return;   // refused, cancelled or nothing to send: no after-actions, no timer
        }
        else if (p.Text.Length > 0)
        {
            host.AppendToTxBox(p.Text);
        }

        var after = new AfterTx(started ?? 0, label, text, p.AfterTx, p.TimerSeconds, ct);
        if (started is { } id && host.TxState != "rx" | host.TxId != id)
        {
            lock (_gate) _after.Add(after);
            // It may have ended between the reply and now.
            if (host.TxState == "rx" && host.TxId == id) TxChanged("rx", id, "done");
        }
        else await Finished(after, "done");
    }

    // A new transmission: the wait, the tune carrier, then the text.
    private async Task<long?> Key(string label, MacroPlan p, CancellationToken ct)
    {
        if (!host.CanTransmit)
        {
            host.Notify($"{label}: transmit is locked: press Unlock TX first", error: true);
            return null;
        }
        if (p.WaitSeconds > 0)
        {
            await Countdown(DateTime.UtcNow + Seconds(p.WaitSeconds, MaxWaitSeconds), t => $"{label} transmits in {t}", ct);
            if (ct.IsCancellationRequested || !host.CanTransmit || host.TxState != "rx") return null;
        }
        if (p.TuneSeconds > 0)
        {
            var (tuned, tuneId) = await TuneFor(label, p.TuneSeconds, ct);
            if (!tuned || ct.IsCancellationRequested) return null;
            // fldigi goes on to transmit only when there is text (or <TX>).
            if (!p.StartTx && !p.ToggleTxRx && p.Text.Length == 0) return tuneId;
            if (!await Until(() => host.TxState == "rx", TimeSpan.FromSeconds(5), ct)) return null;
            if (!host.CanTransmit) return null;
        }

        var start = new JsonObject();
        if (p.ModeId) start["modeId"] = true;
        if (p.CwId) start["cwId"] = true;
        if (p.IdleSeconds > 0)
        {
            // The modem idles (no text queued, not stopping when empty), then the text follows.
            start["stopWhenEmpty"] = false;
            var r = await Command(label, "tx.start", start);
            if (r == null) return null;
            long? id = TxIdOf(r);
            // The transmission idles until told otherwise: every way out of
            // here that does not hand it its text ends it (a cancel, the text
            // refused), or the radio would idle keyed until the time limit.
            bool handedOn = false;
            try
            {
                Pending = $"{label}: idle for {p.IdleSeconds:0.#} s";
                try { await Task.Delay(Seconds(p.IdleSeconds, MaxIdleSeconds), ct); } catch (TaskCanceledException) { }
                Pending = "";
                // Only into the same transmission: never left in the queue for the next one.
                if (ct.IsCancellationRequested || !Running(id)) return id;
                if (p.Text.Length > 0 && !await Send(label, p.Text)) return id;
                handedOn = true;
                if (p.ReturnToRx) await Command(label, "tx.stop", new JsonObject { ["afterQueue"] = true });
                return id;
            }
            finally
            {
                if (!handedOn && Running(id))
                {
                    await Command(label, "tx.stop", new JsonObject { ["afterQueue"] = true });
                    await Until(() => !Running(id), TimeSpan.FromSeconds(5), CancellationToken.None);
                }
            }
        }
        if (p.Text.Length > 0 && !await Send(label, p.Text)) return null;
        start["stopWhenEmpty"] = p.ReturnToRx && !p.ToggleTxRx;
        var s = await Command(label, "tx.start", start);
        return s == null ? null : TxIdOf(s);
    }

    /// <summary>The transmission with this number is starting or running, as
    /// far as the window knows. One newer than the last tx event is taken as
    /// running: the reply to its start can come before its event.</summary>
    private bool Running(long? id)
    {
        if (id == null) return false;
        var seen = host.TxId;
        if (seen == null || seen < id) return true;
        return seen == id && host.TxState is "tx" or "starting" or "tune";
    }

    /// <summary>A tune carrier for so many seconds; it is switched off however
    /// this ends (the time up, a cancel, an exception), and this returns once
    /// the engine reports it over (5 s at most). False when it did not start.</summary>
    private async Task<(bool ok, long? id)> TuneFor(string label, double seconds, CancellationToken ct)
    {
        var r = await Command(label, "tx.tune", new JsonObject { ["on"] = true });
        if (r == null) return (false, null);
        long? id = TxIdOf(r);
        try
        {
            Pending = $"{label}: tune carrier for {Math.Min(seconds, MaxTuneSeconds):0.#} s";
            try { await Task.Delay(Seconds(seconds, MaxTuneSeconds), ct); } catch (TaskCanceledException) { }
        }
        finally
        {
            Pending = "";
            // Not "is it tuning now?": the tune event may not have come yet.
            // tx.tune off ends a tune and nothing else (a transmission of text
            // is refused with busy), so it is sent unless this one is over.
            if (Running(id) || id == null)
            {
                await Command(label, "tx.tune", new JsonObject { ["on"] = false });
                await Until(() => !Running(id), TimeSpan.FromSeconds(5), CancellationToken.None);
            }
        }
        return (true, id);
    }

    private static long? TxIdOf(MacroReply r) =>
        r.Json["txId"] is not JsonValue v ? null : v.TryGetValue<long>(out var l) ? l : v.TryGetValue<double>(out var d) ? (long)d : null;

    private async Task<bool> Send(string label, string text) =>
        await Command(label, "tx.send", new JsonObject { ["text"] = text }) != null;

    private async Task<MacroReply?> Command(string label, string cmd, JsonObject? fields = null)
    {
        try
        {
            var r = await host.CommandAsync(cmd, fields);
            if (r.Ok) return r;
            host.Notify($"{label}: {cmd} refused: {r.Why}", error: true);
        }
        catch (Exception e) when (e is not OutOfMemoryException) { host.Notify($"{label}: {cmd}: {e.Message}", error: true); }
        return null;
    }

    // The transmission has ended (or the macro did not transmit): the actions that
    // waited for it, then the timer.
    private async Task Finished(AfterTx a, string reason)
    {
        bool normal = reason is "done" or "stopped" or "";
        bool cancelled = a.Token.IsCancellationRequested;
        foreach (var act in a.Actions)
        {
            // After a cancel or an abort, only what puts things back: nothing that keys or waits.
            if ((cancelled || !normal) && act.Kind is MacroActionKind.Tune or MacroActionKind.Wait) continue;
            // A transmission that did not end normally (aborted, locked, the
            // time limit, the radio lost) did not finish the contact: it is
            // not logged, nor cleared, nor sent to eQSL.
            if (!normal && act.Kind is MacroActionKind.Log or MacroActionKind.ClearQso or MacroActionKind.Eqsl)
            {
                host.Notify($"{a.Label}: {act.Kind switch { MacroActionKind.Log => "<LOG>", MacroActionKind.Eqsl => "<EQSL>", _ => "<CLRLOG>" }} left out: the transmission ended with \"{reason}\"", error: true);
                continue;
            }
            await Do(act, a.Label, a.Token);
        }
        if (a.TimerSeconds <= 0 || a.Token.IsCancellationRequested) return;
        if (!normal)
        {
            host.Notify($"{a.Label}: not repeated: the transmission ended with \"{reason}\"", error: true);
            return;
        }
        await Countdown(DateTime.UtcNow + Seconds(a.TimerSeconds, MaxWaitSeconds), t => $"{a.Label} again in {t}", a.Token);
        if (a.Token.IsCancellationRequested) return;
        if (!host.CanTransmit || host.TxState != "rx") { host.Notify($"{a.Label}: not repeated: transmit is locked or busy", error: true); return; }
        await Run(a.Label, a.Text, skipSked: false, a.Token);
    }

    // Waits until a time, showing what will happen and how long is left.
    private async Task Countdown(DateTime atUtc, Func<string, string> what, CancellationToken ct)
    {
        try
        {
            while (!ct.IsCancellationRequested)
            {
                var left = atUtc - DateTime.UtcNow;
                if (left <= TimeSpan.Zero) break;
                Pending = what(left.TotalSeconds < 120 ? $"{Math.Ceiling(left.TotalSeconds):0} s"
                                                       : left.ToString(left.TotalHours >= 1 ? @"h\:mm\:ss" : @"m\:ss", CultureInfo.InvariantCulture));
                await Task.Delay(TimeSpan.FromMilliseconds(Math.Min(1000, Math.Max(1, left.TotalMilliseconds))), ct);
            }
        }
        catch (TaskCanceledException) { }
        if (!ct.IsCancellationRequested) Pending = "";
    }

    private static async Task<bool> Until(Func<bool> cond, TimeSpan max, CancellationToken ct)
    {
        var end = DateTime.UtcNow + max;
        while (!cond())
        {
            if (DateTime.UtcNow > end || ct.IsCancellationRequested) return false;
            try { await Task.Delay(50, ct); } catch (TaskCanceledException) { return false; }
        }
        return true;
    }

    private bool On(MacroAction a) => a.Arg == "on" || (a.Arg == "t" && !host.Switch(a.Kind));

    // One action. False when the engine refused it.
    private async Task<bool> Do(MacroAction a, string label, CancellationToken ct)
    {
        switch (a.Kind)
        {
            case MacroActionKind.TxRsid: return await Set(label, "modem.TransmitRSid", On(a));
            case MacroActionKind.RxRsid: return await Set(label, "modem.rsid", On(a));
            case MacroActionKind.Afc: return await Command(label, "rx.set", new JsonObject { ["afc"] = On(a) }) != null;
            case MacroActionKind.Squelch: return await Command(label, "rx.set", new JsonObject { ["squelch"] = On(a) }) != null;
            case MacroActionKind.Reverse: return await Command(label, "rx.set", new JsonObject { ["reverse"] = On(a) }) != null;
            case MacroActionKind.SquelchLevel: return await Command(label, "rx.set", new JsonObject { ["squelchLevel"] = a.Value }) != null;
            case MacroActionKind.CwWpm:
                if (!await Set(label, "modem.CWspeed", a.Value)) return false;
                if (!double.IsNaN(a.Value2) && a.Value2 < a.Value)
                    return await Set(label, "modem.CWfarnsworth", a.Value2) && await Set(label, "modem.CWusefarnsworth", true);
                return await Set(label, "modem.CWusefarnsworth", false);
            case MacroActionKind.CwRise: return await Set(label, "modem.CWrisetime", a.Value);
            case MacroActionKind.CwPre: return await Set(label, "modem.CWpre", a.Value);
            case MacroActionKind.CwPost: return await Set(label, "modem.CWpost", a.Value);
            case MacroActionKind.TxAtten: return await Command(label, "tx.set", new JsonObject { ["levelDb"] = a.Value }) != null;
            case MacroActionKind.Mode:
                if (await Command(label, "mode.set", new JsonObject { ["mode"] = a.Arg }) == null) return false;
                return double.IsNaN(a.Value) || await Command(label, "rx.set", new JsonObject { ["carrierHz"] = a.Value }) != null;
            case MacroActionKind.GoFreq: return await Command(label, "rx.set", new JsonObject { ["carrierHz"] = Math.Clamp(a.Value, 0, 4000) }) != null;
            case MacroActionKind.GoHome: return await Command(label, "rx.set", new JsonObject { ["carrierHz"] = host.HomeHz }) != null;
            case MacroActionKind.Qsy:
                if (await Command(label, "rig.set", new JsonObject { ["frequencyHz"] = Math.Round(a.Value) }) == null) return false;
                return double.IsNaN(a.Value2) || await Command(label, "rx.set", new JsonObject { ["carrierHz"] = Math.Clamp(a.Value2, 0, 4000) }) != null;
            case MacroActionKind.SearchUp: return await Command(label, "rx.search", new JsonObject { ["direction"] = "up" }) != null;
            case MacroActionKind.SearchDown: return await Command(label, "rx.search", new JsonObject { ["direction"] = "down" }) != null;
            case MacroActionKind.RigMode: return await Command(label, "rig.set", new JsonObject { ["modulation"] = a.Arg }) != null;
            case MacroActionKind.Push:
                lock (_gate) _stack.Push((host.Mode, host.CarrierHz, a.Arg.Contains('m'), a.Arg.Contains('f')));
                return true;
            case MacroActionKind.Pop:
            {
                (string mode, double hz, bool hasMode, bool hasHz) top;
                lock (_gate) { if (_stack.Count == 0) return true; top = _stack.Pop(); }
                if (top.hasHz && await Command(label, "rx.set", new JsonObject { ["carrierHz"] = top.hz }) == null) return false;
                return !top.hasMode || await Command(label, "mode.set", new JsonObject { ["mode"] = top.mode }) != null;
            }
            case MacroActionKind.ClearRx: host.ClearRx(); await Command(label, "rx.clear"); return true;
            case MacroActionKind.ClearTx: host.ClearTxBox(); return true;
            case MacroActionKind.ClearQso: host.ClearQso(); return true;
            case MacroActionKind.Log:
                return double.IsNaN(a.Value) ? await host.LogContact(a.Arg) : await host.LogContact(a.Arg, (int)a.Value);
            case MacroActionKind.Eqsl: return await host.SendEqsl(a.Arg);
            case MacroActionKind.Wait:
                await Countdown(DateTime.UtcNow + Seconds(a.Value, MaxWaitSeconds), t => $"{label} waits {t}", ct);
                return !ct.IsCancellationRequested;
            case MacroActionKind.Tune:
            {
                if (!host.CanTransmit || host.TxState != "rx") return false;
                return (await TuneFor(label, a.Value, ct)).ok;
            }
            default: return true;
        }
    }

    private async Task<bool> Set(string label, string key, bool value) =>
        await Command(label, "settings.set", new JsonObject { ["key"] = key, ["value"] = value }) != null;

    private async Task<bool> Set(string label, string key, double value) =>
        await Command(label, "settings.set", new JsonObject { ["key"] = key, ["value"] = value }) != null;
}
