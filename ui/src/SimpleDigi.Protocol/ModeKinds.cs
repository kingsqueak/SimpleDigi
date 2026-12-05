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
}
