using System.Globalization;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Threading;
using SimpleDigi.Protocol;

namespace SimpleDigi.Controls;

/// <summary>
/// The tuning scope, from the engine's scope frames (binary type 2), with a
/// line of plain words under it that says whether the signal is tuned in.
///
/// What it draws depends on what the mode sends:
/// - xy (RTTY): the crossed ellipses. Mark lies on the horizontal line and
///   space on the vertical one when tuned; a cross that leans is off tune.
///   A bar under it shows which side the signal is on.
/// - phase (PSK): the phase of each symbol as a pointer and a trail of dots.
///   Tuned, they sit on the marks; off tune, they wander round the circle.
/// - trace (CW, MFSK, THOR, DominoEX, Throb): the signal against time.
/// - video (THOR, DominoEX, when no trace comes): the same as bars.
/// </summary>
public sealed class ScopeView : Control
{
    public static readonly StyledProperty<bool> AfcProperty =
        AvaloniaProperty.Register<ScopeView, bool>(nameof(Afc));
    public static readonly StyledProperty<bool> InvertedProperty =
        AvaloniaProperty.Register<ScopeView, bool>(nameof(Inverted));
    public static readonly StyledProperty<bool> SignalPresentProperty =
        AvaloniaProperty.Register<ScopeView, bool>(nameof(SignalPresent), true);
    public static readonly StyledProperty<string> FamilyProperty =
        AvaloniaProperty.Register<ScopeView, string>(nameof(Family), "");

    /// <summary>AFC is on: the words say it is correcting, not "tune".</summary>
    public bool Afc { get => GetValue(AfcProperty); set => SetValue(AfcProperty, value); }
    /// <summary>RTTY: the engine finds the signal upside down (rx.inverted).</summary>
    public bool Inverted { get => GetValue(InvertedProperty); set => SetValue(InvertedProperty, value); }
    /// <summary>The modem's signal quality says a signal is there.</summary>
    public bool SignalPresent { get => GetValue(SignalPresentProperty); set => SetValue(SignalPresentProperty, value); }
    /// <summary>The mode's family (<see cref="ModeFamilies.Of"/>): chooses the words and PSK's marks.</summary>
    public string Family { get => GetValue(FamilyProperty); set => SetValue(FamilyProperty, value); }

    static ScopeView()
    {
        AffectsRender<ScopeView>(AfcProperty, InvertedProperty, SignalPresentProperty, FamilyProperty);
        ClipToBoundsProperty.OverrideDefaultValue<ScopeView>(true);
        FamilyProperty.Changed.AddClassHandler<ScopeView>((v, _) => v.Clear());
    }

    private const double HintH = 34, BarH = 14;
    private static readonly TimeSpan Stale = TimeSpan.FromSeconds(1.5);

    private byte _kind;                          // what is on the scope: 0 nothing
    private float[] _values = [];
    private bool _flag;
    private DateTime _at, _strongAt;             // the frame shown; the last xy or phase frame; the last trace
    private DateTime _traceAt;
    private readonly RttyTuning _rtty = new();
    private readonly float[] _trail = new float[24];   // PSK: the last phases
    private int _trailN, _trailHead;
    private TuneHint _hint = TuneHint.Nothing;
    private DispatcherTimer? _timer;

    private static readonly IBrush Bg = new SolidColorBrush(Color.Parse("#0B0D11"));
    private static readonly IBrush Muted = new SolidColorBrush(Color.Parse("#8A93A3"));
    private static readonly IBrush Good = new SolidColorBrush(Color.Parse("#4CC38A"));
    private static readonly IBrush Off = new SolidColorBrush(Color.Parse("#F2A93B"));
    private static readonly IBrush Line = new SolidColorBrush(Color.Parse("#7FD4FF"));
    private static readonly Pen Grid = new(new SolidColorBrush(Color.Parse("#2A2F3A")), 1);
    private static readonly Pen GridGood = new(new SolidColorBrush(Color.Parse("#2E6B4E")), 1);

    /// <summary>What the scope says about the tuning now.</summary>
    public TuneHint Hint => _hint;

    public void Clear()
    {
        _kind = 0; _values = []; _trailN = 0; _hint = TuneHint.Nothing; _rtty.Reset();
        _strongAt = _traceAt = default;
        InvalidateVisual();
    }

    public void Push(ScopeFrame f)
    {
        if (f.Header.Decoder != 0) return;
        var now = DateTime.UtcNow;
        switch (f.Kind)
        {
            case 4:
                _strongAt = now;
                _hint = _rtty.Add(f.Values, SignalPresent);
                break;
            case 1 when f.Values.Length >= 2:
                _strongAt = now;
                _trail[_trailHead] = f.Values[0];
                _trailHead = (_trailHead + 1) % _trail.Length;
                if (_trailN < _trail.Length) _trailN++;
                _hint = ScopeTuning.Psk(f.Values[1], (f.ScopeFlags & 1) != 0);
                break;
            // RTTY sends its bit trace beside the xy picture, THOR a video
            // picture beside its trace: the better picture wins.
            case 2 when now - _strongAt > Stale:
                _traceAt = now;
                _hint = TuneHint.Nothing;
                break;
            case 3 when now - _strongAt > Stale && now - _traceAt > Stale:
                _hint = TuneHint.Nothing;
                break;
            default: return;
        }
        _kind = f.Kind; _values = f.Values; _flag = (f.ScopeFlags & 1) != 0; _at = now;
        InvalidateVisual();
    }

