using System.Text;

namespace SimpleDigi.Protocol;

/// <summary>
/// Keeps received text by its address (decoder, channel, offset), as
/// PROTOCOL.md "Reconnecting, and joining late" asks: a character whose offset
/// is already held is dropped, whichever way it came (an <c>rx.text</c> event or
/// an <c>rx.history</c> reply), so their order does not matter.
///
/// Offsets count Unicode code points, not UTF-16 units: C# strings are sliced
/// here by code point.
/// </summary>
public sealed class TextStore
{
    private readonly Dictionary<(int decoder, string channel), long> _next = new();

    /// <summary>What to show of a piece of text, and how many characters were
    /// lost before it (a gap the engine reported by jumping offsets).</summary>
    public readonly record struct Accepted(string Text, long Missed);

    /// <summary>The offset the next new character of that channel will have, or
    /// -1 when nothing is held yet.</summary>
    public long Next(int decoder, string channel) =>
        _next.TryGetValue((decoder, channel), out var n) ? n : -1;

    /// <summary>Forget everything: a new engine session.</summary>
    public void Reset() => _next.Clear();

    /// <summary>Take a piece of text that starts at <paramref name="offset"/>.
    /// Returns the part not already held (possibly empty) and the gap before it.
    /// The first piece of a channel is taken as it is, with no gap.</summary>
    public Accepted Add(int decoder, string channel, long offset, string text)
    {
        var key = (decoder, channel);
        long len = CodePoints(text);
        if (!_next.TryGetValue(key, out var held))
        {
            _next[key] = offset + len;
            return new Accepted(text, 0);
        }
        long end = offset + len;
        if (end <= held) return new Accepted("", 0);
        long missed = 0;
        if (offset < held) text = SkipCodePoints(text, held - offset);
        else missed = offset - held;
        _next[key] = end;
        return new Accepted(text, missed);
    }

    /// <summary><c>rx.cleared</c>: nothing before <paramref name="offset"/> is
    /// wanted any more, and text from there on is new.</summary>
    public void Cleared(int decoder, string channel, long offset)
    {
        var key = (decoder, channel);
        if (!_next.TryGetValue(key, out var held) || held < offset) _next[key] = offset;
    }

    public static long CodePoints(string s)
    {
        long n = 0;
        for (int i = 0; i < s.Length; i++)
        {
            if (char.IsHighSurrogate(s[i]) && i + 1 < s.Length && char.IsLowSurrogate(s[i + 1])) i++;
            n++;
        }
        return n;
    }

    public static string SkipCodePoints(string s, long count)
    {
        int i = 0;
        while (count > 0 && i < s.Length)
        {
            if (char.IsHighSurrogate(s[i]) && i + 1 < s.Length && char.IsLowSurrogate(s[i + 1])) i += 2;
            else i++;
            count--;
        }
        return s[i..];
    }
}

/// <summary>Messages kept by <c>messageId</c>, with <c>replaces</c> honoured.</summary>
public sealed class MessageStore
{
    private readonly SortedDictionary<long, System.Text.Json.Nodes.JsonObject> _byId = new();

    public long Last { get; private set; }

    public void Reset() { _byId.Clear(); Last = 0; }

    /// <summary>Adds a message. Returns false if it was already held. When it
    /// replaces an earlier one, <paramref name="replaced"/> names that one.</summary>
    public bool Add(System.Text.Json.Nodes.JsonObject m, out long? replaced)
    {
        replaced = null;
        long id = m["messageId"]?.GetValue<long>() ?? 0;
        if (id <= 0 || _byId.ContainsKey(id)) return false;
        _byId[id] = m;
        if (id > Last) Last = id;
        if (m["replaces"] is { } r && r.GetValue<long>() is var rid && _byId.Remove(rid)) replaced = rid;
        return true;
    }

    public IEnumerable<System.Text.Json.Nodes.JsonObject> All => _byId.Values;
}
