using System.Buffers.Binary;
using System.Net;
using System.Net.Sockets;
using System.Text;
using SimpleDigi.Logbook;
using SimpleDigi.Online;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>Answers HTTP requests from a function, and keeps what was asked.</summary>
internal sealed class FakeHttp(Func<HttpRequestMessage, string, (HttpStatusCode, string)> answer) : HttpMessageHandler
{
    public List<(HttpRequestMessage Req, string Body)> Seen { get; } = [];

    protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken ct)
    {
        var body = request.Content != null ? await request.Content.ReadAsStringAsync(ct) : "";
        Seen.Add((request, body));
        var (code, text) = answer(request, body);
        return new HttpResponseMessage(code) { Content = new StringContent(text) };
    }
}

public class OnlineTests
{
    private static AdifRecord Contact()
    {
        var input = new ContactInput
        {
            Call = "dl1abc", Name = "Hans", Qth = "Berlin", Locator = "JO62qm", RstSent = "599", RstRcvd = "579",
            TimeOnUtc = new DateTime(2026, 12, 4, 14, 3, 27, DateTimeKind.Utc), TimeOffUtc = new DateTime(2026, 12, 4, 14, 9, 5, DateTimeKind.Utc),
            FreqMhz = 14.0705, AdifMode = "PSK", AdifSubmode = "PSK31", StationCallsign = "N0CALL", MyLocator = "FN42ab",
            Power = "50", Notes = "first PSK",
        };
        return input.ToRecord();
    }

    private static string Query(HttpRequestMessage r, string name) =>
        System.Web.HttpUtility.ParseQueryString(r.RequestUri!.Query)[name] ?? "";

    // ---- QRZ XML ----

    private const string QrzLogin = """
        <?xml version="1.0" ?>
        <QRZDatabase version="1.34" xmlns="http://xmldata.qrz.com">
          <Session><Key>KEY1</Key><Count>12</Count><SubExp>non-subscriber</SubExp></Session>
        </QRZDatabase>
        """;

    private const string QrzRecord = """
        <?xml version="1.0" ?>
        <QRZDatabase version="1.34" xmlns="http://xmldata.qrz.com">
          <Callsign><call>DL1ABC</call><fname>HANS PETER</fname><name>Muster</name><addr2>Berlin</addr2>
            <country>Germany</country><grid>JO62qm</grid></Callsign>
          <Session><Key>KEY1</Key><Message>A subscription is required to access the complete record.</Message></Session>
        </QRZDatabase>
        """;

    [Fact]
    public async Task QrzLooksUpAfterOneLogin()
    {
        var h = new FakeHttp((r, _) => Query(r, "username").Length > 0 ? (HttpStatusCode.OK, QrzLogin) : (HttpStatusCode.OK, QrzRecord));
        var q = new QrzLookup(new HttpClient(h)) { Agent = "SimpleDigi-test" };
        q.SetLogin("n0call", "pw&;x");
        var a = await q.LookupAsync("dl1abc");
        var b = await q.LookupAsync("DL1ABC");
        Assert.True(a.Found, a.Error);
        Assert.Equal("DL1ABC", a.Info!.Call);
        Assert.Equal("Hans", a.Info.Name);
        Assert.Equal("HANS PETER Muster", a.Info.FullName);
        Assert.Equal("Berlin", a.Info.Qth);
        Assert.Equal("JO62qm", a.Info.Locator);
        Assert.Equal("Germany", a.Info.Country);
        Assert.StartsWith("A subscription", a.Info.Note);
        Assert.True(b.Found);
        Assert.Equal(3, h.Seen.Count);   // one login, two lookups
        // the password goes in a POST body, never in the address
        Assert.Equal(HttpMethod.Post, h.Seen[0].Req.Method);
        Assert.DoesNotContain("password", h.Seen[0].Req.RequestUri!.Query);
        Assert.Contains("password=pw%26%3Bx", h.Seen[0].Body);
        Assert.Equal("KEY1", Query(h.Seen[1].Req, "s"));
        Assert.Equal("DL1ABC", Query(h.Seen[1].Req, "callsign"));
    }

