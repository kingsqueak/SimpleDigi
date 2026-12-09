using Xunit;

namespace SimpleDigi.Tests;

public class IdleLineTests
{
    [Fact]
    public void ControlCharactersBecomeOneSpace()
    {
        var l = new IdleLine();
        l.Add("SimpleDigi\r\n", false);
        l.Add("\nK1ABC\tFN42", false);
        Assert.Equal("SimpleDigi K1ABC FN42", l.Text);
    }

    [Fact]
    public void KeepsTheNewestCharacters()
    {
        var l = new IdleLine();
        l.Add(new string('a', IdleLine.Keep), false);
        l.Add("XYZ", false);
        Assert.Equal(IdleLine.Keep, l.Text.Length);
        Assert.EndsWith("aXYZ", l.Text);
    }

    [Fact]
    public void NeverCutsHalfACharacter()
    {
        var l = new IdleLine();
        l.Add("😀" + new string('b', IdleLine.Keep - 1), false);   // the emoji is two UTF-16 units
        l.Add("c", false);
        Assert.False(char.IsLowSurrogate(l.Text[0]));
    }

    [Fact]
    public void HeardAndSentAreNotRunTogether()
    {
        var l = new IdleLine();
        l.Add("their text ", false);
        l.Add("my text", true);
        Assert.Equal("my text", l.Text);
        Assert.True(l.Ours);
        l.Add("back", false);
        Assert.Equal("back", l.Text);
        Assert.False(l.Ours);
    }
}
