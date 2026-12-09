using SimpleDigi.ViewModels;
using Xunit;

namespace SimpleDigi.Tests;

// The Heard list: SigID's and RSID's lines, and the text of a station SigID
// settled by decoding it (rx.sigidText, code review 2026-12-07 stage 9 item 2
// step 4) or whose RSID started a decoder (rx.rsidText, item 2's RSID half).
public class HeardTests
{
    private static readonly DateTime T0 = new(2026, 12, 8, 12, 0, 0);
    private static double Width(string mode) => mode.StartsWith("OLIVIA", StringComparison.OrdinalIgnoreCase) ? 500 : 316;

    private static SignalTag Sigid(string label, double hz, int conf = 60, double? rf = null, bool iq = false, string? mode = null)
        => new("sigid", mode ?? label.Split(' ')[0], label, hz, rf, conf, T0, iq);
    private static SignalTag Heard(string mode, double hz, double? rf = null, bool iq = false)
        => new("sigid", mode, mode, hz, rf, 0, T0.AddSeconds(1), iq);

    [Fact]
    public void TextReplacesTheLookAlikeLineAndSigidsNewNameKeepsIt()
    {
        var tags = new List<SignalTag> { Sigid("MFSK16 or Cont-16/250", 1500) };
        var line = HeardList.Text(tags, 1, Heard("MFSK16", 1508), "CQ CQ de KC2RGW", Width);
        Assert.Single(tags);
        Assert.Same(line, tags[0]);
        Assert.Equal("MFSK16", tags[0].Display);           // no percentage: decoded, not guessed
        Assert.Equal("CQ CQ de KC2RGW", tags[0].Live.Text);
        // SigID then names it MFSK16 alone: the text stays on the new line
        HeardList.Add(tags, Sigid("MFSK16", 1500, 70), Width);
        Assert.Single(tags);
        Assert.Equal("MFSK16 70%", tags[0].Display);
        Assert.Equal(1, tags[0].Live.Station);
        HeardList.Text(tags, 1, Heard("MFSK16", 1509), " KC2RGW pse k", Width);
        Assert.Single(tags);
        Assert.Equal("CQ CQ de KC2RGW KC2RGW pse k", tags[0].Live.Text);
    }

    [Fact]
    public void TextGoesOnALineSigidAlreadyNamedInThatMode()
    {
        // an Olivia line: SigID's middle and the decoder's 60 Hz apart, within half its width
        var tags = new List<SignalTag> { Sigid("OLIVIA-8/500", 1000), Sigid("RTTY", 2200) };
        HeardList.Text(tags, 3, Heard("OLIVIA-8/500", 1060), "hello", Width);
        Assert.Equal(2, tags.Count);
        Assert.Equal("OLIVIA-8/500 60%", tags[0].Display);
        Assert.Equal("hello", tags[0].Live.Text);
        Assert.False(tags[1].Live.HasText);
    }

    [Fact]
    public void TwoStationsKeepTheirOwnLines()
    {
        var tags = new List<SignalTag>();
        HeardList.Text(tags, 1, Heard("THOR16", 800), "first", Width);
        HeardList.Text(tags, 2, Heard("THOR16", 1400), "second", Width);
        HeardList.Text(tags, 1, Heard("THOR16", 805), " more", Width);
        Assert.Equal(2, tags.Count);
        Assert.Equal("first more", tags.Single(t => t.Live.Station == 1).Live.Text);
        Assert.Equal("second", tags.Single(t => t.Live.Station == 2).Live.Text);
        // SigID naming one of them again takes no text from the other
        HeardList.Add(tags, Sigid("THOR16", 1402), Width);
        Assert.Equal(2, tags.Count);
        Assert.Equal("second", tags[0].Live.Text);
        Assert.Equal("first more", tags[1].Live.Text);
    }

    [Fact]
    public void ANameInAnotherModeTakesNoText()
    {
        var tags = new List<SignalTag>();
        HeardList.Text(tags, 1, Heard("DOMX16", 1500), "abc", Width);
        HeardList.Add(tags, Sigid("THOR16 or DOMX16", 1500, mode: "THOR16"), Width);
        Assert.Single(tags);
        Assert.False(tags[0].Live.HasText);
    }

