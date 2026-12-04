using System.Net;
using System.Net.Sockets;
using System.Text;
using SimpleDigi.Online;
using Xunit;

namespace SimpleDigi.Tests;

public class ClusterTests
{
    private static readonly DateTime Now = new(2026, 12, 4, 18, 40, 0, DateTimeKind.Utc);

    private static readonly string[] Modes =
    [
        "CW", "BPSK31", "BPSK63", "BPSK63F", "BPSK125", "QPSK31", "8PSK250F", "RTTY", "MFSK16", "MFSK32", "MFSK64L",
        "OLIVIA", "OLIVIA-8/500", "OLIVIA-16/1K", "OLIVIA-32/1K", "CONTESTIA", "Cont-4/250", "MT63-1KL", "MT63-2KS",
        "THOR16", "THOR22", "DOMX11", "DOMEX4", "FELDHELL", "THROB1", "FSQ", "IFKP", "NAVTEX", "SITORB", "SCAMPFSK",
    ];

    [Theory]
    // DX Spider, with a skimmer's "-#" and a locator after the time
    [InlineData("DX de W3LPL-#:   14080.0  K1ABC        RTTY 15 dB 45 BPS CQ           1832Z FN42",
        "W3LPL-#", 14_080_000, "K1ABC", "RTTY 15 dB 45 BPS CQ", 18, 32, "FN42")]
    // CC Cluster
    [InlineData("DX de KB8O:      14240.0  D66D         up 10 59 Ohio                  2059Z EN81",
        "KB8O", 14_240_000, "D66D", "up 10 59 Ohio", 20, 59, "EN81")]
    // no locator, a bell already taken out, lower case
    [InlineData("dx de n3zv:      10147.0  an400g       RTTY                           2220Z",
        "N3ZV", 10_147_000, "AN400G", "RTTY", 22, 20, "")]
    // no comment at all
    [InlineData("DX de W4DL:      18082.0  V44KAI                                      2220Z",
        "W4DL", 18_082_000, "V44KAI", "", 22, 20, "")]
    // fldigi's own spot: the hertz below 100 in [nn]
    [InlineData("DX de K1TST:     14070.5  DL1ABC       BPSK31 [37] cq                 1835Z",
        "K1TST", 14_070_537, "DL1ABC", "BPSK31 [37] cq", 18, 35, "")]
    // a call with a slash, the frequency glued to the colon
    [InlineData("DX de G4ABC:7038.2  EA8/DL2XYZ  PSK31 tnx                  1801Z",
        "G4ABC", 7_038_200, "EA8/DL2XYZ", "PSK31 tnx", 18, 1, "")]
    public void Reads_a_live_spot(string line, string spotter, double hz, string call, string comment, int h, int m, string loc)
    {
        var s = DxSpotParser.Parse(line, Now);
        Assert.NotNull(s);
        Assert.Equal(spotter, s.Spotter);
        Assert.Equal(hz, s.FrequencyHz);
        Assert.Equal(call, s.Call);
        Assert.Equal(comment, s.Comment);
        Assert.Equal(loc, s.Locator);
        // 22:20 is later than now (18:40): yesterday's
        var day = h * 60 + m > 18 * 60 + 50 ? Now.Date.AddDays(-1) : Now.Date;
        Assert.Equal(day + new TimeSpan(h, m, 0), s.TimeUtc);
    }

    [Theory]
    [InlineData("  14074.0  JA1XYZ       4-Dec-2026 1830Z  FT8 -12dB              <W1AW>", 14_074_000, "JA1XYZ", "FT8 -12dB", "W1AW")]
    [InlineData("14070.6  DL1ABC      04-Dec-2026 1729Z  PSK31 cq                 <G4ABC>", 14_070_600, "DL1ABC", "PSK31 cq", "G4ABC")]
    [InlineData(" 7080.0  K2XX         3-Dec-2026 2359Z                             <N1RX-#>", 7_080_000, "K2XX", "", "N1RX-#")]
    public void Reads_a_show_dx_line(string line, double hz, string call, string comment, string spotter)
    {
        var s = DxSpotParser.Parse(line, Now);
        Assert.NotNull(s);
        Assert.Equal(hz, s.FrequencyHz);
        Assert.Equal(call, s.Call);
        Assert.Equal(comment, s.Comment);
        Assert.Equal(spotter, s.Spotter);
    }

