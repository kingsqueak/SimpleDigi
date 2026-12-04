using SimpleDigi.Logbook;
using Xunit;

namespace SimpleDigi.Tests;

public class LogbookTests : IDisposable
{
    private readonly string _dir = Path.Combine(Path.GetTempPath(), "sd-logbook-" + Guid.NewGuid().ToString("N"));

    public LogbookTests() => Directory.CreateDirectory(_dir);
    public void Dispose() { try { Directory.Delete(_dir, true); } catch (IOException) { } }

    private static string CtyPath()
    {
        for (var d = new DirectoryInfo(AppContext.BaseDirectory); d != null; d = d.Parent)
        {
            var p = Path.Combine(d.FullName, "src", "SimpleDigi", "Assets", "cty.dat");
            if (File.Exists(p)) return p;
        }
        throw new FileNotFoundException("cty.dat");
    }

    private static readonly Lazy<CtyDat> Cty = new(() => CtyDat.Load(CtyPath()));

    [Fact]
    public void AdifReadsHeaderFieldsAndUnknownFields()
    {
        var text = "Made by hand\n<ADIF_VER:5>3.1.4 <EOH>\n" +
                   "<call:5>k2abc<QSO_DATE:8>20261204<TIME_ON:4>1830<BAND:3>20M<MODE:3>PSK<SUBMODE:5>PSK31<APP_X_FOO:3>bar<eor>\n" +
                   "<CALL:4>W1AW<QSO_DATE:8>20261204<TIME_ON:6>184512<MODE:4>RTTY<EOR>";
        var r = Adif.Read(text);
        Assert.Contains("Made by hand", r.Header);
        Assert.Equal(2, r.Records.Count);
        var a = r.Records[0];
        Assert.Equal("K2ABC", a.Call);
        Assert.Equal("20m", a.Band);
        Assert.Equal("PSK31", a.ModeShown);
        Assert.Equal("bar", a["APP_X_FOO"]);
        Assert.Equal(new DateTime(2026, 12, 4, 18, 30, 0, DateTimeKind.Utc), a.TimeOn);
        Assert.Equal(new DateTime(2026, 12, 4, 18, 45, 12, DateTimeKind.Utc), r.Records[1].TimeOn);
    }

    [Fact]
    public void AdifWithNoHeaderAndCutShortRecord()
    {
        var r = Adif.Read("<CALL:4>W1AW<EOR><CALL:9>K2");
        Assert.Single(r.Records);
        Assert.Equal(1, r.Skipped);
    }

    [Fact]
    public void AdifLengthsAreUtf8Bytes()
    {
        var rec = new AdifRecord { ["CALL"] = "OH2ABC", ["NAME"] = "Jüri" };
        var line = Adif.Write(rec);
        Assert.Contains("<NAME:5>Jüri", line);
        var back = Adif.Read(Adif.Header("1") + line).Records.Single();
        Assert.Equal("Jüri", back["NAME"]);
    }

    [Fact]
    public void WrittenRecordReadsBackUnchanged()
    {
        var input = new ContactInput
        {
            Call = "dl1abc", Name = "Hans", Qth = "Berlin", Locator = "jo62qm", RstSent = "599", RstRcvd = "579",
            Notes = "first <PSK> contact, tnx", Power = "50",
            TimeOnUtc = new DateTime(2026, 12, 4, 18, 30, 5, DateTimeKind.Utc),
            TimeOffUtc = new DateTime(2026, 12, 4, 18, 41, 0, DateTimeKind.Utc),
            FreqMhz = 14.071234, AdifMode = "PSK", AdifSubmode = "PSK31",
            StationCallsign = "n0call", MyLocator = "FN42", Country = Cty.Value.Lookup("DL1ABC"),
        };
        var rec = input.ToRecord();
        Assert.Equal("JO62qm", rec["GRIDSQUARE"]);
        Assert.Equal("20m", rec["BAND"]);
        Assert.Equal("14.071234", rec["FREQ"]);
        Assert.Equal("Fed. Rep. of Germany", rec["COUNTRY"]);
        Assert.Equal("14", rec["CQZ"]);

        var path = Path.Combine(_dir, "log.adi");
        var log = ContactLog.Open(path, "test");
        log.Add(rec);
        var again = ContactLog.Open(path).Records.Single();
        Assert.Equal(rec.Fields.OrderBy(f => f.Key), again.Fields.OrderBy(f => f.Key));
    }

    [Fact]
    public void WorkedBeforeByBandAndModeAndPortable()
    {
        var log = ContactLog.Open(Path.Combine(_dir, "wb.adi"));
        log.Add(new AdifRecord { ["CALL"] = "K2ABC", ["QSO_DATE"] = "20261101", ["TIME_ON"] = "1200", ["BAND"] = "20m", ["MODE"] = "PSK", ["SUBMODE"] = "PSK31" });
        log.Add(new AdifRecord { ["CALL"] = "K2ABC/P", ["QSO_DATE"] = "20261102", ["TIME_ON"] = "1200", ["BAND"] = "40m", ["MODE"] = "RTTY" });

        var w = log.Worked("k2abc", "20m", "PSK31");
        Assert.Equal(2, w.Count);
        Assert.True(w.OnBand);
        Assert.True(w.OnBandMode);
        Assert.Equal("K2ABC/P", w.Last!.Call);
        Assert.False(log.Worked("K2ABC", "20m", "RTTY").OnBandMode);
        Assert.False(log.Worked("K2ABC", "15m", "PSK31").OnBand);
        Assert.Equal(0, log.Worked("W1AW", "20m", "PSK31").Count);
    }

