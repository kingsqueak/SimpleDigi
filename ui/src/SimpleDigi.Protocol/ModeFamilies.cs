using System.Text.RegularExpressions;

namespace SimpleDigi.Protocol;

/// <summary>The family a mode belongs to, from its name: Olivia for
/// OLIVIA-8/500, BPSK for BPSK31. The mode menu shows the families, each
/// opening onto its modes. A mode on its own (CW, RTTY) is its own family.</summary>
public static partial class ModeFamilies
{
    public static string Of(string mode)
    {
        var m = mode.ToUpperInvariant();
        if (m.StartsWith("CONT")) return "Contestia";
        if (m.StartsWith("DOM")) return "DominoEX";
        if (m.Contains("HELL") || m.StartsWith("FSKH")) return "Hell";
        if (m.StartsWith("MFSK")) return "MFSK";
        if (m.StartsWith("WEFAX")) return "WEFAX";
        if (m is "NAVTEX" or "SITORB") return "NAVTEX and SITOR-B";
        if (m.StartsWith("MT63")) return "MT63";
        if (m.StartsWith("BPSK")) return "BPSK";
        if (m.StartsWith("QPSK")) return "QPSK";
        if (m.StartsWith("8PSK")) return "8PSK";
        if (RobustMulti().IsMatch(m)) return "PSK-R, several carriers";
        if (Robust().IsMatch(m)) return "PSK-R";
        if (Multi().IsMatch(m)) return "PSK, several carriers";
        if (m.StartsWith("OLIVIA")) return "Olivia";
        if (m.StartsWith("SC") && m != "SCOPE") return "Scamp";
        if (m.StartsWith("THOR")) return "THOR";
        if (m.StartsWith("THROB") || m.StartsWith("THRB")) return "Throb";
        return mode;
    }

    /// <summary>The modes in families, the families in alphabetical order, each family's modes as they came.</summary>
    public static List<(string Family, List<T> Modes)> Group<T>(IEnumerable<T> modes, Func<T, string> name) =>
        modes.GroupBy(m => Of(name(m)))
             .OrderBy(g => g.Key, StringComparer.OrdinalIgnoreCase)
             .Select(g => (g.Key, g.ToList()))
             .ToList();

    [GeneratedRegex(@"^PSK\d+RC\d+$")] private static partial Regex RobustMulti();
    [GeneratedRegex(@"^PSK\d+R$")] private static partial Regex Robust();
    [GeneratedRegex(@"^PSK\d+C\d+$")] private static partial Regex Multi();
}
