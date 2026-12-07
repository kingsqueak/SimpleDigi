using System.Text.Json.Nodes;
using SimpleDigi.Macros;
using Xunit;
using Xunit.Abstractions;

namespace SimpleDigi.Tests;

public class MacroTests(ITestOutputHelper log)
{
    // A macro file laid out as TCIdigi writes one, with the tags of the user's own
    // file (S5b's "Done when"), but a made-up station.
    private const string File = """
        //fldigi macro definition file extended
        // This file defines the macro structure(s) for the digital modem program, fldigi
        //

        //
        // Macro # 1
        /$ 0 RsID CQ
        <TXRSID:on><TX>\n
        \n
        CQ CQ de <MYCALL> <MYCALL>\n
        CQ CQ de <MYCALL> <MYCALL> k\n
        \n
        <RX><@TXRSID:off>\n
        <TIMER:25>

        //
        // Macro # 2
        /$ 1 ANS @>|
        <TX>\n
        \n
        <CALL> <CALL> <CALL> de <MYCALL> <MYCALL> <MYCALL> kn\n
        \n
        <RX>

        //
        // Macro # 3
        /$ 2 QSO @>>
        <TX>\n
        \n
        <CALL> de <MYCALL> \n
        \n


        //
        // Macro # 4
        /$ 3 KN @||
         \n
        \n
        btu <CALL> de <MYCALL> k\n
        \n
        <RX>\n
        \n
        \n


        //
        // Macro # 5
        /$ 4 SK @||
        \n
        \n
        73 for now\n
        <ZDT> <CALL> de <MYCALL> sk\n
        \n
        <RX>

        //
        // Macro # 6
        /$ 5 Brag
        \n
        << <MYCALL>, <MYNAME> >>\n
        op:  <MYNAME>\n
        qth: <MYQTH>\n
        loc: <MYLOC>\n
        \n


        //
        // Macro # 7
        /$ 6 T/R
        <TX/RX>

        //
        // Macro # 8
        /$ 7 C rpt @>|
        <TX><CNTR> <CNTR> QSL DE <MYCALL> K\n
        <RX>

        //
        // Macro # 9
        /$ 8 Log QSO
        <LOG><INCR>

        //
        // Macro # 10
        /$ 9 CQ @-3+
        <TX>\n
        <IDLE:5>CQ CQ CQ de <MYCALL> <MYCALL>\n
        CQ CQ CQ de <MYCALL> k<RX><TIMER:15>

        //
        // Macro # 11
        /$ 10 CQ-ID @>|
        <TX><ID>\n
        CQ CQ CQ de <MYCALL> <MYCALL>\n
        CQ CQ CQ de <MYCALL> <MYCALL> K\n
        <RX>

        //
        // Macro # 12
        /$ 11 C Ans @>|
        <TX>de <MYCALL> <MYCALL><RX>

        //
        // Macro # 13
        /$ 12

        //
        // Macro # 48
        /$ 47
        """;

    private static readonly DateTime Now = new(2026, 12, 4, 18, 30, 15, DateTimeKind.Utc);

    private static MacroContext Ctx(int counter = 1) => new()
    {
        Call = "W1AW", Name = "Hiram", MyCall = "N0CALL", MyName = "Op", MyQth = "Anytown", MyLocator = "FN42AA",
        RstSent = "599", RstRcvd = "579", Counter = counter, UtcNow = Now, Zone = TimeZoneInfo.Utc, Mode = "BPSK31",
        Band = "20m", FreqKhz = "14070.500",
    };

    private static List<MdfMacro> Macros => Mdf.Parse(File);
    private static MacroPlan Plan(string label, int counter = 1) =>
        MacroExpander.Expand(Macros.Single(m => m.Label.StartsWith(label, StringComparison.Ordinal)).Text, Ctx(counter));

