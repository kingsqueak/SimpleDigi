using CommunityToolkit.Mvvm.ComponentModel;

namespace SimpleDigi.ViewModels;

/// <summary>The text of a station the engine decodes on its own: one SigID
/// settled by decoding it (<c>rx.sigidText</c>: the decoder that told it from
/// its look-alikes keeps reading it), or one that sent an RSID away from where
/// the operator is tuned (<c>rx.rsidText</c>). The Heard list shows the newest
/// of what it reads.</summary>
public sealed partial class StationText : ObservableObject
{
    /// <summary>The engine's number for the decoder; 0: none yet.</summary>
    public int Station { get; set; }
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(HasText))] private string _text = "";
    /// <summary>False once the engine has stopped decoding it (the signal gone).</summary>
    [ObservableProperty] private bool _running = true;
    public DateTime LastHeard { get; private set; } = DateTime.MinValue;
    public bool HasText => Text.Length > 0;
    private string _raw = "";

    /// <summary>Keep the newest characters, on one line.</summary>
    public void Append(string s)
    {
        var t = _raw + s.Replace('\r', ' ').Replace('\n', ' ');
        _raw = t.Length > 120 ? t[^120..] : t;
        Text = _raw;
        Running = true;
        LastHeard = DateTime.Now;
    }
}

/// <summary>A signal named by signal identification or an RSID, shown on the
/// waterfall and in the Heard list. Clicking it tunes there in that mode.</summary>
public sealed record SignalTag(string Source, string Mode, string Label, double AudioHz, double? RfHz, int Confidence, DateTime Heard, bool Iq = false)
{
    /// <summary>What the engine's decoder reads from it: once SigID has settled
    /// it by decoding, or once its RSID started one (empty until then).</summary>
    public StationText Live { get; init; } = new();
    /// <summary>When it was last heard: named, or its text grew.</summary>
    public DateTime LastHeard => Live.LastHeard > Heard ? Live.LastHeard : Heard;
    public string Display => Source == "rsid" ? $"RSID {Mode}" : Confidence > 0 ? $"{Label} {Confidence}%" : Label;
    /// <summary>The audio frequency. With an IQ source (Iq: RSID and SigID
    /// hear the whole window, and the operator tunes by frequency), the
    /// frequency on the air in kHz.</summary>
    public string HzText => RfHz is { } rf && (Iq || AudioHz < 0 || AudioHz > 4000)
        ? (rf / 1000).ToString("0.00", System.Globalization.CultureInfo.InvariantCulture) + " kHz" : $"{AudioHz:0} Hz";
    public string TimeText => Heard.ToString("HH:mm:ss");
}

/// <summary>The Heard list's rules: one line per signal, the newest first,
/// and a station's text (<c>rx.sigidText</c>, <c>rx.rsidText</c>) on its line.</summary>
public static class HeardList
{
    public const int Max = 40;

    /// <summary>A signal named (<c>rx.sigid</c>, <c>rx.rsid</c>). A new report
    /// near the same frequency replaces the old line. A station's text stays
    /// with it when SigID or an RSID names it again in the same mode. widthOf
    /// gives a mode's bandwidth in Hz (0: not known).</summary>
    public static void Add(IList<SignalTag> tags, SignalTag tag, Func<string, double> widthOf)
    {
        for (int i = tags.Count - 1; i >= 0; i--)
        {
            var old = tags[i];
            bool keepsText = old.Live.Station != 0 && tag.Live.Station == 0
                             && SameMode(old, tag) && !LookAlike(tag) && Near(old, tag, widthOf);
            if (keepsText) tag = tag with { Live = old.Live };
            if (keepsText || SameSignal(old, tag)) tags.RemoveAt(i);
        }
        tags.Insert(0, tag);
        while (tags.Count > Max) tags.RemoveAt(tags.Count - 1);
    }

    /// <summary>Text from the decoder SigID keeps on a station it settled by
    /// decoding (it usually comes a moment before SigID names the signal again
    /// with the one mode), or from the decoder an RSID started (its line is
    /// the RSID's). heard: the station as the event places it (source, mode,
    /// frequency, time). Returns its line.</summary>
    public static SignalTag Text(IList<SignalTag> tags, int station, SignalTag heard, string text, Func<string, double> widthOf)
    {
        var tag = tags.FirstOrDefault(t => t.Live.Station == station);
        if (tag == null)
        {
            // its line, if SigID (or its RSID) has already named it in this mode
            tag = tags.FirstOrDefault(t => t.Source == heard.Source && t.Live.Station == 0 && SameMode(t, heard)
                                           && !LookAlike(t) && Near(t, heard, widthOf));
            if (tag == null)
            {
                // a line of its own; one naming it as either of two look-alikes goes
                for (int i = tags.Count - 1; i >= 0; i--)
                    if (tags[i].Source == "sigid" && tags[i].Live.Station == 0 && Near(tags[i], heard, widthOf)) tags.RemoveAt(i);
                heard.Live.Station = station;
                Add(tags, heard, widthOf);
                tag = heard;
            }
            tag.Live.Station = station;
        }
        tag.Live.Append(text);
        return tag;
    }

    /// <summary>The engine stopped decoding a station: its text stays, greyed.</summary>
    public static void End(IList<SignalTag> tags, int station)
    {
        if (tags.FirstOrDefault(t => t.Live.Station == station) is { } tag) tag.Live.Running = false;
    }

    /// <summary>Lines last heard more than two minutes ago go.</summary>
    public static void Expire(IList<SignalTag> tags, DateTime now)
    {
        for (int i = tags.Count - 1; i >= 0; i--)
            if ((now - tags[i].LastHeard).TotalSeconds > 120) tags.RemoveAt(i);
    }

    // With an IQ source a tag's audio frequency is one of the decoder's channel
    // as it lay when the tag was made, and the channel moves with the decoder:
    // two tags are compared by their frequencies on the air.
    public static bool SameSignal(SignalTag a, SignalTag b) => Apart(a, b) < 30;
    private static double Apart(SignalTag a, SignalTag b) =>
        a.Iq && b.Iq && a.RfHz is { } ra && b.RfHz is { } rb ? Math.Abs(ra - rb) : Math.Abs(a.AudioHz - b.AudioHz);
    // Within half of b's mode's width: where SigID puts a wide signal's middle
    // and where a decoder settles on it can lie further apart than 30 Hz.
    private static bool Near(SignalTag a, SignalTag b, Func<string, double> widthOf) =>
        Apart(a, b) < Math.Max(30, widthOf(b.Mode) / 2);
    private static bool SameMode(SignalTag a, SignalTag b) => string.Equals(a.Mode, b.Mode, StringComparison.OrdinalIgnoreCase);
    // "MFSK16 or Cont-16/250": SigID could not yet tell which
    private static bool LookAlike(SignalTag t) => t.Label.Contains(" or ", StringComparison.Ordinal);
}
