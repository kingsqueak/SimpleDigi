namespace SimpleDigi;

/// <summary>
/// How the received text and the transmit text box look: background, text
/// colours and font, as TCIdigi's (fldigi's) Colours and Fonts → Text Ctrls.
/// Colours are "#RRGGBB"; a font of "" is the built-in fixed-width list.
/// Kept in ui.json (<see cref="UiSettings.Look"/>).
/// </summary>
public sealed class TextLook
{
    /// <summary>The fixed-width fonts tried in turn when no font is chosen.</summary>
    public const string DefaultFont = "Menlo, Consolas, DejaVu Sans Mono, monospace";
    public const double MinSize = 8, MaxSize = 40;

    // ---- the received text ----
    public string RxBackground { get; set; } = "#171A21";
    /// <summary>Text decoded from the signal (fldigi's RX font colour).</summary>
    public string RxText { get; set; } = "#E6E8EB";
    /// <summary>What we sent, shown back in the received text (fldigi's XMIT).</summary>
    public string RxSent { get; set; } = "#FF6B6B";
    /// <summary>Control characters and skipped text (fldigi's CTRL and SKIP).</summary>
    public string RxControl { get; set; } = "#788296";
    /// <summary>A mode's second text, such as the secondary channel of DominoEX or THOR.</summary>
    public string RxSecondary { get; set; } = "#8CB4DC";
    /// <summary>SimpleDigi's own notes in the text: RxID heard, text lost.</summary>
    public string RxNote { get; set; } = "#F2A93B";
    /// <summary>A call the engine spotted (underlined; a click picks it).</summary>
    public string RxCall { get; set; } = "#7CC4FF";
    /// <summary>The background behind what an alert found.</summary>
    public string RxAlert { get; set; } = "#6E5400";
    public string RxFont { get; set; } = "";
    public double RxSize { get; set; } = 14;

    // ---- the transmit text box ----
    public string TxBackground { get; set; } = "#101216";
    public string TxText { get; set; } = "#E6E8EB";
    public string TxFont { get; set; } = "";
    public double TxSize { get; set; } = 14;

    /// <summary>The background of selected text, in both.</summary>
    public string Selection { get; set; } = "#3A5A8C";

    public TextLook Copy() => (TextLook)MemberwiseClone();

    /// <summary>A colour as this file keeps them: "#RRGGBB".</summary>
    public static bool IsColour(string? c) =>
        c is { Length: 7 } && c[0] == '#' && c.Skip(1).All(Uri.IsHexDigit);

    /// <summary>Anything missing or unreadable (a hand-edited ui.json) back to its default.</summary>
    public void Normalise()
    {
        var d = new TextLook();
        static string Fix(string? c, string def) => IsColour(c) ? c!.ToUpperInvariant() : def;
        RxBackground = Fix(RxBackground, d.RxBackground);
        RxText = Fix(RxText, d.RxText);
        RxSent = Fix(RxSent, d.RxSent);
        RxControl = Fix(RxControl, d.RxControl);
        RxSecondary = Fix(RxSecondary, d.RxSecondary);
        RxNote = Fix(RxNote, d.RxNote);
        RxCall = Fix(RxCall, d.RxCall);
        RxAlert = Fix(RxAlert, d.RxAlert);
        TxBackground = Fix(TxBackground, d.TxBackground);
        TxText = Fix(TxText, d.TxText);
        Selection = Fix(Selection, d.Selection);
        RxFont ??= "";
        TxFont ??= "";
        RxSize = double.IsFinite(RxSize) ? Math.Clamp(RxSize, MinSize, MaxSize) : d.RxSize;
        TxSize = double.IsFinite(TxSize) ? Math.Clamp(TxSize, MinSize, MaxSize) : d.TxSize;
    }

    public static IReadOnlyList<TextLookPreset> Presets { get; } =
    [
        new TextLookPreset("SimpleDigi dark", "Light text on a dark background: SimpleDigi's own colours", l => CopyColours(new TextLook(), l)),
        new TextLookPreset("fldigi light", "Black text on cream (receive) and pale blue (transmit), as fldigi and TCIdigi have them", l =>
        {
            l.RxBackground = "#FFF2BE"; l.RxText = "#000000"; l.RxSent = "#FF0000"; l.RxControl = "#00A800";
            l.RxSecondary = "#A800A8"; l.RxNote = "#0000FF"; l.RxCall = "#0000C0"; l.RxAlert = "#FFD24A";
            l.TxBackground = "#C8EBEB"; l.TxText = "#000000"; l.Selection = "#A8C8F0";
        }),
        new TextLookPreset("Black on white", "Plain black text on white, for a bright room", l =>
        {
            l.RxBackground = "#FFFFFF"; l.RxText = "#000000"; l.RxSent = "#C00000"; l.RxControl = "#008000";
            l.RxSecondary = "#800080"; l.RxNote = "#B05A00"; l.RxCall = "#0040C0"; l.RxAlert = "#FFE066";
            l.TxBackground = "#FFFFFF"; l.TxText = "#000000"; l.Selection = "#B4D0F5";
        }),
        new TextLookPreset("Green screen", "Green text on black, as an old terminal", l =>
        {
            l.RxBackground = "#000000"; l.RxText = "#33FF66"; l.RxSent = "#FFB000"; l.RxControl = "#1E8C3C";
            l.RxSecondary = "#66CCFF"; l.RxNote = "#C0C0C0"; l.RxCall = "#B0FFC8"; l.RxAlert = "#5A4A00";
            l.TxBackground = "#000000"; l.TxText = "#33FF66"; l.Selection = "#205A30";
        }),
    ];

    private static void CopyColours(TextLook from, TextLook to)
    {
        to.RxBackground = from.RxBackground; to.RxText = from.RxText; to.RxSent = from.RxSent;
        to.RxControl = from.RxControl; to.RxSecondary = from.RxSecondary; to.RxNote = from.RxNote;
        to.RxCall = from.RxCall; to.RxAlert = from.RxAlert;
        to.TxBackground = from.TxBackground; to.TxText = from.TxText; to.Selection = from.Selection;
    }
}

/// <summary>A ready-made set of colours for <see cref="TextLook"/> (fonts are left as they are).</summary>
public sealed record TextLookPreset(string Name, string Tip, Action<TextLook> Apply)
{
    public override string ToString() => Name;
}
