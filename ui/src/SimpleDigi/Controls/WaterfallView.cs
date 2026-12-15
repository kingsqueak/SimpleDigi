using System.Globalization;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using SimpleDigi.Protocol;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Controls;

/// <summary>
/// Frequency scale, spectrum trace and waterfall, from the engine's spectrum
/// rows (binary type 1). Click to tune; the wheel moves the carrier (10 Hz, or
/// 1 Hz with Shift). Signals named by SigID or RSID are tagged at their
/// frequency; clicking a tag tunes there in that mode.
///
/// The colours follow the noise floor by themselves: the floor sits near the
/// bottom of the palette and <see cref="RangeDb"/> above it is the top.
///
/// With an IQ source (<see cref="WindowCenterRfHz"/> set) every frequency the
/// control is given or reports is Hz from the window's centre, the rows are
/// the window's (stream 1), the scale is in MHz, the radio's dial is marked,
/// and dragging the scale moves the window's centre.
/// </summary>
public sealed class WaterfallView : Control
{
    public static readonly StyledProperty<double> CarrierHzProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(CarrierHz), 1000);
    public static readonly StyledProperty<double> BandwidthHzProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(BandwidthHz));
    /// <summary>Where the signal's middle is above the carrier (JTTY: its
    /// carrier is its lowest tone, as in WSJT-X); 0 for the other modes.</summary>
    public static readonly StyledProperty<double> SignalCentreHzProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(SignalCentreHz));
    public static readonly StyledProperty<double?> TrackedHzProperty =
        AvaloniaProperty.Register<WaterfallView, double?>(nameof(TrackedHz));
    /// <summary>HOLD TX: where the transmit frequency is held (as CarrierHz); null when it follows the receiver.</summary>
    public static readonly StyledProperty<double?> TxHzProperty =
        AvaloniaProperty.Register<WaterfallView, double?>(nameof(TxHz));
    public static readonly StyledProperty<double> LoHzProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(LoHz), 0);
    public static readonly StyledProperty<double> HiHzProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(HiHz), 3000);
    public static readonly StyledProperty<double> RangeDbProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(RangeDb), 50);
    public static readonly StyledProperty<IEnumerable<SignalTag>?> TagsProperty =
        AvaloniaProperty.Register<WaterfallView, IEnumerable<SignalTag>?>(nameof(Tags));
    public static readonly StyledProperty<double> WindowCenterRfHzProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(WindowCenterRfHz));
    public static readonly StyledProperty<double> CenterMinHzProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(CenterMinHz));
    public static readonly StyledProperty<double> CenterMaxHzProperty =
        AvaloniaProperty.Register<WaterfallView, double>(nameof(CenterMaxHz));
    public static readonly StyledProperty<double?> DialHzProperty =
        AvaloniaProperty.Register<WaterfallView, double?>(nameof(DialHz));

    public double CarrierHz { get => GetValue(CarrierHzProperty); set => SetValue(CarrierHzProperty, value); }
    public double BandwidthHz { get => GetValue(BandwidthHzProperty); set => SetValue(BandwidthHzProperty, value); }
    public double SignalCentreHz { get => GetValue(SignalCentreHzProperty); set => SetValue(SignalCentreHzProperty, value); }
    public double? TrackedHz { get => GetValue(TrackedHzProperty); set => SetValue(TrackedHzProperty, value); }
    public double? TxHz { get => GetValue(TxHzProperty); set => SetValue(TxHzProperty, value); }
    public double LoHz { get => GetValue(LoHzProperty); set => SetValue(LoHzProperty, value); }
    public double HiHz { get => GetValue(HiHzProperty); set => SetValue(HiHzProperty, value); }
    public double RangeDb { get => GetValue(RangeDbProperty); set => SetValue(RangeDbProperty, value); }
    public IEnumerable<SignalTag>? Tags { get => GetValue(TagsProperty); set => SetValue(TagsProperty, value); }
    /// <summary>IQ source: the window's centre on the air, Hz; 0 with an audio source.</summary>
    public double WindowCenterRfHz { get => GetValue(WindowCenterRfHzProperty); set => SetValue(WindowCenterRfHzProperty, value); }
    /// <summary>IQ source: how far the centre may be dragged (where the radio's stream reaches), Hz on the air; 0 not known.</summary>
    public double CenterMinHz { get => GetValue(CenterMinHzProperty); set => SetValue(CenterMinHzProperty, value); }
    public double CenterMaxHz { get => GetValue(CenterMaxHzProperty); set => SetValue(CenterMaxHzProperty, value); }
    /// <summary>IQ source: the radio's dial (VFO), Hz from the centre; null when not known.</summary>
    public double? DialHz { get => GetValue(DialHzProperty); set => SetValue(DialHzProperty, value); }

    private bool Iq => WindowCenterRfHz > 0;

    /// <summary>The user clicked or scrolled to a frequency (audio Hz, or Hz from the window's centre).</summary>
    /// <summary>A frequency to tune to, and whether the decoder should snap
    /// onto a signal near it (a click without Shift; never the wheel).</summary>
    public event Action<double, bool>? TuneRequested;
    /// <summary>IQ source: the user dragged the scale; the new centre on the air, Hz.</summary>
    public event Action<double>? CenterRequested;
    public event Action<SignalTag>? TagClicked;

    static WaterfallView()
    {
        AffectsRender<WaterfallView>(CarrierHzProperty, BandwidthHzProperty, SignalCentreHzProperty, TrackedHzProperty, TxHzProperty, LoHzProperty, HiHzProperty, TagsProperty,
            WindowCenterRfHzProperty, DialHzProperty);
        ClipToBoundsProperty.OverrideDefaultValue<WaterfallView>(true);
        FocusableProperty.OverrideDefaultValue<WaterfallView>(true);
    }

    private const int Rows = 600;          // waterfall history, about 38 s
    private const double ScaleH = 20, TraceH = 70;
    private WriteableBitmap? _bmp;
    private int _bins, _head;               // _head: the newest row
    private float _startHz, _hzPerBin = 1;
    private double _dbPerStep = 0.5, _refDb;
    private double _floorByte = 60;         // running noise floor, in byte steps
    private float[] _trace = [];
    private int _rowsWritten;
    private double _txPeak;                 // transmit rows: their strongest bin, held between rows
    private bool _lastWasTx;
    private int _floorRows;                 // received rows the floor was taken from
    private SpectrumRow? _last;
    private Point? _hover;
    private double? _dragFrom;              // IQ: where a drag of the scale began (x)
    private double _dragDx;
    private readonly List<(Rect r, SignalTag t)> _tagHits = [];
    private static readonly uint[] Palette = MakePalette();

    public void Clear()
    {
        _bmp?.Dispose();
        _bmp = null;
        _bins = 0;
        _rowsWritten = 0;
        _floorRows = 0;
        InvalidateVisual();
    }

    public void PushRow(SpectrumRow row)
    {
        int n = row.Bins.Length;
        if (n == 0) return;
        if (_bmp == null || n != _bins || row.StartHz != _startHz || row.HzPerBin != _hzPerBin)
        {
            _bmp?.Dispose();
            _bins = n;
            _startHz = row.StartHz;
            _hzPerBin = row.HzPerBin;
            _bmp = new WriteableBitmap(new PixelSize(n, Rows), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Opaque);
            using (var fb = _bmp.Lock()) unsafe
            {
                new Span<byte>((void*)fb.Address, fb.RowBytes * Rows).Clear();
            }
            _trace = new float[n];
            _head = 0;
            _rowsWritten = 0;
            _floorRows = 0;
        }
        _dbPerStep = row.DbPerStep > 0 ? row.DbPerStep : 0.5;
        _refDb = row.RefDb;
        _last = row;

        double range = Math.Max(10, RangeDb) / _dbPerStep;
        double lo;
        bool tx = row.IsTransmit;
        if (tx)
        {
            // The transmitted signal: a row that is empty but for it. It must
            // not pull the noise floor down (received noise would then glow
            // for seconds after the transmission, and the signal's own skirts
            // would fill the picture). Coloured from its strongest bin down,
            // that bin a strong signal's colour, whatever the receive floor is.
            int max = 0;
            foreach (var b in row.Bins) if (b > max) max = b;
            // Held through the transmission, falling only slowly: after a
            // pause (CW between words, the gap after an RSID) the signal comes
            // back weak and smeared for a moment, and following it down would
            // paint that as a wide bright burst.
            _txPeak = _lastWasTx ? Math.Max(max, _txPeak - 0.05) : max;
            lo = _txPeak - 0.85 * range;
        }
        else
        {
            // The floor: a low percentile of this row, followed slowly.
            Span<int> hist = stackalloc int[256];
            foreach (var b in row.Bins) hist[b]++;
            int want = n / 5, acc = 0, p20 = 0;
            for (int i = 0; i < 256; i++) { acc += hist[i]; if (acc >= want) { p20 = i; break; } }
            _floorByte = _rowsWritten == 0 || _floorRows == 0 ? p20 : _floorByte + (p20 - _floorByte) * 0.05;
            _floorRows++;
            lo = _floorByte - 3 / _dbPerStep;    // the floor a little above black
        }
        _lastWasTx = tx;
        _head = (_head - 1 + Rows) % Rows;
        using (var fb = _bmp!.Lock()) unsafe
        {
            uint* px = (uint*)((byte*)fb.Address + (long)_head * fb.RowBytes);
            for (int i = 0; i < n; i++)
            {
                int c = tx && row.Bins[i] == 0 ? 0 : (int)((row.Bins[i] - lo) / range * 255);
                px[i] = Palette[Math.Clamp(c, 0, 255)];
            }
        }
        for (int i = 0; i < n; i++)
        {
            float db = (float)row.LevelDb(i);
            _trace[i] = _rowsWritten == 0 ? db : _trace[i] + (db - _trace[i]) * 0.3f;
        }
        _rowsWritten++;
        InvalidateVisual();
    }

    private double HzToX(double hz) => (hz - LoHz) / Math.Max(1, HiHz - LoHz) * Bounds.Width;
    private double XToHz(double x) => LoHz + x / Math.Max(1, Bounds.Width) * (HiHz - LoHz);

    public override void Render(DrawingContext ctx)
    {
        var w = Bounds.Width;
        var h = Bounds.Height;
        ctx.FillRectangle(Brushes.Black, new Rect(0, 0, w, h));
        var wfTop = ScaleH + TraceH;
        var wfRect = new Rect(0, wfTop, w, Math.Max(0, h - wfTop));

        // Waterfall: newest row at the top. The ring is drawn in two pieces.
        if (_bmp != null && _rowsWritten > 0 && wfRect.Height > 0)
        {
            double b0 = (LoHz - _startHz) / _hzPerBin, b1 = (HiHz - _startHz) / _hzPerBin;
            const double rowH = 1;   // one row a pixel: time runs at a steady speed
            int visible = (int)Math.Min(Math.Min(_rowsWritten, Rows), wfRect.Height);
            int first = Math.Min(visible, Rows - _head);
            using (ctx.PushClip(wfRect))
            {
                ctx.DrawImage(_bmp, new Rect(b0, _head, b1 - b0, first), new Rect(0, wfTop, w, first * rowH));
                if (visible > first)
                    ctx.DrawImage(_bmp, new Rect(b0, 0, b1 - b0, visible - first), new Rect(0, wfTop + first * rowH, w, (visible - first) * rowH));
            }
        }

        // Spectrum trace.
        var traceRect = new Rect(0, ScaleH, w, TraceH);
        ctx.FillRectangle(new SolidColorBrush(Color.FromRgb(10, 14, 22)), traceRect);
        if (_trace.Length > 0 && _rowsWritten > 0)
        {
            double floorDb = _refDb - (255 - _floorByte) * _dbPerStep;
            double top = floorDb + Math.Max(10, RangeDb), bottom = floorDb - 6;
            var geo = new StreamGeometry();
            using (var g = geo.Open())
            {
                bool started = false;
                for (int x = 0; x < (int)w; x++)
                {
                    int i0 = (int)((XToHz(x) - _startHz) / _hzPerBin), i1 = (int)((XToHz(x + 1) - _startHz) / _hzPerBin);
                    if (i1 <= i0) i1 = i0 + 1;
                    if (i0 < 0 || i0 >= _trace.Length) continue;
                    float m = float.MinValue;
                    for (int i = i0; i < i1 && i < _trace.Length; i++) m = Math.Max(m, _trace[i]);
                    double y = ScaleH + TraceH * (1 - Math.Clamp((m - bottom) / (top - bottom), 0, 1));
                    if (!started) { g.BeginFigure(new Point(x, y), false); started = true; }
                    else g.LineTo(new Point(x, y));
                }
                if (started) g.EndFigure(false);
            }
            ctx.DrawGeometry(null, new Pen(new SolidColorBrush(Color.FromRgb(120, 200, 255)), 1), geo);
        }

        // Scale.
        ctx.FillRectangle(new SolidColorBrush(Color.FromRgb(24, 28, 36)), new Rect(0, 0, w, ScaleH));
        double span = HiHz - LoHz;
        double step = span > 5000 ? 1000 : span > 2500 ? 500 : span > 1200 ? 200 : span > 500 ? 100 : 50;
        var tick = new Pen(new SolidColorBrush(Color.FromArgb(160, 200, 210, 230)), 1);
        var grid = new Pen(new SolidColorBrush(Color.FromArgb(40, 200, 210, 230)), 1);
        if (Iq)
        {
            // On the air: ticks on round frequencies, labelled in MHz.
            double c = WindowCenterRfHz;
            string fmt = step >= 1000 ? "0.000" : step >= 100 ? "0.0000" : "0.00000";
            for (double f = Math.Ceiling((c + LoHz) / step) * step; f <= c + HiHz; f += step)
            {
                double x = Math.Round(HzToX(f - c)) + 0.5;
                ctx.DrawLine(tick, new Point(x, ScaleH - 5), new Point(x, ScaleH));
                ctx.DrawLine(grid, new Point(x, ScaleH), new Point(x, ScaleH + TraceH));
                var ft = Text((f / 1e6).ToString(fmt, CultureInfo.InvariantCulture), 10, Brushes.LightGray);
                ctx.DrawText(ft, new Point(Math.Clamp(x - ft.Width / 2, 0, w - ft.Width), 2));
            }
            DrawWindowMarks(ctx, w, h);
        }
        else
        {
            for (double f = Math.Ceiling(LoHz / step) * step; f <= HiHz; f += step)
            {
                double x = Math.Round(HzToX(f)) + 0.5;
                ctx.DrawLine(tick, new Point(x, ScaleH - 5), new Point(x, ScaleH));
                ctx.DrawLine(grid, new Point(x, ScaleH), new Point(x, ScaleH + TraceH));
                var ft = Text($"{f:0}", 10, Brushes.LightGray);
                ctx.DrawText(ft, new Point(Math.Clamp(x - ft.Width / 2, 0, w - ft.Width), 2));
            }
            DrawRfScale(ctx, w, h, step);
        }

        // The carrier and the modem's width, around the signal's middle.
        double cx = HzToX(CarrierHz), mx = HzToX(CarrierHz + SignalCentreHz);
        double bw = Math.Max(2, BandwidthHz / Math.Max(1, span) * w);
        ctx.FillRectangle(new SolidColorBrush(Color.FromArgb(50, 255, 200, 40)), new Rect(mx - bw / 2, ScaleH, bw, h - ScaleH));
        var carrierPen = new Pen(new SolidColorBrush(Color.FromRgb(255, 200, 40)), 1.5);
        ctx.DrawLine(carrierPen, new Point(mx - bw / 2, ScaleH), new Point(mx - bw / 2, wfTop + 12));
        ctx.DrawLine(carrierPen, new Point(mx + bw / 2, ScaleH), new Point(mx + bw / 2, wfTop + 12));
        var marker = new StreamGeometry();
        using (var g = marker.Open())
        {
            g.BeginFigure(new Point(cx - 6, 0), true);
            g.LineTo(new Point(cx + 6, 0));
            g.LineTo(new Point(cx, 8));
            g.EndFigure(true);
        }
        ctx.DrawGeometry(new SolidColorBrush(Color.FromRgb(255, 200, 40)), null, marker);
        if (TrackedHz is { } th && Math.Abs(th - CarrierHz) > 0.5)
        {
            double tx = HzToX(th);
            ctx.DrawLine(new Pen(new SolidColorBrush(Color.FromRgb(80, 255, 140)), 1, new DashStyle([3, 3], 0)),
                new Point(tx, ScaleH), new Point(tx, h));
        }
        // HOLD TX: a red line where the next transmission goes out (the signal's middle).
        if (TxHz is { } held)
        {
            var red = new SolidColorBrush(Color.FromRgb(255, 70, 70));
            double hx = HzToX(held + SignalCentreHz);
            ctx.DrawLine(new Pen(red, 1.5), new Point(hx, ScaleH), new Point(hx, h));
            var lbl = Text("TX", 10, red);
            ctx.DrawText(lbl, new Point(Math.Clamp(hx + 3, 0, Math.Max(0, w - lbl.Width)), ScaleH + 2));
        }

        // Tags.
        _tagHits.Clear();
        if (Tags != null)
        {
            double y = wfTop + 4;
            foreach (var t in Tags.Take(12))
            {
                // IQ: placed by the frequency on the air; a tag without one is not drawn.
                double tagHz = Iq ? (t.RfHz is { } trf ? trf - WindowCenterRfHz : double.NaN) : t.AudioHz;
                if (double.IsNaN(tagHz) || tagHz < LoHz || tagHz > HiHz) continue;
                var ft = Text(t.Display, 11, Brushes.Black);
                double x = Math.Clamp(HzToX(tagHz) - ft.Width / 2 - 4, 0, w - ft.Width - 8);
                var r = new Rect(x, y, ft.Width + 8, ft.Height + 2);
                var fill = t.Source == "rsid" ? Color.FromRgb(255, 140, 220) : Color.FromRgb(140, 220, 255);
                ctx.DrawRectangle(new SolidColorBrush(fill, 0.9), null, r, 3, 3);
                ctx.DrawText(ft, new Point(x + 4, y + 1));
                ctx.DrawLine(new Pen(new SolidColorBrush(fill, 0.7), 1), new Point(HzToX(tagHz), wfTop), new Point(HzToX(tagHz), y));
                _tagHits.Add((r, t));
                y += r.Height + 3;
                if (y > h - 20) break;
            }
        }

        // Where the pointer is: audio and, when the dial is known, on the air.
        if (_hover is { } hp)
        {
            double hz = XToHz(hp.X);
            ctx.DrawLine(new Pen(new SolidColorBrush(Color.FromArgb(120, 255, 255, 255)), 1), new Point(hp.X, ScaleH), new Point(hp.X, h));
            var rf = Iq ? WindowCenterRfHz + hz : _last?.RfHz(hz);
            var label = Iq ? $"{rf / 1e6:0.000000} MHz  ·  {hz:+0;-0;0} Hz from the centre"
                : rf is { } f ? $"{hz:0} Hz  ·  {f / 1e6:0.000000} MHz" : $"{hz:0} Hz";
            var ft = Text(label, 11, Brushes.White);
            double lx = hp.X + 8 + ft.Width > w ? hp.X - ft.Width - 8 : hp.X + 8;
            ctx.DrawRectangle(new SolidColorBrush(Color.FromArgb(180, 0, 0, 0)), null, new Rect(lx - 3, ScaleH + 3, ft.Width + 6, ft.Height + 2));
            ctx.DrawText(ft, new Point(lx, ScaleH + 4));
        }
    }

    /// <summary>IQ: the window's centre (a notch in the scale), the radio's
    /// dial (a dashed line: where its own audio passband starts; a
    /// transmission moves it), and while the scale is dragged, where the
    /// centre will go.</summary>
    private void DrawWindowMarks(DrawingContext ctx, double w, double h)
    {
        var centreBrush = new SolidColorBrush(Color.FromRgb(200, 160, 255));
        double x0 = HzToX(0);
        if (x0 >= 0 && x0 <= w)
        {
            var notch = new StreamGeometry();
            using (var g = notch.Open())
            {
                g.BeginFigure(new Point(x0 - 5, ScaleH), true);
                g.LineTo(new Point(x0 + 5, ScaleH));
                g.LineTo(new Point(x0, ScaleH - 6));
                g.EndFigure(true);
            }
            ctx.DrawGeometry(centreBrush, null, notch);
        }
        if (DialHz is { } d && d >= LoHz && d <= HiHz)
        {
            double x = Math.Round(HzToX(d)) + 0.5;
            var pen = new Pen(new SolidColorBrush(Color.FromArgb(200, 255, 255, 255)), 1, new DashStyle([6, 4], 0));
            ctx.DrawLine(pen, new Point(x, ScaleH), new Point(x, h));
            var ft = Text("dial", 10, Brushes.White);
            double lx = Math.Clamp(x + 3, 0, w - ft.Width);
            ctx.DrawRectangle(new SolidColorBrush(Color.FromArgb(160, 0, 0, 0)), null, new Rect(lx - 2, h - ft.Height - 4, ft.Width + 4, ft.Height + 2));
            ctx.DrawText(ft, new Point(lx, h - ft.Height - 3));
        }
        if (_dragFrom != null && Math.Abs(_dragDx) > 2)
        {
            double newCentre = Rf.DragCenter(WindowCenterRfHz, _dragDx * HzPerPixel, 10, CenterMinHz, CenterMaxHz);
            double x = HzToX(newCentre - WindowCenterRfHz);
            ctx.DrawLine(new Pen(centreBrush, 2), new Point(x, 0), new Point(x, h));
            var ft = Text($"centre to {Rf.Mhz(newCentre)} MHz", 11, Brushes.White);
            double lx = x + 8 + ft.Width > w ? x - ft.Width - 8 : x + 8;
            ctx.DrawRectangle(new SolidColorBrush(Color.FromArgb(200, 40, 20, 70)), null, new Rect(lx - 3, ScaleH + 22, ft.Width + 6, ft.Height + 2));
            ctx.DrawText(ft, new Point(lx, ScaleH + 23));
        }
    }

    private double HzPerPixel => (HiHz - LoHz) / Math.Max(1, Bounds.Width);

    /// <summary>The frequency on the air along the bottom edge, at the same
    /// spacing as the audio scale on top, when the radio has told us its
    /// dial. On LSB the numbers fall from left to right.</summary>
    private void DrawRfScale(DrawingContext ctx, double w, double h, double step)
    {
        if (_last is not { } row || row.RfHz(0) is not { } refRf || h < ScaleH + TraceH + 2 * ScaleH) return;
        int dir = row.RfDirection;
        double a = refRf + dir * LoHz, b = refRf + dir * HiHz;
        double rfLo = Math.Min(a, b), rfHi = Math.Max(a, b);
        double y0 = h - ScaleH;
        ctx.FillRectangle(new SolidColorBrush(Color.FromArgb(220, 24, 28, 36)), new Rect(0, y0, w, ScaleH));
        var tick = new Pen(new SolidColorBrush(Color.FromArgb(160, 200, 210, 230)), 1);
        // Enough decimals in MHz to tell the ticks apart: 500 Hz steps need four.
        string fmt = step >= 1000 ? "0.000" : step >= 100 ? "0.0000" : "0.00000";
        double lastRight = double.NegativeInfinity, lastLeft = double.PositiveInfinity;
        for (double f = Math.Ceiling(rfLo / step) * step; f <= rfHi; f += step)
        {
            double x = Math.Round(HzToX((f - refRf) * dir)) + 0.5;
            ctx.DrawLine(tick, new Point(x, y0), new Point(x, y0 + 5));
            var ft = Text((f / 1e6).ToString(fmt, CultureInfo.InvariantCulture), 10, Brushes.LightGray);
            double lx = Math.Clamp(x - ft.Width / 2, 0, w - ft.Width);
            // Labels may come in either order (LSB): skip one that would overlap.
            if (lx < lastRight + 6 && lx + ft.Width > lastLeft - 6) continue;
            ctx.DrawText(ft, new Point(lx, y0 + 5));
            lastLeft = Math.Min(lastLeft, lx); lastRight = Math.Max(lastRight, lx + ft.Width);
        }
    }

    private static FormattedText Text(string s, double size, IBrush brush) =>
        new(s, CultureInfo.InvariantCulture, FlowDirection.LeftToRight, Typeface.Default, size, brush);

    protected override void OnPointerPressed(PointerPressedEventArgs e)
    {
        base.OnPointerPressed(e);
        var p = e.GetPosition(this);
        if (!e.GetCurrentPoint(this).Properties.IsLeftButtonPressed) return;
        // IQ: the scale is a handle; dragging it moves the window's centre.
        if (Iq && p.Y < ScaleH)
        {
            _dragFrom = p.X;
            _dragDx = 0;
            e.Pointer.Capture(this);
            e.Handled = true;
            return;
        }
        foreach (var (r, t) in _tagHits)
            if (r.Contains(p)) { TagClicked?.Invoke(t); e.Handled = true; return; }
        // a click on a signal's middle puts the carrier where its own goes
        TuneRequested?.Invoke(XToHz(p.X) - SignalCentreHz, !e.KeyModifiers.HasFlag(KeyModifiers.Shift));
        e.Handled = true;
    }

    protected override void OnPointerMoved(PointerEventArgs e)
    {
        base.OnPointerMoved(e);
        _hover = e.GetPosition(this);
        if (_dragFrom is { } from) _dragDx = _hover.Value.X - from;
        Cursor = Iq && (_dragFrom != null || _hover.Value.Y < ScaleH) ? new Cursor(StandardCursorType.SizeWestEast) : new Cursor(StandardCursorType.Cross);
        InvalidateVisual();
    }

    protected override void OnPointerReleased(PointerReleasedEventArgs e)
    {
        base.OnPointerReleased(e);
        if (_dragFrom == null) return;
        double dx = _dragDx;
        _dragFrom = null;
        _dragDx = 0;
        e.Pointer.Capture(null);
        if (Iq && Math.Abs(dx) > 2) CenterRequested?.Invoke(Rf.DragCenter(WindowCenterRfHz, dx * HzPerPixel, 10, CenterMinHz, CenterMaxHz));
        InvalidateVisual();
        e.Handled = true;
    }

    protected override void OnPointerCaptureLost(PointerCaptureLostEventArgs e)
    {
        base.OnPointerCaptureLost(e);
        _dragFrom = null;
        _dragDx = 0;
        InvalidateVisual();
    }

    protected override void OnPointerExited(PointerEventArgs e)
    {
        base.OnPointerExited(e);
        _hover = null;
        InvalidateVisual();
    }

    protected override void OnPointerWheelChanged(PointerWheelEventArgs e)
    {
        base.OnPointerWheelChanged(e);
        double step = e.KeyModifiers.HasFlag(KeyModifiers.Shift) ? 1 : 10;
        double d = e.Delta.Y != 0 ? e.Delta.Y : e.Delta.X;
        if (d == 0) return;
        TuneRequested?.Invoke(CarrierHz + Math.Sign(d) * step, false);
        e.Handled = true;
    }

    /// <summary>Black, deep blue, blue, cyan, yellow, red, white.</summary>
    private static uint[] MakePalette()
    {
        (double at, byte r, byte g, byte b)[] stops =
        [
            (0.00, 0, 0, 0), (0.20, 0, 0, 90), (0.40, 0, 60, 200), (0.58, 0, 200, 220),
            (0.75, 240, 230, 0), (0.90, 255, 60, 0), (1.00, 255, 255, 255),
        ];
        var p = new uint[256];
        for (int i = 0; i < 256; i++)
        {
            double t = i / 255.0;
            int k = 0;
            while (k < stops.Length - 2 && t > stops[k + 1].at) k++;
            var (a0, r0, g0, b0) = stops[k];
            var (a1, r1, g1, b1) = stops[k + 1];
            double f = (t - a0) / (a1 - a0);
            byte R = (byte)(r0 + (r1 - r0) * f), G = (byte)(g0 + (g1 - g0) * f), B = (byte)(b0 + (b1 - b0) * f);
            p[i] = 0xFF000000u | ((uint)R << 16) | ((uint)G << 8) | B;
        }
        return p;
    }
}
