using System.Collections.Concurrent;
using System.Net;
using System.Net.Sockets;
using System.Text.Json.Nodes;
using SimpleDigi.Protocol;
using Xunit;
using Xunit.Abstractions;

namespace SimpleDigi.Tests;

/// <summary>
/// Against the real engine (build/engine/simpledigi-engine, or $SIMPLEDIGI_ENGINE),
/// with its own settings file in a temporary directory and a recording from
/// tests/corpus as the audio source. No radio: nothing here can transmit.
/// Skipped (passes with a note) when the engine has not been built.
/// </summary>
public sealed class EngineTests(ITestOutputHelper log) : IAsyncLifetime
{
    private EngineProcess? _engine;
    private string _dir = "";
    private Uri? _uri;
    private string? _token;

    private static string? RepoRoot()
    {
        for (var d = new DirectoryInfo(AppContext.BaseDirectory); d != null; d = d.Parent)
            if (File.Exists(Path.Combine(d.FullName, "tests", "corpus", "clean", "BPSK31.wav"))) return d.FullName;
        return null;
    }

    private static int FreePort()
    {
        var l = new TcpListener(IPAddress.Loopback, 0);
        l.Start();
        int p = ((IPEndPoint)l.LocalEndpoint).Port;
        l.Stop();
        return p;
    }

    public async Task InitializeAsync()
    {
        var exe = EnginePaths.FindEngine();
        if (exe == null) { log.WriteLine("simpledigi-engine not built: skipped"); return; }
        _dir = Directory.CreateTempSubdirectory("sdui-test").FullName;
        var config = Path.Combine(_dir, "engine.json");
        _engine = new EngineProcess(exe, Path.Combine(_dir, "engine.log"));
        await _engine.StartAsync(["--config", config, "--port", FreePort().ToString()], CancellationToken.None);
        _uri = _engine.Uri;
        _token = EnginePaths.ReadToken(_engine.TokenFile!);
        Assert.NotNull(_token);
        Assert.Equal(EnginePaths.TokenFor(config), _engine.TokenFile);
    }

    public async Task DisposeAsync()
    {
        if (_engine == null) return;
        await _engine.StopAsync(TimeSpan.FromSeconds(1));
        _engine.Dispose();
        try { Directory.Delete(_dir, true); } catch (IOException) { }
    }

    [Fact]
    public async Task MonitorMayNotChangeAnything()
    {
        if (_engine == null) return;
        var events = new BlockingCollection<JsonObject>();
        await using var c = new EngineConnection();
        c.EventReceived += events.Add;
        await c.ConnectAsync(_uri!, null, CancellationToken.None);
        var hello = Next(events, "hello");
        Assert.Equal("monitor", hello["role"]!.GetValue<string>());
        Assert.Equal(2, hello["version"]!.GetValue<int>());
        var r = await c.SendAsync("mode.set", new JsonObject { ["mode"] = "RTTY" });
        Assert.Equal("not_authorized", r.Error);
        Assert.True((await c.SendAsync("mode.list")).Ok);
    }

    [Fact]
    public async Task WrongTokenIsRefused()
    {
        if (_engine == null) return;
        await using var c = new EngineConnection();
        await Assert.ThrowsAnyAsync<Exception>(() => c.ConnectAsync(_uri!, new string('0', 64), CancellationToken.None));
    }

