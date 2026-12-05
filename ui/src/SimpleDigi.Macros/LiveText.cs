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
}
