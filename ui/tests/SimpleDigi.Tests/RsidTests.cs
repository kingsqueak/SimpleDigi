using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

public class RsidTests
{
    [Theory]
    [InlineData(1500, 1500, true)]     // on the frequency
    [InlineData(1590, 1500, true)]     // within 100 Hz
    [InlineData(1400, 1500, true)]
    [InlineData(1650, 1500, false)]    // another station: the offer
    [InlineData(-2100, 1500, false)]   // outside the decoder's channel of an IQ window
    public void AnRsidOnTheTunedFrequencySwitchesAtOnce(double heard, double carrier, bool atOnce)
        => Assert.Equal(atOnce, RsidRule.SwitchesAtOnce(heard, carrier, 200, control: true, sending: false));

    [Fact]
    public void NoSwitchWhileSendingOrWithoutControl()
    {
        Assert.False(RsidRule.SwitchesAtOnce(1500, 1500, 200, control: true, sending: true));
        Assert.False(RsidRule.SwitchesAtOnce(1500, 1500, 200, control: false, sending: false));
    }

    [Fact]
    public void TheNarrowSearchWidthSetsHowNear()
    {
        Assert.True(RsidRule.SwitchesAtOnce(1900, 1500, 1000, true, false));
        Assert.False(RsidRule.SwitchesAtOnce(2100, 1500, 1000, true, false));
    }
}
