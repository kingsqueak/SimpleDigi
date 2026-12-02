using System.Globalization;

namespace SimpleDigi.Protocol;

/// <summary>Radio frequencies as the user types and reads them.</summary>
public static class Rf
{
    /// <summary>The lowest and highest RF frequency the engine takes (rig.set, rx.set rfHz).</summary>
    public const double MinHz = 10_000, MaxHz = 25e9;

    /// <summary>A frequency as typed: MHz ("14.074", "14,074") or Hz
    /// ("14074000"). Numbers below 100 000 are MHz. False when it is not a
    /// number or is out of the engine's range.</summary>
    public static bool TryParse(string? text, out double hz)
    {
        hz = 0;
        if (string.IsNullOrWhiteSpace(text)) return false;
        var t = text.Trim().Replace(" ", "").Replace(',', '.');
        if (t.EndsWith("mhz", StringComparison.OrdinalIgnoreCase)) t = t[..^3];
        else if (t.EndsWith("hz", StringComparison.OrdinalIgnoreCase)) t = t[..^2];
        if (!double.TryParse(t, NumberStyles.Float, CultureInfo.InvariantCulture, out var v) || !double.IsFinite(v)) return false;
        hz = v < 100_000 ? v * 1e6 : v;
        hz = Math.Round(hz, 2);
        return hz is >= MinHz and <= MaxHz;
    }

    /// <summary>MHz with six decimals (1 Hz), as a dial shows it.</summary>
    public static string Mhz(double hz) => (hz / 1e6).ToString("0.000000", CultureInfo.InvariantCulture);

    /// <summary>Where the window's centre goes when its scale is dragged by
    /// dragHz (positive: the picture moves to higher frequencies, so the
    /// centre moves down), rounded to <paramref name="step"/> Hz, and kept
    /// from <paramref name="minHz"/> to <paramref name="maxHz"/> (where the
    /// radio's IQ stream reaches; 0 when not known).</summary>
    public static double DragCenter(double centerHz, double dragHz, double step = 10, double minHz = 0, double maxHz = 0)
    {
        double lo = Math.Max(MinHz, minHz), hi = maxHz > lo ? Math.Min(MaxHz, maxHz) : MaxHz;
        return Math.Clamp(Math.Round((centerHz - dragHz) / step) * step, lo, hi);
    }
}
