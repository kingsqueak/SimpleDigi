using System.Text.RegularExpressions;

namespace SimpleDigi.Logbook;

/// <summary>Callsigns as an operator types or a modem prints them.</summary>
public static partial class Callsign
{
    /// <summary>Upper case, no spaces, and none of the characters a call cannot have.</summary>
    public static string Clean(string s)
    {
        var chars = s.Trim().ToUpperInvariant().Where(c => c is (>= 'A' and <= 'Z') or (>= '0' and <= '9') or '/').ToArray();
        return new string(chars).Trim('/');
    }

    /// <summary>Looks like an amateur callsign, with or without a /prefix or /suffix:
    /// letters and digits with at least one digit that is not at the end (K2ABC,
    /// 9A1AA, 4X4XX, W1AW/P, PA/K2ABC). Words such as "599" or "TNX" do not.</summary>
    public static bool LooksLikeCall(string s)
    {
        s = s.Trim().ToUpperInvariant();
        if (s.Length < 3 || s.Length > 15) return false;
        return CallRe().IsMatch(Base(s));
    }

    /// <summary>The home call in a call with a portable prefix or suffix:
    /// PA/K2ABC, K2ABC/P and K2ABC/MM are all K2ABC. The longest part that
    /// looks like a call.</summary>
    public static string Base(string call)
    {
        call = Clean(call);
        if (!call.Contains('/')) return call;
        var parts = call.Split('/', StringSplitOptions.RemoveEmptyEntries);
        string best = "";
        foreach (var p in parts)
            if (CallRe().IsMatch(p) && p.Length > best.Length) best = p;
        return best.Length > 0 ? best : parts.OrderByDescending(p => p.Length).First();
    }

    // A prefix of one or two letters, a digit and one or two letters (3DA0, 2E0),
    // or a letter and a digit (A7, E5); then one to four digits; then one to
    // four letters or digits ending in a letter.
    [GeneratedRegex("^(?:[A-Z]{1,2}|[0-9][A-Z]{1,2}|[A-Z][0-9])[0-9]{1,4}[A-Z0-9]{0,3}[A-Z]$")]
    private static partial Regex CallRe();
}

/// <summary>Maidenhead locators: 4, 6 or 8 characters.</summary>
public static partial class Locator
{
    [GeneratedRegex("^[A-R]{2}[0-9]{2}(?:[A-X]{2}(?:[0-9]{2})?)?$", RegexOptions.IgnoreCase)]
    private static partial Regex LocRe();

    public static bool IsValid(string s) => LocRe().IsMatch(s.Trim());

    /// <summary>Upper case field and square, lower case subsquare: FN42ab.</summary>
    public static string Normalise(string s)
    {
        s = s.Trim();
        if (!IsValid(s)) return s.ToUpperInvariant();
        return s.Length <= 4 ? s.ToUpperInvariant()
            : s[..4].ToUpperInvariant() + s[4..6].ToLowerInvariant() + s[6..];
    }

    /// <summary>The middle of a locator's square, degrees (latitude north, longitude east).</summary>
    public static (double lat, double lon)? Centre(string s)
    {
        s = s.Trim().ToUpperInvariant();
        if (!IsValid(s)) return null;
        double lon = (s[0] - 'A') * 20 - 180, lat = (s[1] - 'A') * 10 - 90;
        lon += (s[2] - '0') * 2; lat += s[3] - '0';
        double w = 2, h = 1;
        if (s.Length >= 6)
        {
            w /= 24; h /= 24;
            lon += (s[4] - 'A') * w; lat += (s[5] - 'A') * h;
        }
        if (s.Length >= 8)
        {
            w /= 10; h /= 10;
            lon += (s[6] - '0') * w; lat += (s[7] - '0') * h;
        }
        return (lat + h / 2, lon + w / 2);
    }

    /// <summary>Great-circle distance (km) and initial bearing (degrees from north).</summary>
    public static (double km, double deg) Path((double lat, double lon) from, (double lat, double lon) to)
    {
        const double R = 6371.0;
        double r(double d) => d * Math.PI / 180;
        double p1 = r(from.lat), p2 = r(to.lat), dl = r(to.lon - from.lon);
        double c = Math.Sin(p1) * Math.Sin(p2) + Math.Cos(p1) * Math.Cos(p2) * Math.Cos(dl);
        double km = R * Math.Acos(Math.Clamp(c, -1, 1));
        double y = Math.Sin(dl) * Math.Cos(p2), x = Math.Cos(p1) * Math.Sin(p2) - Math.Sin(p1) * Math.Cos(p2) * Math.Cos(dl);
        double deg = (Math.Atan2(y, x) * 180 / Math.PI + 360) % 360;
        return (km, deg);
    }
}