    [Fact]
    public async Task QrzLogsInAgainWhenTheSessionEnds()
    {
        int lookups = 0;
        var h = new FakeHttp((r, body) =>
        {
            if (body.Contains("username=")) return (HttpStatusCode.OK, QrzLogin);
            return ++lookups == 2
                ? (HttpStatusCode.OK, """<QRZDatabase xmlns="http://xmldata.qrz.com"><Session><Error>Session Timeout</Error></Session></QRZDatabase>""")
                : (HttpStatusCode.OK, QrzRecord);
        });
        var q = new QrzLookup(new HttpClient(h));
        q.SetLogin("n0call", "pw");
        Assert.True((await q.LookupAsync("DL1ABC")).Found);
        Assert.True((await q.LookupAsync("DL1ABC")).Found);
        Assert.Equal(2, h.Seen.Count(s => s.Body.Contains("username=")));
    }

    [Fact]
    public async Task QrzSaysWhatWentWrong()
    {
        var notFound = new FakeHttp((r, body) => body.Contains("username=")
            ? (HttpStatusCode.OK, QrzLogin)
            : (HttpStatusCode.OK, """<QRZDatabase xmlns="http://xmldata.qrz.com"><Session><Key>KEY1</Key><Error>Not found: ZZ9ZZZ</Error></Session></QRZDatabase>"""));
        var q = new QrzLookup(new HttpClient(notFound));
        q.SetLogin("n0call", "pw");
        var r = await q.LookupAsync("ZZ9ZZZ");
        Assert.False(r.Found);
        Assert.Equal("QRZ: Not found: ZZ9ZZZ", r.Error);
        Assert.Equal(2, notFound.Seen.Count);   // no second login for "not found"

        var badLogin = new FakeHttp((_, _) => (HttpStatusCode.OK,
            """<QRZDatabase xmlns="http://xmldata.qrz.com"><Session><Error>Username/password incorrect</Error></Session></QRZDatabase>"""));
        var q2 = new QrzLookup(new HttpClient(badLogin));
        q2.SetLogin("n0call", "wrong");
        Assert.Equal("QRZ login: Username/password incorrect", (await q2.LookupAsync("DL1ABC")).Error);

        var none = new QrzLookup(new HttpClient(badLogin));
        Assert.Contains("user name and password", (await none.LookupAsync("DL1ABC")).Error);
    }

    // ---- HamQTH ----

    [Fact]
    public async Task HamQthLooksUp()
    {
        var h = new FakeHttp((r, _) => Query(r, "u").Length > 0
            ? (HttpStatusCode.OK, """<?xml version="1.0"?><HamQTH version="2.8" xmlns="https://www.hamqth.com"><session><session_id>SID9</session_id></session></HamQTH>""")
            : (HttpStatusCode.OK, """
                <?xml version="1.0"?><HamQTH version="2.8" xmlns="https://www.hamqth.com"><search>
                <callsign>ok1abc</callsign><nick>Petr</nick><qth>Praha</qth><country>Czech Republic</country>
                <grid>JO70fc</grid><adr_name>Petr Novak</adr_name></search></HamQTH>
                """));
        var q = new HamQthLookup(new HttpClient(h));
        q.SetLogin("n0call", "pw");
        var r = await q.LookupAsync("OK1ABC");
        Assert.True(r.Found, r.Error);
        Assert.Equal("OK1ABC", r.Info!.Call);
        Assert.Equal("Petr", r.Info.Name);
        Assert.Equal("Praha", r.Info.Qth);
        Assert.Equal("JO70fc", r.Info.Locator);
        Assert.Equal("HamQTH", r.Info.Source);
        Assert.Equal("SID9", Query(h.Seen[1].Req, "id"));
        Assert.Equal("SimpleDigi", Query(h.Seen[1].Req, "prg"));
    }

    // ---- the QRZ logbook ----

