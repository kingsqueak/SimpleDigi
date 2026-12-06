using CommunityToolkit.Mvvm.ComponentModel;

namespace SimpleDigi.ViewModels;

/// <summary>One entry of the engine's mode list (<c>mode.list</c>).</summary>
public sealed record ModeInfo(string Name, string LongName, double BandwidthHz, string AdifMode = "", string AdifSubmode = "")
{
    public string Display => LongName.Length > 0 && LongName != Name ? $"{Name}  ·  {LongName}" : Name;
    public override string ToString() => Name;
}

/// <summary>A channel of the multi-signal browser (<c>rx.channelText</c>).</summary>
public sealed partial class ChannelRow : ObservableObject
{
    public int Channel { get; init; }
    [ObservableProperty] private double _audioHz;
    [ObservableProperty] private string _text = "";
    [ObservableProperty] private DateTime _lastHeard = DateTime.Now;

    /// <summary>Its frequency on the air, with an IQ source: the window is
    /// wider than the decoder's channel, so an audio frequency says little.</summary>
    [ObservableProperty] private double? _rfHz;

    /// <summary>The audio frequency in Hz, or the frequency on the air in kHz.</summary>
    public string HzText => RfHz is { } rf ? (rf / 1000).ToString("0.00", System.Globalization.CultureInfo.InvariantCulture) : $"{AudioHz:0}";
    /// <summary>Where the row sorts.</summary>
    public double SortHz => RfHz ?? AudioHz;
    partial void OnAudioHzChanged(double value) => OnPropertyChanged(nameof(HzText));
    partial void OnRfHzChanged(double? value) => OnPropertyChanged(nameof(HzText));

    /// <summary>Keep the newest characters of a line, one line only.</summary>
    public void Append(string s)
    {
        var t = (Text + s.Replace('\r', ' ').Replace('\n', ' '));
        Text = t.Length > 120 ? t[^120..] : t;
        LastHeard = DateTime.Now;
    }
}

/// <summary>A signal named by signal identification or an RSID, shown on the
/// waterfall and in the Heard list. Clicking it tunes there in that mode.</summary>
public sealed record SignalTag(string Source, string Mode, string Label, double AudioHz, double? RfHz, int Confidence, DateTime Heard, bool Iq = false)
{
    public string Display => Source == "rsid" ? $"RSID {Mode}" : $"{Label} {Confidence}%";
    /// <summary>The audio frequency. With an IQ source (Iq: RSID and SigID
    /// hear the whole window, and the operator tunes by frequency), the
    /// frequency on the air in kHz.</summary>
    public string HzText => RfHz is { } rf && (Iq || AudioHz < 0 || AudioHz > 4000)
        ? (rf / 1000).ToString("0.00", System.Globalization.CultureInfo.InvariantCulture) + " kHz" : $"{AudioHz:0} Hz";
    public string TimeText => Heard.ToString("HH:mm:ss");
}

/// <summary>An <c>rx.message</c>: FSQ, IFKP, WEFAX, NAVTEX bulletins today; slot protocols later.</summary>
public sealed record MessageRow(long Id, string Time, string Protocol, string Kind, string Text, double AudioHz, string Fields)
{
    public string HzText => $"{AudioHz:0}";
}

/// <summary>A macro button bound to its definition in ui.json. Tags SimpleDigi
/// does not carry out are listed, and the button is marked.</summary>
public sealed partial class MacroButton : ObservableObject
{
    public MacroDef Def { get; }
    public MacroButton(MacroDef def) { Def = def; _label = def.Label; _text = def.Text; Check(); }
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(Shown))] private string _label;
    [ObservableProperty] private string _text;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(HasUnsupported), nameof(Shown))] private string _unsupported = "";
    public bool HasUnsupported => Unsupported.Length > 0;
    /// <summary>The label, with ⚠ when a tag will be left out.</summary>
    public string Shown => HasUnsupported ? "⚠ " + Label : Label;
    /// <summary>Its place in the row, from 0: the first twelve have a function
    /// key, and groups of four are shaded in turn.</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(Key), nameof(HasKey), nameof(LightGroup), nameof(Tip))] private int _index;
    public string Key => Index < 12 ? $"F{Index + 1}" : "";
    public bool HasKey => Index < 12;
    public bool LightGroup => Index / 4 % 2 == 1;
    public string Tip => (HasKey ? $"{Key} runs this macro (on a Mac hold fn, unless the function keys are set to be standard function keys).\n\n" : "")
                         + (HasUnsupported ? "Left out when it runs:\n" + Unsupported + "\n\n" : "") + Text;
    partial void OnLabelChanged(string value) => Def.Label = value;
    partial void OnTextChanged(string value) { Def.Text = value; Check(); OnPropertyChanged(nameof(Tip)); }

    private void Check() =>
        Unsupported = string.Join("\n", SimpleDigi.Macros.MacroTags.Check(Text).Select(u => $"{u.Text}: {u.Tag.Note}"));
}
