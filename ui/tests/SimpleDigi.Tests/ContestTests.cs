using SimpleDigi.Logbook;
using SimpleDigi.Macros;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>Contests (S5f): the contest tags as fldigi fills them, the dupe rules,
/// Field Day's classes and sections, and the Cabrillo file.</summary>
public class ContestTests
{
    private static readonly DateTime Now = new(2026, 6, 27, 18, 30, 0, DateTimeKind.Utc);

    private static MacroContext Ctx(int counter = 7) => new()
    {
        Call = "W1AW", MyCall = "N0CALL", RstSent = "599", Counter = counter, UtcNow = Now, Zone = TimeZoneInfo.Utc,
        ExchangeIn = "MA", MyExchange = "NY", Class = "3A", Section = "CT", MyClass = "2A", MySection = "ENY",
    };

    [Fact]
    public void ContestTagsRunAndFill()
    {
        const string text = "<XIN> <XOUT> <X1> <CLASS> <SECTION> <FDCLASS> <FDSECT> <MYCLASS> <MYSECTION> <SERNO> <LASTNO> <CNTR>";
        Assert.Empty(MacroTags.Check(text));
        var p = MacroExpander.Expand(text, Ctx());
        Assert.Equal("MA NY NY 3A CT 3A CT 2A ENY 007 006 007", p.Text);
        Assert.Equal(7, p.SerialSent);
        Assert.Null(p.SavedExchange);

        // fldigi: a number at 0 sends nothing, and <LASTNO> of 1 is 0, nothing.
        p = MacroExpander.Expand("[<SERNO>][<LASTNO>]", Ctx(1));
        Assert.Equal("[001][]", p.Text);
        p = MacroExpander.Expand("[<SERNO>]", Ctx(0));
        Assert.Equal("[]", p.Text);
        Assert.Null(p.SerialSent);

        // No leading zeros.
        p = MacroExpander.Expand("<CNTR>", new MacroContext { Counter = 7, CounterLeadingZeros = false });
        Assert.Equal("7", p.Text);
    }

    [Fact]
    public void ExchangeKeptForTheLog()
    {
        // <XBEG> and <XEND> mark the exchange in the text sent; they take the newline before them, as fldigi's action tags do.
        var p = MacroExpander.Expand("<TX><CALL> TU\n<XBEG>599 <CNTR> <XOUT>\n<XEND> K\n<RX>", Ctx());
        Assert.Equal("W1AW TU599 007 NY K", p.Text);
        Assert.Equal("599 007 NY", p.SavedExchange);
        Assert.Equal(7, p.SerialSent);

        // <SAVEXCHG>: the whole text.
        p = MacroExpander.Expand("<TX><SAVEXCHG><CALL> 599 <CNTR> <XOUT> K<RX>", Ctx());
        Assert.Equal("W1AW 599 007 NY K", p.SavedExchange);

        // <XEND> before <XBEG>: nothing kept, as in fldigi.
        Assert.Null(MacroExpander.Expand("<XEND>a<XBEG>", Ctx()).SavedExchange);
    }

    private static AdifRecord Rec(string call, string band, string mode, DateTime on, string freq = "") => new()
    {
        ["CALL"] = call, ["BAND"] = band, ["MODE"] = mode, ["QSO_DATE"] = Adif.Date(on), ["TIME_ON"] = Adif.Time(on),
        ["FREQ"] = freq,
    };