    [Theory]
    [InlineData("")]
    [InlineData("N0CALL de VE7CC-1 04-Dec-2026 1840Z dxspider >")]
    [InlineData("Hello Op, this is VE7CC-1 in Vancouver")]
    [InlineData("WWV de W0MU <18>:   SFI=128, A=5, K=1, No Storms -> No Storms")]
    [InlineData("To ALL de W1AW: QST")]
    public void Other_lines_are_not_spots(string line) => Assert.Null(DxSpotParser.Parse(line, Now));

    [Theory]
    [InlineData("PSK31 cq", 14_070_500, SpotKind.Ours, "BPSK31", "PSK31")]
    [InlineData("bpsk-63 up 1", 14_070_500, SpotKind.Ours, "BPSK63", "PSK63")]
    [InlineData("psk63f", 14_070_500, SpotKind.Ours, "BPSK63F", "PSK63F")]
    [InlineData("QPSK31", 14_070_500, SpotKind.Ours, "QPSK31", "QPSK31")]
    [InlineData("8PSK250F nbems", 7_065_000, SpotKind.Ours, "8PSK250F", "8PSK250F")]
    [InlineData("RTTY 15 dB 45 BPS CQ", 14_080_000, SpotKind.Ours, "RTTY", "RTTY")]
    [InlineData("Olivia 8/500 cq", 14_072_500, SpotKind.Ours, "OLIVIA-8/500", "OLIVIA-8/500")]
    [InlineData("OLIVIA 16-1000", 14_072_500, SpotKind.Ours, "OLIVIA-16/1K", "OLIVIA-16/1K")]
    [InlineData("OL32/1K", 14_072_500, SpotKind.Ours, "OLIVIA-32/1K", "OLIVIA-32/1K")]
    [InlineData("olivia", 14_072_500, SpotKind.Ours, "OLIVIA-8/500", "OLIVIA-8/500")]
    [InlineData("Contestia 4/250", 14_072_500, SpotKind.Ours, "Cont-4/250", "Cont-4/250")]
    [InlineData("MT63 net", 7_036_000, SpotKind.Ours, "MT63-1KL", "MT63-1KL")]
    [InlineData("mt63-2ks", 7_036_000, SpotKind.Ours, "MT63-2KS", "MT63-2KS")]
    [InlineData("MFSK-32 sstv pic", 14_072_000, SpotKind.Ours, "MFSK32", "MFSK32")]
    [InlineData("MFSK", 14_072_000, SpotKind.Ours, "MFSK16", "MFSK16")]
    [InlineData("THOR 22", 3_583_000, SpotKind.Ours, "THOR22", "THOR22")]
    [InlineData("DominoEX 4", 3_583_000, SpotKind.Ours, "DOMEX4", "DOMEX4")]
    [InlineData("domino", 3_583_000, SpotKind.Ours, "DOMX11", "DOMX11")]
    [InlineData("Feld Hell club", 3_583_000, SpotKind.Ours, "FELDHELL", "FELDHELL")]
    [InlineData("FSQ", 7_104_000, SpotKind.Ours, "FSQ", "FSQ")]
    [InlineData("FT8 -12dB", 14_075_100, SpotKind.OtherDigital, "", "FT8")]
    [InlineData("ft-4 tnx", 14_081_000, SpotKind.OtherDigital, "", "FT4")]
    [InlineData("JS8Call", 7_079_000, SpotKind.OtherDigital, "", "JS8CALL")]
    [InlineData("CW 23 dB 25 WPM CQ", 14_025_000, SpotKind.Other, "CW", "CW")]
    [InlineData("up 5 59 Ohio", 14_240_000, SpotKind.Other, "", "")]
    [InlineData("SSB", 14_195_000, SpotKind.Other, "", "SSB")]
    [InlineData("", 14_075_500, SpotKind.OtherDigital, "", "FT8?")]
    [InlineData("tnx qso", 14_071_000, SpotKind.DataBand, "", "")]
    [InlineData("", 14_025_000, SpotKind.Other, "", "")]
    public void Finds_the_mode(string comment, double hz, SpotKind kind, string mode, string label)
    {
        var g = SpotModes.Classify(comment, hz, Modes);
        Assert.Equal(kind, g.Kind);
        Assert.Equal(mode, g.Mode);
        Assert.Equal(label, g.Label);
    }