    [Fact]
    public void MdfReadsAsFldigiDoes()
    {
        var m = Macros;
        Assert.Equal(12, m.Count);   // slots 0 to 11; "/$ 12" and "/$ 47" have no space after the number and are ignored, as fldigi ignores them
        Assert.Equal("RsID CQ", m[0].Label);
        Assert.Equal("<TXRSID:on><TX>\n\nCQ CQ de <MYCALL> <MYCALL>\nCQ CQ de <MYCALL> <MYCALL> k\n\n<RX><@TXRSID:off>\n<TIMER:25>", m[0].Text);
        Assert.Equal(" \n\nbtu <CALL> de <MYCALL> k\n\n<RX>\n\n\n", m[3].Text);
        Assert.True(Mdf.Parse("//fldigi macro definition file extended\n/$ 3 \n")[0].IsEmpty);
        Assert.Equal("ANS ▶|", Mdf.ButtonLabel(m[1].Label));
        Assert.Equal("QSO ▶▶", Mdf.ButtonLabel(m[2].Label));
        Assert.Equal("KN ||", Mdf.ButtonLabel(m[3].Label));
        Assert.Equal("CQ +", Mdf.ButtonLabel(m[9].Label));
        Assert.Equal("Brag", Mdf.ButtonLabel("Brag"));
        Assert.Equal("a@b", Mdf.ButtonLabel("a@@b"));
    }

    [Fact]
    public void MdfWritesWhatItReads()
    {
        var again = Mdf.Parse(Mdf.Write(Macros));
        Assert.Equal(Macros.Where(x => !x.IsEmpty), again.Where(x => !x.IsEmpty));
        Assert.Equal(48, again.Count);   // every slot is written
        Assert.Throws<Mdf.FormatException>(() => Mdf.Parse("hello\n"));
    }

    [Fact]
    public void MdfOldLayoutMovesSlotsUp()
    {
        var old = Mdf.Parse("//fldigi macro definition file\n/$ 9 nine\nx\n/$ 10 ten\ny\n");
        Assert.Equal([9, 12], old.Select(x => x.Slot));
    }

    [Fact]
    public void ExpandsTheUsersMacrosAsTciDigi()
    {
        var p = Plan("RsID CQ");
        Assert.Equal("\n\nCQ CQ de N0CALL N0CALL\nCQ CQ de N0CALL N0CALL k\n", p.Text);
        Assert.True(p.StartTx && p.ReturnToRx);
        Assert.Equal([new MacroAction(MacroActionKind.TxRsid, "on")], p.Now);
        Assert.Equal([new MacroAction(MacroActionKind.TxRsid, "off")], p.AfterTx);
        Assert.Equal(25, p.TimerSeconds);

        p = Plan("ANS");
        Assert.Equal("\n\nW1AW W1AW W1AW de N0CALL N0CALL N0CALL kn\n", p.Text);
        Assert.True(p.StartTx && p.ReturnToRx);

        p = Plan("QSO");
        Assert.Equal("\n\nW1AW de N0CALL \n\n", p.Text);
        Assert.True(p.StartTx && !p.ReturnToRx);   // stays on the air for the operator to type

        p = Plan("KN");
        Assert.Equal(" \n\nbtu W1AW de N0CALL k\n\n\n\n", p.Text);
        Assert.True(!p.StartTx && p.ReturnToRx);

        p = Plan("SK");
        Assert.Equal("\n\n73 for now\n12/04/26 18:30Z W1AW de N0CALL sk\n", p.Text);   // <ZDT>: %x in the C locale

        p = Plan("Brag");
        Assert.Equal("\n<< N0CALL, Op >>\nop:  Op\nqth: Anytown\nloc: FN42AA\n\n", p.Text);   // "<<" and ">>" stay
        Assert.False(p.StartTx || p.ReturnToRx);

        p = Plan("T/R");
        Assert.True(p.ToggleTxRx);
        Assert.Equal("", p.Text);

        p = Plan("C rpt", counter: 7);
        Assert.Equal("007 007 QSL DE N0CALL K", p.Text);
        Assert.Equal("", Plan("C rpt", counter: 0).Text.Split(' ')[0]);   // a counter at 0 is left out

        p = Plan("Log QSO", counter: 7);
        Assert.Equal("", p.Text);
        Assert.Equal([new MacroAction(MacroActionKind.Log, "", Value: 7)], p.Now);   // logged with the number before <INCR>
        Assert.Equal(8, p.Counter);

        p = Plan("CQ @-3+");
        Assert.Equal("CQ CQ CQ de N0CALL N0CALL\nCQ CQ CQ de N0CALL k", p.Text);
        Assert.Equal(5, p.IdleSeconds);
        Assert.Equal(15, p.TimerSeconds);

        p = Plan("CQ-ID");
        Assert.Equal("\nCQ CQ CQ de N0CALL N0CALL\nCQ CQ CQ de N0CALL N0CALL K", p.Text);
        Assert.True(p.ModeId && p.StartTx && p.ReturnToRx);

        p = Plan("C Ans");
        Assert.Equal("de N0CALL N0CALL", p.Text);

        foreach (var m in Macros) Assert.Empty(MacroTags.Check(m.Text));   // every tag of the user's file runs
    }