    [Fact]
    public void MergeSkipsDuplicatesAndSurvivesReopen()
    {
        var path = Path.Combine(_dir, "main.adi");
        var log = ContactLog.Open(path);
        log.Add(new AdifRecord { ["CALL"] = "K2ABC", ["QSO_DATE"] = "20261101", ["TIME_ON"] = "120000", ["BAND"] = "20m", ["MODE"] = "RTTY" });
        var other = Path.Combine(_dir, "other.adi");
        File.WriteAllText(other,
            "<CALL:5>K2ABC<QSO_DATE:8>20261101<TIME_ON:4>1201<BAND:3>20m<MODE:4>RTTY<EOR>\n" +   // the same contact, a minute off
            "<CALL:4>W1AW<QSO_DATE:8>20261001<TIME_ON:4>0900<BAND:3>40m<MODE:2>CW<EOR>\n" +
            "<CALL:4>W1AW<QSO_DATE:8>20261001<TIME_ON:4>0900<BAND:3>40m<MODE:2>CW<EOR>\n");     // twice in one file
        var m = log.Merge(other);
        Assert.Equal(1, m.Added);
        Assert.Equal(2, m.Duplicates);
        var again = ContactLog.Open(path);
        Assert.Equal(["W1AW", "K2ABC"], again.Records.Select(r => r.Call));
        again.Remove([again.Records[0]]);
        Assert.Equal(["K2ABC"], ContactLog.Open(path).Records.Select(r => r.Call));
    }

    [Fact]
    public void AddingToAFileWithoutATrailingNewline()
    {
        var path = Path.Combine(_dir, "x.adi");
        File.WriteAllText(path, "<EOH><CALL:4>W1AW<EOR>");
        var log = ContactLog.Open(path);
        log.Add(new AdifRecord { ["CALL"] = "K2ABC" });
        Assert.Equal(["W1AW", "K2ABC"], ContactLog.Open(path).Records.Select(r => r.Call));
    }

    [Fact]
    public void ExportCsvQuotesAndText()
    {
        var recs = new[] { new AdifRecord { ["CALL"] = "K2ABC", ["QSO_DATE"] = "20261204", ["TIME_ON"] = "1830", ["NOTES"] = "hi, \"Bob\"" } };
        var csv = Path.Combine(_dir, "a.csv");
        ContactLog.ExportCsv(csv, recs);
        var lines = File.ReadAllLines(csv);
        Assert.StartsWith("Date,On,Off,Call", lines[0]);
        Assert.StartsWith("2026-12-04,18:30,,K2ABC", lines[1]);
        Assert.EndsWith("\"hi, \"\"Bob\"\"\"", lines[1]);
        var txt = Path.Combine(_dir, "a.txt");
        ContactLog.ExportText(txt, recs);
        Assert.Contains("K2ABC", File.ReadAllText(txt));
    }

    [Theory]
    [InlineData(14.070, "20m")]
    [InlineData(7.035, "40m")]
    [InlineData(3.580, "80m")]
    [InlineData(50.313, "6m")]
    [InlineData(144.174, "2m")]
    [InlineData(15.0, "")]
    public void BandOfFrequency(double mhz, string band) => Assert.Equal(band, Bands.Of(mhz));

    [Theory]
    [InlineData("K2ABC", true)]
    [InlineData("9A1AA", true)]
    [InlineData("3DA0XX", true)]
    [InlineData("2E0ABC", true)]
    [InlineData("A71AB", true)]
    [InlineData("PA/K2ABC", true)]
    [InlineData("W1AW/P", true)]
    [InlineData("599", false)]
    [InlineData("TNX", false)]
    [InlineData("PSK31", false)]
    [InlineData("FN42", false)]
    [InlineData("20M", false)]
    public void CallsLookLikeCalls(string s, bool yes) => Assert.Equal(yes, Callsign.LooksLikeCall(s));

    [Theory]
    [InlineData("K2ABC", "United States", 5)]
    [InlineData("DL1ABC", "Fed. Rep. of Germany", 14)]
    [InlineData("VE3XYZ", "Canada", 5)]
    [InlineData("JA1ABC", "Japan", 25)]
    [InlineData("PA/K2ABC", "Netherlands", 14)]
    [InlineData("K2ABC/VE3", "Canada", 5)]
    [InlineData("K2ABC/P", "United States", 5)]
    [InlineData("KH6ABC", "Hawaii", 31)]
    public void CountryOfCall(string call, string country, int cq)
    {
        var c = Cty.Value.Lookup(call);
        Assert.NotNull(c);
        Assert.Equal(country, c!.Name);
        Assert.Equal(cq, c.CqZone);
    }

    [Fact]
    public void CountryFileFacts()
    {
        Assert.True(Cty.Value.EntityCount > 300);
        Assert.Matches("^20[0-9]{6}$", Cty.Value.Version);
        Assert.Null(Cty.Value.Lookup("K2ABC/MM"));
        Assert.Equal(4, Cty.Value.Lookup("VE2ABC")!.ItuZone);   // an override on the prefix: VE2[4]
        Assert.Equal(9, Cty.Value.Lookup("VE3ABC")!.ItuZone);
        var us = Cty.Value.Lookup("W1AW")!;
        Assert.True(us.Lon < 0);   // east-positive here; cty.dat has west positive
    }

    [Fact]
    public void LocatorDistance()
    {
        Assert.True(Locator.IsValid("FN42"));
        Assert.True(Locator.IsValid("jo62qm"));
        Assert.False(Locator.IsValid("FN4"));
        Assert.Equal("JO62qm", Locator.Normalise("jo62QM"));
        var (km, deg) = Locator.Path(Locator.Centre("FN42")!.Value, Locator.Centre("JO62")!.Value);
        Assert.InRange(km, 6000, 6300);   // Boston to Berlin
        Assert.InRange(deg, 35, 50);
    }
}
