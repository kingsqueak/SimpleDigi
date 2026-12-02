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
/// Hell is drawn turned, as a paper strip running to the right; only the
/// latest stretch of the strip is kept.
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
    private const int HellKeep = 2400;      // columns of the Hell strip kept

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

    public void Row(ImageRow r)
    {
        if (r.ImageId != _imageId) return;
        long i = _imgBase + r.Row - _rowBase;
        if (i < 0) return;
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
        int bh = hell ? _width : Math.Max(rows, _height);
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
                    // Hell: column r of the strip, pixel c from the top.
                    int x = hell ? r : c, y = hell ? c : r;
                    ((uint*)(basePtr + (long)y * fb.RowBytes))[x] = v;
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
        Rect dst;
        if (_kind == "hell")
        {
            // A strip: fill the height, show the latest columns at the right.
            double scale = Math.Max(1, Math.Floor(Bounds.Height / Math.Max(1, src.Height)));
            double cols = Math.Min(src.Width, Bounds.Width / scale);
            src = new Rect(src.Width - cols, 0, cols, src.Height);
            dst = new Rect(Bounds.Width - cols * scale, 0, cols * scale, src.Height * scale);
        }
        else
        {
            double scale = Math.Min(Bounds.Width / src.Width, Bounds.Height / src.Height);
            dst = new Rect((Bounds.Width - src.Width * scale) / 2, 0, src.Width * scale, src.Height * scale);
        }
        ctx.DrawImage(_bmp, src, dst);
    }
}
