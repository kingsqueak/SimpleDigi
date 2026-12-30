using System.Collections.ObjectModel;
using System.Net;
using System.Text.Json.Nodes;
using Avalonia.Threading;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Protocol;

namespace SimpleDigi.ViewModels;

public enum TextKind { Rx, Echo, Ctrl, Secondary, Gap }

/// <summary>
/// The whole window's state, drawn from the engine's events. The UI keeps no
/// modem state of its own: everything here is what the engine last said, and a
/// reconnect rebuilds it from the snapshot (PROTOCOL.md, "Reconnecting").
///
/// Controls the user changes (carrier, AFC, mode, ...) send a command; the
/// value shown changes when the engine's event comes back, so two UIs on one
/// engine always agree.
/// </summary>
public sealed partial class MainViewModel : ObservableObject
{
    private readonly UiSettings _settings;
    private EngineConnection? _conn;
    private EngineProcess? _child;
    private readonly CancellationTokenSource _quit = new();
    private string? _sessionId;
    private readonly TextStore _text = new();
    private readonly MessageStore _messages = new();
    private bool _applying;       // an event is being applied: do not send it back as a command
    private DispatcherTimer? _statusTimer;
    private DateTime _noticeUntil;

    public MainViewModel(UiSettings settings)
    {
        _settings = settings;
        MacroBanks = BuildMacroBanks(settings);
#pragma warning disable MVVMTK0034
        _macroBank = settings.MacroBank;
#pragma warning restore MVVMTK0034
        _viewLoHz = settings.ViewLoHz;
        _viewHiHz = settings.ViewHiHz;
        _waterfallRangeDb = settings.WaterfallRangeDb;
        _showScope = settings.ShowScope;
        _tciHost = settings.TciHost;
        _tciPort = settings.TciPort.ToString();
        _tciReceiver = settings.TciReceiver;
        _wavFast = settings.WavFast;
        _wavLoop = settings.WavLoop;
        _follow = settings.FollowSigid;
        _tciIq = settings.TciIq;
        _myLocator = settings.MyLocator;
        LoadStation();
        LoadAlerts();
        LoadContest();
        LoadCluster();
        LoadCapture();
        settings.SaveFailed += text => Ui(() => Notify(text, error: true));
    }

    public UiSettings Settings => _settings;

    // ---- view hooks: things drawn by controls rather than bound ----
    public event Action<string, TextKind>? TextArrived;
    public event Action? TextCleared;
    public event Action<SpectrumRow>? SpectrumArrived;
    /// <summary>The waterfall starts again (the source changed between audio and IQ).</summary>
    public event Action? SpectrumCleared;
    public event Action<JsonObject>? ImageStarted;
    public event Action<ImageRow>? ImageRowArrived;
    /// <summary>A frame for the tuning scope, of decoder 0.</summary>
    public event Action<ScopeFrame>? ScopeArrived;
    public event Action<JsonObject>? ImageEnded;

