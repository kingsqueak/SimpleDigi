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

    /// <summary>A CW row: word spaces the decoder missed are put back
    /// (<see cref="SimpleDigi.Cw.CwWordFormer"/>), over the whole line each
    /// time, since a callsign seen later settles an earlier run.</summary>
    public bool FormWords { get; init; }
    private string _raw = "";

    /// <summary>Keep the newest characters of a line, one line only.</summary>
    public void Append(string s)
    {
        var t = (_raw + s.Replace('\r', ' ').Replace('\n', ' '));
        _raw = t.Length > 120 ? t[^120..] : t;
        t = FormWords ? SimpleDigi.Cw.CwWordFormer.Form(_raw) : _raw;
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

/// <summary>A macro button bound to its slot in ui.json: one of the twelve of a
/// bank, F1 to F12. A slot with neither label nor text is unused and not shown.
/// Tags SimpleDigi does not carry out are listed, and the button is marked.</summary>
public sealed partial class MacroButton : ObservableObject
{
    public MacroDef Def { get; }
    /// <summary>The bank (from 0) and the place in it (from 0: F1).</summary>
    public int Bank { get; }
    public int Slot { get; }
    public MacroButton(MacroDef def, int bank = 0, int slot = 0)
    {
        Def = def; Bank = bank; Slot = slot;
        _label = def.Label; _text = def.Text;
        Check();
    }
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(Shown), nameof(IsAssigned), nameof(ListLabel))] private string _label;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(IsAssigned), nameof(ListLabel))] private string _text;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(HasUnsupported), nameof(Shown), nameof(ListLabel))] private string _unsupported = "";
    public bool HasUnsupported => Unsupported.Length > 0;
    /// <summary>The label, with ⚠ when a tag will be left out.</summary>
    public string Shown => HasUnsupported ? "⚠ " + Label : Label;
    /// <summary>Has a label or a text: shown as a button.</summary>
    public bool IsAssigned => Label.Trim().Length > 0 || Text.Trim().Length > 0;
    /// <summary>As the editor's list shows it: "CQ", or "(unused)".</summary>
    public string ListLabel => !IsAssigned ? "(unused)" : Label.Trim().Length > 0 ? Shown : "(no label)";
    /// <summary>Its function key: the place in its bank, whichever buttons are hidden.</summary>
    public string Key => $"F{Slot + 1}";
    public bool HasKey => true;
    /// <summary>"F3 of bank 2", as the editor heads it.</summary>
    public string Place => $"{Key} of bank {Bank + 1}";
    /// <summary>Groups of four are shaded in turn.</summary>
    public bool LightGroup => Slot / 4 % 2 == 1;
    public string Tip => $"{Key} runs this macro (on a Mac hold fn, unless the function keys are set to be standard function keys).\n\n"
                         + (HasUnsupported ? "Left out when it runs:\n" + Unsupported + "\n\n" : "") + Text;
    partial void OnLabelChanged(string value) => Def.Label = value;
    partial void OnTextChanged(string value) { Def.Text = value; Check(); OnPropertyChanged(nameof(Tip)); }

    private void Check() =>
        Unsupported = string.Join("\n", SimpleDigi.Macros.MacroTags.Check(Text).Select(u => $"{u.Text}: {u.Tag.Note}"));
}

/// <summary>One bank of twelve macros, as the main window switches between them
/// and the macro editor shows them, a tab each.</summary>
public sealed partial class MacroBankVm : ObservableObject
{
    public MacroBankVm(int index, IReadOnlyList<MacroButton> slots)
    {
        Index = index;
        Slots = slots;
#pragma warning disable MVVMTK0034
        _selected = slots[0];
#pragma warning restore MVVMTK0034
        foreach (var m in slots)
            m.PropertyChanged += (_, e) =>
            {
                if (e.PropertyName != nameof(MacroButton.IsAssigned)) return;
                OnPropertyChanged(nameof(Used));
                OnPropertyChanged(nameof(Header));
                OnPropertyChanged(nameof(IsEmpty));
            };
    }
    /// <summary>From 0.</summary>
    public int Index { get; }
    public int Number => Index + 1;
    public IReadOnlyList<MacroButton> Slots { get; }
    public int Used => Slots.Count(m => m.IsAssigned);
    public bool IsEmpty => Used == 0;
    public string Header => $"Bank {Number} ({Used})";
    /// <summary>The slot the editor has open.</summary>
    [ObservableProperty] private MacroButton _selected;
}
