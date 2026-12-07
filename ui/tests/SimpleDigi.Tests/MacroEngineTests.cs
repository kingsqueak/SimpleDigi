using System.Collections.Concurrent;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Text.Json.Nodes;
using SimpleDigi.Macros;
using SimpleDigi.Protocol;
using Xunit;
using Xunit.Abstractions;

namespace SimpleDigi.Tests;

/// <summary>
/// Macros run by <see cref="MacroRunner"/> against the real engine: what the
/// engine sends (its echo of the transmitted text) is the text TCIdigi sends for
/// the same macro. With the fake TCI server (engine/tests/tci_fake.py) always;
/// on the air only with a go-ahead file, which needs two radios on a dummy
/// load (see <see cref="OnAir"/>). Skipped when the engine is not built.
/// </summary>
public sealed class MacroEngineTests(ITestOutputHelper log)
{
    private static int FreePort()
    {
        var l = new TcpListener(IPAddress.Loopback, 0);
        l.Start();
        int p = ((IPEndPoint)l.LocalEndpoint).Port;
        l.Stop();
        return p;
    }

    private static string? RepoRoot()
    {
        for (var d = new DirectoryInfo(AppContext.BaseDirectory); d != null; d = d.Parent)
            if (File.Exists(Path.Combine(d.FullName, "engine", "tests", "tci_fake.py"))) return d.FullName;
        return null;
    }

    /// <summary>An engine of its own, in a temporary folder, and a connection to it.</summary>
    private sealed class Engine : IAsyncDisposable
    {
        public EngineProcess Proc = null!;
        public EngineConnection Conn = null!;
        public readonly BlockingCollection<JsonObject> Events = [];
        public readonly ConcurrentQueue<JsonObject> All = new();
        public string Dir = "";

        public static async Task<Engine?> Start(string exe)
        {
            var e = new Engine { Dir = Directory.CreateTempSubdirectory("sdmacro-test").FullName };
            var config = Path.Combine(e.Dir, "engine.json");
            e.Proc = new EngineProcess(exe, Path.Combine(e.Dir, "engine.log"));
            await e.Proc.StartAsync(["--config", config, "--port", FreePort().ToString()], CancellationToken.None);
            e.Conn = new EngineConnection();
            e.Conn.EventReceived += j => { e.Events.Add(j); e.All.Enqueue(j); };
            await e.Conn.ConnectAsync(e.Proc.Uri!, EnginePaths.ReadToken(e.Proc.TokenFile!), CancellationToken.None);
            return e;
        }

        public async Task Must(string cmd, JsonObject? f = null)
        {
            var r = await Conn.SendAsync(cmd, f);
            Assert.True(r.Ok, $"{cmd}: {r}");
        }

        public JsonObject Until(Func<JsonObject, bool> pred, double seconds, string what)
        {
            var end = DateTime.UtcNow.AddSeconds(seconds);
            while (DateTime.UtcNow < end)
                if (Events.TryTake(out var e, 200) && pred(e)) return e;
            throw new TimeoutException("no " + what);
        }

        public async ValueTask DisposeAsync()
        {
            await Conn.DisposeAsync();
            await Proc.StopAsync(TimeSpan.FromSeconds(1));
            Proc.Dispose();
            try { Directory.Delete(Dir, true); } catch (IOException) { }
        }
    }

    /// <summary>The runner's host over a real engine connection: the tx state from its events.</summary>
    private sealed class Host : IMacroHost
    {
        private readonly Engine _e;
        public MacroRunner Runner { get; }
        public MacroContext Context = new();
        public readonly List<string> Notes = [];
        public string TxBox = "";
        public int Logged;

        public Host(Engine e)
        {
            _e = e;
            Runner = new MacroRunner(this);
            e.Conn.EventReceived += j =>
            {
                if (j["event"]?.GetValue<string>() != "tx") return;
                if (j["state"]?.GetValue<string>() is { } s) TxState = s;
                if (j["txId"] is JsonValue v && v.TryGetValue<double>(out var id)) TxId = (long)id;
                Runner.TxChanged(TxState, TxId, j["reason"]?.GetValue<string>() ?? "");
            };
        }

        public async Task<MacroReply> CommandAsync(string cmd, JsonObject? fields = null)
        {
            var r = await _e.Conn.SendAsync(cmd, fields);
            return new MacroReply(r.Ok, r.Error, r.Message, r.Json);
        }

