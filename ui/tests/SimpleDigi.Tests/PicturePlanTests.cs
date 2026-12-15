using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

public class PicturePlanTests
{
    [Theory]
    [InlineData("MFSK16", PicturePlan.Kind.Mfsk)] [InlineData("mfsk128", PicturePlan.Kind.Mfsk)]
    [InlineData("THOR22", PicturePlan.Kind.Thor)] [InlineData("THOR56", PicturePlan.Kind.Thor)]
    [InlineData("IFKP", PicturePlan.Kind.Ifkp)] [InlineData("FSQ", PicturePlan.Kind.Fsq)]
    [InlineData("WEFAX576", PicturePlan.Kind.Wefax)] [InlineData("WEFAX288", PicturePlan.Kind.Wefax)]
    // fldigi gave these no pictures: the engine answers not_implemented
    [InlineData("MFSK31", PicturePlan.Kind.None)] [InlineData("MFSK64L", PicturePlan.Kind.None)]
    [InlineData("THOR100", PicturePlan.Kind.None)] [InlineData("THOR25x4", PicturePlan.Kind.None)]
    [InlineData("BPSK31", PicturePlan.Kind.None)] [InlineData("", PicturePlan.Kind.None)]
    public void ModesThatSendPictures(string mode, PicturePlan.Kind kind) => Assert.Equal(kind, new PicturePlan(mode).Family);

    [Fact]
    public void ThorOffersOnlyItsOwnSizes()
    {
        var sizes = new PicturePlan("THOR16").Sizes(1000, 700, grey: false);
        var want = new[] { (160, 120), (320, 240), (640, 480), (120, 150), (240, 300), (59, 74) };
        Assert.Equal(want.OrderBy(x => x), sizes.Select(s => (s.Width, s.Height)).OrderBy(x => x));
        Assert.All(sizes, s => Assert.Equal(PictureFit.Fill, s.Fit));
    }

    [Fact]
    public void FillCropsFromTheMiddleToTheShape()
    {
        // 1000 x 500 (2:1) into 160 x 120 (4:3): the middle 667 x 500
        var f = PicturePlan.Fit(new("x", 160, 120, PictureFit.Fill), 1000, 500);
        Assert.Equal((160, 120), (f.W, f.H));
        Assert.Equal((667, 500), (f.SrcW, f.SrcH));
        Assert.Equal((166, 0), (f.SrcX, f.SrcY));
        // a tall one into a wide size: cut top and bottom
        f = PicturePlan.Fit(new("x", 160, 120, PictureFit.Fill), 300, 900);
        Assert.Equal((300, 225, 0, 337), (f.SrcW, f.SrcH, f.SrcX, f.SrcY));
    }

    [Fact]
    public void InsideKeepsTheWholePictureAndItsShape()
    {
        var f = PicturePlan.Fit(new("x", 320, 240, PictureFit.Inside), 1000, 500);
        Assert.Equal((320, 160), (f.W, f.H));
        Assert.Equal((0, 0, 1000, 500), (f.SrcX, f.SrcY, f.SrcW, f.SrcH));
        // never larger than it was loaded
        f = PicturePlan.Fit(new("x", 640, 480, PictureFit.Inside), 100, 80);
        Assert.Equal((100, 80), (f.W, f.H));
    }

    [Fact]
    public void MfskOffersTheLoadedSizeOnlyWhenTheEngineTakesIt()
    {
        var plan = new PicturePlan("MFSK32");
        Assert.Contains(plan.Sizes(800, 600, false), s => s.Width == 800 && s.Height == 600);
        Assert.DoesNotContain(plan.Sizes(5000, 3000, false), s => s.Width == 5000);
    }

    [Fact]
    public void FsqGreyIsUpright()
    {
        var plan = new PicturePlan("FSQ");
        Assert.Equal((160, 120), (plan.Sizes(640, 480, false)[0].Width, plan.Sizes(640, 480, false)[0].Height));
        Assert.Equal((120, 150), (plan.Sizes(640, 480, true)[0].Width, plan.Sizes(640, 480, true)[0].Height));
        Assert.Equal("allcall% S", PicturePlan.FsqHeader("", false));
        Assert.Equal("k1abc% m", PicturePlan.FsqHeader(" K1ABC ", true));
    }

    [Fact]
    public void AFaxKeepsItsShapeAtTheLineWidth()
    {
        var s = new PicturePlan("WEFAX576").Sizes(800, 600, true)[0];
        Assert.Equal((1809, 1357), (s.Width, s.Height));
        s = new PicturePlan("WEFAX288").Sizes(800, 600, true)[0];
        Assert.Equal((904, 678), (s.Width, s.Height));
        // within the engine's 4,000,000 pixels
        Assert.True(PicturePlan.FaxLines(100, 10000, PicturePlan.FaxLine576) * PicturePlan.FaxLine576 <= PicturePlan.MaxPixels);
        Assert.True(new PicturePlan("WEFAX576").AlwaysGrey);
        Assert.False(new PicturePlan("WEFAX576").TextFollows);
    }

    [Theory]
    [InlineData(45, "45 s")] [InlineData(60, "1 min")] [InlineData(65.4, "1 min 5 s")] [InlineData(921, "15 min 21 s")]
    public void Durations(double secs, string text) => Assert.Equal(text, PicturePlan.Duration(secs));
}
