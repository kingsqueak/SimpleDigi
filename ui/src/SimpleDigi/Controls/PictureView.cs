using System.Text.Json.Nodes;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Threading;
using SimpleDigi.Protocol;

namespace SimpleDigi.Controls;

/// <summary>
/// The picture being received (PROTOCOL.md, "Pictures"): MFSK, THOR and IFKP
/// pictures, Feld Hell and WEFAX. A Hell "row" is one column of the raster, so
/// Hell is drawn turned, as a paper strip that runs to the right and wraps
/// into lines like a page; only the latest stretch of the strip is kept. The
/// strip is drawn twice, one copy above the other, as every Hell printer
/// does: nothing in the signal says where a column begins, so a single copy
/// may show the letters cut in half (the bottom above the top), and of the
/// two copies one line of text is always whole.
/// </summary>
public sealed class PictureView : Control
{
    private uint _imageId;
    private string _kind = "";
    private int _width, _height;           // as announced; height 0 = open ended
    private bool _rgb;
    private readonly List<byte[]?> _rows = [];
    private long _rowBase, _imgBase;        // Hell: strip column of _rows[0], and of this picture's row 0
    private WriteableBitmap? _bmp;
    private bool _dirty, _posted;
    private const int HellKeep = 4800;      // columns of the Hell strip kept
    private const double HellScale = 2;     // screen units for a pixel of the strip
    private const double HellGap = 8;       // between two lines of the strip

    public string Caption { get; private set; } = "";
    public event Action? CaptionChanged;

    public void Start(JsonObject e)
    {
        _imageId = (uint)(e["imageId"]?.GetValue<long>() ?? 0);
        bool hellGoesOn = _kind == "hell" && e["kind"]?.GetValue<string>() == "hell";
        _kind = e["kind"]?.GetValue<string>() ?? "picture";
        _width = e["width"]?.GetValue<int>() ?? 0;
        _height = e["height"]?.GetValue<int>() ?? 0;
        _rgb = e["format"]?.GetValue<string>() == "rgb8";
        // A Hell strip goes on across a new picture (the engine cuts one every
        // 60,000 columns); anything else starts afresh.
        if (hellGoesOn) _imgBase = _rowBase + _rows.Count;
        else { _rows.Clear(); _rowBase = 0; _imgBase = 0; }
        SetCaption($"{_kind} {_width}×{(_height > 0 ? _height.ToString() : "…")}, receiving");
        Touch();
    }

    private const int MaxRows = 20000;   // far past any picture; a Hell strip is trimmed sooner

    public void Row(ImageRow r)
    {
        if (r.ImageId != _imageId) return;
        long i = _imgBase + r.Row - _rowBase;
        if (i < 0 || i >= MaxRows) return;
        while (_rows.Count <= i) _rows.Add(null);
        _rows[(int)i] = r.Pixels;
        if (_kind == "hell" && _rows.Count > HellKeep * 2)
        {
            int drop = _rows.Count - HellKeep;
            _rows.RemoveRange(0, drop);
            _rowBase += drop;
        }
        Touch();
    }

    public void End(JsonObject e)
    {
        if ((uint)(e["imageId"]?.GetValue<long>() ?? 0) != _imageId) return;
        SetCaption($"{_kind} {_width}×{e["rows"]?.GetValue<int>()}, complete");
    }

    private void SetCaption(string s) { Caption = s; CaptionChanged?.Invoke(); }

    private void Touch()
    {
        _dirty = true;
        if (_posted) return;
        _posted = true;
        // At most a few redraws a second: a fax row comes many times a second.
        DispatcherTimer.RunOnce(() => { _posted = false; InvalidateVisual(); }, TimeSpan.FromMilliseconds(250));
    }

    /// <summary>The picture as it is now, for saving.</summary>
    public Bitmap? Snapshot() { Rebuild(); return _bmp; }

