using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;

namespace SimpleDigi.ViewModels;

/// <summary>
/// SigID on and off (the engine's setting <c>modem.sigid</c>), and Follow:
/// decoder 0 moves by itself to signals that signal identification names.
///
/// The engine already filters what it reports: a signal is named once it has
/// held the same answer for a few passes, at <c>modem.sigid_min_conf</c> or
/// better, and not while it is the one being decoded; it is named again only
/// after <c>modem.sigid_repeat_s</c> (300 s). Its confidence is a margin
/// between candidate modes, not a probability, so Follow sets no threshold of
/// its own. Because each signal is reported once, a hit that arrives while
/// Follow must wait is not lost: Follow looks at the Heard list every second
/// and takes the newest hit of the last <see cref="FollowFreshS"/> seconds
/// heard since the last move.
///
/// Follow holds back, because a decoder that jumps away in the middle of a
/// QSO is worse than none. It does not move
/// <list type="bullet">
/// <item>while transmit is unlocked by anyone, or the radio may be keyed;</item>
/// <item>while the signal being decoded still prints (squelch open, or with
///   squelch off a metric of <see cref="FollowPresentMetric"/> or more, in the
///   last <see cref="FollowQuietS"/> seconds);</item>
/// <item>within <see cref="FollowDwellS"/> seconds of the last move, the
///   operator's own (a click, a mode change) or its own;</item>
/// <item>to a hit it has already followed, one in a mode the engine does not
///   have, or one where the decoder already is.</item>
/// </list>
/// </summary>
public sealed partial class MainViewModel
{
    public const double FollowDwellS = 10, FollowQuietS = 3, FollowFreshS = 30;

    /// <summary>The quality metric (0 to 100) above which, with squelch off,
    /// the current signal counts as still printing.</summary>
    public const double FollowPresentMetric = 30;

    /// <summary>The engine's signal identification, as it last said.</summary>
    [ObservableProperty] private bool _sigidOn;
    /// <summary>Listening for RSID, and sending it (the engine's settings
    /// <c>modem.rsid</c> and <c>modem.TransmitRSid</c>), as it last said.</summary>
    [ObservableProperty] private bool _rxIdOn;
    [ObservableProperty] private bool _txIdOn;
    /// <summary>The engine's <c>modem.rsid_min_bw</c>: an RSID heard within
    /// half of this of the carrier is the station being worked.</summary>
    private double _rsidNearHz = 200;
    /// <summary>Kept in ui.json; needs SigID, and turns it on.</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(FollowText))] private bool _follow;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(FollowText))] private string _followState = "";

    private DateTime _lastMove = DateTime.MinValue;
    private DateTime _lastPresent = DateTime.MinValue;
    private readonly HashSet<SignalTag> _followed = [];

    public string FollowText => !Follow ? "" : FollowState.Length > 0 ? FollowState : "Following SigID";

    /// <summary>The operator tuned or changed mode: Follow waits before it moves again.</summary>
    private void OperatorMoved() => _lastMove = DateTime.Now;

    partial void OnSigidOnChanged(bool value)
    {
        if (_applying) return;
        Send("settings.set", new JsonObject { ["key"] = "modem.sigid", ["value"] = value });
        if (!value && Follow) Follow = false;
    }

    partial void OnRxIdOnChanged(bool value)
    {
        if (!_applying) Send("settings.set", new JsonObject { ["key"] = "modem.rsid", ["value"] = value });
    }

    partial void OnTxIdOnChanged(bool value)
    {
        if (!_applying) Send("settings.set", new JsonObject { ["key"] = "modem.TransmitRSid", ["value"] = value });
    }

    partial void OnFollowChanged(bool value)
    {
        _settings.FollowSigid = value;
        _settings.Save();
        FollowState = "";
        _followed.Clear();
        if (value && !SigidOn && Connected) SigidOn = true;    // sends settings.set
    }

