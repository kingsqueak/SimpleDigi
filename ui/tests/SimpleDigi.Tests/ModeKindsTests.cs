using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

public class ModeKindsTests
{
    [Theory]
    [InlineData("FELDHELL")] [InlineData("SLOWHELL")] [InlineData("HELLX5")] [InlineData("HELLX9")]
    [InlineData("FSKHELL")] [InlineData("FSKH105")] [InlineData("HELL80")] [InlineData("WEFAX576")] [InlineData("WEFAX288")]
    public void HellAndFaxAreDrawn(string mode) => Assert.True(ModeKinds.IsDrawn(mode));

    [Theory]
    [InlineData("BPSK31")] [InlineData("MFSK16")] [InlineData("OLIVIA-8/500")] [InlineData("RTTY")] [InlineData("THOR22")] [InlineData("")]
    public void TextModesAreNot(string mode) => Assert.False(ModeKinds.IsDrawn(mode));
}
