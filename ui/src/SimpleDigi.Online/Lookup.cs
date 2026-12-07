using System.Net;
using System.Xml;
using System.Xml.Linq;

namespace SimpleDigi.Online;

/// <summary>What a lookup found about a call. Fields the service does not give are "".</summary>
public sealed record CallInfo
{
    public string Call { get; init; } = "";
    /// <summary>What to call the operator on the air: the nickname (HamQTH) or the first name (QRZ).</summary>
    public string Name { get; init; } = "";
    public string FullName { get; init; } = "";
    /// <summary>The town.</summary>
    public string Qth { get; init; } = "";
    public string State { get; init; } = "";
    public string County { get; init; } = "";
    public string Locator { get; init; } = "";
    public string Country { get; init; } = "";
    /// <summary>"QRZ" or "HamQTH".</summary>
    public string Source { get; init; } = "";
    /// <summary>What the service said besides the record (QRZ: "a subscription is required…").</summary>
    public string Note { get; init; } = "";
}

/// <summary>A lookup's answer: the record, or why there is none.</summary>
public sealed record LookupResult(CallInfo? Info, string Error)
{
    public bool Found => Info != null;
    public static LookupResult Fail(string why) => new(null, why);
}

public interface ICallLookup
{
    string Name { get; }
    Task<LookupResult> LookupAsync(string call, CancellationToken ct = default);
}

/// <summary>Shared by the two XML services: a session key fetched with the login,
/// kept, and fetched once more when the service says it has expired.</summary>
public abstract class XmlLookup : ICallLookup
{
    private readonly HttpClient _http;
    private readonly SemaphoreSlim _one = new(1, 1);
    private string? _session;
    private string _user = "", _password = "";

    protected XmlLookup(HttpClient http) => _http = http;

    public abstract string Name { get; }
    public string Agent { get; set; } = "SimpleDigi";

    /// <summary>Sets the login; a change drops the session.</summary>
    public void SetLogin(string user, string password)
    {
        user = user.Trim();
        if (user != _user || password != _password) _session = null;
        _user = user;
        _password = password;
    }

    public bool HasLogin => _user.Length > 0 && _password.Length > 0;

    protected abstract Uri LoginUri(string user, string password);
    protected abstract Uri CallUri(string session, string call);
    /// <summary>The session key, or the error.</summary>
    protected abstract (string? Key, string Error) ReadSession(XElement root);
    /// <summary>The record, or the error and whether it means the session is gone.</summary>
    protected abstract (CallInfo? Info, string Error, bool SessionGone) ReadCall(XElement root);

    public async Task<LookupResult> LookupAsync(string call, CancellationToken ct = default)
    {
        call = call.Trim().ToUpperInvariant();
        if (call.Length == 0) return LookupResult.Fail("No call to look up");
        if (!HasLogin) return LookupResult.Fail($"Set the {Name} user name and password first (Log, Online)");
        await _one.WaitAsync(ct);
        try
        {
            for (int attempt = 0; attempt < 2; attempt++)
            {
                if (_session == null)
                {
                    var login = await GetXml(LoginUri(_user, _password), ct);
                    if (login.Root == null) return LookupResult.Fail(login.Error);
                    var (key, err) = ReadSession(login.Root);
                    if (key == null) return LookupResult.Fail($"{Name} login: {(err.Length > 0 ? err : "no session given")}");
                    _session = key;
                }
                var r = await GetXml(CallUri(_session, call), ct);
                if (r.Root == null) return LookupResult.Fail(r.Error);
                var (info, error, gone) = ReadCall(r.Root);
                if (info != null) return new LookupResult(info, "");
                if (gone && attempt == 0) { _session = null; continue; }
                return LookupResult.Fail(error.Length > 0 ? $"{Name}: {error}" : $"{Name} does not know {call}");
            }
            return LookupResult.Fail($"{Name}: the login was not accepted");
        }
        finally { _one.Release(); }
    }

    protected virtual HttpRequestMessage Request(Uri uri) => new(HttpMethod.Get, uri);

    private async Task<(XElement? Root, string Error)> GetXml(Uri uri, CancellationToken ct)
    {
        try
        {
            using var req = Request(uri);
            req.Headers.UserAgent.ParseAdd(Agent);
            using var resp = await _http.SendAsync(req, ct);
            var body = await resp.Content.ReadAsStringAsync(ct);
            if (!resp.IsSuccessStatusCode) return (null, $"{Name} answered {(int)resp.StatusCode} {resp.ReasonPhrase}");
            return (XDocument.Parse(body).Root, "");
        }
        catch (HttpRequestException e) { return (null, $"Cannot reach {Name}: {e.Message}"); }
        catch (TaskCanceledException) when (!ct.IsCancellationRequested) { return (null, $"{Name} did not answer in time"); }
        catch (XmlException) { return (null, $"{Name} sent an answer that could not be read"); }
    }

    // Namespaces differ between the services (and QRZ's versions): match local names only.
    protected static XElement? Child(XElement? e, string name) =>
        e?.Elements().FirstOrDefault(x => string.Equals(x.Name.LocalName, name, StringComparison.OrdinalIgnoreCase));