    [Fact]
    public void EqslRunsWithItsMessage()
    {
        Assert.Empty(MacroTags.Check("<LOG><EQSL><EQSL:Tnx {NAME}>"));
        var p = MacroExpander.Expand("73\n<LOG>\n<EQSL:Tnx fer QSO>", Ctx());
        Assert.Equal("73", p.Text);
        Assert.Equal([new MacroAction(MacroActionKind.Log, "", Value: 1), new MacroAction(MacroActionKind.Eqsl, "Tnx fer QSO")], p.Now);
        Assert.Equal([new MacroAction(MacroActionKind.Eqsl, "")], MacroExpander.Expand("<EQSL>", Ctx()).Now);
    }

    [Fact]
    public void TagsLeftOutAreMarkedAndTakenOut()
    {
        var bad = MacroTags.Check("<TX><EXEC>rm -rf</EXEC> <INFO1> <MAPIT> <!WPM:20> <CALL>");
        Assert.Equal(["<EXEC>", "</EXEC>", "<INFO1>", "<MAPIT>", "<!WPM:20>"], bad.Select(b => b.Text));
        Assert.Equal(TagStatus.Dropped, bad[0].Tag.Status);
        Assert.Equal(TagStatus.Later, bad[2].Tag.Status);
        var p = MacroExpander.Expand("a\n<RIGCAT:x>b <INFO1>c\n<EXEC>d<CALL>", Ctx());
        Assert.Equal("ab c\ndW1AW", p.Text);   // <RIGCAT:> took the newline before it, as fldigi's action tags do; <EXEC> does not
        Assert.Equal(3, p.Skipped.Count);
        p = MacroExpander.Expand("a\n<RIGCAT:x>b <INFO1>c<CALL>", Ctx());
        Assert.Equal(2, p.Skipped.Count);
    }