        public bool CanTransmit => true;
        public string TxState { get; private set; } = "rx";
        public long? TxId { get; private set; }
        public MacroPlan Expand(string text, bool skipSked) =>
            MacroExpander.Expand(text, new MacroContext
            {
                Call = Context.Call, MyCall = Context.MyCall, MyName = Context.MyName, MyQth = Context.MyQth, MyLocator = Context.MyLocator,
                Counter = Context.Counter, UtcNow = DateTime.UtcNow, SkipSked = skipSked, Zone = TimeZoneInfo.Utc,
            });
        public string Mode => "BPSK31";
        public double CarrierHz => 1500;
        public double HomeHz => 1000;
        public bool Switch(MacroActionKind kind) => false;
        public void AppendToTxBox(string text) => TxBox += text;
        public string TakeTxBox() { var t = TxBox; TxBox = ""; return t; }
        public void ClearTxBox() => TxBox = "";
        public void ClearRx() { }
        public void ClearQso() { }
        public void FillFromGet(string name, string qth, string locator) { }
        public void SetCounter(int value) { }
        public Task<bool> LogContact(string note) { Logged++; return Task.FromResult(true); }
        public void Notify(string text, bool error = false) { lock (Notes) Notes.Add(text); }
    }

    private static string Echo(Engine e, int from) =>
        string.Concat(e.All.Skip(from).Where(j => j["event"]?.GetValue<string>() == "rx.text" && j["channel"]?.GetValue<string>() == "echo")
                                      .Select(j => j["text"]!.GetValue<string>()));

    private static JsonObject TxEnd(Engine e, long? after, double seconds) =>
        e.Until(j => j["event"]?.GetValue<string>() == "tx" && j["state"]?.GetValue<string>() == "rx"
                     && j["txId"] is JsonValue v && v.TryGetValue<double>(out var id) && (after == null || (long)id > after) && j["reason"] != null,
                seconds, "the end of the transmission");

    // A tx event with state rx and a txId, the start of the next one after `after`.
    private static long TxStart(Engine e, long? after, double seconds) =>
        (long)e.Until(j => j["event"]?.GetValue<string>() == "tx" && j["state"]?.GetValue<string>() is "starting" or "tx"
                           && j["txId"] is JsonValue v && v.TryGetValue<double>(out var id) && (after == null || (long)id > after),
                      seconds, "a transmission starting")["txId"]!.GetValue<double>();

    private const string Ans = "<TX>\n\n<CALL> <CALL> de <MYCALL> <MYCALL> kn\n\n<RX>";
    private const string Cq = "<TXRSID:on><TX>\n\nCQ de <MYCALL>\n\n<RX><@TXRSID:off>\n<TIMER:2>";
    private const string IdleCq = "<TX>\n<IDLE:2><ID>CQ de <MYCALL> k<RX>";

