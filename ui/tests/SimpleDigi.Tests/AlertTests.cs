using SimpleDigi.Logbook;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>Alerts in the received text (S5e): the operator's call and patterns,
/// with the text arriving a piece at a time.</summary>
public class AlertTests
{
    private static List<AlertHit> Feed(TextAlerts a, params string[] pieces) => pieces.SelectMany(a.Add).ToList();

    [Fact]
    public void MyCall_found_once_whole_and_across_pieces()
    {
        var a = new TextAlerts { MyCall = "KC2RGW" };
        Assert.Empty(Feed(a, "cq de k1abc ", "KC2R", "G"));            // not complete yet
        var hits = Feed(a, "W de K1ABC kn\n");
        Assert.Single(hits);
        Assert.Equal("mycall", hits[0].Key);
        Assert.Equal("KC2RGW", hits[0].Matched);
        Assert.Empty(Feed(a, "more text here "));                       // found once, not again
    }

    [Fact]
    public void MyCall_not_inside_another_call_and_with_portable()
    {
        var a = new TextAlerts { MyCall = "K1AB" };
        Assert.Empty(Feed(a, "de K1ABC K1ABC "));
        Assert.Single(Feed(a, "de K1AB/P "));    // a /P suffix is still my call
        var off = new TextAlerts { MyCall = "K1AB", MyCallOn = false };
        Assert.Empty(Feed(off, "K1AB K1AB "));
    }

    [Fact]
    public void Patterns_plain_and_regular_expressions()
    {
        var a = new TextAlerts();
        a.SetPatterns("qrv\n\\bDX\\b\n[bad");
        Assert.Equal(["[bad"], a.BadPatterns);
        var hits = Feed(a, "I am QRV now, a DXpedition, ", "DX here, and [bad text ");
        Assert.Equal(3, hits.Count);
        Assert.Contains(hits, h => h.Matched == "QRV");
        Assert.Contains(hits, h => h.Matched == "DX");
        Assert.Contains(hits, h => h.Matched == "[bad");
    }

    [Fact]
    public void A_long_stream_keeps_finding_new_matches()
    {
        var a = new TextAlerts();
        a.SetPatterns("sked");
        int n = 0;
        for (int i = 0; i < 50; i++) n += a.Add($"line {i} of filler text that goes on ... sked {i}\n").Count;
        Assert.Equal(50, n);
    }
}