    [Fact]
    public async Task QrzLogbookInserts()
    {
        var h = new FakeHttp((_, _) => (HttpStatusCode.OK, "RESULT=OK&LOGID=130877825&COUNT=1"));
        var lb = new QrzLogbook(new HttpClient(h)) { ApiKey = " ABCD-1234 " };
        var res = await lb.InsertAsync(Contact());
        Assert.True(res.Ok);
        Assert.False(res.Duplicate);
        Assert.Contains("130877825", res.Message);
        var form = QrzLogbook.ParseForm(h.Seen[0].Body);
        Assert.Equal("ABCD-1234", form["KEY"]);
        Assert.Equal("INSERT", form["ACTION"]);
        Assert.StartsWith("<CALL:6>DL1ABC", form["ADIF"]);
        Assert.Contains("<STATION_CALLSIGN:6>N0CALL", form["ADIF"]);
        Assert.EndsWith("<EOR>", form["ADIF"]);
        Assert.Equal(HttpMethod.Post, h.Seen[0].Req.Method);
    }

    [Theory]
    [InlineData("RESULT=FAIL&REASON=Unable to add QSO to database: duplicate&EXTENDED=", true, true, "already has")]
    [InlineData("RESULT=AUTH&REASON=invalid api key", false, false, "API key was not accepted")]
    [InlineData("RESULT=FAIL&REASON=wrong station_callsign for this logbook N0CALL", false, false, "wrong station_callsign")]
    public async Task QrzLogbookSaysWhy(string answer, bool ok, bool dup, string said)
    {
        var lb = new QrzLogbook(new HttpClient(new FakeHttp((_, _) => (HttpStatusCode.OK, answer)))) { ApiKey = "K" };
        var res = await lb.InsertAsync(Contact());
        Assert.Equal(ok, res.Ok);
        Assert.Equal(dup, res.Duplicate);
        Assert.Contains(said, res.Message);
    }

    [Fact]
    public async Task QrzLogbookStatusNamesTheLogbook()
    {
        var lb = new QrzLogbook(new HttpClient(new FakeHttp((_, _) =>
            (HttpStatusCode.OK, "RESULT=OK&DATA=CALLSIGN%3DN0CALL%26COUNT%3D1234")))) { ApiKey = "K" };
        var res = await lb.StatusAsync();
        Assert.True(res.Ok);
        Assert.Equal("QRZ logbook key works: logbook of N0CALL, 1234 contacts", res.Message);
    }

    [Fact]
    public async Task QrzLogbookWantsAKeyAndACall()
    {
        var h = new FakeHttp((_, _) => (HttpStatusCode.OK, "RESULT=OK"));
        Assert.Contains("API key", (await new QrzLogbook(new HttpClient(h)).InsertAsync(Contact())).Message);
        var r = Contact();
        r.Set("STATION_CALLSIGN", "");
        Assert.Contains("MYCALL", (await new QrzLogbook(new HttpClient(h)) { ApiKey = "K" }.InsertAsync(r)).Message);
        Assert.Empty(h.Seen);
    }

    // ---- eQSL ----

    [Fact]
    public async Task EqslSendsWhatFldigiSends()
    {
        var h = new FakeHttp((_, _) => (HttpStatusCode.OK,
            "<HTML><BODY>Result: 1 out of 1 records added<BR>\r\n</BODY></HTML>"));
        var e = new EqslUpload(new HttpClient(h)) { User = "n0call", Password = "p w", Nickname = "Home", Message = "Tnx {NAME} for {MODE} QSO, {CALL}" };
        var res = await e.UploadAsync(Contact());
        Assert.True(res.Ok, res.Message);
        Assert.Equal("eQSL: 1 out of 1 records added", res.Message);
        var sent = Query(h.Seen[0].Req, "ADIFdata");
        Assert.Equal(
            "upload <ADIF_VER:5>3.1.5<EQSL_USER:6>N0CALL<EQSL_PSWD:3>p w<PROGRAMID:10>SimpleDigi<EOH>" +
            "<APP_EQSL_QTH_NICKNAME:4>Home<CALL:6>DL1ABC<MODE:3>PSK<SUBMODE:5>PSK31<FREQ:7>14.0705<BAND:3>20m" +
            "<QSO_DATE:8>20261204<TIME_ON:4>1403<RST_SENT:3>599<QSLMSG:34>Tnx Hans for PSK/PSK31 QSO, DL1ABC<EOR>", sent);
    }