    // ---- connection ----
    [ObservableProperty] private string _connectionText = "Starting…";
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(TxLine))] private bool _connected;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(IsControl), nameof(RoleText), nameof(CanQsy), nameof(QsyToolTip))] private string _role = "";
    [ObservableProperty] private string _engineVersion = "";
    [ObservableProperty] private string _notice = "";
    [ObservableProperty] private bool _noticeIsError;
    private HashSet<string> _caps = [];

    public bool IsControl => Role == "control";
    /// <summary>The engine connected to is one this program started.</summary>
    public bool StartedEngine => _child is { HasExited: false };
    public string RoleText => Role switch
    {
        "control" => "",
        "monitor" => "Monitor only: the engine's token was not found, so this window can watch but not change anything.",
        _ => "",
    };

    public void Start()
    {
        // One clock for time-outs, ageing and Follow.
        _statusTimer ??= new DispatcherTimer(TimeSpan.FromSeconds(1), DispatcherPriority.Background, (_, _) => Tick());
        _statusTimer.Start();
        if (_settings.LoadProblem.Length > 0) Notify(_settings.LoadProblem, error: true);
        _loop = Task.Run(() => ConnectLoop(_quit.Token));
    }

    private Task? _loop;
    private volatile bool _closing;
    private volatile EngineConnection? _live;   // the loop's connection, known before _conn is

    private Uri EngineUri => new($"ws://{_settings.EngineHost}:{_settings.EnginePort}/");

    private bool EngineIsLocal =>
        _settings.EngineHost is "127.0.0.1" or "localhost" or "::1" ||
        (IPAddress.TryParse(_settings.EngineHost, out var a) && IPAddress.IsLoopback(a));

    private async Task ConnectLoop(CancellationToken ct)
    {
        while (!ct.IsCancellationRequested && !_closing)
        {
            var closed = new TaskCompletionSource<string>(TaskCreationOptions.RunContinuationsAsynchronously);
            EngineConnection? conn = null;
            try
            {
                conn = await TryConnect(closed, ct);
            }
            // Only quitting ends the loop; a time-out is a failure to try again after.
            catch (OperationCanceledException) when (ct.IsCancellationRequested) { return; }
            catch (Exception e)
            {
                Ui(() => { Connected = false; ConnectionText = "No engine: " + Short(e); });
            }
            if (conn != null)
            {
                _live = conn;
                Ui(() => { _conn = conn; Connected = true; });
                var why = await closed.Task.WaitAsync(ct).ContinueWith(t => t.IsCompletedSuccessfully ? t.Result : "closed");
                if (_closing || ct.IsCancellationRequested) return;   // Shutdown closes it
                _live = null;
                Ui(() =>
                {
                    if (_conn == conn) _conn = null;
                    if (_eventsFrom == conn) _eventsFrom = null;   // nothing more from it is applied
                    Connected = false;
                    ConnectionText = "Engine connection lost: " + why;
                    LogEvent(ConnectionText, error: true);
                    ConnectionLostTx();
                });
                await conn.DisposeAsync();
            }
            try { await Task.Delay(2000, ct); } catch (OperationCanceledException) { return; }
        }
    }

    /// <summary>Connect to a running engine with its token; failing that, start
    /// one (on loopback, when allowed); failing the token, connect as a monitor.</summary>
    private async Task<EngineConnection?> TryConnect(TaskCompletionSource<string> closed, CancellationToken ct)
    {
        var tokenFile = _child?.TokenFile ?? EnginePaths.TokenFor(UiSettings.EngineConfig);
        var uri = _child is { HasExited: false, Uri: { } cu } ? cu : EngineUri;
        Ui(() => ConnectionText = $"Connecting to {uri.Authority}…");
        try
        {
            return await Open(uri, EnginePaths.ReadToken(tokenFile), closed, ct);
        }
        catch (Exception first) when (!ct.IsCancellationRequested)
        {
            // Nothing listening: start our own engine.
            if (IsRefused(first) && EngineIsLocal && _settings.StartEngine && _child is null or { HasExited: true })
            {
                var exe = EnginePaths.FindEngine() ?? throw new InvalidOperationException(
                    "simpledigi-engine not found (build it, or set SIMPLEDIGI_ENGINE)");
                Ui(() => ConnectionText = "Starting the engine…");
                _child?.Dispose();
                var log = Path.Combine(Path.GetDirectoryName(UiSettings.EngineConfig)!, "engine.log");
                _child = new EngineProcess(exe, log);
                _child.Exited += code => Ui(() => Notify($"The engine stopped (exit code {code}); see {log}", error: true));
                // (A start that fails or is cancelled stops its own process.)
                await _child.StartAsync(["--config", UiSettings.EngineConfig, "--port", _settings.EnginePort.ToString()], ct);
                return await Open(_child.Uri!, EnginePaths.ReadToken(_child.TokenFile!), closed, ct);
            }
            // The engine is there but refused the token (an old token file, or
            // an engine with another settings file): watch without it.
            if (IsUnauthorized(first))
                return await Open(uri, null, closed, ct);
            throw;
        }
    }

    private static bool IsRefused(Exception e)
    {
        for (var x = e; x != null; x = x.InnerException)
            if (x is System.Net.Sockets.SocketException { SocketErrorCode: System.Net.Sockets.SocketError.ConnectionRefused }) return true;
        return false;
    }

    private static bool IsUnauthorized(Exception e) =>
        e.ToString().Contains("401", StringComparison.Ordinal);

    private async Task<EngineConnection> Open(Uri uri, string? token, TaskCompletionSource<string> closed, CancellationToken ct)
    {
        var c = new EngineConnection();
        // Only the newest connection's events and frames count: one from a
        // connection that has been lost or replaced, still in the queue, would
        // put back state that is no longer so. Set before it connects, so the
        // snapshot that comes first is taken (it comes before _conn is set).
        Ui(() => _eventsFrom = c);
        c.EventReceived += e => Ui(() => { if (_eventsFrom == c) OnEvent(c, e); });
        c.FrameReceived += f => Ui(() => { if (_eventsFrom == c) OnFrame(f); });
        c.Closed += why => closed.TrySetResult(why);
        try
        {
            using var t = CancellationTokenSource.CreateLinkedTokenSource(ct);
            t.CancelAfter(TimeSpan.FromSeconds(5));
            try { await c.ConnectAsync(uri, token, t.Token); }
            catch (OperationCanceledException) when (!ct.IsCancellationRequested)
            { throw new TimeoutException("it did not answer in 5 s"); }
        }
        catch
        {
            await c.DisposeAsync();
            throw;
        }
        return c;
    }

    private static string Short(Exception e)
    {
        var x = e;
        while (x.InnerException != null) x = x.InnerException;
        return x.Message;
    }

    private static void Ui(Action a) => Dispatcher.UIThread.Post(a);

    /// <summary>Sends a command; a refusal shows in the notice line.</summary>
    private void Send(string cmd, JsonObject? fields = null)
    {
        var c = _conn;
        if (c == null) { Notify("Not connected to the engine", error: true); return; }
        c.Post(cmd, fields, r => Ui(() => Notify($"{cmd}: {r.Message ?? r.Error}", error: true)));
    }

    private async Task<Reply?> Ask(string cmd, JsonObject? fields = null)
    {
        var c = _conn;
        if (c == null) return null;
        try { return await c.SendAsync(cmd, fields); }
        catch (ReplyLostException) { return null; }
    }

    public void Notify(string text, bool error = false)
    {
        if (text != Notice) LogEvent(text, error);
        Notice = text;
        NoticeIsError = error;
        _noticeUntil = DateTime.Now.AddSeconds(error ? 10 : 5);
        StartClock();
    }

    private void StartClock()
    {
        _statusTimer ??= new DispatcherTimer(TimeSpan.FromSeconds(1), DispatcherPriority.Background, (_, _) => Tick());
        _statusTimer.Start();
    }

    private void Tick()
    {
        if (Notice.Length > 0 && DateTime.Now > _noticeUntil) Notice = "";
        // Status lines with a time-out, and tags that are old.
        var now = DateTime.Now;
        if (_s1Until is { } a && now > a) { S1 = ""; _s1Until = null; }
        if (_s2Until is { } b && now > b) { S2 = ""; _s2Until = null; }
        if (_mainUntil is { } m && now > m) { StatusMain = ""; _mainUntil = null; }
        if (ContactCall.Length > 0) RefreshContactInfo();
        HeardList.Expire(Tags, now);
        for (int i = Channels.Count - 1; i >= 0; i--)
            if ((now - Channels[i].LastHeard).TotalMinutes > 5) Channels.RemoveAt(i);
        if (RsidPrompt != null && now > _rsidUntil) RsidPrompt = null;
        if (Recording) OnPropertyChanged(nameof(RecordText));
        TryFollow();
    }

    /// <summary>The window is closing. Stop an engine this UI started, unless
    /// told to leave it running; one that was already running is left alone.</summary>
    public void Shutdown()
    {
        _settings.ViewLoHz = ViewLoHz;
        _settings.ViewHiHz = ViewHiHz;
        _settings.WaterfallRangeDb = WaterfallRangeDb;
        _settings.ShowScope = ShowScope;
        _settings.Save();
        ShutdownCluster();
        StopCapture(save: false);
        _closing = true;
        var conn = _live ?? _conn;
        try
        {
            Task.Run(async () =>
            {
                // Say goodbye before the loop is cancelled: it must not close the
                // connection, or start another engine, under these.
                if (conn != null)
                {
                    // Never leave the radio keyed or the lock open behind a closed UI.
                    if (TxHolder == ClientId && ClientId != null)
                        try { await conn.SendAsync("tx.lock", timeout: TimeSpan.FromSeconds(1)); } catch { }
                    if (_child != null && _settings.StopEngineOnExit)
                        try { await conn.SendAsync("engine.quit", timeout: TimeSpan.FromSeconds(1)); } catch { }
                }
                _quit.Cancel();
                // An engine still starting is stopped by the loop's own cancel.
                if (_loop != null) try { await _loop.WaitAsync(TimeSpan.FromSeconds(6)); } catch { }
                if (_live is { } open) await open.DisposeAsync();
                if (_child is { } child && _settings.StopEngineOnExit)
                {
                    await child.StopAsync(TimeSpan.FromSeconds(3));
                    child.Dispose();
                }
            }).Wait(TimeSpan.FromSeconds(10));
        }
        catch (AggregateException) { }
        _quit.Cancel();
    }

    // ---- events ----

    private void OnEvent(EngineConnection c, JsonObject e)
    {
        var name = e["event"]?.GetValue<string>();
        // This window shows decoder 0, the one that is tuned by hand. An engine
        // can run more (decoder.create, from another client): their events
        // carry their number and are not this window's.
        if (e["decoder"] is JsonValue dv && dv.TryGetValue<int>(out var dn) && dn != 0) return;
        bool was = _applying;
        _applying = true;
        try
        {
            switch (name)
            {
                case "hello": OnHello(e); break;
                case "state": OnState(c, e); break;
                case "resync": Notify($"The engine fell behind and dropped {e["lost"]} events; state reloaded", error: true); break;
                case "mode": ApplyMode(e); break;
                case "rx": ApplyRx(e); break;
                case "rx.text": OnRxText(e); break;
                case "rx.cleared": OnRxCleared(e); break;
                case "rx.status": ApplyStatus(e["slot"]?.GetValue<string>(), e); break;
                case "rx.metric": ApplyMetric(e); break;
                case "rx.frequency": ApplyFrequency(e); break;
                case "rx.channelText": OnChannelText(e); break;
                case "rx.channelClear": OnChannelClear(e); break;
                case "rx.message": OnMessage(e); break;
                case "rx.inverted": if ((e["decoder"]?.GetValue<int>() ?? 0) == 0) RttyInverted = e["inverted"]?.GetValue<bool>() ?? false; break;
                case "rx.cwSpeed": CwWpm = $"{e["wpm"]?.GetValue<double>():0} WPM"; break;
                case "rx.rsid": OnRsid(e); break;
                case "rx.sigid": OnSigid(e); break;
                case "rx.sigidText": OnStationText(e, "sigid"); break;
                case "rx.sigidTextEnd": OnStationTextEnd(e); break;
                case "rx.rsidText": OnStationText(e, "rsid"); break;
                case "rx.rsidTextEnd": OnStationTextEnd(e); break;
                case "audio": ApplyAudio(e); break;
                case "audio.level": ApplyLevel(e); break;
                case "rig": ApplyRig(e); break;
                case "tx": ApplyTx(e); break;
                case "image.start": ImageStarted?.Invoke(e); HasPicture = true; break;
                case "image.end": ImageEnded?.Invoke(e); break;
                case "settings": OnSettingEvent(e); break;
                case "nbems": OnNbems(e, fresh: true); break;
                case "pskreporter": OnPskReporter(e); break;
                case "audio.record": OnRecordEvent(e, fresh: true); break;
                case "audio.monitor": OnMonitorEvent(e, fresh: true); break;
            }
        }
        // One event the window cannot take must not close the program.
        catch (Exception x) { LogEvent($"The engine's {name} event could not be shown: {x.Message}", error: true); }
        finally { _applying = was; }
    }

    private void OnFrame(object f)
    {
        switch (f)
        {
            case SpectrumRow s when WantsRow(s): SpectrumArrived?.Invoke(s); break;
            case ImageRow r when r.Header.Decoder == 0: ImageRowArrived?.Invoke(r); break;   // a picture of decoder 0
            case ScopeFrame s when s.Header.Decoder == 0 && ScopeVisible: ScopeArrived?.Invoke(s); break;
        }
    }

    [ObservableProperty] private long? _clientId;

    private void OnHello(JsonObject e)
    {
        var sid = e["sessionId"]?.GetValue<string>();
        if (sid != _sessionId)
        {
            // Another run of the engine: everything kept belongs to the old one.
            _sessionId = sid;
            _text.Reset();
            _messages.Reset();
            Messages.Clear();
            Channels.Clear();
            Tags.Clear();
            TextCleared?.Invoke();
            _textAlerts.Reset();
            Recording = false;
            MonitorOn = false;      // _applying is set by OnEvent: nothing is sent
            MonitorError = "";
            QsyUndoSummary = "";
        }
        Role = e["role"]?.GetValue<string>() ?? "";
        ClientId = e["clientId"]?.GetValue<long>();
        EngineVersion = e["engine"]?.GetValue<string>() ?? "";
        _caps = (e["capabilities"] as JsonArray)?.Select(x => x?.GetValue<string>() ?? "").ToHashSet() ?? [];
        HasTxCapability = _caps.Contains("tx");
        OnPropertyChanged(nameof(CanRecord));
        OnPropertyChanged(nameof(CanTxWav));
        OnPropertyChanged(nameof(HasMonitor));
        ConnectionText = $"Engine {EngineVersion} at {EngineUri.Authority}" + (Role == "monitor" ? " (monitor)" : "");
        LogEvent("Connected: " + ConnectionText);
    }

    private void OnState(EngineConnection c, JsonObject s)
    {
        // tx first: nothing is moved while another window is on the air.
        if (s["tx"] is JsonObject t) ApplyTx(t);
        if (s["audio"] is JsonObject a) ApplyAudio(a);
        if (s["rig"] is JsonObject r) ApplyRig(r);
        if (s["nbems"] is JsonObject nb) OnNbems(nb, fresh: false);
        if (s["pskReporter"] is JsonObject pr) OnPskReporter(pr);
        if (s["record"] is JsonObject rec && rec.Count > 0) OnRecordEvent(rec, fresh: false);
        if (s["monitor"] is JsonObject mon && mon.Count > 0) OnMonitorEvent(mon, fresh: false);
        _ = Task.Run(LoadMacroSettings);
        _ = Task.Run(LoadBrowserSettings);
        _ = Task.Run(SyncStation);
        if (s["decoders"] is JsonArray ds && ds.OfType<JsonObject>().FirstOrDefault(x => (x["decoder"]?.GetValue<int>() ?? 0) == 0) is JsonObject d)
        {
            if (d["mode"] is JsonObject m) ApplyMode(m);
            // A picture already open (a Hell strip runs for as long as the mode
            // does): its rows that come from now on belong to it.
            if (d["image"] is JsonObject img && img["imageId"] != null) { ImageStarted?.Invoke(img); HasPicture = true; }
            if (d["rx"] is JsonObject rx) ApplyRx(rx);
            if (d["frequency"] is JsonObject f) ApplyFrequency(f);
            if (d["metric"] is JsonObject me) ApplyMetric(me);
            if (d["status"] is JsonObject st)
                foreach (var slot in new[] { "main", "s1", "s2" })
                    if (st[slot] is JsonObject line) ApplyStatus(slot, line);
        }
        // Everything after the snapshot: streams, the modes, missed text.
        _ = AfterState(c);
    }

    private async Task AfterState(EngineConnection c)
    {
        try
        {
            _scopeAsked = ScopeVisible;
            var streams = new JsonObject
            {
                ["spectrum"] = new JsonObject { ["enabled"] = true, ["loHz"] = 0, ["hiHz"] = 4000, ["every"] = 1 },
                ["images"] = new JsonObject { ["enabled"] = true },
                ["scope"] = new JsonObject { ["enabled"] = ScopeVisible },
            };
            // The IQ window (rows come only while the source is IQ), from an engine that has it.
            if (_caps.Contains("audio.iq"))
                streams["wideband"] = new JsonObject { ["enabled"] = true, ["loHz"] = -4500, ["hiHz"] = 4500, ["every"] = 1 };
            await c.SendAsync("stream.set", streams);
            if (Modes.Count == 0)
            {
                var ml = await c.SendAsync("mode.list");
                if (ml.Json["modes"] is JsonArray arr)
                {
                    var list = arr.OfType<JsonObject>()
                        .Select(m => new ModeInfo(m["name"]?.GetValue<string>() ?? "",
                            m["longName"]?.GetValue<string>() ?? "",
                            m["bandwidthHz"]?.GetValue<double>() ?? 0,
                            m["adifMode"]?.GetValue<string>() ?? "",
                            m["adifSubmode"]?.GetValue<string>() ?? ""))
                        .Where(m => m.Name.Length > 0).ToList();
                    Ui(() => SetModes(list));
                }
            }
            await ReadSigid(c);
            await ReadIqBlanker(c);
            if (SettingsOpen) await Dispatcher.UIThread.InvokeAsync(() => LoadSettings());
            long next = _text.Next(0, "rx");
            var hist = await c.SendAsync("rx.history", next >= 0
                ? new JsonObject { ["fromOffset"] = next }
                : new JsonObject { ["maxChars"] = 20000 });
            if (hist.Ok) Ui(() =>
            {
                var add = _text.Add(0, "rx", hist.Json["offset"]?.GetValue<long>() ?? 0, hist.Json["text"]?.GetValue<string>() ?? "");
                long missed = (hist.Json["missed"]?.GetValue<long>() ?? 0) + add.Missed;
                if (missed > 0) TextArrived?.Invoke($" […{missed} characters not kept by the engine…] ", TextKind.Gap);
                if (add.Text.Length > 0) TextArrived?.Invoke(add.Text, TextKind.Rx);
            });
            var msgs = await c.SendAsync("rx.history", new JsonObject { ["kind"] = "messages", ["max"] = 500 });
            if (msgs.Json["messages"] is JsonArray ma)
                Ui(() => { foreach (var m in ma.OfType<JsonObject>()) AddMessage((JsonObject)m.DeepClone()); });
        }
        catch (ReplyLostException) { }
    }

    // ---- receive text ----

    private void OnRxText(JsonObject e)
    {
        int dec = e["decoder"]?.GetValue<int>() ?? 0;
        var ch = e["channel"]?.GetValue<string>() ?? "rx";
        var add = _text.Add(dec, ch, e["offset"]?.GetValue<long>() ?? 0, e["text"]?.GetValue<string>() ?? "");
        // DominoEX's and THOR's idle text: on its own line, not in the received text
        if (ch == "secondary") { if (add.Text.Length > 0) ShowIdleText(add.Text); return; }
        if (add.Missed > 0) TextArrived?.Invoke($" […{add.Missed} lost…] ", TextKind.Gap);
        if (add.Text.Length == 0) return;
        var kind = ch switch
        {
            "echo" => TextKind.Echo,
            "secondary" => TextKind.Secondary,
            _ => e["style"]?.GetValue<string>() switch
            {
                "xmit" => TextKind.Echo,
                "ctrl" or "skip" => TextKind.Ctrl,
                _ => TextKind.Rx,
            },
        };
        TextArrived?.Invoke(add.Text, kind);
        if (ch == "echo" && dec == 0) NoteEchoed(add.Text);
        if (kind == TextKind.Rx && ch == "rx") CheckTextAlerts(add.Text);
        if (ch == "rx" && kind == TextKind.Rx) CaptureText(add.Text, e["rfHz"]?.GetValue<double>());
    }

    private void OnRxCleared(JsonObject e)
    {
        _text.Cleared(e["decoder"]?.GetValue<int>() ?? 0, e["channel"]?.GetValue<string>() ?? "rx", e["offset"]?.GetValue<long>() ?? 0);
        HideIdleText();
        TextCleared?.Invoke();
    }

    [RelayCommand] private void ClearRx() => Send("rx.clear");

    // ---- messages ----

    public ObservableCollection<MessageRow> Messages { get; } = [];
    [ObservableProperty] private bool _hasPicture;
    /// <summary>The tab on show at the left: 0 Receive, 1 Messages, 2 Picture.</summary>
    [ObservableProperty] private int _rxTab;

    private void OnMessage(JsonObject e)
    {
        // Spotted calls mark the received text; they would bury the other messages in the list.
        if (e["protocol"]?.GetValue<string>() == "spot") { OnSpot(e); return; }
        AddMessage(e);
    }

    private void AddMessage(JsonObject e)
    {
        if (e["protocol"]?.GetValue<string>() == "spot") return;
        if (!_messages.Add(e, out var replaced)) return;
        if (replaced is { } r)
            for (int i = 0; i < Messages.Count; i++)
                if (Messages[i].Id == r) { Messages.RemoveAt(i); break; }
        var fields = e["fields"] is JsonObject f ? string.Join("  ", f.Select(kv => $"{kv.Key}={kv.Value}")) : "";
        long ms = e["timeMs"]?.GetValue<long>() ?? 0;
        var time = ms > 0 ? DateTimeOffset.FromUnixTimeMilliseconds(ms).ToLocalTime().ToString("HH:mm:ss") : "";
        Messages.Insert(0, new MessageRow(e["messageId"]?.GetValue<long>() ?? 0, time,
            e["protocol"]?.GetValue<string>() ?? "", e["kind"]?.GetValue<string>() ?? "",
            e["text"]?.GetValue<string>() ?? "", e["audioHz"]?.GetValue<double>() ?? 0, fields));
        while (Messages.Count > 500) Messages.RemoveAt(Messages.Count - 1);
    }
}