    [Fact]
    public void DupeRules()
    {
        var start = Now.AddHours(-2);
        var log = new[]
        {
            Rec("K1ABC", "20m", "PSK", Now.AddHours(-1)),
            Rec("K1ABC", "40m", "CW", Now.AddMinutes(-30)),
            Rec("W2XYZ", "20m", "RTTY", Now.AddHours(-3)),   // before the contest began
            Rec("K1ABC/P", "15m", "PSK", Now.AddMinutes(-10)),
        };

        // Field Day: once a band in each mode group; PSK, RTTY and FT8 are all digital.
        Assert.NotNull(Contests.FindDupe(log, "K1ABC", "20m", "RTTY", start, DupeRule.PerBandAndMode));
        Assert.NotNull(Contests.FindDupe(log, "k1abc", "20m", "MFSK", start, DupeRule.PerBandAndMode));
        Assert.Null(Contests.FindDupe(log, "K1ABC", "20m", "CW", start, DupeRule.PerBandAndMode));
        Assert.Null(Contests.FindDupe(log, "K1ABC", "40m", "PSK", start, DupeRule.PerBandAndMode));
        Assert.NotNull(Contests.FindDupe(log, "K1ABC", "40m", "CW", start, DupeRule.PerBandAndMode));

        // Per band: the mode does not matter.
        Assert.NotNull(Contests.FindDupe(log, "K1ABC", "40m", "RTTY", start, DupeRule.PerBand));
        Assert.Null(Contests.FindDupe(log, "K1ABC", "15m", "RTTY", start, DupeRule.PerBand));   // K1ABC/P is another station in a contest
        Assert.NotNull(Contests.FindDupe(log, "K1ABC/P", "15m", "RTTY", start, DupeRule.PerBand));

        // Before the contest's start it does not count; with no start, it does.
        Assert.Null(Contests.FindDupe(log, "W2XYZ", "20m", "RTTY", start, DupeRule.PerBand));
        Assert.NotNull(Contests.FindDupe(log, "W2XYZ", "20m", "RTTY", null, DupeRule.PerBand));
    }

    [Fact]
    public void ModeGroups()
    {
        Assert.Equal("RY", Contests.CabrilloMode("RTTY"));
        Assert.Equal("DG", Contests.CabrilloMode("PSK"));
        Assert.Equal("DG", Contests.CabrilloMode("OLIVIA"));
        Assert.Equal("CW", Contests.CabrilloMode("cw"));
        Assert.Equal("PH", Contests.CabrilloMode("SSB"));
        Assert.Equal("DG", Contests.DupeGroup("RTTY"));
        Assert.Equal("PH", Contests.DupeGroup("FM"));
    }

    [Fact]
    public void FieldDayClassesAndSections()
    {
        var fd = Contests.Find("ARRL-FD");
        var wfd = Contests.Find("wfd");
        Assert.True(Contests.IsValidClass(fd, "2A"));
        Assert.True(Contests.IsValidClass(fd, "12f"));
        Assert.False(Contests.IsValidClass(fd, "2H"));
        Assert.False(Contests.IsValidClass(fd, "0A"));
        Assert.True(Contests.IsValidClass(wfd, "1H"));
        Assert.False(Contests.IsValidClass(wfd, "1A"));
        foreach (var s in new[] { "ENY", "EMA", "SV", "GH", "ONE", "TER", "DX", "wcf" }) Assert.True(Contests.IsValidSection(s), s);
        foreach (var s in new[] { "ON", "NT", "NY", "XX" }) Assert.False(Contests.IsValidSection(s), s);
        Assert.Same(Contests.Other, Contests.Find("BARTG-RTTY"));
        Assert.Equal("2A ENY", Contests.ClassSection(" 2a", "eny "));
    }

