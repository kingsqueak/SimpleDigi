using System.Text.RegularExpressions;

namespace SimpleDigi.Logbook;

/// <summary>An alert found in the received text: what for (a key that is the
/// same each time the same thing turns up), what to say, and the text it matched.</summary>
public sealed record AlertHit(string Key, string Message, string Matched);

/// <summary>
/// What makes an alert in the received text: the operator's own call, and
/// words or patterns. Text is given as it arrives, in pieces; each match is
/// found once. The UI adds the sound, the highlight and the limit of one alert
/// in two minutes for each key.
/// </summary>
public sealed class TextAlerts
{
    private string _buf = "";
    private long _cut;                       // characters dropped from the front of _buf
    private readonly HashSet<(string Key, long At)> _told = [];
    private List<Regex> _patterns = [];

    /// <summary>The operator's call; "" for none.</summary>
    public string MyCall { get; set; } = "";
    public bool MyCallOn { get; set; } = true;
    /// <summary>Lines that are not regular expressions, matched as plain text.</summary>
    public IReadOnlyList<string> BadPatterns { get; private set; } = [];

    /// <summary>Words or regular expressions, one a line, matched whatever the case.</summary>
    public void SetPatterns(string lines)
    {
        var list = new List<Regex>();
        var bad = new List<string>();
        foreach (var line in lines.Split('\n').Select(l => l.Trim()).Where(l => l.Length > 0))
        {
            try { list.Add(new Regex(line, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant, TimeSpan.FromMilliseconds(50))); }
            catch (ArgumentException) { bad.Add(line); list.Add(new Regex(Regex.Escape(line), RegexOptions.IgnoreCase)); }
        }
        _patterns = list;
        BadPatterns = bad;
    }

    public void Reset() { _buf = ""; _cut = 0; _told.Clear(); }

    /// <summary>More received text: the alerts it completes.</summary>
    public List<AlertHit> Add(string text)
    {
        var hits = new List<AlertHit>();
        _buf += text;
        var mine = MyCall.Trim();
        if (MyCallOn && mine.Length >= 3)
        {
            // the whole call (PA/K1AB and K1AB/P are it too), once the character after it has come (KC2RG is not yet KC2RGW)
            var re = new Regex($"(?<![A-Za-z0-9]){Regex.Escape(mine)}(?=[^A-Za-z0-9])", RegexOptions.IgnoreCase);
            foreach (Match m in re.Matches(_buf))
                if ((m.Index > 0 || _cut == 0) && _told.Add(("mycall", _cut + m.Index))) hits.Add(new AlertHit("mycall", $"Your call {mine.ToUpperInvariant()} in the received text", m.Value));
        }
        foreach (var p in _patterns)
        {
            try
            {
                foreach (Match m in p.Matches(_buf))
                    if (m.Length > 0 && (m.Index > 0 || _cut == 0) && _told.Add(("pattern " + p, _cut + m.Index)))
                        hits.Add(new AlertHit("pattern " + p, $"“{m.Value.Trim()}” in the received text", m.Value));
            }
            catch (RegexMatchTimeoutException) { }
        }
        if (_buf.Length > 400)
        {
            int cut = _buf.Length - 300;
            _buf = _buf[cut..];
            _cut += cut;
            _told.RemoveWhere(t => t.At < _cut);
        }
        return hits;
    }
}
