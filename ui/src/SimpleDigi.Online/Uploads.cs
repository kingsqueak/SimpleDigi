using System.Globalization;
using System.Net;
using System.Text;
using System.Text.RegularExpressions;
using SimpleDigi.Logbook;

namespace SimpleDigi.Online;

/// <summary>What an upload came to. A contact the service already had counts as
/// sent (<see cref="Duplicate"/>): it is there either way.</summary>
public sealed record UploadResult(bool Ok, bool Duplicate, string Message)
{
    public static UploadResult Fail(string why) => new(false, false, why);
}

/// <summary>The ADIF fields that record an upload in the local log, as fldigi and
/// other loggers write them.</summary>
public static class UploadMarks
{
    public static void MarkQrz(AdifRecord r, DateTime utc)
    {
        r.Set("QRZCOM_QSO_UPLOAD_STATUS", "Y");
        r.Set("QRZCOM_QSO_UPLOAD_DATE", Adif.Date(utc));
    }

    public static void MarkEqsl(AdifRecord r, DateTime utc)
    {
        r.Set("EQSL_QSL_SENT", "Y");
        r.Set("EQSL_QSLSDATE", Adif.Date(utc));
    }

    public static bool SentToQrz(AdifRecord r) => r["QRZCOM_QSO_UPLOAD_STATUS"].Equals("Y", StringComparison.OrdinalIgnoreCase);
    public static bool SentToEqsl(AdifRecord r) => r["EQSL_QSL_SENT"].Equals("Y", StringComparison.OrdinalIgnoreCase);
}

/// <summary>
/// The QRZ Logbook's API (logbook.qrz.com/api): a form POST with the logbook's
/// API key (QRZ: My Logbook, Settings, "API key"). Any QRZ member may use it; the
/// key belongs to one logbook, whose call must be the contact's STATION_CALLSIGN.
/// </summary>
public sealed class QrzLogbook(HttpClient http)
{
    public const string Url = "https://logbook.qrz.com/api";
    public string ApiKey { get; set; } = "";
    public string Agent { get; set; } = "SimpleDigi";

    public async Task<UploadResult> InsertAsync(AdifRecord r, CancellationToken ct = default)
    {
        if (ApiKey.Trim().Length == 0) return UploadResult.Fail("Set the QRZ logbook's API key first (Log, Online)");
        if (!r.Has("STATION_CALLSIGN")) return UploadResult.Fail("The contact has no station call: set your call in Settings (MYCALL)");
        var (form, error) = await Post(new() { ["ACTION"] = "INSERT", ["ADIF"] = Adif.Write(r).TrimEnd() }, ct);
        if (form == null) return UploadResult.Fail(error);
        var result = form.GetValueOrDefault("RESULT", "");
        var reason = form.GetValueOrDefault("REASON", "");
        if (result.Equals("OK", StringComparison.OrdinalIgnoreCase))
            return new(true, false, $"QRZ logbook: logged (id {form.GetValueOrDefault("LOGID", "?")})");
        if (reason.Contains("duplicate", StringComparison.OrdinalIgnoreCase))
            return new(true, true, "QRZ logbook already has this contact");
        if (result.Equals("AUTH", StringComparison.OrdinalIgnoreCase))
            return UploadResult.Fail("QRZ logbook: the API key was not accepted" + (reason.Length > 0 ? $" ({reason})" : ""));
        return UploadResult.Fail("QRZ logbook: " + (reason.Length > 0 ? reason : $"not logged ({result})"));
    }