    [Fact]
    public void CabrilloFieldDay()
    {
        var fd = Contests.Find("ARRL-FD");
        var a = Rec("K1ABC", "20m", "PSK", new DateTime(2026, 6, 27, 18, 2, 0, DateTimeKind.Utc), "14.070150");
        a["STX_STRING"] = "2A ENY"; a["CLASS"] = "3A"; a["ARRL_SECT"] = "CT";
        var b = Rec("VE3XYZ", "2m", "RTTY", new DateTime(2026, 6, 27, 18, 1, 0, DateTimeKind.Utc), "144.100000");
        b["STX_STRING"] = "2A ENY"; b["CLASS"] = "1D"; b["ARRL_SECT"] = "ONS";
        var h = new CabrilloHeader { Location = "eny", Name = "Op", Address = "1 Main St\n\nApt 2", Soapbox = "Fun\nThanks" };
        var text = Cabrillo.Write(fd, "ARRL-FD", h, [a, b], "SimpleDigi 1.0", "n0call");
        var lines = text.Split("\r\n");
        Assert.Equal("START-OF-LOG: 3.0", lines[0]);
        Assert.Contains("CONTEST: ARRL-FD", lines);
        Assert.Contains("CALLSIGN: N0CALL", lines);
        Assert.Contains("OPERATORS: N0CALL", lines);
        Assert.Contains("LOCATION: ENY", lines);
        Assert.Contains("CATEGORY-MODE: DIGI", lines);
        Assert.Equal(["ADDRESS: 1 Main St", "ADDRESS: Apt 2"], lines.Where(l => l.StartsWith("ADDRESS:", StringComparison.Ordinal)));
        Assert.Equal(["SOAPBOX: Fun", "SOAPBOX: Thanks"], lines.Where(l => l.StartsWith("SOAPBOX:", StringComparison.Ordinal)));
        var qso = lines.Where(l => l.StartsWith("QSO:", StringComparison.Ordinal)).ToList();
        // Oldest first; VHF by its band; the columns as the Cabrillo specification shows them.
        Assert.Equal("QSO:   144 RY 2026-06-27 1801 N0CALL        2A ENY     VE3XYZ        1D ONS", qso[0]);
        Assert.Equal("QSO: 14070 DG 2026-06-27 1802 N0CALL        2A ENY     K1ABC         3A CT", qso[1]);
        Assert.Equal("END-OF-LOG:", lines[^2]);
        Assert.Equal("", lines[^1]);
    }

    [Fact]
    public void CabrilloSerialsAndExchanges()
    {
        var wpx = Contests.Find("CQ-WPX-RTTY");
        var r = Rec("DL1ABC", "40m", "RTTY", new DateTime(2026, 2, 14, 0, 5, 0, DateTimeKind.Utc), "7.045500");
        r["RST_SENT"] = "599"; r["RST_RCVD"] = "599"; r["STX"] = "1"; r["SRX"] = "123";
        Assert.Equal("QSO:  7046 RY 2026-02-14 0005 N0CALL        599 1      DL1ABC        599 123", Cabrillo.QsoLine(wpx, r, "N0CALL"));

        // Roundup: the report and the state; a macro's kept exchange "599 NY" does not send 599 twice.
        var ru = Contests.Find("ARRL-RTTY");
        r = Rec("W1AW", "80m", "PSK", new DateTime(2026, 1, 3, 19, 0, 0, DateTimeKind.Utc));
        r["RST_SENT"] = "599"; r["STX_STRING"] = "599 NY"; r["SRX_STRING"] = "ct";
        Assert.Equal("QSO:  3500 DG 2026-01-03 1900 N0CALL        599 NY     W1AW          599 CT", Cabrillo.QsoLine(ru, r, "N0CALL"));

        // Other: a kept "599 007 NY" with STX 7 sends 599 007 NY once.
        r = Rec("G4ABC", "20m", "RTTY", new DateTime(2026, 3, 1, 12, 0, 0, DateTimeKind.Utc), "14.085");
        r["RST_SENT"] = "599"; r["STX"] = "7"; r["STX_STRING"] = "599 007 NY"; r["RST_RCVD"] = "579"; r["SRX"] = "12"; r["SRX_STRING"] = "LON";
        Assert.Equal("QSO: 14085 RY 2026-03-01 1200 N0CALL        599 7 NY   G4ABC         579 12 LON", Cabrillo.QsoLine(Contests.Other, r, "N0CALL"));
    }

    [Fact]
    public void SerialFormat()
    {
        Assert.Equal("007", Contests.FormatSerial(7, 3, true));
        Assert.Equal("1234", Contests.FormatSerial(1234, 3, true));
        Assert.Equal("7", Contests.FormatSerial(7, 3, false));
        Assert.Equal("", Contests.FormatSerial(0, 3, true));
    }
}
