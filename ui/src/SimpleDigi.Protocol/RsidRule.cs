namespace SimpleDigi.Protocol;

/// <summary>What a client does with an <c>rx.rsid</c> event that asks for a
/// switch. The engine reports and changes nothing.</summary>
public static class RsidRule
{
    /// <summary>The switch at once, when the RSID was heard on the frequency
    /// being worked (within half of <paramref name="nearHz"/>, the engine's
    /// <c>modem.rsid_min_bw</c>, of the carrier) and nothing is being sent;
    /// otherwise the client offers it.</summary>
    public static bool SwitchesAtOnce(double heardHz, double carrierHz, double nearHz, bool control, bool sending)
        => control && !sending && Math.Abs(heardHz - carrierHz) <= Math.Max(nearHz, 50) / 2;
}