    private void Rebuild()
    {
        if (!_dirty) return;
        _dirty = false;
        int rows = _rows.Count;
        if (_width <= 0 || rows == 0) return;
        bool hell = _kind == "hell";
        int bw = hell ? rows : _width;
        int bh = hell ? 2 * _width : Math.Max(rows, _height);
        if (_bmp == null || _bmp.PixelSize.Width != bw || _bmp.PixelSize.Height != bh)
        {
            _bmp?.Dispose();
            _bmp = new WriteableBitmap(new PixelSize(bw, bh), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Opaque);
        }
        using var fb = _bmp.Lock();
        unsafe
        {
            byte* basePtr = (byte*)fb.Address;
            new Span<byte>(basePtr, fb.RowBytes * bh).Fill(0x20);
            for (int r = 0; r < rows; r++)
            {
                var px = _rows[r];
                if (px == null) continue;
                int n = Math.Min(_width, _rgb ? px.Length / 3 : px.Length);
                for (int c = 0; c < n; c++)
                {
                    uint v;
                    if (_rgb) v = 0xFF000000u | ((uint)px[c * 3] << 16) | ((uint)px[c * 3 + 1] << 8) | px[c * 3 + 2];
                    else { uint g = px[c]; v = 0xFF000000u | (g << 16) | (g << 8) | g; }
                    // Hell: column r of the strip, pixel c from the bottom (a
                    // column is sent and received from its foot upwards), and
                    // the same again below it.
                    int x = hell ? r : c, y = hell ? _width - 1 - c : r;
                    // The upper copy runs one column ahead: a letter that
                    // crosses the join has its foot at the end of one column
                    // and its head at the start of the next, and this puts
                    // the two in line (fldigi's raster does the same).
                    if (!hell) ((uint*)(basePtr + (long)y * fb.RowBytes))[x] = v;
                    else
                    {
                        ((uint*)(basePtr + (long)(y + _width) * fb.RowBytes))[x] = v;
                        if (x > 0) ((uint*)(basePtr + (long)y * fb.RowBytes))[x - 1] = v;
                    }
                }
            }
        }
    }

    public override void Render(DrawingContext ctx)
    {
        ctx.FillRectangle(new SolidColorBrush(Color.FromRgb(16, 18, 24)), new Rect(Bounds.Size));
        Rebuild();
        if (_bmp == null) return;
        var src = new Rect(0, 0, _bmp.PixelSize.Width, _bmp.PixelSize.Height);
        if (_kind == "hell")
        {
            // A strip at a fixed size, wrapped into lines: a line holds the
            // same columns until the width changes, so the text stands still
            // while the newest line fills, and the lines move up when the
            // view is full.
            // Hard edges: a Hell pixel is a square, not a blur.
            using var crisp = ctx.PushRenderOptions(new RenderOptions { BitmapInterpolationMode = BitmapInterpolationMode.None });
            int perLine = Math.Max(1, (int)(Bounds.Width / HellScale));
            double lineH = src.Height * HellScale;
            long end = _rowBase + _bmp.PixelSize.Width;             // the strip column after the newest
            long last = (end - 1) / perLine;
            long fit = Math.Max(1, (long)((Bounds.Height + HellGap) / (lineH + HellGap)));
            long first = Math.Max(_rowBase / perLine, last - fit + 1);
            if (fit == 1)
            {
                // Room for one line only: wrapping would wipe the text at
                // every line's end, so the strip slides to the left instead.
                double cols = Math.Min(src.Width, perLine);
                ctx.DrawImage(_bmp, new Rect(src.Width - cols, 0, cols, src.Height), new Rect(0, 0, cols * HellScale, lineH));
                return;
            }
            for (long line = first; line <= last; line++)
            {
                long a0 = Math.Max(line * perLine, _rowBase), a1 = Math.Min((line + 1) * perLine, end);
                if (a1 <= a0) continue;
                ctx.DrawImage(_bmp, new Rect(a0 - _rowBase, 0, a1 - a0, src.Height),
                    new Rect((a0 - line * perLine) * HellScale, (line - first) * (lineH + HellGap), (a1 - a0) * HellScale, lineH));
            }
            return;
        }
        double scale = Math.Min(Bounds.Width / src.Width, Bounds.Height / src.Height);
        var dst = new Rect((Bounds.Width - src.Width * scale) / 2, 0, src.Width * scale, src.Height * scale);
        ctx.DrawImage(_bmp, src, dst);
    }
}