    /// <summary>What the settings window does: the pages from the engine, a
    /// change, the event another window would get, and the value read back.</summary>
    [Fact]
    public async Task SettingsPagesComeFromTheEngine()
    {
        if (_engine == null) return;
        var events = new BlockingCollection<JsonObject>();
        await using var c = new EngineConnection();
        c.EventReceived += events.Add;
        await c.ConnectAsync(_uri!, _token, CancellationToken.None);
        Next(events, "state");

        var list = SettingsList.Parse((await c.SendAsync("settings.list")).Json);
        Assert.Equal(["engine", "general"], list.Pages.Take(2).Select(p => p.Id));
        foreach (var id in new[] { "psk", "rtty", "cw", "rsid", "sigid" }) Assert.Contains(list.Pages, p => p.Id == id);
        // Every setting has a page or is unused, and no page is a wall of everything.
        Assert.All(list.Settings, s => Assert.True(s.Group == SettingsList.Unused || list.Pages.Any(p => p.Id == s.Group), s.Key));
        Assert.All(list.Pages, p => Assert.InRange(list.On(p.Id).Count(), 0, 120));
        Assert.Contains(list.On("engine"), s => s.Key == "engine.tciHost");
        log.WriteLine(string.Join(", ", list.Pages.Select(p => $"{p.Title} {list.On(p.Id).Count()}")));

        var shift = list.On("rtty").Single(s => s.Key == "modem.rtty_shift");
        Assert.Equal("170 Hz", shift.Choices.Single(ch => SettingsList.Same(ch.Value, shift.Value)).Label);
        var wide = shift.Choices.Single(ch => ch.Label == "850 Hz");
        Assert.True((await c.SendAsync("settings.set", new JsonObject { ["key"] = shift.Key, ["value"] = wide.Value.DeepClone() })).Ok);
        var e = Next(events, "settings");
        Assert.Equal(shift.Key, e["key"]!.GetValue<string>());
        var again = SettingsList.Parse((await c.SendAsync("settings.list", new JsonObject { ["prefix"] = "modem.rtty_shift" })).Json);
        Assert.True(SettingsList.Same(again.Settings.Single(s => s.Key == shift.Key).Value, wide.Value));
        // A value of the wrong type is refused with words for the user.
        var bad = await c.SendAsync("settings.set", new JsonObject { ["key"] = shift.Key, ["value"] = "wide" });
        Assert.Equal("bad_request", bad.Error);
        Assert.False(string.IsNullOrEmpty(bad.Message));
    }

    /// <summary>What the UI does at start: hello, state, modes, streams, a
    /// recording as the source, then decoded text and spectrum rows arrive.</summary>
    [Fact]
    public async Task DecodesARecording()
    {
        if (_engine == null) return;
        var root = RepoRoot();
        Assert.NotNull(root);
        var events = new BlockingCollection<JsonObject>();
        int rows = 0;
        await using var c = new EngineConnection();
        c.EventReceived += events.Add;
        c.FrameReceived += f => { if (f is SpectrumRow { Bins.Length: > 0 }) Interlocked.Increment(ref rows); };
        await c.ConnectAsync(_uri!, _token, CancellationToken.None);
        var hello = Next(events, "hello");
        Assert.Equal("control", hello["role"]!.GetValue<string>());
        var state = Next(events, "state");
        Assert.True(state["tx"]!["locked"]!.GetValue<bool>());   // the engine always starts locked

        var modes = await c.SendAsync("mode.list");
        Assert.Contains(modes.Json["modes"]!.AsArray(), m => m!["name"]!.GetValue<string>() == "BPSK31");
        Assert.True((await c.SendAsync("stream.set", new JsonObject
        {
            ["spectrum"] = new JsonObject { ["enabled"] = true, ["loHz"] = 0, ["hiHz"] = 4000, ["every"] = 1 },
        })).Ok);
        Assert.True((await c.SendAsync("mode.set", new JsonObject { ["mode"] = "BPSK31" })).Ok);
        // The click-to-tune command: the carrier of the recording, and AFC on.
        Assert.True((await c.SendAsync("rx.set", new JsonObject { ["carrierHz"] = 2985, ["afc"] = true, ["squelch"] = false })).Ok);
        var path = Path.Combine(root!, "tests", "corpus", "clean", "BPSK31.wav");
        Assert.True((await c.SendAsync("audio.open", new JsonObject { ["source"] = "wav", ["path"] = path, ["pace"] = "fast" })).Ok);

        var text = new System.Text.StringBuilder();
        var deadline = DateTime.UtcNow.AddSeconds(20);
        bool ended = false, sawRx = false;
        while (DateTime.UtcNow < deadline && !ended)
        {
            if (!events.TryTake(out var e, 500)) continue;
            switch (e["event"]?.GetValue<string>())
            {
                case "rx.text" when e["channel"]?.GetValue<string>() == "rx":
                    text.Append(e["text"]!.GetValue<string>());
                    break;
                case "rx" when e["carrierHz"]?.GetValue<double>() == 2985:
                    sawRx = true;
                    break;
                case "audio" when e["state"]?.GetValue<string>() == "ended":
                    ended = true;
                    break;
            }
        }
        log.WriteLine($"decoded: {text}");
        Assert.True(ended, "the recording did not end");
        Assert.True(sawRx, "no rx event for the new carrier");
        Assert.True(rows > 10, $"only {rows} spectrum rows");
        Assert.True(text.Length > 40, $"little text decoded: '{text}'");

        // rx.history gives back what the events gave, by offset.
        var store = new TextStore();
        var h = await c.SendAsync("rx.history");
        var got = store.Add(0, "rx", h.Json["offset"]!.GetValue<long>(), h.Json["text"]!.GetValue<string>());
        Assert.EndsWith(text.ToString()[^20..], got.Text);
    }

