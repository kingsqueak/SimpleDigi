namespace SimpleDigi.Protocol;

/// <summary>How a picture is fitted to a size: kept whole inside it (the
/// result may be smaller one way), or cropped from the middle to fill it.</summary>
public enum PictureFit { Inside, Fill }

/// <summary>One size the operator can choose for a picture to send. MayGrow:
/// a smaller picture is scaled up to it (a fax line); otherwise never.</summary>
public sealed record PictureSize(string Label, int Width, int Height, PictureFit Fit, bool MayGrow = false)
{
    public override string ToString() => Label;
}

/// <summary>
/// What a mode does with a picture to send (docs/PROTOCOL.md, "Sending a
/// picture"): the sizes it takes, whether it can send grey, and the size a
/// loaded picture becomes. The engine checks again; this is what the send
/// window offers.
/// </summary>
public sealed class PicturePlan
{
    public enum Kind { None, Mfsk, Thor, Ifkp, Fsq, Wefax }

    public Kind Family { get; }
    public string Mode { get; }
    /// <summary>The operator may choose grey or colour.</summary>
    public bool GreyChoice => Family is Kind.Mfsk or Kind.Thor or Kind.Fsq;
    /// <summary>Always sent in grey (a fax).</summary>
    public bool AlwaysGrey => Family == Kind.Wefax;
    public bool SendsPictures => Family != Kind.None;
    /// <summary>The text box goes out after the picture (FSQ sends its own header; a fax sends nothing else).</summary>
    public bool TextFollows => Family is Kind.Mfsk or Kind.Thor or Kind.Ifkp;

    public const int MaxSide = 4095, MaxPixels = 4_000_000;
    // fldigi's IOC 576 and 288 fax lines: the picture's rows are stretched over them.
    public const int FaxLine576 = 1809, FaxLine288 = 904;

    private static readonly HashSet<string> MfskModes = new(StringComparer.OrdinalIgnoreCase) { "MFSK16", "MFSK32", "MFSK64", "MFSK128" };
    private static readonly HashSet<string> ThorModes = new(StringComparer.OrdinalIgnoreCase) { "THOR11", "THOR16", "THOR22", "THOR25", "THOR32", "THOR44", "THOR56" };

    public PicturePlan(string mode)
    {
        Mode = mode;
        var m = mode.ToUpperInvariant();
        Family = MfskModes.Contains(m) ? Kind.Mfsk
            : ThorModes.Contains(m) ? Kind.Thor
            : m == "IFKP" ? Kind.Ifkp
            : m == "FSQ" ? Kind.Fsq
            : m.StartsWith("WEFAX") ? Kind.Wefax
            : Kind.None;
    }

    /// <summary>The sizes offered for a picture of w x h (as loaded), the
    /// first the one to start with. FSQ's depends on grey.</summary>
    public IReadOnlyList<PictureSize> Sizes(int w, int h, bool grey)
    {
        switch (Family)
        {
            case Kind.Mfsk:
                var list = new List<PictureSize>
                {
                    new("Small, 160 × 120 (quick)", 160, 120, PictureFit.Inside),
                    new("Medium, 320 × 240", 320, 240, PictureFit.Inside),
                    new("Large, 640 × 480 (slow)", 640, 480, PictureFit.Inside),
                };
                if (w > 0 && h > 0 && w <= MaxSide && h <= MaxSide && (long)w * h <= MaxPixels)
                    list.Add(new($"As it is, {w} × {h}", w, h, PictureFit.Inside));
                return list;
            case Kind.Thor:
                return
                [
                    new("160 × 120", 160, 120, PictureFit.Fill),
                    new("320 × 240", 320, 240, PictureFit.Fill),
                    new("640 × 480 (slow)", 640, 480, PictureFit.Fill),
                    new("120 × 150, upright", 120, 150, PictureFit.Fill),
                    new("240 × 300, upright", 240, 300, PictureFit.Fill),
                    new("59 × 74, a portrait", 59, 74, PictureFit.Fill),
                ];
            case Kind.Ifkp:
                return
                [
                    new("Picture, 160 × 120", 160, 120, PictureFit.Fill),
                    new("Avatar, 59 × 74 (your portrait)", 59, 74, PictureFit.Fill),
                ];
            case Kind.Fsq:
                return grey
                    ? [new("120 × 150, upright (grey)", 120, 150, PictureFit.Fill)]
                    : [new("160 × 120", 160, 120, PictureFit.Fill)];
            case Kind.Wefax:
                int line = Mode.Contains("288") ? FaxLine288 : FaxLine576;
                return [new($"Full width, {line} pixels a line", line, FaxLines(w, h, line), PictureFit.Inside, MayGrow: true)];
            default:
                return [];
        }
    }

    /// <summary>A fax keeps the picture's shape: as many lines as its height
    /// at the line's width, within the engine's pixel limit.</summary>
    public static int FaxLines(int w, int h, int line)
    {
        if (w <= 0 || h <= 0) return 1;
        int lines = (int)Math.Round((double)h * line / w);
        return Math.Clamp(lines, 1, Math.Min(MaxSide, MaxPixels / line));
    }

    /// <summary>The size a w x h picture becomes for this choice, and the part
    /// of it that is used (x, y, width, height in the picture as loaded).</summary>
    public static (int W, int H, int SrcX, int SrcY, int SrcW, int SrcH) Fit(PictureSize s, int w, int h)
    {
        if (w <= 0 || h <= 0) return (s.Width, s.Height, 0, 0, Math.Max(w, 0), Math.Max(h, 0));
        if (s.Fit == PictureFit.Fill)
        {
            // Crop from the middle to the size's shape, then scale to it.
            double want = (double)s.Width / s.Height, have = (double)w / h;
            int cw = w, ch = h;
            if (have > want) cw = Math.Max(1, (int)Math.Round(h * want));
            else ch = Math.Max(1, (int)Math.Round(w / want));
            return (s.Width, s.Height, (w - cw) / 2, (h - ch) / 2, cw, ch);
        }
        // Whole, inside the size, never made larger than it was loaded
        // (except a fax, whose width is its line).
        double k = Math.Min((double)s.Width / w, (double)s.Height / h);
        if (!s.MayGrow) k = Math.Min(k, 1);
        int tw = Math.Max(1, (int)Math.Round(w * k)), th = Math.Max(1, (int)Math.Round(h * k));
        if (tw > s.Width) tw = s.Width;
        if (th > s.Height) th = s.Height;
        return (tw, th, 0, 0, w, h);
    }

    /// <summary>"1 min 5 s", "45 s".</summary>
    public static string Duration(double seconds)
    {
        var s = (int)Math.Round(seconds);
        return s < 60 ? $"{s} s" : s % 60 == 0 ? $"{s / 60} min" : $"{s / 60} min {s % 60} s";
    }

    /// <summary>FSQ's picture header: the text the picture follows.</summary>
    public static string FsqHeader(string to, bool grey) =>
        (string.IsNullOrWhiteSpace(to) ? "allcall" : to.Trim().ToLowerInvariant()) + (grey ? "% m" : "% S");
}