    protected override void OnAttachedToVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnAttachedToVisualTree(e);
        // PSK sends nothing while it holds no signal: say so when the frames stop.
        _timer = new DispatcherTimer(TimeSpan.FromSeconds(0.5), DispatcherPriority.Background, (_, _) =>
        {
            if (_kind == 1 && DateTime.UtcNow - _at > Stale && _hint.State != TuneState.NoSignal)
            {
                _hint = new TuneHint(TuneState.NoSignal, 0, 0);
                InvalidateVisual();
            }
        });
        _timer.Start();
    }

    protected override void OnDetachedFromVisualTree(VisualTreeAttachmentEventArgs e)
    {
        _timer?.Stop();
        _timer = null;
        base.OnDetachedFromVisualTree(e);
    }

    public override void Render(DrawingContext ctx)
    {
        var b = new Rect(Bounds.Size);
        ctx.FillRectangle(Bg, b);
        bool bar = _kind == 4;
        double plotH = b.Height - HintH - (bar ? BarH : 0);
        if (plotH < 20 || b.Width < 20) return;
        var plot = new Rect(0, 0, b.Width, plotH);

        switch (_kind)
        {
            case 4: DrawXy(ctx, plot); DrawBar(ctx, new Rect(8, plotH, b.Width - 16, BarH)); break;
            case 1: DrawPhase(ctx, plot); break;
            case 2: DrawTrace(ctx, plot); break;
            case 3: DrawVideo(ctx, plot); break;
            default: DrawRound(ctx, plot, out _, out _, false); break;
        }

        // An upside-down RTTY signal can look perfectly tuned: the cross is the same either way.
        bool upsideDown = Inverted && Family == "RTTY" && _kind != 0 && _hint.State != TuneState.NoSignal;
        string words = _kind == 0 ? "Waiting for a signal" : upsideDown ? ScopeTuning.UpsideDown : ScopeTuning.Words(Family, _hint, Afc);
        var brush = upsideDown ? Off : _hint.IsGood ? Good : _hint.IsOff ? Off : Muted;
        var text = new FormattedText(words, CultureInfo.InvariantCulture, FlowDirection.LeftToRight, Typeface.Default, 11, brush)
        {
            MaxTextWidth = Math.Max(20, b.Width - 8), MaxTextHeight = HintH, TextAlignment = TextAlignment.Center, Trimming = TextTrimming.CharacterEllipsis,
        };
        ctx.DrawText(text, new Point(4, b.Height - HintH + Math.Max(0, (HintH - text.Height) / 2)));
    }

    /// <summary>The round face the xy and phase pictures share: a circle and a cross.</summary>
    private static void DrawRound(DrawingContext ctx, Rect plot, out Point c, out double r, bool good)
    {
        c = plot.Center;
        r = Math.Min(plot.Width, plot.Height) / 2 - 6;
        var pen = good ? GridGood : Grid;
        ctx.DrawEllipse(null, pen, c, r, r);
        ctx.DrawLine(pen, new Point(c.X - r, c.Y), new Point(c.X + r, c.Y));
        ctx.DrawLine(pen, new Point(c.X, c.Y - r), new Point(c.X, c.Y + r));
    }

    private void DrawXy(DrawingContext ctx, Rect plot)
    {
        DrawRound(ctx, plot, out var c, out double r, _hint.IsGood);
        int n = _values.Length / 2;
        if (n < 2) return;
        // The modem's picture reaches about 0.8 from the middle.
        double k = r * 1.2;
        var g = new StreamGeometry();
        using (var s = g.Open())
        {
            s.BeginFigure(new Point(c.X + _values[0] * k, c.Y - _values[1] * k), false);
            for (int i = 1; i < n; i++) s.LineTo(new Point(c.X + _values[2 * i] * k, c.Y - _values[2 * i + 1] * k));
            s.EndFigure(false);
        }
        var brush = _hint.IsGood ? Good : _hint.IsOff ? Off : Muted;
        using (ctx.PushClip(plot)) ctx.DrawGeometry(null, new Pen(brush, 1), g);
        Label(ctx, "mark", new Point(c.X + r - 26, c.Y + 2));
        Label(ctx, "space", new Point(c.X + 4, c.Y - r + 1));
    }

    /// <summary>RTTY: a centre-zero bar. The dot is the signal, the middle
    /// mark the decoder: move the marker on the waterfall towards the dot.</summary>
    private void DrawBar(DrawingContext ctx, Rect bar)
    {
        double y = bar.Center.Y, mid = bar.Center.X, half = bar.Width / 2;
        ctx.DrawLine(Grid, new Point(bar.Left, y), new Point(bar.Right, y));
        // The stretch that counts as tuned.
        double ok = half * RttyTuning.TunedDeg / 45;
        ctx.DrawLine(new Pen(GridGood.Brush, 3), new Point(mid - ok, y), new Point(mid + ok, y));
        ctx.DrawLine(new Pen(Muted, 1), new Point(mid, y - 5), new Point(mid, y + 5));
        if (_hint.State is TuneState.None or TuneState.NoSignal) return;
        // The cross leans counter-clockwise when the decoder is above the signal: the signal is to the left.
        double x = mid - Math.Clamp(_hint.TiltDeg / 45, -1, 1) * half;
        ctx.DrawEllipse(_hint.IsGood ? Good : Off, null, new Point(x, y), 4, 4);
    }

    private void DrawPhase(DrawingContext ctx, Rect plot)
    {
        bool live = DateTime.UtcNow - _at <= Stale && _hint.State != TuneState.NoSignal;
        DrawRound(ctx, plot, out var c, out double r, _hint.IsGood);
        // Where the dots sit when tuned: 2 places for BPSK, 4 for QPSK, 8 for 8PSK.
        int marks = Family == "8PSK" ? 8 : Family == "QPSK" ? 4 : 2;
        var markPen = new Pen(_hint.IsGood ? Good : Muted, 2);
        for (int i = 0; i < marks; i++)
        {
            double a = 2 * Math.PI * i / marks;
            ctx.DrawLine(markPen, At(c, a, r - 5), At(c, a, r + 3));
        }
        var brush = !live ? Muted : _hint.IsGood ? Good : Off;
        for (int i = 0; i < _trailN; i++)
        {
            int idx = ((_trailHead - 1 - i) % _trail.Length + _trail.Length) % _trail.Length;
            using (ctx.PushOpacity(live ? 1.0 - 0.8 * i / _trail.Length : 0.3))
                ctx.DrawEllipse(brush, null, At(c, _trail[idx], r * 0.82), 2.5, 2.5);
        }
        if (live && _trailN > 0)
        {
            int last = ((_trailHead - 1) % _trail.Length + _trail.Length) % _trail.Length;
            ctx.DrawLine(new Pen(brush, 1.5), c, At(c, _trail[last], r * 0.82));
        }
    }

    /// <summary>Phase 0 points up, and it turns clockwise.</summary>
    private static Point At(Point c, double phase, double r) => new(c.X + Math.Sin(phase) * r, c.Y - Math.Cos(phase) * r);

    private void DrawTrace(DrawingContext ctx, Rect plot)
    {
        int n = _values.Length;
        if (n < 2) return;
        float min = 0, max = 0;
        foreach (var v in _values) { if (v < min) min = v; if (v > max) max = v; }
        // Autoscale: the frame's own top. Otherwise the modems send 0 to 1, or ±0.5 (RTTY's bits).
        double lo, hi;
        if (_flag) { lo = Math.Min(min, 0); hi = Math.Max(max, 1e-6); }
        else if (min < 0) { lo = -0.6; hi = 0.6; }
        else { lo = 0; hi = Math.Max(1, max); }
        var r = plot.Deflate(new Thickness(6, 8));
        ctx.DrawLine(Grid, new Point(r.Left, r.Bottom), new Point(r.Right, r.Bottom));
        ctx.DrawLine(Grid, new Point(r.Left, r.Center.Y), new Point(r.Right, r.Center.Y));
        var g = new StreamGeometry();
        using (var s = g.Open())
        {
            for (int i = 0; i < n; i++)
            {
                var p = new Point(r.Left + r.Width * i / (n - 1), r.Bottom - r.Height * Math.Clamp((_values[i] - lo) / (hi - lo), 0, 1));
                if (i == 0) s.BeginFigure(p, false); else s.LineTo(p);
            }
            s.EndFigure(false);
        }
        ctx.DrawGeometry(null, new Pen(Line, 1), g);
    }

    private void DrawVideo(DrawingContext ctx, Rect plot)
    {
        int n = _values.Length;
        if (n < 1) return;
        float max = 1e-6f;
        foreach (var v in _values) if (v > max) max = v;
        var r = plot.Deflate(new Thickness(6, 8));
        double w = r.Width / n;
        for (int i = 0; i < n; i++)
        {
            double h = r.Height * Math.Clamp(_values[i] / max, 0, 1);
            ctx.FillRectangle(Line, new Rect(r.Left + i * w, r.Bottom - h, Math.Max(1, w - 0.5), h));
        }
    }

    private static void Label(DrawingContext ctx, string s, Point at) =>
        ctx.DrawText(new FormattedText(s, CultureInfo.InvariantCulture, FlowDirection.LeftToRight, Typeface.Default, 9, Muted), at);
}