    [Fact]
    public void TheLineKeepsTheNewest120CharactersOnOneLine()
    {
        var tags = new List<SignalTag>();
        var line = HeardList.Text(tags, 1, Heard("MFSK32", 1500), new string('a', 100) + "\r\n", Width);
        HeardList.Text(tags, 1, Heard("MFSK32", 1500), new string('b', 50), Width);
        Assert.Equal(120, line.Live.Text.Length);
        Assert.EndsWith(new string('a', 68) + "  " + new string('b', 50), line.Live.Text);
    }

    [Fact]
    public void TheEndGreysItAndMoreTextBringsItBack()
    {
        var tags = new List<SignalTag>();
        var line = HeardList.Text(tags, 4, Heard("MFSK16", 1500), "abc", Width);
        Assert.True(line.Live.Running);
        HeardList.End(tags, 4);
        Assert.False(line.Live.Running);
        Assert.Equal("abc", line.Live.Text);
        HeardList.End(tags, 99);   // not on the list: nothing
        Assert.Single(tags);
    }

    [Fact]
    public void ALineWithTextLastsTwoMinutesFromItsLastText()
    {
        var tags = new List<SignalTag> { Sigid("OLIVIA-8/500", 1000), Sigid("RTTY", 2200) };
        var line = HeardList.Text(tags, 1, Heard("OLIVIA-8/500", 1000), "x", Width);
        HeardList.Expire(tags, DateTime.Now.AddSeconds(60));
        Assert.Single(tags);               // RTTY, named at T0, is gone
        Assert.Same(line, tags[0]);
        HeardList.Expire(tags, DateTime.Now.AddSeconds(130));
        Assert.Empty(tags);
    }

    private static SignalTag Rsid(string mode, double hz, double sec = 0, double? rf = null, bool iq = false)
        => new("rsid", mode, mode, hz, rf, 100, T0.AddSeconds(sec), iq);

    [Fact]
    public void RsidTextGoesOnTheRsidsLineAndStaysThroughLaterNames()
    {
        var tags = new List<SignalTag> { Rsid("MFSK16", 1003), Sigid("MFSK16 or Cont-16/250", 2000) };
        var line = HeardList.Text(tags, 7, Rsid("MFSK16", 1002.8, 2), "CQ CQ de SD1TEST", Width);
        Assert.Equal(2, tags.Count);
        Assert.Same(line, tags[0]);
        Assert.Equal("RSID MFSK16", line.Display);
        Assert.Equal("CQ CQ de SD1TEST", line.Live.Text);
        Assert.False(tags[1].Live.HasText);   // SigID's look-alike elsewhere is left alone
        // SigID names the same signal, then the station sends its RSID again: the text stays on the line
        HeardList.Add(tags, Sigid("MFSK16", 1000, 70), Width);
        HeardList.Add(tags, Rsid("MFSK16", 1001, 30), Width);
        HeardList.Text(tags, 7, Rsid("MFSK16", 1001, 31), " pse k", Width);
        Assert.Equal(2, tags.Count);
        Assert.Equal("RSID MFSK16", tags[0].Display);
        Assert.Equal("CQ CQ de SD1TEST pse k", tags[0].Live.Text);
        HeardList.End(tags, 7);
        Assert.False(tags[0].Live.Running);
    }

    [Fact]
    public void RsidTextWithNoRsidLineMakesOneInPlaceOfSigidsLine()
    {
        // (the RSID's own line expired, or came before the list was cleared)
        var tags = new List<SignalTag> { Sigid("MFSK16", 1500), Sigid("RTTY", 2200) };
        HeardList.Text(tags, 8, Rsid("MFSK16", 1505, 1), "abc", Width);
        Assert.Equal(2, tags.Count);
        Assert.Equal("RSID MFSK16", tags[0].Display);
        Assert.Equal("RTTY 60%", tags[1].Display);
        Assert.Equal("abc", tags[0].Live.Text);
    }

    [Fact]
    public void WithIqLinesAreMatchedByTheFrequencyOnTheAir()
    {
        // the same audio frequency, 2 kHz apart on the air
        var tags = new List<SignalTag> { Sigid("MFSK16", 1500, rf: 14070000, iq: true) };
        HeardList.Text(tags, 1, Heard("MFSK16", 1500, rf: 14072000, iq: true), "far", Width);
        Assert.Equal(2, tags.Count);
        Assert.False(tags[1].Live.HasText);
        HeardList.Text(tags, 2, Heard("MFSK16", -500, rf: 14070010, iq: true), "near", Width);
        Assert.Equal("near", tags[1].Live.Text);
    }
}
