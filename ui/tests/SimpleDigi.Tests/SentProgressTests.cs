using SimpleDigi.Macros;
using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

public class SentProgressTests
{
    [Fact]
    public void TheEchoGreysTheTextAsItGoesOut()
    {
        var s = new SentProgress();
        s.Queue("cq cq de kc2rgw\n");
        Assert.Equal("", s.Sent);
        Assert.True(s.Echo("CQ C"));                 // a modem that sends capitals only
        Assert.Equal("cq c", s.Sent);
        Assert.Equal("q de kc2rgw\n", s.Waiting);
        s.Queue("k");
        s.Echo("Q DE KC2RGW\r\nK");
        Assert.Equal("", s.Waiting);
        s.Clear();
        Assert.Equal("", s.Text);
    }

    [Fact]
    public void WhatTheModemLeavesOutOrAddsDoesNotStopIt()
    {
        var s = new SentProgress();
        s.Queue("tnx ~ 73");
        s.Echo("\n");                                 // the modem's own start of line
        Assert.Equal("", s.Sent);
        s.Echo("TNX  73");                            // '~' not sent
        Assert.Equal("", s.Waiting);
        Assert.False(s.Echo("more"));                 // nothing waiting: nothing changes
    }

    [Theory]
    [InlineData(4000, 2000)]
    [InlineData(2400, 2000)]
    [InlineData(9000, 2000)]
    [InlineData(2000, 1000)]
    [InlineData(1000, 500)]
    [InlineData(500, 2000)]
    public void ZoomGoesThroughItsThreeWidths(double shown, double next) => Assert.Equal(next, ZoomSteps.Next(shown));
}

public class LiveEditTests
{
    private static (SimpleDigi.Macros.LiveText.EditKind, int) E(string before, string after, int committed) =>
        SimpleDigi.Macros.LiveText.Edit(before, after, committed);

    [Fact]
    public void TypingAfterWhatWasSentIsFree()
    {
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Free, 0), E("cq cq ", "cq cq d", 6));
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Free, 0), E("cq cq de", "cq cq d", 6));
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Free, 0), E("cq cq de", "cq cq ", 6));
    }

    [Fact]
    public void BackspaceOverSentTextIsCounted()
    {
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Backspace, 1), E("cq cq ", "cq cq", 6));
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Backspace, 3), E("cq cq ", "cq ", 6));
        // with a word being typed after it: the last sent character goes, the word stays
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Backspace, 1), E("cq cq de", "cq cqde", 6));
    }

    [Fact]
    public void ChangingSentTextElsewhereIsRefused()
    {
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Refused, 0), E("cq cq de", "c cq de", 6));
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Refused, 0), E("cq cq ", "xcq cq ", 6));
        Assert.Equal((SimpleDigi.Macros.LiveText.EditKind.Refused, 0), E("cq cq de", "", 6));
    }

    [Fact]
    public void TakingBackUnsentProgress()
    {
        var s = new SimpleDigi.Macros.SentProgress();
        s.Queue("cq cq ");
        s.Echo("cq cq");
        s.Unqueue(3);
        Assert.Equal("cq ", s.Text);
        Assert.Equal(3, s.Done);
    }
}

public class ModeFamilyTests
{
    [Theory]
    [InlineData("CW", "CW")]
    [InlineData("Cont-8/500", "Contestia")]
    [InlineData("DOMX16", "DominoEX")]
    [InlineData("FSKH105", "Hell")]
    [InlineData("SLOWHELL", "Hell")]
    [InlineData("MFSK64L", "MFSK")]
    [InlineData("BPSK63F", "BPSK")]
    [InlineData("8PSK125FL", "8PSK")]
    [InlineData("PSK125C12", "PSK, several carriers")]
    [InlineData("PSK250R", "PSK-R")]
    [InlineData("PSK63RC20", "PSK-R, several carriers")]
    [InlineData("OLIVIA-8/250", "Olivia")]
    [InlineData("OLIVIA", "Olivia")]
    [InlineData("SCFSKVSL", "Scamp")]
    [InlineData("THOR50x2", "THOR")]
    [InlineData("THRBX4", "Throb")]
    [InlineData("SITORB", "NAVTEX and SITOR-B")]
    [InlineData("JTTY", "JTTY")]
    public void FamilyOfAMode(string mode, string family) => Assert.Equal(family, ModeFamilies.Of(mode));

    [Fact]
    public void FamiliesInOrderModesAsTheyCame()
    {
        var g = ModeFamilies.Group(new[] { "RTTY", "OLIVIA-8/500", "BPSK31", "OLIVIA-4/250" }, m => m);
        Assert.Equal(new[] { "BPSK", "Olivia", "RTTY" }, g.Select(x => x.Family));
        Assert.Equal(new[] { "OLIVIA-8/500", "OLIVIA-4/250" }, g[1].Modes);
    }
}