    [Theory]
    [InlineData("Result: 0 out of 1 records added<BR>Warning: Y=2026 M=12 D=04 DL1ABC 20M PSK31 Bad record: Duplicate<BR>", true, true)]
    [InlineData("Error: No match on eQSL_User/eQSL_Pswd for date 20261204<BR>", false, false)]
    [InlineData("<p>Something else</p>", false, false)]
    [InlineData("Result: 1 out of 1 records added<BR>Caution: Your QTH nickname is not set<BR>", true, false)]
    public void EqslAnswersAreRead(string page, bool ok, bool dup)
    {
        var r = EqslUpload.ReadAnswer("<html><body>" + page + "</body></html>");
        Assert.Equal(ok, r.Ok);
        Assert.Equal(dup, r.Duplicate);
    }

    // ---- WSJT-X's UDP ----

    private sealed class QtReader(byte[] b)
    {
        private int _i;
        public uint U32() { var v = BinaryPrimitives.ReadUInt32BigEndian(b.AsSpan(_i)); _i += 4; return v; }
        public ulong U64() { var v = BinaryPrimitives.ReadUInt64BigEndian(b.AsSpan(_i)); _i += 8; return v; }
        public string Utf8() { var n = (int)U32(); if (n == -1) return ""; var s = Encoding.UTF8.GetString(b, _i, n); _i += n; return s; }
        public DateTime When() { var jd = (long)U64(); var ms = U32(); Assert.Equal(1, b[_i++]); return new DateTime(1970, 1, 1).AddDays(jd - 2440588).AddMilliseconds(ms); }
        public bool AtEnd => _i == b.Length;
    }

    [Fact]
    public async Task UdpSendsWsjtxsTwoMessages()
    {
        using var listen = new UdpClient(new IPEndPoint(IPAddress.Loopback, 0));
        int port = ((IPEndPoint)listen.Client.LocalEndPoint!).Port;
        using var udp = new WsjtxUdp { ProgramVersion = "0.1.0" };
        await udp.SendLoggedAsync("127.0.0.1", port, Contact());

        using var cts = new CancellationTokenSource(TimeSpan.FromSeconds(5));
        var five = (await listen.ReceiveAsync(cts.Token)).Buffer;
        var twelve = (await listen.ReceiveAsync(cts.Token)).Buffer;

        var r = new QtReader(five);
        Assert.Equal(WsjtxUdp.Magic, r.U32());
        Assert.Equal(2u, r.U32());
        Assert.Equal(5u, r.U32());
        Assert.Equal("SimpleDigi", r.Utf8());
        Assert.Equal(new DateTime(2026, 12, 4, 14, 9, 5), r.When());
        Assert.Equal("DL1ABC", r.Utf8());
        Assert.Equal("JO62qm", r.Utf8());
        Assert.Equal(14070500ul, r.U64());
        Assert.Equal("PSK31", r.Utf8());
        Assert.Equal("599", r.Utf8());
        Assert.Equal("579", r.Utf8());
        Assert.Equal("50", r.Utf8());
        Assert.Equal("first PSK", r.Utf8());
        Assert.Equal("Hans", r.Utf8());
        Assert.Equal(new DateTime(2026, 12, 4, 14, 3, 27), r.When());
        Assert.Equal("", r.Utf8());          // operator
        Assert.Equal("N0CALL", r.Utf8());
        Assert.Equal("FN42ab", r.Utf8());
        Assert.Equal("", r.Utf8());
        Assert.Equal("", r.Utf8());
        Assert.Equal("", r.Utf8());
        Assert.True(r.AtEnd);

        var a = new QtReader(twelve);
        Assert.Equal(WsjtxUdp.Magic, a.U32());
        Assert.Equal(2u, a.U32());
        Assert.Equal(12u, a.U32());
        Assert.Equal("SimpleDigi", a.Utf8());
        var adif = a.Utf8();
        Assert.True(a.AtEnd);
        var back = Adif.Read(adif);
        Assert.Single(back.Records);
        Assert.Equal("DL1ABC", back.Records[0].Call);
        Assert.Equal("PSK31", back.Records[0].Submode);
        Assert.Contains("<programid:10>SimpleDigi", adif);
    }

