using System.Globalization;
using System.Text;
using System.Xml;
using System.Xml.Linq;

namespace SimpleDigi.Online;

/// <summary>The online logins TCIdigi and fldigi keep in their own files, read so
/// the user can move them into the keychain with one click. Nothing is read
/// until the user asks, and nothing in those files is changed.</summary>
public sealed record OldLogins
{
    public string QrzUser { get; init; } = "";
    public string QrzPassword { get; init; } = "";
    public string QrzApiKey { get; init; } = "";
    public string EqslUser { get; init; } = "";
    public string EqslPassword { get; init; } = "";
    public string EqslNickname { get; init; } = "";
    public string EqslMessage { get; init; } = "";
    public bool? EqslWhenLogged { get; init; }
    public bool? QrzWhenLogged { get; init; }
    /// <summary>The files they came from.</summary>
    public List<string> From { get; init; } = [];

    public bool Any => QrzUser.Length > 0 || QrzPassword.Length > 0 || QrzApiKey.Length > 0 || EqslUser.Length > 0 || EqslPassword.Length > 0;

    /// <summary>The usual places: TCIdigi's folder, then fldigi's. TCIdigi's own
    /// tcidigi.ini is read over its fldigi_def.xml, as TCIdigi does.</summary>
    public static OldLogins Find(string? home = null)
    {
        home ??= Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        foreach (var dir in new[] { ".tcidigi", ".fldigi", "fldigi.files" })
        {
            var d = Path.Combine(home, dir);
            var xml = Path.Combine(d, "fldigi_def.xml");
            var ini = Path.Combine(d, "tcidigi.ini");
            if (!File.Exists(xml) && !File.Exists(ini)) continue;
            var r = FromFldigi(xml);
            r = r.Over(FromTcidigiIni(ini));
            if (r.Any) return r;
        }
        var cfgIni = Path.Combine(home, ".config", "TCIdigi", "tcidigi.ini");
        return FromTcidigiIni(cfgIni);
    }

    /// <summary>fldigi's settings file: QRZUSER, QRZPASSWORD, QRZ_LOG_APIKEY, EQSL_ID and the rest.</summary>
    public static OldLogins FromFldigi(string path)
    {
        if (!File.Exists(path)) return new();
        XElement root;
        try { root = XElement.Load(path); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or XmlException) { return new(); }
        string G(string tag) => root.Element(tag)?.Value.Trim() ?? "";
        bool? B(string tag) => G(tag) is { Length: > 0 } v ? v == "1" : null;
        return new OldLogins
        {
            QrzUser = G("QRZUSER"), QrzPassword = G("QRZPASSWORD"), QrzApiKey = G("QRZ_LOG_APIKEY"),
            EqslUser = G("EQSL_ID"), EqslPassword = G("EQSL_PASSWORD"), EqslNickname = G("EQSL_NICKNAME"),
            EqslMessage = G("EQSL_DEF_MSG"), EqslWhenLogged = B("EQSL_WHEN_LOGGED"), QrzWhenLogged = B("QRZ_WHEN_LOGGED"),
            From = [path],
        };
    }

    /// <summary>TCIdigi's tcidigi.ini (Qt's QSettings): [qrz] user, password, xmlKey;
    /// [eqsl] user, password, nickname, message, whenLogged.</summary>
    public static OldLogins FromTcidigiIni(string path)
    {
        if (!File.Exists(path)) return new();
        string[] lines;
        try { lines = File.ReadAllLines(path, Encoding.UTF8); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return new(); }
        var v = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        string group = "";
        foreach (var raw in lines)
        {
            var line = raw.Trim();
            if (line.Length == 0 || line[0] == ';' || line[0] == '#') continue;
            if (line[0] == '[' && line[^1] == ']') { group = line[1..^1].Trim(); continue; }
            int eq = line.IndexOf('=');
            if (eq <= 0) continue;
            v[group + "/" + line[..eq].Trim()] = QtValue(line[(eq + 1)..].Trim());
        }
        string G(string k) => v.GetValueOrDefault(k, "");
        bool? B(string k) => G(k) is { Length: > 0 } s ? s.Equals("true", StringComparison.OrdinalIgnoreCase) || s == "1" : null;
        return new OldLogins
        {
            QrzUser = G("qrz/user"), QrzPassword = G("qrz/password"), QrzApiKey = G("qrz/xmlKey"),
            EqslUser = G("eqsl/user"), EqslPassword = G("eqsl/password"), EqslNickname = G("eqsl/nickname"),
            EqslMessage = G("eqsl/message"), EqslWhenLogged = B("eqsl/whenLogged"),
            From = [path],
        };
    }

    /// <summary>This, with the other's values where it has them.</summary>
    public OldLogins Over(OldLogins o) => new()
    {
        QrzUser = Pick(o.QrzUser, QrzUser), QrzPassword = Pick(o.QrzPassword, QrzPassword), QrzApiKey = Pick(o.QrzApiKey, QrzApiKey),
        EqslUser = Pick(o.EqslUser, EqslUser), EqslPassword = Pick(o.EqslPassword, EqslPassword),
        EqslNickname = Pick(o.EqslNickname, EqslNickname), EqslMessage = Pick(o.EqslMessage, EqslMessage),
        EqslWhenLogged = o.EqslWhenLogged ?? EqslWhenLogged, QrzWhenLogged = o.QrzWhenLogged ?? QrzWhenLogged,
        From = [.. From, .. o.From.Where(f => o.Any)],
    };

    private static string Pick(string a, string b) => a.Length > 0 ? a : b;

    /// <summary>A QSettings INI value: quoted when it holds a comma or spaces at an
    /// end, with \" \\ \n \t \xHHHH escapes; "@@" for a leading "@".</summary>
    public static string QtValue(string s)
    {
        if (s.Length >= 2 && s[0] == '"' && s[^1] == '"') s = s[1..^1];
        else if (s.StartsWith("@@", StringComparison.Ordinal)) return s[1..];
        if (s.IndexOf('\\') < 0) return s;
        var sb = new StringBuilder();
        for (int i = 0; i < s.Length; i++)
        {
            char c = s[i];
            if (c != '\\' || i + 1 >= s.Length) { sb.Append(c); continue; }
            char n = s[++i];
            switch (n)
            {
                case 'n': sb.Append('\n'); break;
                case 't': sb.Append('\t'); break;
                case 'r': sb.Append('\r'); break;
                case '0': sb.Append('\0'); break;
                case 'x':
                    int j = i + 1;
                    while (j < s.Length && j < i + 5 && Uri.IsHexDigit(s[j])) j++;
                    if (j > i + 1) { sb.Append((char)int.Parse(s[(i + 1)..j], NumberStyles.HexNumber, CultureInfo.InvariantCulture)); i = j - 1; }
                    else sb.Append('x');
                    break;
                default: sb.Append(n); break;
            }
        }
        return sb.ToString();
    }
}
