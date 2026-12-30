using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

public class QsyTests
{
    [Theory]
    [InlineData("none", "closed", false)]
    [InlineData("tci", "running", false)]
    [InlineData("wav", "running", false)]
    [InlineData("soundcard", "closed", false)]
    [InlineData("soundcard", "error", false)]
    [InlineData("soundcard", "running", true)]
    public void IsSoundCardOnlyWhenSoundCardIsRunning(string source, string state, bool expected)
    {
        Assert.Equal(expected, QsyState.IsSoundCard(source, state));
    }

    [Theory]
    [InlineData("soundcard", "running", false, 0, true, false, false)]
    [InlineData("soundcard", "running", true, 0, true, false, false)]
    [InlineData("soundcard", "running", true, 14_070_000, true, false, true)]
    [InlineData("soundcard", "running", true, 14_070_000, false, false, false)]
    [InlineData("soundcard", "running", true, 14_070_000, true, true, false)]
    [InlineData("tci", "running", true, 14_070_000, true, false, false)]
    [InlineData("soundcard", "closed", true, 14_070_000, true, false, false)]
    public void CanQsyRequiresSoundCardCatControlAndRx(
        string source, string state, bool rigConnected, double rigFrequencyHz, bool isControl, bool onAir, bool expected)
    {
        Assert.Equal(expected, QsyState.CanQsy(source, state, rigConnected, rigFrequencyHz, isControl, onAir));
    }

    [Fact]
    public void ToolTipExplainsStateSweetSpotAndUndo()
    {
        // Disconnected CAT explains requirement and shows Sweet Spot.
        var disconnected = QsyState.ToolTip(isControl: true, onAir: false, rigConnected: false, rigFrequencyHz: 0, sweetSpotHz: 1400, undoSummary: "");
        Assert.Contains("CAT", disconnected);
        Assert.Contains("1400 Hz", disconnected);

        // Connected without undo history.
        var ready = QsyState.ToolTip(isControl: true, onAir: false, rigConnected: true, rigFrequencyHz: 14_070_000, sweetSpotHz: 1400, undoSummary: "");
        Assert.Contains("1400 Hz", ready);
        Assert.Contains("Right-click", ready);
        Assert.DoesNotContain("14.070000", ready);

        // Connected with undo history shows previous frequency.
        var withUndo = QsyState.ToolTip(isControl: true, onAir: false, rigConnected: true, rigFrequencyHz: 14_071_000, sweetSpotHz: 1400, undoSummary: "14.070000 MHz / 2500 Hz");
        Assert.Contains("14.070000 MHz / 2500 Hz", withUndo);

        // While transmitting.
        var tx = QsyState.ToolTip(isControl: true, onAir: true, rigConnected: true, rigFrequencyHz: 14_070_000, sweetSpotHz: 1400, undoSummary: "");
        Assert.Contains("transmitting", tx);

        // Monitor role.
        var monitor = QsyState.ToolTip(isControl: false, onAir: false, rigConnected: true, rigFrequencyHz: 14_070_000, sweetSpotHz: 1400, undoSummary: "");
        Assert.Contains("Monitor only", monitor);
    }
}