    [EngineFact]
    public async Task MacrosOverTheFakeRadio()
    {
        var exe = EnginePaths.FindEngine();
        var root = RepoRoot();
        Assert.True(exe != null && root != null, "no engine, or not run inside the repository");
        int port = FreePort();
        var psi = new System.Diagnostics.ProcessStartInfo("python3")
        {
            ArgumentList = { Path.Combine(root!, "engine", "tests", "tci_fake.py"), "--port", port.ToString() },
            RedirectStandardOutput = true, RedirectStandardError = true,
        };
        System.Diagnostics.Process? fake;
        try { fake = System.Diagnostics.Process.Start(psi); }
        catch (System.ComponentModel.Win32Exception) { Assert.Fail("python3 not found"); return; }
        await using var e = await Engine.Start(exe!);
        try
        {
            Assert.Contains("listening", await fake!.StandardOutput.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(10)));
            await e!.Must("mode.set", new JsonObject { ["mode"] = "BPSK63" });   // RSID is sent in BPSK63, not BPSK31
            await e.Must("audio.open", new JsonObject { ["source"] = "tci", ["host"] = "127.0.0.1", ["port"] = port });
            e.Until(j => j["event"]?.GetValue<string>() == "audio" && j["state"]?.GetValue<string>() == "running", 15, "the fake radio");
            await e.Must("tx.unlock");
            var h = new Host(e) { Context = new MacroContext { Call = "W1AW", MyCall = "N0CALL" } };

            // <TX> ... <RX>: the text TCIdigi sends, then back to receive.
            int n = e.All.Count;
            await h.Runner.Press("ANS", Ans);
            var end = TxEnd(e, null, 60);
            Assert.Equal("done", end["reason"]!.GetValue<string>());
            Assert.Equal("\n\nW1AW W1AW de N0CALL N0CALL kn\n", Echo(e, n).Replace("\r", ""));
            long last = (long)end["txId"]!.GetValue<double>();

            // RSID on for it, off after it, and the macro again 2 s later; cancelled then.
            n = e.All.Count;
            await h.Runner.Press("CQ", Cq);
            end = TxEnd(e, last, 90);
            last = (long)end["txId"]!.GetValue<double>();
            Assert.Equal("\n\nCQ de N0CALL\n", Echo(e, n).Replace("\r", ""));
            e.Until(j => j["event"]?.GetValue<string>() == "settings" && j["key"]?.GetValue<string>() == "modem.TransmitRSid"
                         && j["value"]?.GetValue<bool>() == false, 10, "RSID off after the transmission");
            long again = TxStart(e, last, 10);
            Assert.True(again > last);
            h.Runner.Cancel();           // the operator takes over: the third does not come
            end = TxEnd(e, last, 90);
            last = (long)end["txId"]!.GetValue<double>();
            await Task.Delay(3500);
            Assert.DoesNotContain(e.All.Skip(n), j => j["event"]?.GetValue<string>() == "tx" && j["txId"] is JsonValue v
                                                      && v.TryGetValue<double>(out var id) && (long)id > last);

            // <IDLE:2>: keyed, idling, then the text; <ID> puts the mode's name on the waterfall.
            n = e.All.Count;
            var t0 = DateTime.UtcNow;
            await h.Runner.Press("CQ idle", IdleCq);
            end = TxEnd(e, last, 90);
            Assert.Equal("CQ de N0CALL k", Echo(e, n).Replace("\r", ""));
            Assert.True(DateTime.UtcNow - t0 > TimeSpan.FromSeconds(4), "idle and mode ID took time on the air");

            // What was typed ahead in the box goes out before the macro's own text.
            last = (long)end["txId"]!.GetValue<double>();
            n = e.All.Count;
            h.TxBox = "typed ahead ";
            await h.Runner.Press("ANS", Ans);
            end = TxEnd(e, last, 60);
            Assert.Equal("typed ahead \n\nW1AW W1AW de N0CALL N0CALL kn\n", Echo(e, n).Replace("\r", ""));
            Assert.Equal("", h.TxBox);

            // <TX> without <RX> stays on the air: words typed then follow, and a
            // macro with <RX> (the box's last word ahead of it) ends it.
            last = (long)end["txId"]!.GetValue<double>();
            n = e.All.Count;
            await h.Runner.Press("Tx", "<TX>W1AW de N0CALL ");
            long live = TxStart(e, last, 10);
            Assert.True((await h.CommandAsync("tx.send", new JsonObject { ["text"] = "name is Chris " })).Ok);
            await Task.Delay(1500);
            Assert.Equal(live, h.TxId);
            Assert.NotEqual("rx", h.TxState);
            h.TxBox = "73";
            await h.Runner.Press("Rx", " sk<RX>");
            end = TxEnd(e, last, 90);
            Assert.Equal("stopped", end["reason"]!.GetValue<string>());
            Assert.Equal("W1AW de N0CALL name is Chris 73 sk", Echo(e, n).Replace("\r", ""));
            log.WriteLine(string.Join("\n", h.Notes));
        }
        finally
        {
            try { fake!.Kill(); } catch (InvalidOperationException) { }
            fake?.Dispose();
        }
    }

    /// <summary>
    /// On the air, into a dummy load: the Anan (SimpleHPSDR, TCI 127.0.0.1:50001)
    /// as an I/Q source sends the macros at 14.068 500 MHz; the SunSDR2 DX
    /// (ExpertSDR3, TCI 127.0.0.1:40001, dial 14.067 MHz DIGU) decodes them. Only
    /// with the operator's go-ahead that the radios are on the dummy load: a file
    /// made just before the run, named by SIMPLEDIGI_ONAIR (see
    /// <see cref="OnAirFactAttribute"/>). SIMPLEDIGI_ONAIR_MDF: a macro file whose
    /// macros are sent as well (TX ones only), SIMPLEDIGI_ONAIR_CALL the call in them.
    /// </summary>
    [OnAirFact]
    public async Task OnAir()
    {
        var go = OnAirFactAttribute.GoFile;
        Assert.NotNull(go);
        File.Delete(go!);   // one run for each go-ahead
        var exe = EnginePaths.FindEngine();
        Assert.NotNull(exe);
        const double centre = 14_068_000, rf = 14_068_500, dial = 14_067_000;
        var call = Environment.GetEnvironmentVariable("SIMPLEDIGI_ONAIR_CALL") ?? "N0CALL";
        await using var a = await Engine.Start(exe!);
        await using var b = await Engine.Start(exe!);
        // B, the receiver: audio at the dial, BPSK31 at 1500 Hz with AFC.
        await b!.Must("audio.open", new JsonObject { ["source"] = "tci", ["host"] = "127.0.0.1", ["port"] = 40001 });
        b.Until(j => j["event"]?.GetValue<string>() == "audio" && j["state"]?.GetValue<string>() == "running", 15, "the Sun");
        await b.Must("rig.set", new JsonObject { ["frequencyHz"] = dial, ["modulation"] = "DIGU" });
        await b.Must("mode.set", new JsonObject { ["mode"] = "BPSK31" });
        await b.Must("rx.set", new JsonObject { ["carrierHz"] = rf - dial, ["afc"] = true });
        // A, the transmitter: the Anan's I/Q window, the decoder on rf, -30 dB.
        await a!.Must("audio.open", new JsonObject { ["source"] = "tci", ["host"] = "127.0.0.1", ["port"] = 50001, ["kind"] = "iq" });
        a.Until(j => j["event"]?.GetValue<string>() == "audio" && j["state"]?.GetValue<string>() == "running" && j["centerRfHz"] is JsonValue, 20, "the Anan's I/Q");
        await a.Must("rig.set", new JsonObject { ["modulation"] = "DIGU" });
        await a.Must("rig.set", new JsonObject { ["centerRfHz"] = centre });
        await a.Must("mode.set", new JsonObject { ["mode"] = "BPSK31" });
        await a.Must("rx.set", new JsonObject { ["rfHz"] = rf, ["afc"] = false });
        await a.Must("settings.set", new JsonObject { ["key"] = "modem.myCall", ["value"] = call });
        int failures = 0;
        var h = default(Host);
        try
        {
            await a.Must("tx.unlock");
            await a.Must("tx.set", new JsonObject { ["levelDb"] = -30 });
            h = new Host(a) { Context = new MacroContext { Call = "W1AW", MyCall = call, MyName = "Op", MyQth = "Anytown", MyLocator = "FN42AA", Counter = 1 } };

            var macros = new List<(string label, string text)> { ("ANS", Ans), ("CQ idle", IdleCq) };
            if (Environment.GetEnvironmentVariable("SIMPLEDIGI_ONAIR_MDF") is { Length: > 0 } mdf)
                foreach (var m in Mdf.Parse(File.ReadAllText(mdf)).Where(m => !m.IsEmpty && m.Text.Contains("<TX>", StringComparison.OrdinalIgnoreCase)
                                                                                  && m.Text.Contains("<RX>", StringComparison.OrdinalIgnoreCase)))
                    macros.Add((Mdf.ButtonLabel(m.Label), System.Text.RegularExpressions.Regex.Replace(m.Text, "<TIMER:[^>]*>", "<COMMENT:once>",
                        System.Text.RegularExpressions.RegexOptions.IgnoreCase)));   // one run each: <TIMER:> becomes a comment, which takes the same newline

            long? last = null;
            foreach (var (label, text) in macros)
            {
                var want = h.Expand(text, false).Text;
                int na = a.All.Count, nb = b.All.Count;
                await h.Runner.Press(label, text);
                var end = TxEnd(a, last, 180);
                last = (long)end["txId"]!.GetValue<double>();
                await Task.Delay(2500);   // the receiver's last characters
                var sent = Echo(a, na).Replace("\r", "");
                var heard = string.Concat(b.All.Skip(nb).Where(j => j["event"]?.GetValue<string>() == "rx.text" && j["channel"]?.GetValue<string>() == "rx")
                                                      .Select(j => j["text"]!.GetValue<string>()));
                static string Words(string s) => string.Join(' ', s.Split([' ', '\n', '\r', '\t'], StringSplitOptions.RemoveEmptyEntries));
                bool same = sent == want, decoded = Words(heard).Contains(Words(want), StringComparison.Ordinal);
                if (!same || !decoded) failures++;
                log.WriteLine($"{label}: reason {end["reason"]}, rf {end["rfHz"]}; sent as TCIdigi would: {same}; decoded on the Sun: {decoded}");
                log.WriteLine($"  want  {System.Text.Json.JsonSerializer.Serialize(want)}");
                log.WriteLine($"  sent  {System.Text.Json.JsonSerializer.Serialize(sent)}");
                log.WriteLine($"  heard {System.Text.Json.JsonSerializer.Serialize(heard)}");
            }
        }
        finally
        {
            // Also after a failed assert: nothing stays keyed.
            await a.Conn.SendAsync("tx.abort");
            await a.Conn.SendAsync("tx.lock");
        }
        log.WriteLine(string.Join("\n", h!.Notes));
        Assert.Equal(0, failures);
    }
}
