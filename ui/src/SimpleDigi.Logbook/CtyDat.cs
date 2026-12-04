using System.Globalization;
using System.Text;

namespace SimpleDigi.Logbook;

/// <summary>A country (DXCC entity) as cty.dat gives it, with any overrides of
/// the prefix or call that matched.</summary>
public sealed record Country(
    string Name, string Prefix, string Continent, int CqZone, int ItuZone,
    double Lat, double Lon, double UtcOffset);

/// <summary>
/// AD1C's country file, cty.dat (country-files.com): each entity is a line
/// "Name: CQ: ITU: Cont: Lat: Lon: UTC offset: Prefix:" and then its prefixes
/// and exact calls ("=" in front), separated by commas, ending in ";". A prefix
/// may carry overrides: (CQ zone) [ITU zone] &lt;lat/lon&gt; {continent} ~offset~.
/// Longitudes in the file are positive to the west; here they are east.
/// </summary>
public sealed class CtyDat
{
    private readonly Dictionary<string, Country> _prefixes = new(StringComparer.Ordinal);
    private readonly Dictionary<string, Country> _exact = new(StringComparer.Ordinal);
    private int _maxPrefix;

    public int EntityCount { get; private set; }
    /// <summary>The file's version, from its "=VERyyyymmdd" entry, or "".</summary>
    public string Version { get; private set; } = "";

    public static CtyDat Load(string path) => Parse(File.ReadAllText(path, Encoding.Latin1));

    public static CtyDat Parse(string text)
    {
        var cty = new CtyDat();
        var lines = text.Replace("\r", "").Split('\n');
        Country? entity = null;
        var body = new StringBuilder();
        foreach (var raw in lines)
        {
            if (raw.Length == 0) continue;
            if (!char.IsWhiteSpace(raw[0]))
            {
                // An entity line: eight fields ending in ':'.
                var f = raw.Split(':');
                if (f.Length < 8) { entity = null; continue; }
                entity = new Country(f[0].Trim(), f[7].Trim().TrimStart('*'), f[3].Trim(),
                    Int(f[1]), Int(f[2]), Dbl(f[4]), -Dbl(f[5]), Dbl(f[6]));
                cty.EntityCount++;
                body.Clear();
                continue;
            }
            if (entity == null) continue;
            body.Append(raw.Trim());
            if (!raw.TrimEnd().EndsWith(';')) continue;
            foreach (var tok in body.ToString().TrimEnd(';').Split(',', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries))
                cty.Add(entity, tok);
            body.Clear();
            entity = null;
        }
        return cty;
    }

    private void Add(Country e, string tok)
    {
        bool exact = tok.StartsWith('=');
        if (exact) tok = tok[1..];
        // Split the prefix or call from its overrides.
        int cut = tok.IndexOfAny(['(', '[', '<', '{', '~']);
        string key = (cut < 0 ? tok : tok[..cut]).ToUpperInvariant();
        var c = e;
        if (cut >= 0)
        {
            var o = tok[cut..];
            if (Between(o, '(', ')') is { } cq && int.TryParse(cq, out int cqz)) c = c with { CqZone = cqz };
            if (Between(o, '[', ']') is { } itu && int.TryParse(itu, out int ituz)) c = c with { ItuZone = ituz };
            if (Between(o, '<', '>') is { } ll && ll.Split('/') is [var la, var lo]) c = c with { Lat = Dbl(la), Lon = -Dbl(lo) };
            if (Between(o, '{', '}') is { } cont) c = c with { Continent = cont };
            if (Between(o, '~', '~') is { } tz) c = c with { UtcOffset = Dbl(tz) };
        }
        if (key.Length == 0) return;
        if (exact)
        {
            _exact[key] = c;
            if (key.StartsWith("VER", StringComparison.Ordinal) && key.Length == 11 && key[3..].All(char.IsDigit)) Version = key[3..];
        }
        else
        {
            _prefixes[key] = c;
            _maxPrefix = Math.Max(_maxPrefix, key.Length);
        }
    }

    /// <summary>The country of a call, or null (unknown, or maritime and
    /// aeronautical mobile, which have none).</summary>
    public Country? Lookup(string call)
    {
        call = Callsign.Clean(call);
        if (call.Length == 0) return null;
        if (_exact.TryGetValue(call, out var hit)) return hit;
        var key = PrefixPart(call);
        if (key == null) return null;
        if (key != call && _exact.TryGetValue(key, out hit)) return hit;
        for (int n = Math.Min(key.Length, _maxPrefix); n > 0; n--)
            if (_prefixes.TryGetValue(key[..n], out hit)) return hit;
        return null;
    }

    private static readonly HashSet<string> Suffixes = ["P", "M", "QRP", "QRPP", "A", "B", "LH", "J", "AE", "AG", "KT", "R", "T"];

    /// <summary>What to look the call up by: the call itself, or its prefix when it
    /// is worked away from home (PA/K2ABC, K2ABC/VE3), or its call area changed
    /// (K2ABC/6 is looked up as K6ABC). Null for /MM and /AM.</summary>
    private static string? PrefixPart(string call)
    {
        var parts = call.Split('/', StringSplitOptions.RemoveEmptyEntries).ToList();
        if (parts.Any(p => p is "MM" or "AM")) return null;
        parts.RemoveAll(p => Suffixes.Contains(p));
        if (parts.Count == 0) return null;
        if (parts.Count == 1) return parts[0];
        string a = parts[0], b = parts[1];
        var home = Callsign.Base(string.Join('/', a, b));
        var other = home == a ? b : a;
        if (other.Length == 1 && char.IsDigit(other[0]))
        {
            // A new call area: the home call's digit replaced.
            int d = home.IndexOfAny("0123456789".ToCharArray());
            return d < 0 ? home : home[..d] + other + home[(d + 1)..].TrimStart("0123456789".ToCharArray());
        }
        return other;
    }

    private static string? Between(string s, char open, char close)
    {
        int i = s.IndexOf(open);
        if (i < 0) return null;
        int j = s.IndexOf(close, i + 1);
        return j < 0 ? null : s[(i + 1)..j];
    }

    private static int Int(string s) => int.TryParse(s.Trim(), NumberStyles.Integer, CultureInfo.InvariantCulture, out int v) ? v : 0;
    private static double Dbl(string s) => double.TryParse(s.Trim(), NumberStyles.Float, CultureInfo.InvariantCulture, out double v) ? v : 0;
}
