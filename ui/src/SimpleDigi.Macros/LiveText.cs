namespace SimpleDigi.Macros;

/// <summary>Typing while transmitting: finished words go to the transmitter,
/// the word still being typed stays in the box, where it can be corrected.</summary>
public static class LiveText
{
    /// <summary>What of the transmit box goes out now (up to and including its
    /// last space or line end) and what stays.</summary>
    public static (string Send, string Keep) Split(string box)
    {
        int i = box.Length - 1;
        while (i >= 0 && !char.IsWhiteSpace(box[i])) i--;
        return (box[..(i + 1)], box[(i + 1)..]);
    }

    public enum EditKind { Free, Backspace, Refused }

    /// <summary>What a change of the transmit box means, when its first
    /// <paramref name="committed"/> characters have already gone to the
    /// transmitter. A change after them is free. Taking away the last of them
    /// (and nothing else of them) is a backspace over sent text: Count
    /// characters, to be sent as backspaces. Anything else would change what
    /// is already on its way, and is refused.</summary>
    public static (EditKind Kind, int Count) Edit(string before, string after, int committed)
    {
        committed = Math.Clamp(committed, 0, before.Length);
        int p = 0;
        while (p < before.Length && p < after.Length && before[p] == after[p]) p++;
        if (p >= committed) return (EditKind.Free, 0);
        var tail = before[committed..];
        if (after.Length == p + tail.Length && after.EndsWith(tail, StringComparison.Ordinal)) return (EditKind.Backspace, committed - p);
        return (EditKind.Refused, 0);
    }
}
