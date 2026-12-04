namespace SimpleDigi.Logbook;

/// <summary>ADIF's band names and their edges (adif.org, the Band enumeration), MHz.</summary>
public static class Bands
{
    private static readonly (string name, double lo, double hi)[] Table =
    [
        ("2190m", 0.1357, 0.1378), ("630m", 0.472, 0.479), ("560m", 0.501, 0.504),
        ("160m", 1.8, 2.0), ("80m", 3.5, 4.0), ("60m", 5.06, 5.45), ("40m", 7.0, 7.3),
        ("30m", 10.1, 10.15), ("20m", 14.0, 14.35), ("17m", 18.068, 18.168),
        ("15m", 21.0, 21.45), ("12m", 24.890, 24.99), ("10m", 28.0, 29.7),
        ("8m", 40.0, 45.0), ("6m", 50.0, 54.0), ("5m", 54.000001, 69.9), ("4m", 70.0, 71.0),
        ("2m", 144.0, 148.0), ("1.25m", 222.0, 225.0), ("70cm", 420.0, 450.0),
        ("33cm", 902.0, 928.0), ("23cm", 1240.0, 1300.0), ("13cm", 2300.0, 2450.0),
        ("9cm", 3300.0, 3500.0), ("6cm", 5650.0, 5925.0), ("3cm", 10000.0, 10500.0),
    ];

    /// <summary>The band a frequency is in, or "" outside every amateur band.</summary>
    public static string Of(double mhz)
    {
        foreach (var (name, lo, hi) in Table)
            if (mhz >= lo && mhz <= hi) return name;
        return "";
    }
}