    [Fact]
    public void ExpanderEdges()
    {
        var c = Ctx();
        Assert.Equal("x <CALL> y", MacroExpander.Expand("x <STOP><CALL><CONT> y", c).Text);
        Assert.Equal("<call> W1AW", MacroExpander.Expand("<STOP><call><CONT> <call>", c).Text);   // case is ignored, <STOP> stops it
        Assert.Equal("1830Z|2026-12-04|18:30", MacroExpander.Expand("<ZT>|<ZD>|<ZT:%H:%M>", c).Text);
        Assert.Equal("2026-12-04 18:30Z", MacroExpander.Expand("<IZDT>", c).Text);
        Assert.Equal("Dec 04", MacroExpander.Expand("<ZD:\"%b %d\">", c).Text);
        Assert.Equal("a", MacroExpander.Expand("a\n<COMMENT:note>", c).Text);
        var p = MacroExpander.Expand("<MODEM:RTTY>\n<AFC:off><SQLCH:40><GOFREQ:1500><WPM:25:15><QSY:14070.5:1200><@MODEM:BPSK31><PUSH><POP><TXATTEN:-6>", c);
        Assert.Equal("", p.Text);   // <MODEM:name> alone takes no newline, but <AFC:> takes the one before it
        Assert.Equal([
            new MacroAction(MacroActionKind.Mode, "RTTY"),
            new MacroAction(MacroActionKind.Afc, "off"),
            new MacroAction(MacroActionKind.SquelchLevel, Value: 40),
            new MacroAction(MacroActionKind.GoFreq, Value: 1500),
            new MacroAction(MacroActionKind.CwWpm, Value: 25, Value2: 15),
            new MacroAction(MacroActionKind.Qsy, Value: 14070500, Value2: 1200),
            new MacroAction(MacroActionKind.Push, "mf"),
            new MacroAction(MacroActionKind.Pop),
            new MacroAction(MacroActionKind.TxAtten, Value: -6),
        ], p.Now);
        Assert.Equal([new MacroAction(MacroActionKind.Mode, "BPSK31")], p.AfterTx);
        Assert.Equal(new DateTime(2026, 12, 5, 6, 0, 0, DateTimeKind.Utc), MacroExpander.Expand("<SKED:0600>", c).SkedAtUtc);   // passed today: tomorrow
        Assert.Equal(new DateTime(2026, 12, 4, 19, 0, 0, DateTimeKind.Utc), MacroExpander.Expand("<SKED:1900>", c).SkedAtUtc);
        Assert.Null(MacroExpander.Expand("<SKED:1900>", new MacroContext { UtcNow = Now, SkipSked = true }).SkedAtUtc);
        var get = MacroExpander.Expand("<GET>$NAME Bob $QTH Paris $LOC JN18", c);
        Assert.True(get.Get);
        Assert.Equal(("Bob", "Paris", "JN18", ""), (get.GetName, get.GetQth, get.GetLocator, get.Text));
        var file = MacroExpander.Expand("x\n<FILE:a.txt>y", new MacroContext { Call = "W1AW", ReadFile = f => f == "a.txt" ? "hi <CALL>" : null });
        Assert.Equal("xhi W1AW y", file.Text);   // the file's tags are worked out too; a space is added
        Assert.Single(MacroExpander.Expand("<FILE:nope>", c).Warnings);
    }

    [Fact]
    public void StrftimeInTheCLocale()
    {
        var t = new DateTime(2026, 3, 7, 9, 5, 3);
        Assert.Equal("03/07/26 09:05:03 Sat Saturday Mar March  7 066 AM 2026 26", Strftime.Format("%x %X %a %A %b %B %e %j %p %Y %y", t, utc: true));
        Assert.Equal("Sat Mar  7 09:05:03 2026|+0000|UTC|%q", Strftime.Format("%c|%z|%Z|%q", t, utc: true));
    }

    // ---- the runner, against a fake engine ----

    private sealed class FakeHost : IMacroHost
    {
        public readonly List<string> Sent = [];
        public bool CanTransmit { get; set; } = true;
        public string TxState { get; set; } = "rx";
        public long? TxId { get; set; }
        public string Mode { get; set; } = "BPSK31";
        public double CarrierHz { get; set; } = 1500;
        public double HomeHz => 1000;
        public string TxBox = "";
        public int Counter = 1;
        public int Logged;
        public readonly List<string> Notes = [];
        public MacroRunner? Runner;
        public Func<string, JsonObject?, MacroReply?>? Refuse;
        /// <summary>The reply to a start comes, its tx event not yet: TxId and TxState stay as they were.</summary>
        public bool Lag;
        private long _next = 10;