    /// <summary>Read the engine's setting after each snapshot.</summary>
    private async Task ReadSigid(SimpleDigi.Protocol.EngineConnection c)
    {
        try
        {
            var r = await c.SendAsync("settings.get", new JsonObject { ["key"] = "modem.sigid" });
            if (!r.Ok) return;
            bool on = r.Json["value"]?.GetValue<bool>() ?? false;
            Ui(() =>
            {
                _applying = true;
                try { SigidOn = on; }
                finally { _applying = false; }
                // Follow was left on: it needs SigID.
                if (Follow && !on && IsControl) SigidOn = true;
            });
        }
        catch (SimpleDigi.Protocol.ReplyLostException) { }
    }

    private void OnSettingEvent(JsonObject e)
    {
        if (e["key"]?.GetValue<string>() is { } key) { _settingsVm?.OnChanged(key, e["value"]); NoteMacroSetting(key, e["value"]); NoteBrowserSetting(key, e["value"]); NoteSpotSetting(key, e["value"]); }
        if (e["key"]?.GetValue<string>() == "modem.sigid" && e["value"] is { } v)
            SigidOn = v.GetValue<bool>();       // _applying is set by OnEvent
        if (e["key"]?.GetValue<string>() == "engine.iqBlanker" && e["value"] is { } nb)
            IqBlanker = nb.GetValue<bool>();
    }

    /// <summary>Is the decoder's signal still there? The engine reports the
    /// squelch open all the time while squelch is off, so then the quality
    /// metric itself is the test.</summary>
    private void NoteSquelch()
    {
        bool present = Squelch ? SquelchOpen : Metric >= FollowPresentMetric;
        if (present) _lastPresent = DateTime.Now;
    }

    /// <summary>On every SigID hit and once a second: move to the newest
    /// recent hit if Follow may move now.</summary>
    private void TryFollow()
    {
        _followed.RemoveWhere(t => !Tags.Contains(t));
        if (!Follow || !IsControl || _conn == null) return;
        var now = DateTime.Now;
        SignalTag? pick = null;
        foreach (var t in Tags)     // newest first
        {
            // Hits from before the last move were taken, or passed over by
            // the operator: going back to them would undo the move.
            if (t.Heard <= _lastMove) break;
            if (t.Source != "sigid" || (now - t.Heard).TotalSeconds > FollowFreshS || _followed.Contains(t)) continue;
            if (Find(t.Mode) is not { } m) continue;
            bool here = string.Equals(m.Name, ModeName, StringComparison.OrdinalIgnoreCase)
                        && (IsIq && t.RfHz is { } trf && RxRfHz is { } here_rf ? Math.Abs(trf - here_rf) : Math.Abs(t.AudioHz - CarrierHz)) < Math.Max(25, BandwidthHz);
            if (here) { _followed.Add(t); continue; }
            pick = t;
            break;
        }
        if (pick == null) { FollowState = ""; return; }

        string? wait =
            !TxLocked || OnAir ? "paused: transmit is unlocked" :
            (now - _lastPresent).TotalSeconds < FollowQuietS ? "waits: the current signal still prints" :
            (now - _lastMove).TotalSeconds < FollowDwellS ? "waits after the last move" :
            null;
        if (wait != null) { FollowState = $"Follow {wait} ({pick.Mode} at {pick.HzText})"; return; }

        var mode = Find(pick.Mode)!;
        _lastMove = now;
        _followed.Add(pick);
        if (!string.Equals(mode.Name, ModeName, StringComparison.OrdinalIgnoreCase))
            Send("mode.set", new JsonObject { ["mode"] = mode.Name });
        // IQ: by the frequency on the air (the signal may be anywhere in the window)
        if (IsIq && pick.RfHz is { } rf) TuneRf(rf);
        else Send("rx.set", new JsonObject { ["carrierHz"] = Math.Clamp(Math.Round(pick.AudioHz), 0, 4000) });
        FollowState = $"Followed to {mode.Name} at {pick.HzText}";
    }
}
