namespace SimpleDigi.Macros;

/// <summary>
/// The text handed to the transmitter in one transmission, and how much of it
/// has gone out. The engine echoes each character as the modem sends it; the
/// echo is matched against the text, so that the part already on the air can
/// be shown greyed. A modem may change what it sends (capitals only, a
/// character it does not have left out), and the echo also carries what was
/// not typed here: an echoed character is looked for a little way ahead, and
/// one that is not found is passed over.
/// </summary>
public sealed class SentProgress
{
    private const int LookAhead = 8;

    public string Text { get; private set; } = "";
    /// <summary>Characters of <see cref="Text"/> that have gone out.</summary>
    public int Done { get; private set; }

    public string Sent => Text[..Done];
    public string Waiting => Text[Done..];

    public void Queue(string text) => Text += text;

    public void Clear() { Text = ""; Done = 0; }

    /// <summary>The last n characters are taken back (the operator backspaced over them).</summary>
    public void Unqueue(int n)
    {
        n = Math.Clamp(n, 0, Text.Length);
        Text = Text[..^n];
        if (Done > Text.Length) Done = Text.Length;
    }

    /// <summary>Characters the modem has just sent. True when more of the text is done.</summary>
    public bool Echo(string echoed)
    {
        int before = Done;
        foreach (char c in echoed)
        {
            // A space or a new line of the modem's own must not jump over words.
            int look = char.IsWhiteSpace(c) ? 1 : LookAhead;
            for (int k = 0; k < look && Done + k < Text.Length; k++)
            {
                if (!Same(Text[Done + k], c)) continue;
                Done += k + 1;
                break;
            }
        }
        return Done != before;
    }

    private static bool Same(char a, char b) =>
        char.IsWhiteSpace(a) ? char.IsWhiteSpace(b) : char.ToUpperInvariant(a) == char.ToUpperInvariant(b);
}