        public Task<MacroReply> CommandAsync(string cmd, JsonObject? fields = null)
        {
            Sent.Add(cmd + (fields == null ? "" : " " + fields.ToJsonString()));
            if (Refuse?.Invoke(cmd, fields) is { } no) return Task.FromResult(no);
            var r = new JsonObject { ["ok"] = true };
            if (cmd is "tx.start" or "tx.tune" && (cmd != "tx.tune" || fields?["on"]?.GetValue<bool>() == true))
            {
                var id = ++_next;
                if (!Lag) { TxId = id; TxState = cmd == "tx.tune" ? "tune" : "tx"; }
                r["txId"] = id;
            }
            if (cmd == "tx.tune" && fields?["on"]?.GetValue<bool>() == false) { if (Lag) TxId = _next; End("stopped"); }
            if (cmd == "tx.stop" && TxState == "tx") End("stopped");
            return Task.FromResult(new MacroReply(true, null, null, r));
        }

        public void End(string reason)
        {
            TxState = "rx";
            Runner?.TxChanged("rx", TxId, reason);
        }

        public MacroPlan Expand(string text, bool skipSked) =>
            MacroExpander.Expand(text, new MacroContext { Call = "W1AW", MyCall = "N0CALL", Counter = Counter, SkipSked = skipSked, UtcNow = DateTime.UtcNow });
        public bool Switch(MacroActionKind kind) => false;
        public void AppendToTxBox(string text) => TxBox += text;
        public void ClearTxBox() => TxBox = "";
        public void ClearRx() { }
        public void ClearQso() { }
        public void FillFromGet(string name, string qth, string locator) { }
        public void SetCounter(int value) => Counter = value;
        public Task<bool> LogContact(string note) { Logged++; return Task.FromResult(true); }
        public int? LoggedCounter;
        public (int? serial, string? exchange)? Exchange;
        public Task<bool> LogContact(string note, int counterAtTag) { LoggedCounter = counterAtTag; return LogContact(note); }
        public void ExchangeSent(int? serial, string? exchange) => Exchange = (serial, exchange);
        public void Notify(string text, bool error = false) => Notes.Add(text);
    }

    private static (FakeHost, MacroRunner) Runner()
    {
        var h = new FakeHost();
        var r = new MacroRunner(h);
        h.Runner = r;
        return (h, r);
    }

    private static async Task Until(Func<bool> cond, double seconds = 5)
    {
        var end = DateTime.UtcNow.AddSeconds(seconds);
        while (!cond())
        {
            if (DateTime.UtcNow > end) throw new TimeoutException();
            await Task.Delay(20);
        }
    }

    [Fact]
    public async Task RunnerSendsThenStarts()
    {
        var (h, r) = Runner();
        await r.Press("ANS", "<TX>\n\n<CALL> de <MYCALL> kn\n\n<RX>");
        Assert.Equal(["tx.send {\"text\":\"\\n\\nW1AW de N0CALL kn\\n\"}", "tx.start {\"stopWhenEmpty\":true}"], h.Sent);
    }

    [Fact]
    public async Task RunnerWithoutTxFillsTheBoxAndDuringTxAppends()
    {
        var (h, r) = Runner();
        await r.Press("KN", "btu <CALL> k\n<RX>");
        Assert.Equal("btu W1AW k", h.TxBox);
        Assert.Empty(h.Sent);
        h.TxState = "tx";
        h.TxId = 5;
        await r.Press("KN", "btu <CALL> k\n<RX>");
        Assert.Equal(["tx.send {\"text\":\"btu W1AW k\"}", "tx.stop {\"afterQueue\":true}"], h.Sent);
    }

    [Fact]
    public async Task RunnerLockedKeysNothing()
    {
        var (h, r) = Runner();
        h.CanTransmit = false;
        await r.Press("CQ", "<TX>cq<RX>");
        Assert.Empty(h.Sent);
        Assert.Contains(h.Notes, n => n.Contains("locked"));
    }