    [Fact]
    public void A_mode_the_engine_lacks_is_not_offered()
    {
        var g = SpotModes.Classify("PSK1000", 14_070_000, ["BPSK31"]);
        Assert.NotEqual(SpotKind.Ours, g.Kind);
        Assert.Equal("", g.Mode);
    }

    [Theory]
    [InlineData(SpotKind.Ours, SpotFilter.Ours, true)]
    [InlineData(SpotKind.DataBand, SpotFilter.Ours, true)]
    [InlineData(SpotKind.OtherDigital, SpotFilter.Ours, false)]
    [InlineData(SpotKind.Other, SpotFilter.Ours, false)]
    [InlineData(SpotKind.OtherDigital, SpotFilter.Digital, true)]
    [InlineData(SpotKind.Other, SpotFilter.Digital, false)]
    [InlineData(SpotKind.Other, SpotFilter.All, true)]
    public void Filters(SpotKind kind, SpotFilter filter, bool shows) => Assert.Equal(shows, SpotModes.Shows(kind, filter));

    [Fact]
    public void Rtty_is_spotted_on_its_mark()
    {
        Assert.Equal(14_079_915, SpotModes.SignalCentreHz(14_080_000, "RTTY"));
        Assert.Equal(14_070_500, SpotModes.SignalCentreHz(14_070_500, "BPSK31"));
    }

    [Fact]
    public void Telnet_options_are_refused_and_taken_out()
    {
        var t = new TelnetFilter();
        // IAC DO ECHO, "lo", IAC WILL SGA, IAC SB NAWS .. IAC SE, "gin", IAC IAC (a 255 byte) split across feeds
        var (d1, r1) = t.Feed([255, 253, 1, (byte)'l', (byte)'o', 255, 251, 3, 255, 250, 31, 0, 80, 255]);
        var (d2, r2) = t.Feed([240, (byte)'g', (byte)'i', (byte)'n', 255, 255]);
        Assert.Equal("login", Encoding.Latin1.GetString([.. d1, .. d2]).TrimEnd('\xff'));
        Assert.Equal(255, d2[^1]);
        Assert.Equal(new byte[] { 255, 252, 1, 255, 254, 3 }, r1);
        Assert.Empty(r2);
    }

    /// <summary>A cluster on loopback: a banner, the login and password prompts, spots.</summary>
    private sealed class FakeCluster : IDisposable
    {
        private readonly TcpListener _l = new(IPAddress.Loopback, 0);
        public int Port => ((IPEndPoint)_l.LocalEndpoint).Port;
        public List<string> Heard { get; } = [];
        public int Accepted;
        public FakeCluster() => _l.Start();

        /// <summary>Serves one connection: banner, login, maybe password, spots, then closes when told.</summary>
        public async Task Serve(bool password, Func<NetworkStream, Task> then)
        {
            using var c = await _l.AcceptTcpClientAsync();
            Interlocked.Increment(ref Accepted);
            var s = c.GetStream();
            var rd = new StreamReader(s, Encoding.Latin1);
            async Task Say(string text) => await s.WriteAsync(Encoding.Latin1.GetBytes(text));
            await s.WriteAsync(new byte[] { 255, 253, 24 });   // IAC DO TERMINAL-TYPE
            await Say("Greetings from the TEST cluster.\r\nPlease enter your call: \r\n\r\nlogin: ");
            Heard.Add((await rd.ReadLineAsync() ?? "").Replace("\xff\xfc\x18", "", StringComparison.Ordinal));   // the client's WONT
            if (password)
            {
                await Say("password: ");
                Heard.Add(await rd.ReadLineAsync() ?? "");
            }
            await Say("Hello Op\r\nN0CALL de TEST 04-Dec-2026 1840Z >\r\n");
            await then(s);
        }

        public void Dispose() => _l.Stop();
    }

