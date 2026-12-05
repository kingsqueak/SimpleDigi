using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>The tuning scope's verdict: tuned or not, and which way to go.</summary>
public class ScopeTuningTests
{
    /// <summary>A crossed-ellipse picture as the RTTY modem draws it: mark
    /// along one line, space along the other, the whole turned by tiltDeg.</summary>
    private static float[] Cross(double tiltDeg, int n = 1024, bool markOnly = false)
    {
        var v = new float[n * 2];
        double t = tiltDeg * Math.PI / 180, ph = 0;
        for (int i = 0; i < n; i++, ph += 2 * Math.PI * 128 / 8000)
        {
            bool mark = markOnly || (i / 176) % 2 == 0;
            double x = mark ? 0.75 * Math.Cos(ph) : 0.04 * Math.Cos(ph + 1), y = mark ? 0.04 * Math.Sin(ph) : 0.75 * Math.Cos(ph + 2);
            v[2 * i] = (float)(x * Math.Cos(t) - y * Math.Sin(t));
            v[2 * i + 1] = (float)(x * Math.Sin(t) + y * Math.Cos(t));
        }
        return v;
    }

    private static TuneHint After(RttyTuning r, float[] frame, bool signal = true)
    {
        TuneHint h = default;
        for (int i = 0; i < 40; i++) h = r.Add(frame, signal);
        return h;
    }

    [Theory]
    [InlineData(0)] [InlineData(3)] [InlineData(-5)]
    public void AnUprightCrossIsTuned(double tilt)
    {
        var h = After(new RttyTuning(), Cross(tilt));
        Assert.Equal(TuneState.Tuned, h.State);
        Assert.InRange(h.TiltDeg, tilt - 1, tilt + 1);
    }

    [Theory]
    // Measured with the engine on a recording: 5 Hz above the signal leans +8.5°, 15 Hz +25°, 40 Hz +32°.
    [InlineData(8.5, TuneState.TuneLower)] [InlineData(25, TuneState.TuneLower)] [InlineData(32, TuneState.TuneLower)]
    [InlineData(-8.5, TuneState.TuneHigher)] [InlineData(-25, TuneState.TuneHigher)]
    public void ALeaningCrossSaysWhichWay(double tilt, TuneState want)
    {
        var h = After(new RttyTuning(), Cross(tilt));
        Assert.Equal(want, h.State);
        Assert.InRange(h.TiltDeg, tilt - 1, tilt + 1);
    }

    [Fact]
    public void AnIdleStationShowsOneArmAndIsStillTuned() =>
        Assert.Equal(TuneState.Tuned, After(new RttyTuning(), Cross(2, markOnly: true)).State);

    [Fact]
    public void NoSignalWhenTheModemSaysSoOrTheScopeIsEmpty()
    {
        // Noise draws a cross too, so only the modem's signal quality can tell.
        Assert.Equal(TuneState.NoSignal, After(new RttyTuning(), Cross(0), signal: false).State);
        Assert.Equal(TuneState.NoSignal, After(new RttyTuning(), new float[2048]).State);
    }

    [Fact]
    public void BandNoiseIsNoSignal()
    {
        // Noise as the modem draws it: ellipses of any shape, leaning any way, a new lot each frame.
        var rnd = new Random(7);
        var r = new RttyTuning();
        TuneHint h = default;
        for (int f = 0; f < 60; f++)
        {
            var v = new float[2048];
            double a = 0, b = 0, pa = 0, pb = 0, ph = 0;
            for (int i = 0; i < 1024; i++, ph += 2 * Math.PI * 128 / 8000)
            {
                if (i % 90 == 0) { a = 0.2 + 0.4 * rnd.NextDouble(); b = 0.2 + 0.4 * rnd.NextDouble(); pa = 6.28 * rnd.NextDouble(); pb = 6.28 * rnd.NextDouble(); }
                v[2 * i] = (float)(a * Math.Cos(ph + pa));
                v[2 * i + 1] = (float)(b * Math.Cos(ph + pb));
            }
            h = r.Add(v);
            if (f > 10) Assert.Equal(TuneState.NoSignal, h.State);
        }
        Assert.True(h.Quality < RttyTuning.CrossMin);
    }

    [Fact]
    public void TheVerdictFollowsTheSignalWithinAFewFrames()
    {
        var r = new RttyTuning();
        After(r, Cross(25));
        TuneHint h = default;
        for (int i = 0; i < 25; i++) h = r.Add(Cross(0));
        Assert.Equal(TuneState.Tuned, h.State);
    }

    [Fact]
    public void TheVerdictDoesNotFlickerAtTheLimit()
    {
        var r = new RttyTuning();
        After(r, Cross(0));
        Assert.Equal(TuneState.Tuned, After(r, Cross(RttyTuning.TunedDeg + 1)).State);   // was tuned: stays
        Assert.Equal(TuneState.TuneLower, After(new RttyTuning(), Cross(RttyTuning.TunedDeg + 1)).State);
    }

    [Fact]
    public void PskReadsTheModemsQuality()
    {
        Assert.Equal(TuneState.Tuned, ScopeTuning.Psk(0.97, true).State);
        Assert.Equal(TuneState.Weak, ScopeTuning.Psk(0.2, true).State);
        Assert.Equal(TuneState.NoSignal, ScopeTuning.Psk(0.9, false).State);
    }

    [Fact]
    public void TheWordsArePlainAndPointTheRightWay()
    {
        var low = new TuneHint(TuneState.TuneLower, 20, 1);
        Assert.StartsWith("◀", ScopeTuning.Words("RTTY", low, afc: false));
        Assert.Contains("lower", ScopeTuning.Words("RTTY", low, afc: false));
        Assert.Contains("AFC is moving", ScopeTuning.Words("RTTY", low, afc: true));
        Assert.EndsWith("▶", ScopeTuning.Words("RTTY", new TuneHint(TuneState.TuneHigher, -20, 1), afc: false));
        Assert.Equal("Tuned in", ScopeTuning.Words("RTTY", new TuneHint(TuneState.Tuned, 0, 1), true));
        Assert.Equal("Locked on", ScopeTuning.Words("BPSK", ScopeTuning.Psk(1, true), true));
        Assert.Equal("", ScopeTuning.Words("CW", TuneHint.Nothing, true));
    }

    [Theory]
    [InlineData("RTTY")] [InlineData("CW")] [InlineData("BPSK31")] [InlineData("QPSK63")] [InlineData("8PSK125")] [InlineData("PSK125R")]
    [InlineData("MFSK16")] [InlineData("THOR22")] [InlineData("DOMX16")] [InlineData("THROB4")]
    public void TheseModesHaveAScope(string mode) => Assert.True(ModeKinds.HasScope(mode));

    [Theory]
    [InlineData("OLIVIA-8/500")] [InlineData("MT63-1KL")] [InlineData("JTTY")] [InlineData("FELDHELL")] [InlineData("")]
    public void TheseDoNot(string mode) => Assert.False(ModeKinds.HasScope(mode));
}
