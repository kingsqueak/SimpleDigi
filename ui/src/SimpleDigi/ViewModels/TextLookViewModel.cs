using System.ComponentModel;
using System.Runtime.CompilerServices;
using Avalonia.Media;
using Avalonia.Threading;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SimpleDigi.ViewModels;

/// <summary>A font in the font lists: "" is SimpleDigi's own fixed-width list.</summary>
public sealed record FontChoice(string Value, string Label, FontFamily Family, bool Fixed)
{
    public override string ToString() => Label;
}

/// <summary>
/// The Colours and fonts window: the receive and transmit backgrounds, text
/// colours and fonts (<see cref="TextLook"/>). Every change shows at once in
/// the main window (<see cref="Changed"/>) and is kept in ui.json a moment later.
/// </summary>
public sealed partial class TextLookViewModel : ObservableObject
{
    private readonly UiSettings _settings;
    private readonly DispatcherTimer _save;
    private TextLook L => _settings.Look;

    /// <summary>The look changed: draw the panes again.</summary>
    public event Action<TextLook>? Changed;

    public TextLookViewModel(UiSettings settings)
    {
        _settings = settings;
        _save = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(600) };
        _save.Tick += (_, _) => { _save.Stop(); _settings.Save(); };
    }

    public TextLook Look => L;

    /// <summary>Writes a change waiting to be saved now (the window closes).</summary>
    public void SaveNow()
    {
        if (!_save.IsEnabled) return;
        _save.Stop();
        _settings.Save();
    }

    private void Touch(params string[] names)
    {
        foreach (var n in names) OnPropertyChanged(n);
        Changed?.Invoke(L);
        _save.Stop();
        _save.Start();
    }

    private static Color C(string hex) => Color.TryParse(hex, out var c) ? c : Colors.Magenta;
    public static string Hex(Color c) => $"#{c.R:X2}{c.G:X2}{c.B:X2}";

    /// <summary>Sets one colour of the look from a picker; the preview's brush goes with it.</summary>
    private void SetColour(Color value, Func<TextLook, string> get, Action<TextLook, string> set, [CallerMemberName] string name = "")
    {
        var hex = Hex(value);
        if (string.Equals(get(L), hex, StringComparison.OrdinalIgnoreCase)) return;
        set(L, hex);
        Touch(name, name + "Brush");
    }

    // ---- the receive colours ----
    public Color RxBackground { get => C(L.RxBackground); set => SetColour(value, l => l.RxBackground, (l, v) => l.RxBackground = v); }
    public Color RxText { get => C(L.RxText); set => SetColour(value, l => l.RxText, (l, v) => l.RxText = v); }
    public Color RxSent { get => C(L.RxSent); set => SetColour(value, l => l.RxSent, (l, v) => l.RxSent = v); }
    public Color RxControl { get => C(L.RxControl); set => SetColour(value, l => l.RxControl, (l, v) => l.RxControl = v); }
    public Color RxSecondary { get => C(L.RxSecondary); set => SetColour(value, l => l.RxSecondary, (l, v) => l.RxSecondary = v); }
    public Color RxNote { get => C(L.RxNote); set => SetColour(value, l => l.RxNote, (l, v) => l.RxNote = v); }
    public Color RxCall { get => C(L.RxCall); set => SetColour(value, l => l.RxCall, (l, v) => l.RxCall = v); }
    public Color RxAlert { get => C(L.RxAlert); set => SetColour(value, l => l.RxAlert, (l, v) => l.RxAlert = v); }
    // ---- the transmit colours, and the selection in both ----
    public Color TxBackground { get => C(L.TxBackground); set => SetColour(value, l => l.TxBackground, (l, v) => l.TxBackground = v); }
    public Color TxText { get => C(L.TxText); set => SetColour(value, l => l.TxText, (l, v) => l.TxText = v); }
    public Color Selection { get => C(L.Selection); set => SetColour(value, l => l.Selection, (l, v) => l.Selection = v); }

    // The preview's brushes.
    public IBrush RxBackgroundBrush => new SolidColorBrush(RxBackground);
    public IBrush RxTextBrush => new SolidColorBrush(RxText);
    public IBrush RxSentBrush => new SolidColorBrush(RxSent);
    public IBrush RxControlBrush => new SolidColorBrush(RxControl);
    public IBrush RxSecondaryBrush => new SolidColorBrush(RxSecondary);
    public IBrush RxNoteBrush => new SolidColorBrush(RxNote);
    public IBrush RxCallBrush => new SolidColorBrush(RxCall);
    public IBrush RxAlertBrush => new SolidColorBrush(RxAlert);
    public IBrush TxBackgroundBrush => new SolidColorBrush(TxBackground);
    public IBrush TxTextBrush => new SolidColorBrush(TxText);
    public IBrush SelectionBrush => new SolidColorBrush(Selection);

    // ---- fonts ----
    private List<FontChoice>? _allFonts;
    [ObservableProperty] private bool _fixedOnly = true;
    [ObservableProperty] private IReadOnlyList<FontChoice> _fonts = [];

    public static FontFamily FamilyOf(string font) => new(font.Length > 0 ? font + ", " + TextLook.DefaultFont : TextLook.DefaultFont);

    private static readonly FontChoice Builtin = new("", "SimpleDigi's fixed-width font", FamilyOf(""), true);

    /// <summary>The fonts of this computer, once, when the window first opens.</summary>
    public void LoadFonts()
    {
        if (_allFonts != null) return;
        var list = new List<FontChoice>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var family in FontManager.Current.SystemFonts)
        {
            var name = family.Name;
            if (name.Length == 0 || name.StartsWith('.') || !seen.Add(name)) continue;
            list.Add(new FontChoice(name, name, new FontFamily(name), IsFixed(family)));
        }
        list.Sort((a, b) => string.Compare(a.Label, b.Label, StringComparison.OrdinalIgnoreCase));
        _allFonts = list;
        FillFonts();
    }

    /// <summary>Whether every letter is the same width: an i as wide as an M.</summary>
    private static bool IsFixed(FontFamily family)
    {
        try
        {
            if (!FontManager.Current.TryGetGlyphTypeface(new Typeface(family), out var gt)) return false;
            if (gt.Metrics.IsFixedPitch) return true;
            var map = gt.CharacterToGlyphMap;
            if (!map.TryGetGlyph('i', out var gi) || !map.TryGetGlyph('M', out var gm)) return false;
            return gt.TryGetHorizontalGlyphAdvance(gi, out var ai) && gt.TryGetHorizontalGlyphAdvance(gm, out var am) && ai == am && ai > 0;
        }
        catch (Exception) { return false; }
    }

    partial void OnFixedOnlyChanged(bool value) => FillFonts();

    private bool _filling;

    private void FillFonts()
    {
        if (_allFonts == null) return;
        _filling = true;
        try
        {
            // The fonts in use stay in the list, fixed-width or not.
            Fonts = [Builtin, .. _allFonts.Where(f => !FixedOnly || f.Fixed || f.Value == L.RxFont || f.Value == L.TxFont)];
        }
        finally { _filling = false; }
        // A new list clears the boxes' choice; give it back once they have taken the list.
        Dispatcher.UIThread.Post(() =>
        {
            OnPropertyChanged(nameof(RxFontChoice));
            OnPropertyChanged(nameof(TxFontChoice));
        }, DispatcherPriority.Background);
    }

    private FontChoice ChoiceFor(string font) =>
        Fonts.FirstOrDefault(f => string.Equals(f.Value, font, StringComparison.OrdinalIgnoreCase))
        ?? (font.Length == 0 ? Builtin : new FontChoice(font, font + " (not on this computer)", FamilyOf(font), false));

    public FontChoice? RxFontChoice
    {
        get => ChoiceFor(L.RxFont);
        set
        {
            if (_filling || value == null || value.Value == L.RxFont) return;
            L.RxFont = value.Value;
            Touch(nameof(RxFontChoice), nameof(RxFamily));
        }
    }

    public FontChoice? TxFontChoice
    {
        get => ChoiceFor(L.TxFont);
        set
        {
            if (_filling || value == null || value.Value == L.TxFont) return;
            L.TxFont = value.Value;
            Touch(nameof(TxFontChoice), nameof(TxFamily));
        }
    }

    public FontFamily RxFamily => FamilyOf(L.RxFont);
    public FontFamily TxFamily => FamilyOf(L.TxFont);

    public decimal? RxSize
    {
        get => (decimal)L.RxSize;
        set
        {
            if (value is not { } v || (double)v == L.RxSize) return;
            L.RxSize = Math.Clamp((double)v, TextLook.MinSize, TextLook.MaxSize);
            Touch(nameof(RxSize), nameof(RxSizeD));
        }
    }

    public decimal? TxSize
    {
        get => (decimal)L.TxSize;
        set
        {
            if (value is not { } v || (double)v == L.TxSize) return;
            L.TxSize = Math.Clamp((double)v, TextLook.MinSize, TextLook.MaxSize);
            Touch(nameof(TxSize), nameof(TxSizeD));
        }
    }

    public double RxSizeD => L.RxSize;
    public double TxSizeD => L.TxSize;
    public decimal MinSize => (decimal)TextLook.MinSize;
    public decimal MaxSize => (decimal)TextLook.MaxSize;

    // ---- ready-made colours ----
    public IReadOnlyList<TextLookPreset> Presets => TextLook.Presets;

    [RelayCommand]
    private void UsePreset(TextLookPreset? preset)
    {
        if (preset == null) return;
        preset.Apply(L);
        Everything();
    }

    /// <summary>Colours, fonts and sizes all back to SimpleDigi's own.</summary>
    [RelayCommand]
    private void ResetAll()
    {
        _settings.Look = new TextLook();
        FillFonts();
        Everything();
    }

    private void Everything()
    {
        OnPropertyChanged(new PropertyChangedEventArgs(string.Empty));
        Changed?.Invoke(L);
        _save.Stop();
        _save.Start();
    }
}