    // ---- logins ----

    [Fact]
    public void OldLoginsComeFromTcidigiOverFldigi()
    {
        var dir = Directory.CreateTempSubdirectory("sd-logins").FullName;
        try
        {
            var tci = Path.Combine(dir, ".tcidigi");
            Directory.CreateDirectory(tci);
            File.WriteAllText(Path.Combine(tci, "fldigi_def.xml"), """
                <FLDIGI_DEFS>
                <QRZUSER>OLDUSER</QRZUSER>
                <QRZPASSWORD>oldpw</QRZPASSWORD>
                <QRZ_LOG_APIKEY>OLDKEY</QRZ_LOG_APIKEY>
                <EQSL_ID>N0CALL</EQSL_ID>
                <EQSL_PASSWORD>eq</EQSL_PASSWORD>
                <EQSL_DEF_MSG>Tnx {NAME}</EQSL_DEF_MSG>
                <EQSL_WHEN_LOGGED>1</EQSL_WHEN_LOGGED>
                </FLDIGI_DEFS>
                """);
            File.WriteAllText(Path.Combine(tci, "tcidigi.ini"), """
                [General]
                x=1

                [qrz]
                user=n0call
                password="a,b\"c\\d"
                xmlKey=NEW-KEY

                [eqsl]
                nickname=Home QTH
                whenLogged=false
                """);
            var o = OldLogins.Find(dir);
            Assert.Equal("n0call", o.QrzUser);
            Assert.Equal("a,b\"c\\d", o.QrzPassword);
            Assert.Equal("NEW-KEY", o.QrzApiKey);
            Assert.Equal("N0CALL", o.EqslUser);
            Assert.Equal("eq", o.EqslPassword);
            Assert.Equal("Home QTH", o.EqslNickname);
            Assert.Equal("Tnx {NAME}", o.EqslMessage);
            Assert.False(o.EqslWhenLogged);
            Assert.Equal(2, o.From.Count);
            Assert.False(OldLogins.Find(Path.Combine(dir, "nobody")).Any);
        }
        finally { Directory.Delete(dir, true); }
    }

    [Theory]
    [InlineData("plain", "plain")]
    [InlineData("\"with, comma\"", "with, comma")]
    [InlineData("@@at", "@at")]
    [InlineData("\"\\x263a smile\"", "☺ smile")]
    public void QtIniValues(string raw, string value) => Assert.Equal(value, OldLogins.QtValue(raw));

    [Fact]
    public void MemoryStoreKeepsAndRemoves()
    {
        var s = new MemorySecretStore();
        Assert.Null(s.Get("qrz.password"));
        s.Set("qrz.password", "x");
        Assert.Equal("x", s.Get("qrz.password"));
        s.Set("qrz.password", "");
        Assert.Null(s.Get("qrz.password"));
    }

    /// <summary>The real store of this system, under a service of its own.
    /// On Linux without secret-tool it says why and is skipped.</summary>
    [Fact]
    public void SystemStoreKeepsChangesAndRemoves()
    {
        var s = SecretStore.ForThisSystem("SimpleDigi-test");
        if (!s.Available) return;
        var name = "test." + Guid.NewGuid().ToString("N")[..8];
        try
        {
            Assert.Null(s.Get(name));
            s.Set(name, "first ☺");
            Assert.Equal("first ☺", s.Get(name));
            s.Set(name, "second");
            Assert.Equal("second", s.Get(name));
        }
        finally { s.Set(name, ""); }
        Assert.Null(s.Get(name));
    }
}