    /// <summary>An engine can run more decoders than the one this UI shows
    /// (decoder.create, PROTOCOL.md "Decoders"). Their events carry
    /// their number, the snapshot lists them, and decoder 0 is always there.</summary>
    [Fact]
    public async Task ASecondDecoderIsToldApart()
    {
        if (_engine == null) return;
        var events = new BlockingCollection<JsonObject>();
        await using var c = new EngineConnection();
        c.EventReceived += events.Add;
        await c.ConnectAsync(_uri!, _token, CancellationToken.None);
        Next(events, "state");
        Assert.True((await c.SendAsync("mode.set", new JsonObject { ["mode"] = "BPSK31" })).Ok);
        var made = await c.SendAsync("decoder.create", new JsonObject { ["mode"] = "BPSK63", ["carrierHz"] = 1800 });
        Assert.True(made.Ok);
        int n = made.Json["decoder"]!.GetValue<int>();
        Assert.NotEqual(0, n);
        var created = Next(events, "decoder.created");
        Assert.Equal(n, created["decoder"]!.GetValue<int>());
        Assert.Equal("BPSK63", created["mode"]!.GetValue<string>());
        var mode = Next(events, "mode");                       // the new decoder's, with its number
        Assert.Equal(n, mode["decoder"]!.GetValue<int>());

        var st = await c.SendAsync("state.get");
        var ds = st.Json["state"]!["decoders"]!.AsArray();
        Assert.Equal(2, ds.Count);
        var d0 = ds.OfType<JsonObject>().First(x => x["decoder"]!.GetValue<int>() == 0);
        Assert.Equal("BPSK31", d0["mode"]!["mode"]!.GetValue<string>());   // decoder 0 is as it was
        // A mode that is not modernised runs as decoder 0 only.
        var no = await c.SendAsync("decoder.create", new JsonObject { ["mode"] = "WEFAX576", ["carrierHz"] = 1500 });
        Assert.False(no.Ok);
        Assert.Equal("not_implemented", no.Error);

        Assert.True((await c.SendAsync("decoder.destroy", new JsonObject { ["decoder"] = n })).Ok);
        Assert.Equal(n, Next(events, "decoder.destroyed")["decoder"]!.GetValue<int>());
        st = await c.SendAsync("state.get");
        Assert.Single(st.Json["state"]!["decoders"]!.AsArray());
    }