    [Fact]
    public async Task RunnerAfterTxActionsAndTimer()
    {
        var (h, r) = Runner();
        await r.Press("CQ", "<TXRSID:on><TX>cq<RX><@TXRSID:off><TIMER:1>");
        Assert.Equal(["settings.set {\"key\":\"modem.TransmitRSid\",\"value\":true}", "tx.send {\"text\":\"cq\"}", "tx.start {\"stopWhenEmpty\":true}"], h.Sent);
        h.Sent.Clear();
        h.End("done");
        await Until(() => h.Sent.Count >= 1);
        Assert.Equal("settings.set {\"key\":\"modem.TransmitRSid\",\"value\":false}", h.Sent[0]);
        await Until(() => r.Pending.Contains("again"));
        await Until(() => h.Sent.Count >= 4, 4);   // the macro again, a second later
        Assert.Equal("tx.start {\"stopWhenEmpty\":true}", h.Sent[3]);

        // An abort: the setting is put back, but no repeat.
        h.Sent.Clear();
        h.End("aborted");
        await Until(() => h.Sent.Count >= 1);
        await Task.Delay(1500);
        Assert.Equal(["settings.set {\"key\":\"modem.TransmitRSid\",\"value\":false}"], h.Sent);
        Assert.Contains(h.Notes, n => n.Contains("not repeated"));
    }

    [Fact]
    public async Task RunnerCancelStopsTheTimer()
    {
        var (h, r) = Runner();
        await r.Press("CQ", "<TX>cq<RX><TIMER:1>");
        h.End("done");
        await Until(() => r.Pending.Length > 0);
        r.Cancel();
        h.Sent.Clear();
        await Task.Delay(1500);
        Assert.Empty(h.Sent);
        Assert.Equal("", r.Pending);
    }

    [Fact]
    public async Task RunnerIdleStartsEmptyThenSends()
    {
        var (h, r) = Runner();
        var run = r.Press("CQ", "<TX><IDLE:0.3><ID><CWID>cq<RX>");
        await Until(() => h.Sent.Count >= 1);
        Assert.Equal("tx.start {\"modeId\":true,\"cwId\":true,\"stopWhenEmpty\":false}", h.Sent[0]);
        await run;
        Assert.Equal(["tx.send {\"text\":\"cq\"}", "tx.stop {\"afterQueue\":true}"], h.Sent.Skip(1));

        // Aborted during the idle: the text is not left in the engine's queue.
        h.TxState = "rx";
        h.Sent.Clear();
        run = r.Press("CQ", "<TX><IDLE:0.5>cq<RX>");
        await Until(() => h.Sent.Count >= 1);
        h.End("aborted");
        await run;
        Assert.Single(h.Sent);
    }

    [Fact]
    public async Task RunnerIdleEndsItsTransmissionWhenItCannotGoOn()
    {
        // Cancelled during the idle (another macro, Stop, Send): the transmission
        // it started is told to end; it does not idle keyed until the time limit.
        var (h, r) = Runner();
        var run = r.Press("CQ", "<TX><IDLE:30>cq<RX>");
        await Until(() => h.Sent.Count >= 1);
        r.Cancel();
        await run;
        Assert.Equal(["tx.start {\"stopWhenEmpty\":false}", "tx.stop {\"afterQueue\":true}"], h.Sent);

        // Its text refused: the same.
        (h, r) = Runner();
        h.Refuse = (cmd, _) => cmd == "tx.send" ? new MacroReply(false, "out_of_range", "full", new JsonObject()) : null;
        await r.Press("CQ", "<TX><IDLE:0.2>cq<RX>");
        Assert.Equal(["tx.start {\"stopWhenEmpty\":false}", "tx.send {\"text\":\"cq\"}", "tx.stop {\"afterQueue\":true}"], h.Sent);
    }

    [Fact]
    public async Task RunnerTuneIsAlwaysSwitchedOff()
    {
        // Cancelled before the tune's tx event came: it is switched off all the same.
        var (h, r) = Runner();
        h.Lag = true;
        var run = r.Press("T", "<TUNE:30>");
        await Until(() => h.Sent.Count >= 1);
        r.Cancel();
        await run;
        Assert.Equal(["tx.tune {\"on\":true}", "tx.tune {\"on\":false}"], h.Sent);

        // A number no TimeSpan holds (fldigi reads digits only): tuned for the engine's longest, not an exception.
        (h, r) = Runner();
        run = r.Press("T", "<TUNE:99999999999999>");
        await Until(() => r.Pending.Contains("tune"));
        Assert.Contains("120", r.Pending);
        r.Cancel();
        await run;
        Assert.Equal(["tx.tune {\"on\":true}", "tx.tune {\"on\":false}"], h.Sent);
    }