    /// <summary>Checks the key: the logbook's call and how many contacts it holds.</summary>
    public async Task<UploadResult> StatusAsync(CancellationToken ct = default)
    {
        if (ApiKey.Trim().Length == 0) return UploadResult.Fail("No QRZ logbook API key");
        var (form, error) = await Post(new() { ["ACTION"] = "STATUS" }, ct);
        if (form == null) return UploadResult.Fail(error);
        if (!form.GetValueOrDefault("RESULT", "").Equals("OK", StringComparison.OrdinalIgnoreCase))
            return UploadResult.Fail("QRZ logbook: " + (form.GetValueOrDefault("REASON", "") is { Length: > 0 } why ? why : "the API key was not accepted"));
        // DATA is itself a form: CALLSIGN=…&COUNT=…; QRZ sends it encoded.
        var data = ParseForm(form.GetValueOrDefault("DATA", ""));
        var call = data.GetValueOrDefault("CALLSIGN", form.GetValueOrDefault("CALLSIGN", ""));
        var count = data.GetValueOrDefault("COUNT", form.GetValueOrDefault("COUNT", ""));
        return new(true, false, $"QRZ logbook key works" + (call.Length > 0 ? $": logbook of {call}" : "") + (count.Length > 0 ? $", {count} contacts" : ""));
    }

    private async Task<(Dictionary<string, string>? Form, string Error)> Post(Dictionary<string, string> fields, CancellationToken ct)
    {
        fields["KEY"] = ApiKey.Trim();
        try
        {
            using var req = new HttpRequestMessage(HttpMethod.Post, Url) { Content = new FormUrlEncodedContent(fields) };
            req.Headers.UserAgent.ParseAdd(Agent);
            using var resp = await http.SendAsync(req, ct);
            var body = await resp.Content.ReadAsStringAsync(ct);
            if (!resp.IsSuccessStatusCode) return (null, $"QRZ logbook answered {(int)resp.StatusCode} {resp.ReasonPhrase}");
            return (ParseForm(body), "");
        }
        catch (HttpRequestException e) { return (null, $"Cannot reach the QRZ logbook: {e.Message}"); }
        catch (TaskCanceledException) when (!ct.IsCancellationRequested) { return (null, "The QRZ logbook did not answer in time"); }
    }

    /// <summary>QRZ's answer: name=value pairs joined by &amp;, the values URL-encoded.</summary>
    public static Dictionary<string, string> ParseForm(string body)
    {
        var d = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (var part in body.Trim().Split('&'))
        {
            int eq = part.IndexOf('=');
            if (eq <= 0) continue;
            d[part[..eq].Trim()] = WebUtility.UrlDecode(part[(eq + 1)..]).Trim();
        }
        return d;
    }
}

/// <summary>
/// eQSL.cc's ADIF import (importADIF.cfm), as fldigi sends it: one record with the
/// user's eQSL login in its header, in the query of a GET. eQSL answers with a
/// web page whose "Result:", "Error:", "Warning:" and "Caution:" lines say what
/// happened.
/// </summary>
public sealed class EqslUpload(HttpClient http)
{
    public const string Url = "https://www.eqsl.cc/qslcard/importADIF.cfm";
    public string User { get; set; } = "";
    public string Password { get; set; } = "";
    /// <summary>The QTH nickname of the eQSL account's location, when it has more than one.</summary>
    public string Nickname { get; set; } = "";
    /// <summary>The card's message; {CALL}, {NAME} and {MODE} are filled in.</summary>
    public string Message { get; set; } = "";
    public string Agent { get; set; } = "SimpleDigi";

    public bool HasLogin => User.Trim().Length > 0 && Password.Length > 0;

    /// <summary>The ADIF eQSL is sent: its login, then the contact.</summary>
    public string Build(AdifRecord r)
    {
        var sb = new StringBuilder("upload ");
        F(sb, "ADIF_VER", Adif.Version);
        F(sb, "EQSL_USER", User.Trim().ToUpperInvariant());
        F(sb, "EQSL_PSWD", Password);
        F(sb, "PROGRAMID", "SimpleDigi");
        sb.Append("<EOH>");
        F(sb, "APP_EQSL_QTH_NICKNAME", Nickname.Trim());
        F(sb, "CALL", r.Call);
        F(sb, "MODE", r.Mode);
        F(sb, "SUBMODE", r.Submode);
        if (r.FreqMhz is { } f) F(sb, "FREQ", f.ToString("0.0000", CultureInfo.InvariantCulture));
        F(sb, "BAND", r.Band);
        F(sb, "QSO_DATE", r["QSO_DATE"]);
        // eQSL matches contacts on the minute.
        F(sb, "TIME_ON", r["TIME_ON"].Length >= 4 ? r["TIME_ON"][..4] : r["TIME_ON"]);
        F(sb, "RST_SENT", r["RST_SENT"]);
        F(sb, "QSLMSG", CardMessage(r));
        sb.Append("<EOR>");
        return sb.ToString();
    }

