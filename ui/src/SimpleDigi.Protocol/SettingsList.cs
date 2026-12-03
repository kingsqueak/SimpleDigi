using System.Globalization;
using System.Text.Json.Nodes;

namespace SimpleDigi.Protocol;

public enum SettingType { Bool, Int, Double, String }

/// <summary>One of the values a setting with <c>choices</c> can have.</summary>
public sealed record SettingChoice(JsonNode Value, string Label)
{
    public override string ToString() => Label;
}

/// <summary>One entry of <c>settings.list</c> (PROTOCOL.md, "Settings pages").</summary>
public sealed class SettingInfo
{
    public required string Key { get; init; }
    public required SettingType Type { get; init; }
    public JsonNode? Value { get; init; }
    public JsonNode? Default { get; init; }
    /// <summary>A few words: what the setting is. Empty from an engine before S4h.</summary>
    public string Label { get; init; } = "";
    /// <summary>What it does and when to change it (before S4h: fldigi's one line).</summary>
    public string Doc { get; init; } = "";
    /// <summary>"Hz", "WPM" or empty.</summary>
    public string Unit { get; init; } = "";
    /// <summary>What the engine takes; it refuses a value outside.</summary>
    public double? Min { get; init; }
    public double? Max { get; init; }
    /// <summary>What most operators use; a value outside gets a hint.</summary>
    public double? CommonLow { get; init; }
    public double? CommonHigh { get; init; }
    /// <summary>The page's id; <see cref="SettingsList.Unused"/> for a setting nothing reads.</summary>
    public string Group { get; init; } = SettingsList.General;
    public IReadOnlyList<SettingChoice> Choices { get; init; } = [];

    /// <summary>The key without <c>modem.</c> or <c>engine.</c>.</summary>
    public string Name => Key[(Key.IndexOf('.') + 1)..];
}

public sealed record SettingsPage(string Id, string Title);

/// <summary>
/// The reply to <c>settings.list</c>: the settings and the pages they go on.
/// The pages come from the engine, so a client shows a new modem's settings
/// without knowing the modem.
/// </summary>
public sealed class SettingsList
{
    public const string General = "general";
    public const string Unused = "unused";

    public IReadOnlyList<SettingsPage> Pages { get; private init; } = [];
    public IReadOnlyList<SettingInfo> Settings { get; private init; } = [];

    /// <summary>The settings of one page, in the engine's order; never the unused ones.</summary>
    public IEnumerable<SettingInfo> On(string pageId) => Settings.Where(s => s.Group == pageId);

    public static SettingsList Parse(JsonObject reply)
    {
        var settings = new List<SettingInfo>();
        foreach (var e in (reply["settings"] as JsonArray ?? []).OfType<JsonObject>())
        {
            var key = Str(e["key"]);
            SettingType? type = Str(e["type"]) switch
            {
                "bool" => SettingType.Bool,
                "int" => SettingType.Int,
                "double" => SettingType.Double,
                "string" => SettingType.String,
                _ => null,           // a type from a later engine: not shown
            };
            if (key.Length == 0 || type is not { } t) continue;
            var choices = (e["choices"] as JsonArray ?? []).OfType<JsonObject>()
                .Where(c => c["value"] != null)
                .Select(c => new SettingChoice(c["value"]!.DeepClone(), Str(c["label"]) is { Length: > 0 } l ? l : Format(c["value"])))
                .ToList();
            settings.Add(new SettingInfo
            {
                Key = key,
                Type = t,
                Value = e["value"]?.DeepClone(),
                Default = e["default"]?.DeepClone(),
                Label = Str(e["label"]).Trim(),
                Doc = Str(e["doc"]).Trim(),
                Unit = Str(e["unit"]).Trim(),
                Min = Num(e["min"]),
                Max = Num(e["max"]),
                CommonLow = e["common"] is JsonArray c && c.Count == 2 ? Num(c[0]) : null,
                CommonHigh = e["common"] is JsonArray c2 && c2.Count == 2 ? Num(c2[1]) : null,
                Group = Str(e["group"]) is { Length: > 0 } g ? g : General,
                Choices = choices,
            });
        }
        var pages = (reply["pages"] as JsonArray ?? []).OfType<JsonObject>()
            .Select(p => new SettingsPage(Str(p["id"]), Str(p["title"]) is { Length: > 0 } title ? title : Str(p["id"])))
            .Where(p => p.Id.Length > 0 && p.Id != Unused)
            .ToList();
        // A group no page was given for still gets one.
        foreach (var g in settings.Select(s => s.Group).Distinct())
            if (g != Unused && pages.All(p => p.Id != g)) pages.Add(new SettingsPage(g, g.ToUpperInvariant()));
        return new SettingsList { Pages = pages, Settings = settings };
    }

