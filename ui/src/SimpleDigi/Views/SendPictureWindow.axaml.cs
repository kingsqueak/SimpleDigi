using System.ComponentModel;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Interactivity;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Platform.Storage;
using SimpleDigi.Protocol;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

/// <summary>
/// Send a picture (MFSK, THOR, IFKP, FSQ, WEFAX): choose a file, a size the
/// mode takes, colour or grey; the engine says how long it takes before
/// anything is keyed (tx.picture with estimate). The pixels are made here:
/// the engine reads no image files (docs/PROTOCOL.md, "Sending a picture").
/// </summary>
public partial class SendPictureWindow : Window
{
    private MainViewModel? Vm => DataContext as MainViewModel;
    private Bitmap? _source;
    private string _fileName = "";
    private PicturePlan _plan = new("");
    private byte[]? _rgb;               // what goes out: rows top to bottom, 3 bytes a pixel
    private int _w, _h;
    private double? _seconds;           // how long it takes, from the engine; null: not known
    private int? _limit;                // engine.txMaxSeconds
    private int _estimateRun;           // the newest timing asked for; older answers are dropped
    private bool _filling;

    public SendPictureWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Pictures);
        DataContextChanged += (_, _) =>
        {
            if (Vm is { } vm) vm.PropertyChanged += OnVmChanged;
            ModeChanged();
        };
        Closed += (_, _) =>
        {
            if (Vm is { } vm) vm.PropertyChanged -= OnVmChanged;
            _source?.Dispose();
        };
    }

    private void OnVmChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(MainViewModel.ModeName)) ModeChanged();
        else if (e.PropertyName is nameof(MainViewModel.IsHolder) or nameof(MainViewModel.CanSend) or nameof(MainViewModel.TxState)
                 or nameof(MainViewModel.TxLocked) or nameof(MainViewModel.TxHolder)) UpdateSend();
    }

    // ---- the mode ---------------------------------------------------------------

    private void ModeChanged()
    {
        _plan = new PicturePlan(Vm?.ModeName ?? "");
        ModeLine.Text = _plan.SendsPictures ? $"Sending a picture in {_plan.Mode}" : $"{(_plan.Mode.Length > 0 ? _plan.Mode : "This mode")} sends no pictures";
        ModeHint.Text = _plan.Family switch
        {
            PicturePlan.Kind.Mfsk => "MFSK sends any size; the picture is kept whole, scaled down to fit. The text box goes out after it.",
            PicturePlan.Kind.Thor => "THOR sends these sizes only: the picture is cropped from the middle to the size's shape. The text box goes out after it. Some receivers show a THOR picture shifted sideways.",
            PicturePlan.Kind.Ifkp => "IFKP sends a picture at 160 × 120, or a 59 × 74 portrait as your avatar, which other stations keep beside your call. The text box goes out after it.",
            PicturePlan.Kind.Fsq => "FSQ sends a picture as a message after a short header: colour at 160 × 120, grey at 120 × 150. Set your call in Settings, and the receiving station needs directed calling (FSQCALL) on.",
            PicturePlan.Kind.Wefax => "A weather fax: in grey, one line for each row of the picture, at the Lines per minute set for the mode. The picture keeps its shape, so a tall one takes long.",
            _ => "Pictures go in MFSK16, MFSK32, MFSK64, MFSK128, THOR (11 to 56), IFKP, FSQ and WEFAX. Choose one of those modes in the main window; this window follows it.",
        };
        GreyBox.IsVisible = _plan.GreyChoice;
        if (_plan.AlwaysGrey) GreyBox.IsChecked = true;
        else if (!_plan.GreyChoice) GreyBox.IsChecked = false;
        ToLabel.IsVisible = ToBox.IsVisible = _plan.Family == PicturePlan.Kind.Fsq;
        ChooseButton.IsEnabled = _plan.SendsPictures;
        FillSizes();
    }

    private bool Grey => _plan.AlwaysGrey || (_plan.GreyChoice && GreyBox.IsChecked == true);

    private void FillSizes()
    {
        var keep = SizeBox.SelectedItem as PictureSize;
        int w = _source?.PixelSize.Width ?? 0, h = _source?.PixelSize.Height ?? 0;
        var sizes = _plan.Sizes(w, h, Grey);
        _filling = true;
        try
        {
            SizeBox.ItemsSource = sizes;
            SizeBox.SelectedItem = sizes.FirstOrDefault(s => keep != null && s.Width == keep.Width && s.Height == keep.Height && s.Fit == keep.Fit)
                                   ?? sizes.FirstOrDefault();
            SizeBox.IsEnabled = sizes.Count > 1;
        }
        finally { _filling = false; }
        Remake();
    }

    private void OnSizeChanged(object? sender, SelectionChangedEventArgs e) { if (!_filling) Remake(); }

    private void OnGreyChanged(object? sender, RoutedEventArgs e)
    {
        if (_filling) return;
        if (_plan.Family == PicturePlan.Kind.Fsq) FillSizes();   // FSQ's grey picture has its own size
        else Remake();
    }

    // ---- the picture ------------------------------------------------------------

    private async void OnChoose(object? sender, RoutedEventArgs e)
    {
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Choose a picture to send",
            AllowMultiple = false,
            FileTypeFilter = [new FilePickerFileType("Pictures") { Patterns = ["*.png", "*.jpg", "*.jpeg", "*.bmp", "*.gif", "*.webp", "*.PNG", "*.JPG", "*.JPEG"] }],
        });
        if (files.Count == 0) return;
        try
        {
            await using var stream = await files[0].OpenReadAsync();
            var bmp = new Bitmap(stream);
            _source?.Dispose();
            _source = bmp;
            _fileName = files[0].Name;
        }
        catch (Exception x)
        {
            Vm?.Notify($"That file could not be read as a picture: {x.Message}", error: true);
            return;
        }
        FillSizes();
    }

    /// <summary>The picture at the size chosen: its pixels, the preview, then its time.</summary>
    private void Remake()
    {
        _rgb = null;
        _seconds = null;
        Preview.Source = null;
        if (_source == null || SizeBox.SelectedItem is not PictureSize size)
        {
            FileLine.Text = _source == null ? "No picture chosen" : _fileName;
            InfoLine.Text = "";
            LimitRow.IsVisible = false;
            UpdateSend();
            return;
        }
        int sw = _source.PixelSize.Width, sh = _source.PixelSize.Height;
        var fit = PicturePlan.Fit(size, sw, sh);
        FileLine.Text = $"{_fileName}, {sw} × {sh}";
        try
        {
            _rgb = Render(_source, fit);
        }
        catch (Exception x)
        {
            Vm?.Notify($"The picture could not be scaled: {x.Message}", error: true);
            UpdateSend();
            return;
        }
        _w = fit.W;
        _h = fit.H;
        if (Grey) ToGrey(_rgb);
        Preview.Source = MakePreview(_rgb, _w, _h);
        InfoLine.Text = $"{_w} × {_h}, {(Grey ? "grey" : "colour")} · working out how long it takes…";
        LimitRow.IsVisible = false;
        UpdateSend();
        _ = Estimate();
    }

    /// <summary>Draws the part of the picture used onto white at the size to
    /// send, smoothly scaled, and reads its pixels back as RGB.</summary>
    private static byte[] Render(Bitmap src, (int W, int H, int SrcX, int SrcY, int SrcW, int SrcH) f)
    {
        // The source rectangle is in the bitmap's own units, which differ
        // from pixels when the file carries a resolution other than 96 dpi.
        double kx = src.Size.Width / src.PixelSize.Width, ky = src.Size.Height / src.PixelSize.Height;
        using var rtb = new RenderTargetBitmap(new PixelSize(f.W, f.H), new Vector(96, 96));
        using (var ctx = rtb.CreateDrawingContext())
        {
            ctx.FillRectangle(Brushes.White, new Rect(0, 0, f.W, f.H));
            using (ctx.PushRenderOptions(new RenderOptions { BitmapInterpolationMode = BitmapInterpolationMode.HighQuality }))
                ctx.DrawImage(src, new Rect(f.SrcX * kx, f.SrcY * ky, f.SrcW * kx, f.SrcH * ky), new Rect(0, 0, f.W, f.H));
        }
        int stride = f.W * 4;
        var bgra = new byte[stride * f.H];
        unsafe
        {
            fixed (byte* p = bgra) rtb.CopyPixels(new PixelRect(0, 0, f.W, f.H), (nint)p, bgra.Length, stride);
        }
        bool rgbaOrder = rtb.Format is { } pf && pf == PixelFormat.Rgba8888;
        var rgb = new byte[f.W * f.H * 3];
        for (int i = 0, j = 0; i < bgra.Length; i += 4, j += 3)
        {
            // Drawn on white, so every pixel is opaque.
            rgb[j] = bgra[i + (rgbaOrder ? 0 : 2)];
            rgb[j + 1] = bgra[i + 1];
            rgb[j + 2] = bgra[i + (rgbaOrder ? 2 : 0)];
        }
        return rgb;
    }

    /// <summary>Grey as MFSK makes it from colour (fldigi's weights), so the preview is what goes out.</summary>
    private static void ToGrey(byte[] rgb)
    {
        for (int i = 0; i < rgb.Length; i += 3)
        {
            byte g = (byte)((31 * rgb[i] + 61 * rgb[i + 1] + 8 * rgb[i + 2]) / 100);
            rgb[i] = rgb[i + 1] = rgb[i + 2] = g;
        }
    }

    private static WriteableBitmap MakePreview(byte[] rgb, int w, int h)
    {
        var bmp = new WriteableBitmap(new PixelSize(w, h), new Vector(96, 96), PixelFormat.Bgra8888, AlphaFormat.Opaque);
        using var fb = bmp.Lock();
        unsafe
        {
            for (int y = 0; y < h; y++)
            {
                uint* row = (uint*)((byte*)fb.Address + (long)y * fb.RowBytes);
                for (int x = 0; x < w; x++)
                {
                    int i = (y * w + x) * 3;
                    row[x] = 0xFF000000u | ((uint)rgb[i] << 16) | ((uint)rgb[i + 1] << 8) | rgb[i + 2];
                }
            }
        }
        return bmp;
    }

    // ---- how long it takes ------------------------------------------------------

    private async Task Estimate()
    {
        if (Vm is not { } vm || _rgb is not { } rgb) return;
        int run = ++_estimateRun;
        // A picture chosen quickly after another: only the last one is timed.
        await Task.Delay(250);
        if (run != _estimateRun) return;
        var (secs, err) = await vm.EstimatePicture(_w, _h, rgb, Grey);
        _limit = await vm.TxMaxSeconds();
        if (run != _estimateRun) return;
        _seconds = secs;
        var what = $"{_w} × {_h}, {(Grey ? "grey" : "colour")}";
        InfoLine.Text = secs is { } s ? $"{what} · takes about {PicturePlan.Duration(s)} in {_plan.Mode}"
            : err == "a picture is not timed while transmitting" ? $"{what} · the time is worked out when you are not transmitting"
            : $"{what} · {err}";
        bool tooLong = secs is { } t && _limit is { } lim && t > lim;
        LimitRow.IsVisible = tooLong;
        if (tooLong)
        {
            int want = Math.Min(1800, (int)Math.Ceiling((secs!.Value + 30) / 60) * 60);
            LimitLine.Text = $"Longer than the longest transmission allowed ({PicturePlan.Duration(_limit!.Value)}): it would be cut off.";
            RaiseButton.Content = $"Allow {PicturePlan.Duration(want)}";
            RaiseButton.Tag = want;
            RaiseButton.IsVisible = secs.Value + 30 <= 1800;
        }
        UpdateSend();
    }

    private async void OnRaiseLimit(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm || RaiseButton.Tag is not int want) return;
        if (await vm.SetTxMaxSeconds(want))
        {
            _limit = want;
            LimitRow.IsVisible = false;
            vm.Notify($"Longest transmission is now {PicturePlan.Duration(want)}");
            UpdateSend();
        }
    }

    // ---- sending ------------------------------------------------------------------

    private void UpdateSend()
    {
        var vm = Vm;
        bool picture = _rgb != null && _plan.SendsPictures;
        bool tooLong = _seconds is { } s && _limit is { } lim && s > lim;
        SendButton.IsEnabled = picture && vm is { CanSend: true } && !tooLong;
        SendHint.Text = vm == null ? ""
            : !picture ? ""
            : !vm.CanSend ? (vm.TxLocked ? "Press Unlock TX in the main window to send." : "Another window holds transmit.")
            : tooLong ? "Allow a longer transmission, or choose a smaller size."
            : vm.TxState != "rx" ? "You are transmitting: the picture goes out at the next chance."
            : "";
    }

    private void OnSend(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm || _rgb is not { } rgb) return;
        if (vm.SendPicture(_w, _h, rgb, Grey, _plan, ToBox.Text ?? "")) Close();
    }

    private void OnClose(object? sender, RoutedEventArgs e) => Close();
    private void OnHelp(object? sender, RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Pictures);
}
