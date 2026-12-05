namespace SimpleDigi.Protocol;

/// <summary>What a client needs to know of a mode by its name.</summary>
public static class ModeKinds
{
    /// <summary>The mode prints nothing as text: what it receives is drawn
    /// (the Hellschreiber modes' strip, a weather fax).</summary>
    public static bool IsDrawn(string mode)
    {
        var m = mode.ToUpperInvariant();
        return m.Contains("HELL") || m.StartsWith("FSKH") || m.StartsWith("WEFAX");
    }

    /// <summary>The mode's modem sends scope frames, so the tuning scope has
    /// something to show: RTTY's crossed ellipses, PSK's phase, the trace of
    /// CW, MFSK, THOR, DominoEX and Throb.</summary>
    public static bool HasScope(string mode) => ModeFamilies.Of(mode) is "RTTY" or "CW"
        or "BPSK" or "QPSK" or "8PSK" or "PSK-R" or "PSK-R, several carriers" or "PSK, several carriers"
        or "MFSK" or "THOR" or "DominoEX" or "Throb";
}