    private static async Task<T> Within<T>(TaskCompletionSource<T> tcs) => await tcs.Task.WaitAsync(TimeSpan.FromSeconds(5));

    [Fact]
    public async Task Logs_in_and_reads_spots()
    {
        using var fake = new FakeCluster();
        var lines = new List<string>();
        var spot = new TaskCompletionSource<string>();
        var loggedIn = new TaskCompletionSource<bool>();
        var cmd = new TaskCompletionSource<string>();
        await using var client = new ClusterClient();
        client.Line += l => { lock (lines) lines.Add(l); if (l.StartsWith("DX de", StringComparison.Ordinal)) spot.TrySetResult(l); };
        client.LoggedIn += () => loggedIn.TrySetResult(true);
        var server = fake.Serve(password: true, async s =>
        {
            await s.WriteAsync(Encoding.Latin1.GetBytes("DX de W3LPL-#:   14080.0  K1ABC        RTTY 15 dB 45 BPS CQ           1832Z\a\a\r\n"));
            var rd = new StreamReader(s, Encoding.Latin1);
            cmd.TrySetResult(await rd.ReadLineAsync() ?? "");
            await rd.ReadLineAsync();   // bye
        });
        var sent = new List<string>();
        client.Sent += t => { lock (sent) sent.Add(t); };
        client.Start(new ClusterClient.Options("127.0.0.1", fake.Port, "N0CALL", "secret"));
        Assert.True(await Within(loggedIn));
        var l = await Within(spot);
        Assert.Equal("DX de W3LPL-#:   14080.0  K1ABC        RTTY 15 dB 45 BPS CQ           1832Z", l);   // bells gone
        Assert.True(client.SendLine("sh/dx 30"));
        Assert.Equal("sh/dx 30", await Within(cmd));
        Assert.Equal(new[] { "N0CALL", "secret" }, fake.Heard);
        lock (sent) Assert.Equal(new[] { "N0CALL", "******", "sh/dx 30" }, sent);
        lock (lines) Assert.Contains("Please enter your call:", lines);
        client.Stop();
        await server.WaitAsync(TimeSpan.FromSeconds(5));
        Assert.Equal(ClusterState.Off, client.Current);
    }

    [Fact]
    public async Task Connects_again_after_a_lost_connection()
    {
        using var fake = new FakeCluster();
        var states = new List<ClusterState>();
        var second = new TaskCompletionSource<bool>();
        int logins = 0;
        await using var client = new ClusterClient { RetryDelays = [TimeSpan.FromMilliseconds(100)] };
        client.State += (st, _) => { lock (states) states.Add(st); };
        client.LoggedIn += () => { if (Interlocked.Increment(ref logins) == 2) second.TrySetResult(true); };
        var server = Task.Run(async () =>
        {
            await fake.Serve(false, _ => Task.CompletedTask);   // closes at once
            await fake.Serve(false, async s => await s.ReadAtLeastAsync(new byte[64], 1, throwOnEndOfStream: false));
        });
        client.Start(new ClusterClient.Options("127.0.0.1", fake.Port, "N0CALL"));
        Assert.True(await Within(second));
        lock (states) Assert.Contains(ClusterState.Waiting, states);
        client.Stop();
        await server.WaitAsync(TimeSpan.FromSeconds(5));
        Assert.Equal(2, fake.Accepted);
    }

    [Fact]
    public async Task Says_when_nothing_answers()
    {
        // A port nothing listens on: refused at once.
        var l = new TcpListener(IPAddress.Loopback, 0);
        l.Start();
        int port = ((IPEndPoint)l.LocalEndpoint).Port;
        l.Stop();
        var waiting = new TaskCompletionSource<string>();
        await using var client = new ClusterClient { RetryDelays = [TimeSpan.FromSeconds(30)] };
        client.State += (st, text) => { if (st == ClusterState.Waiting) waiting.TrySetResult(text); };
        client.Start(new ClusterClient.Options("127.0.0.1", port, "N0CALL"));
        var text = await Within(waiting);
        Assert.StartsWith($"Could not connect to 127.0.0.1:{port}", text);
        Assert.EndsWith("Trying again in 30 s.", text);
        Assert.False(client.SendLine("sh/dx"));
    }
}