    protected static string Text(XElement? e, string name) => Child(e, name)?.Value.Trim() ?? "";

    protected static string Q(string s) => WebUtility.UrlEncode(s);
}

/// <summary>
/// QRZ.com's XML data service (xmldata.qrz.com, version "current"). Any QRZ
/// account logs in; without an XML subscription QRZ gives only part of a
/// record (no locator, no address) and says so in its Message.
/// </summary>
public sealed class QrzLookup(HttpClient http) : XmlLookup(http)
{
    public const string Url = "https://xmldata.qrz.com/xml/current/";
    public override string Name => "QRZ";

    // QRZ takes GET or POST: the login goes in a POST body, so the password is in
    // no address that a proxy or server writes to its log.
    protected override HttpRequestMessage Request(Uri uri) =>
        uri.Query.Contains("password=", StringComparison.Ordinal)
            ? new(HttpMethod.Post, uri.GetLeftPart(UriPartial.Path))
              { Content = new StringContent(uri.Query[1..], System.Text.Encoding.ASCII, "application/x-www-form-urlencoded") }
            : base.Request(uri);

    protected override Uri LoginUri(string user, string password) =>
        new($"{Url}?username={Q(user)}&password={Q(password)}&agent={Q(Agent)}");

    protected override Uri CallUri(string session, string call) =>
        new($"{Url}?s={Q(session)}&callsign={Q(call)}");

    protected override (string? Key, string Error) ReadSession(XElement root)
    {
        var s = Child(root, "Session");
        var key = Text(s, "Key");
        return (key.Length > 0 ? key : null, Text(s, "Error"));
    }

    protected override (CallInfo? Info, string Error, bool SessionGone) ReadCall(XElement root)
    {
        var s = Child(root, "Session");
        var c = Child(root, "Callsign");
        var error = Text(s, "Error");
        if (c == null || Text(c, "call").Length == 0)
        {
            bool gone = Text(s, "Key").Length == 0
                        || error.Contains("session", StringComparison.OrdinalIgnoreCase)
                        || error.Contains("password", StringComparison.OrdinalIgnoreCase);
            return (null, error, gone && !error.StartsWith("Not found", StringComparison.OrdinalIgnoreCase));
        }
        var fname = Text(c, "fname");
        var surname = Text(c, "name");
        var state = Text(c, "state");
        return (new CallInfo
        {
            Call = Text(c, "call").ToUpperInvariant(),
            Name = Capitalise(fname.Split(' ', StringSplitOptions.RemoveEmptyEntries).FirstOrDefault() ?? ""),
            FullName = string.Join(' ', new[] { fname, surname }.Where(x => x.Length > 0)),
            Qth = Text(c, "addr2"),
            State = state,
            County = Text(c, "county"),
            Locator = Text(c, "grid"),
            Country = Text(c, "country"),
            Source = Name,
            Note = Text(s, "Message"),
        }, "", false);
    }

    internal static string Capitalise(string w) =>
        w.Length == 0 ? w : char.ToUpperInvariant(w[0]) + w[1..].ToLowerInvariant();
}

/// <summary>HamQTH.com's free XML service (hamqth.com/xml.php): any HamQTH
/// account; a session lasts an hour.</summary>
public sealed class HamQthLookup(HttpClient http) : XmlLookup(http)
{
    public const string Url = "https://www.hamqth.com/xml.php";
    public override string Name => "HamQTH";

    protected override Uri LoginUri(string user, string password) => new($"{Url}?u={Q(user)}&p={Q(password)}");

    protected override Uri CallUri(string session, string call) =>
        new($"{Url}?id={Q(session)}&callsign={Q(call)}&prg={Q(Agent)}");

    protected override (string? Key, string Error) ReadSession(XElement root)
    {
        var s = Child(root, "session");
        var key = Text(s, "session_id");
        return (key.Length > 0 ? key : null, Text(s, "error"));
    }

    protected override (CallInfo? Info, string Error, bool SessionGone) ReadCall(XElement root)
    {
        var c = Child(root, "search");
        if (c == null || Text(c, "callsign").Length == 0)
        {
            var error = Text(Child(root, "session"), "error");
            return (null, error, error.Contains("session", StringComparison.OrdinalIgnoreCase));
        }
        var nick = Text(c, "nick");
        var full = Text(c, "adr_name");
        return (new CallInfo
        {
            Call = Text(c, "callsign").ToUpperInvariant(),
            Name = nick.Length > 0 ? nick : QrzLookup.Capitalise(full.Split(' ', StringSplitOptions.RemoveEmptyEntries).FirstOrDefault() ?? ""),
            FullName = full,
            Qth = Text(c, "qth") is { Length: > 0 } q ? q : Text(c, "adr_city"),
            State = Text(c, "us_state"),
            County = Text(c, "us_county"),
            Locator = Text(c, "grid"),
            Country = Text(c, "country"),
            Source = Name,
        }, "", false);
    }
}
