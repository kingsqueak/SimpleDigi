using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

namespace SimpleDigi.Macros;

/// <summary>
/// C's strftime in the "C" locale, which is what fldigi's date and time tags
/// (&lt;ZDT&gt;, &lt;LT:%H%M&gt;...) give when fldigi or TCIdigi is started
/// from the desktop, with no LANG: "%x" is 12/04/26, "%c" Fri Dec  4 18:30:00 2026.
/// </summary>
public static class Strftime
{
    private static readonly string[] Days = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
    private static readonly string[] Months = ["January", "February", "March", "April", "May", "June", "July",
        "August", "September", "October", "November", "December"];

    /// <summary><paramref name="t"/> as <paramref name="format"/> says.
    /// <paramref name="utc"/>: the time is UTC (%Z is "UTC", %z +0000); otherwise
    /// it is local time in <paramref name="zone"/> (default: this computer's).</summary>
    public static string Format(string format, DateTime t, bool utc, TimeZoneInfo? zone = null)
    {
        zone ??= TimeZoneInfo.Local;
        var sb = new StringBuilder();
        for (int i = 0; i < format.Length; i++)
        {
            char c = format[i];
            if (c != '%' || i + 1 >= format.Length) { sb.Append(c); continue; }
            char f = format[++i];
            // E and O modifiers change nothing in the C locale.
            if ((f == 'E' || f == 'O') && i + 1 < format.Length) f = format[++i];
            switch (f)
            {
                case 'a': sb.Append(Days[(int)t.DayOfWeek][..3]); break;
                case 'A': sb.Append(Days[(int)t.DayOfWeek]); break;
                case 'b': case 'h': sb.Append(Months[t.Month - 1][..3]); break;
                case 'B': sb.Append(Months[t.Month - 1]); break;
                case 'c': sb.Append(Format("%a %b %e %H:%M:%S %Y", t, utc, zone)); break;
                case 'C': sb.Append((t.Year / 100).ToString("00", CultureInfo.InvariantCulture)); break;
                case 'd': sb.Append(t.Day.ToString("00", CultureInfo.InvariantCulture)); break;
                case 'D': case 'x': sb.Append(Format("%m/%d/%y", t, utc, zone)); break;
                case 'e': sb.Append(t.Day.ToString(CultureInfo.InvariantCulture).PadLeft(2)); break;
                case 'F': sb.Append(Format("%Y-%m-%d", t, utc, zone)); break;
                case 'G': sb.Append(ISOWeek.GetYear(t).ToString(CultureInfo.InvariantCulture)); break;
                case 'g': sb.Append((ISOWeek.GetYear(t) % 100).ToString("00", CultureInfo.InvariantCulture)); break;
                case 'H': sb.Append(t.Hour.ToString("00", CultureInfo.InvariantCulture)); break;
                case 'I': sb.Append(((t.Hour + 11) % 12 + 1).ToString("00", CultureInfo.InvariantCulture)); break;
                case 'j': sb.Append(t.DayOfYear.ToString("000", CultureInfo.InvariantCulture)); break;
                case 'k': sb.Append(t.Hour.ToString(CultureInfo.InvariantCulture).PadLeft(2)); break;
                case 'l': sb.Append(((t.Hour + 11) % 12 + 1).ToString(CultureInfo.InvariantCulture).PadLeft(2)); break;
                case 'm': sb.Append(t.Month.ToString("00", CultureInfo.InvariantCulture)); break;
                case 'M': sb.Append(t.Minute.ToString("00", CultureInfo.InvariantCulture)); break;
                case 'n': sb.Append('\n'); break;
                case 'p': sb.Append(t.Hour < 12 ? "AM" : "PM"); break;
                case 'r': sb.Append(Format("%I:%M:%S %p", t, utc, zone)); break;
                case 'R': sb.Append(Format("%H:%M", t, utc, zone)); break;
                case 's': sb.Append(new DateTimeOffset(t, utc ? TimeSpan.Zero : zone.GetUtcOffset(t)).ToUnixTimeSeconds().ToString(CultureInfo.InvariantCulture)); break;
                case 'S': sb.Append(t.Second.ToString("00", CultureInfo.InvariantCulture)); break;
                case 't': sb.Append('\t'); break;
                case 'T': case 'X': sb.Append(Format("%H:%M:%S", t, utc, zone)); break;
                case 'u': sb.Append(t.DayOfWeek == DayOfWeek.Sunday ? 7 : (int)t.DayOfWeek); break;
                case 'U': sb.Append(((t.DayOfYear + 6 - (int)t.DayOfWeek) / 7).ToString("00", CultureInfo.InvariantCulture)); break;
                case 'V': sb.Append(ISOWeek.GetWeekOfYear(t).ToString("00", CultureInfo.InvariantCulture)); break;
                case 'w': sb.Append((int)t.DayOfWeek); break;
                case 'W': sb.Append(((t.DayOfYear + 6 - ((int)t.DayOfWeek + 6) % 7) / 7).ToString("00", CultureInfo.InvariantCulture)); break;
                case 'y': sb.Append((t.Year % 100).ToString("00", CultureInfo.InvariantCulture)); break;
                case 'Y': sb.Append(t.Year.ToString(CultureInfo.InvariantCulture)); break;
                case 'z':
                {
                    var off = utc ? TimeSpan.Zero : zone.GetUtcOffset(t);
                    sb.Append(off < TimeSpan.Zero ? '-' : '+').Append(Math.Abs(off.Hours).ToString("00", CultureInfo.InvariantCulture))
                      .Append(Math.Abs(off.Minutes).ToString("00", CultureInfo.InvariantCulture));
                    break;
                }
                case 'Z': sb.Append(utc ? "UTC" : ZoneAbbreviation(t, zone)); break;
                case '%': sb.Append('%'); break;
                default: sb.Append('%').Append(f); break;   // as glibc: an unknown conversion is copied
            }
        }
        return sb.ToString();
    }

    /// <summary>"EST", "CEST": the C library's name for the zone at that time
    /// (Linux and macOS). Elsewhere, or for another zone than this computer's,
    /// the offset ("-0500"), as strftime gives when it knows no name.</summary>
    public static string ZoneAbbreviation(DateTime local, TimeZoneInfo zone)
    {
        var off = zone.GetUtcOffset(local);
        string fallback = (off < TimeSpan.Zero ? "-" : "+") + Math.Abs(off.Hours).ToString("00", CultureInfo.InvariantCulture)
                          + Math.Abs(off.Minutes).ToString("00", CultureInfo.InvariantCulture);
        if (OperatingSystem.IsWindows() || zone.Id != TimeZoneInfo.Local.Id) return fallback;
        try
        {
            long secs = new DateTimeOffset(local, off).ToUnixTimeSeconds();
            var tm = new byte[128];   // struct tm, with room to spare: never read here
            var buf = new byte[64];
            if (localtime_r(ref secs, tm) == IntPtr.Zero) return fallback;
            var n = strftime(buf, (UIntPtr)buf.Length, "%Z", tm);
            var name = Encoding.ASCII.GetString(buf, 0, (int)n);
            return name.Length > 0 ? name : fallback;
        }
        catch (Exception e) when (e is DllNotFoundException or EntryPointNotFoundException or MarshalDirectiveException) { return fallback; }
    }

    [DllImport("libc", EntryPoint = "localtime_r")]
    private static extern IntPtr localtime_r(ref long time, byte[] result);

    [DllImport("libc", EntryPoint = "strftime")]
    private static extern UIntPtr strftime(byte[] s, UIntPtr max, [MarshalAs(UnmanagedType.LPStr)] string format, byte[] tm);
}