    public string CardMessage(AdifRecord r) =>
        Message.Replace("{CALL}", r.Call).Replace("{NAME}", r["NAME"])
               .Replace("{MODE}", r.Submode.Length > 0 ? $"{r.Mode}/{r.Submode}" : r.Mode).Trim();

    private static void F(StringBuilder sb, string name, string value)
    {
        if (value.Length == 0) return;
        sb.Append('<').Append(name).Append(':').Append(Encoding.UTF8.GetByteCount(value).ToString(CultureInfo.InvariantCulture))
          .Append('>').Append(value);
    }

    public async Task<UploadResult> UploadAsync(AdifRecord r, CancellationToken ct = default)
    {
        if (!HasLogin) return UploadResult.Fail("Set the eQSL user and password first (Log, Online)");
        if (!r.Has("QSO_DATE") || !r.Has("TIME_ON") || !r.Has("MODE") || !r.Has("BAND"))
            return UploadResult.Fail("eQSL needs the date, time, band and mode of the contact");
        var uri = Url + "?ADIFdata=" + Uri.EscapeDataString(Build(r));
        try
        {
            using var req = new HttpRequestMessage(HttpMethod.Get, uri);
            req.Headers.UserAgent.ParseAdd(Agent);
            using var resp = await http.SendAsync(req, ct);
            var body = await resp.Content.ReadAsStringAsync(ct);
            if (!resp.IsSuccessStatusCode) return UploadResult.Fail($"eQSL answered {(int)resp.StatusCode} {resp.ReasonPhrase}");
            return ReadAnswer(body);
        }
        catch (HttpRequestException e) { return UploadResult.Fail($"Cannot reach eQSL: {e.Message}"); }
        catch (TaskCanceledException) when (!ct.IsCancellationRequested) { return UploadResult.Fail("eQSL did not answer in time"); }
    }

    /// <summary>Reads eQSL's page: "Result: 1 out of 1 records added" is success.</summary>
    public static UploadResult ReadAnswer(string html)
    {
        var text = WebUtility.HtmlDecode(Regex.Replace(html, "<[^>]*>", "\n"));
        string result = "", problem = "";
        foreach (var raw in text.Split('\n'))
        {
            var line = Regex.Replace(raw, @"\s+", " ").Trim();
            if (line.StartsWith("Result:", StringComparison.Ordinal)) { if (result.Length == 0) result = line[7..].Trim(); }
            else if (line.StartsWith("Error:", StringComparison.Ordinal) || line.StartsWith("Warning:", StringComparison.Ordinal)
                     || line.StartsWith("Caution:", StringComparison.Ordinal))
            {
                if (problem.Length == 0 || (line.StartsWith("Error:") && !problem.StartsWith("Error:"))) problem = line;
            }
        }
        if (problem.Contains("Duplicate", StringComparison.OrdinalIgnoreCase))
            return new(true, true, "eQSL already has this contact");
        if (problem.StartsWith("Error:", StringComparison.Ordinal)) return UploadResult.Fail("eQSL " + problem);
        if (result.Length == 0 || result.StartsWith("0 ", StringComparison.Ordinal))
            return UploadResult.Fail(problem.Length > 0 ? "eQSL " + problem : "eQSL did not take the contact");
        return new(true, false, "eQSL: " + result + (problem.Length > 0 ? $" ({problem})" : ""));
    }
}