    [Fact]
    public async Task RunnerAfterAnAbortLogsNothing()
    {
        var (h, r) = Runner();
        await r.Press("TU", "<TX>tu<RX><LNW><CLRLOG>");
        h.End("aborted");
        await Until(() => h.Notes.Count(n => n.Contains("left out")) >= 2);
        Assert.Equal(0, h.Logged);

        await r.Press("TU", "<TX>tu<RX><LNW>");
        h.End("done");
        await Until(() => h.Logged == 1);
    }

    [Fact]
    public async Task RunnerTuneThenTransmit()
    {
        var (h, r) = Runner();
        await r.Press("T", "<TUNE:0.2><TX>cq<RX>");
        Assert.Equal(["tx.tune {\"on\":true}", "tx.tune {\"on\":false}", "tx.send {\"text\":\"cq\"}", "tx.start {\"stopWhenEmpty\":true}"], h.Sent);
    }

    [Fact]
    public async Task RunnerToggleAndRefusal()
    {
        var (h, r) = Runner();
        await r.Press("T/R", "<TX/RX>");
        Assert.Equal(["tx.start {\"stopWhenEmpty\":false}"], h.Sent);
        await r.Press("T/R", "<TX/RX>");
        Assert.Equal("tx.stop {\"afterQueue\":true}", h.Sent[^1]);

        // A mode change the engine refuses: nothing is transmitted.
        (h, r) = Runner();
        h.Refuse = (cmd, _) => cmd == "mode.set" ? new MacroReply(false, "busy", "no", new JsonObject()) : null;
        await r.Press("X", "<MODEM:RTTY><TX>ryry<RX>");
        Assert.Equal(["mode.set {\"mode\":\"RTTY\"}"], h.Sent);
    }

    [Fact]
    public async Task RunnerLogAndCounter()
    {
        var (h, r) = Runner();
        await r.Press("Log", "<LOG><INCR>");
        Assert.Equal(1, h.Logged);
        Assert.Equal(1, h.LoggedCounter);   // the serial this contact had, before <INCR>
        Assert.Equal(2, h.Counter);
        Assert.Null(h.Exchange);

        // A contest reply: the number and the exchange it sends are handed over for the log.
        await r.Press("Rpt", "<CALL> 599 <XBEG><CNTR> NY<XEND> K");
        Assert.Equal((2, "002 NY"), h.Exchange);
    }

    /// <summary>The user's own macro file from TCIdigi, when this computer has one:
    /// every macro is read, and every tag in it runs. Its texts go to the test log.</summary>
    [Fact]
    public void UsersTciDigiFile()
    {
        var path = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), ".tcidigi", "macros", "macros.mdf");
        if (!System.IO.File.Exists(path)) { log.WriteLine("no ~/.tcidigi/macros/macros.mdf: skipped"); return; }
        var ms = Mdf.Parse(System.IO.File.ReadAllText(path)).Where(m => !m.IsEmpty).ToList();
        Assert.NotEmpty(ms);
        foreach (var m in ms)
        {
            Assert.Empty(MacroTags.Check(m.Text));
            var p = MacroExpander.Expand(m.Text, Ctx());
            log.WriteLine($"{Mdf.ButtonLabel(m.Label),-12} tx={p.StartTx} rx={p.ReturnToRx} toggle={p.ToggleTxRx} idle={p.IdleSeconds} timer={p.TimerSeconds} " +
                          $"now=[{string.Join(",", p.Now)}] after=[{string.Join(",", p.AfterTx)}] text={System.Text.Json.JsonSerializer.Serialize(p.Text)}");
        }
    }
}
