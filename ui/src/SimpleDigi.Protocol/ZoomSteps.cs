namespace SimpleDigi.Protocol;

/// <summary>The Zoom button's widths: each press shows less, and after the
/// narrowest it starts again.</summary>
public static class ZoomSteps
{
    public static readonly double[] WidthsHz = [2000, 1000, 500];

    /// <summary>The width the next press gives, from the width shown now.</summary>
    public static double Next(double shownHz)
    {
        for (int i = 0; i < WidthsHz.Length - 1; i++)
            if (Math.Abs(shownHz - WidthsHz[i]) < 0.5) return WidthsHz[i + 1];
        return WidthsHz[0];
    }
}