    private static string Str(JsonNode? n) => n is JsonValue v && v.TryGetValue<string>(out var s) ? s : "";
    private static double? Num(JsonNode? n) => AsDouble(n) is { } d && double.IsFinite(d) ? d : null;

    /// <summary>A number from the wire (any numeric kind) or one made here (int, double).</summary>
    public static double? AsDouble(JsonNode? n)
    {
        if (n is not JsonValue v) return null;
        if (v.TryGetValue<double>(out var d)) return d;
        if (v.TryGetValue<int>(out var i)) return i;
        if (v.TryGetValue<long>(out var l)) return l;
        return null;
    }

    /// <summary>A number as a person reads it: 0.5, 1500, -30.</summary>
    public static string Number(double v) => v.ToString("0.############", CultureInfo.InvariantCulture);

    /// <summary>Why the engine would refuse this value (outside min and max), or null.</summary>
    public static string? OutOfLimits(SettingInfo s, JsonNode? v)
    {
        if (s.Choices.Count > 0 || AsDouble(v) is not { } x) return null;
        var u = s.Unit.Length > 0 ? " " + s.Unit : "";
        if (s.Min is { } lo && s.Max is { } hi && (x < lo || x > hi)) return $"From {Number(lo)} to {Number(hi)}{u}";
        if (s.Min is { } lo2 && x < lo2) return $"At least {Number(lo2)}{u}";
        if (s.Max is { } hi2 && x > hi2) return $"At most {Number(hi2)}{u}";
        return null;
    }

    /// <summary>A line for a value outside what most operators use, or null.</summary>
    public static string? Unusual(SettingInfo s, JsonNode? v)
    {
        if (s.Choices.Count > 0 || s.CommonLow is not { } lo || s.CommonHigh is not { } hi) return null;
        if (AsDouble(v) is not { } x || (x >= lo && x <= hi)) return null;
        var u = s.Unit.Length > 0 ? " " + s.Unit : "";
        return $"Unusual value: most stations use {Number(lo)} to {Number(hi)}{u}.";
    }

    /// <summary>A value as the user types it: no quotes, a point for decimals.</summary>
    public static string Format(JsonNode? v)
    {
        if (v is not JsonValue j) return "";
        if (j.TryGetValue<string>(out var s)) return s;
        if (j.TryGetValue<bool>(out var b)) return b ? "on" : "off";
        if (j.TryGetValue<long>(out var l)) return l.ToString(CultureInfo.InvariantCulture);
        if (j.TryGetValue<double>(out var d)) return d.ToString("0.############", CultureInfo.InvariantCulture);
        return v.ToJsonString();
    }

    /// <summary>What the user typed, as a value of the setting's type; null and
    /// <paramref name="error"/> when it is not one. A comma counts as a decimal point.</summary>
    public static JsonNode? FromText(SettingType type, string text, out string? error)
    {
        error = null;
        text = text.Trim();
        switch (type)
        {
            case SettingType.String:
                return JsonValue.Create(text);
            case SettingType.Int:
                if (int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var i)) return JsonValue.Create(i);
                error = "A whole number is needed";
                return null;
            case SettingType.Double:
                if (double.TryParse(text.Replace(',', '.'), NumberStyles.Float, CultureInfo.InvariantCulture, out var d) && double.IsFinite(d))
                    return JsonValue.Create(d);
                error = "A number is needed";
                return null;
            default:
                if (text is "on" or "true" or "1") return JsonValue.Create(true);
                if (text is "off" or "false" or "0") return JsonValue.Create(false);
                error = "on or off";
                return null;
        }
    }

    /// <summary>Same value: numbers by value (3 and 3.0), the rest as written.</summary>
    public static bool Same(JsonNode? a, JsonNode? b)
    {
        if (a is JsonValue x && b is JsonValue y && x.TryGetValue<double>(out var dx) && y.TryGetValue<double>(out var dy))
            return dx == dy;
        return Format(a) == Format(b) && (a == null) == (b == null);
    }
}
