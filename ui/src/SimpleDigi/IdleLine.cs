using System.Text;

namespace SimpleDigi;

/// <summary>
/// The secondary text of DominoEX and THOR, the "idle text" a station sends
/// in the background while its operator is not typing. It runs alongside the
/// main text, so mixed into the received text it breaks up what the station
/// types; SimpleDigi shows it on one line of its own under the received text.
/// This keeps that line: the newest characters, on one line, and whose they
/// are (the station heard, or our own while we transmit).
/// </summary>
public sealed class IdleLine
{
    /// <summary>The most characters kept; the line shows the newest that fit.</summary>
    public const int Keep = 200;

    private readonly StringBuilder _text = new();

    public string Text => _text.ToString();
    /// <summary>The text is our own idle text, sent while we transmit.</summary>
    public bool Ours { get; private set; }

    /// <summary>Adds characters as they arrive. Line breaks and other control
    /// characters become one space. A change between heard and sent starts
    /// the line again, so the two are never run together.</summary>
    public void Add(string s, bool ours)
    {
        if (ours != Ours) { _text.Clear(); Ours = ours; }
        foreach (char c in s)
        {
            if (c < ' ' || c == '\x7f')
            {
                if (_text.Length > 0 && _text[^1] != ' ') _text.Append(' ');
            }
            else _text.Append(c);
        }
        if (_text.Length > Keep)
        {
            int cut = _text.Length - Keep;
            if (char.IsLowSurrogate(_text[cut])) cut++;   // never half a character
            _text.Remove(0, cut);
        }
    }

    public void Clear() { _text.Clear(); Ours = false; }
}