    /// <summary>What the UI does with a wideband IQ source, against the fake
    /// TCI server (engine/tests/tci_fake.py, which needs python3): the window's
    /// centre and its rows, a carrier where the fake put it, tuning by RF
    /// frequency, moving the centre and iq.swap. Receive only.</summary>
    [Fact]
    public async Task WidebandIqWindow()
    {
        if (_engine == null) return;
        var root = RepoRoot();
        Assert.NotNull(root);
        int port = FreePort();
        const double centre = 14_071_000, tone = 14_072_500;
        var psi = new System.Diagnostics.ProcessStartInfo("python3")
        {
            ArgumentList = { Path.Combine(root!, "engine", "tests", "tci_fake.py"), "--port", port.ToString(), "--tone", tone.ToString(System.Globalization.CultureInfo.InvariantCulture) },
            RedirectStandardOutput = true, RedirectStandardError = true,
        };
        System.Diagnostics.Process? fake;
        try { fake = System.Diagnostics.Process.Start(psi); }
        catch (System.ComponentModel.Win32Exception) { log.WriteLine("python3 not found: skipped"); return; }
        Assert.NotNull(fake);
        try
        {
            Assert.Contains("listening", await fake!.StandardOutput.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(10)));
            var events = new BlockingCollection<JsonObject>();
            var rows = new BlockingCollection<SpectrumRow>();
            await using var c = new EngineConnection();
            c.EventReceived += events.Add;
            c.FrameReceived += f => { if (f is SpectrumRow { IsWideband: true } r) rows.Add(r); };
            await c.ConnectAsync(_uri!, _token, CancellationToken.None);
            var hello = Next(events, "hello");
            Assert.Contains(hello["capabilities"]!.AsArray(), x => x!.GetValue<string>() == "audio.iq");
            Assert.True((await c.SendAsync("stream.set", new JsonObject
            {
                ["wideband"] = new JsonObject { ["enabled"] = true, ["loHz"] = -4500, ["hiHz"] = 4500, ["every"] = 1 },
            })).Ok);
            Assert.True((await c.SendAsync("mode.set", new JsonObject { ["mode"] = "BPSK31" })).Ok);
            Assert.True((await c.SendAsync("audio.open", new JsonObject
            {
                ["source"] = "tci", ["kind"] = "iq", ["host"] = "127.0.0.1", ["port"] = port,
            })).Ok);
            var audio = Until(events, e => e["event"]?.GetValue<string>() == "audio" && e["state"]?.GetValue<string>() == "running"
                && e["centerRfHz"]?.GetValue<double>() == centre, 15, "the IQ source running with its centre");
            Assert.Equal("iq", audio["kind"]!.GetValue<string>());
            Assert.Equal(9000, audio["spanHz"]!.GetValue<int>());
            Assert.False(audio["iqSwap"]!.GetValue<bool>());

            // A settled row: the fake's carrier is the peak, at its frequency.
            SpectrumRow? row = null;
            for (int i = 0; i < 30 && rows.TryTake(out var r, 2000); i++) row = r;
            Assert.NotNull(row);
            Assert.Equal(-4500, row!.StartHz);
            Assert.Equal(9000, row.Bins.Length);
            int peak = Array.IndexOf(row.Bins, row.Bins.Max());
            Assert.InRange(row.RfHz(row.BinHz(peak))!.Value, tone - 2, tone + 2);

            // Tuning by RF frequency: the rx event says it back.
            Assert.True((await c.SendAsync("rx.set", new JsonObject { ["rfHz"] = 14_072_400, ["afc"] = false })).Ok);
            Until(events, e => e["event"]?.GetValue<string>() == "rx" && e["rfHz"]?.GetValue<double>() == 14_072_400, 5, "rx at 14072400");
            var outside = await c.SendAsync("rx.set", new JsonObject { ["rfHz"] = centre + 6000 });
            Assert.Equal("out_of_range", outside.Error);

            // The window moves inside the stream (the radio is not retuned); the decoder keeps its frequency.
            Assert.True((await c.SendAsync("rig.set", new JsonObject { ["centerRfHz"] = centre + 1000 })).Ok);
            var moved = Until(events, e => e["event"]?.GetValue<string>() == "audio" && e["centerRfHz"]?.GetValue<double>() == centre + 1000, 5, "the new centre");
            // A 48 kHz stream reaches 17100 Hz either side of the radio's centre.
            Assert.Equal(centre - 17_100, moved["centerMinHz"]!.GetValue<double>());
            Assert.Equal(centre + 17_100, moved["centerMaxHz"]!.GetValue<double>());
            Assert.Equal("out_of_range", (await c.SendAsync("rig.set", new JsonObject { ["centerRfHz"] = centre + 20_000 })).Error);
            Assert.True((await c.SendAsync("audio.set", new JsonObject { ["iqSwap"] = true })).Ok);
            Until(events, e => e["event"]?.GetValue<string>() == "audio" && e["iqSwap"]?.GetValue<bool>() == true, 5, "iqSwap on");
            Assert.True((await c.SendAsync("audio.set", new JsonObject { ["iqSwap"] = false })).Ok);
            var st = await c.SendAsync("state.get");
            Assert.Equal(14_072_400, st.Json["state"]!["decoders"]![0]!["rx"]!["rfHz"]!.GetValue<double>());
        }
        finally
        {
            try { fake!.Kill(); } catch (InvalidOperationException) { }
            fake?.Dispose();
        }
    }

    private static JsonObject Until(BlockingCollection<JsonObject> q, Func<JsonObject, bool> pred, double seconds, string what)
    {
        var deadline = DateTime.UtcNow.AddSeconds(seconds);
        while (DateTime.UtcNow < deadline)
            if (q.TryTake(out var e, 200) && pred(e)) return e;
        throw new TimeoutException("no " + what);
    }

    private static JsonObject Next(BlockingCollection<JsonObject> q, string name)
    {
        var deadline = DateTime.UtcNow.AddSeconds(5);
        while (DateTime.UtcNow < deadline)
            if (q.TryTake(out var e, 200) && e["event"]?.GetValue<string>() == name) return e;
        throw new TimeoutException("no " + name);
    }
}
