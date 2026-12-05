using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Presenters;
using Avalonia.Media;
using Avalonia.VisualTree;

namespace SimpleDigi.Controls;

/// <summary>
/// Lies over the transmit text box and dims the part of its text that has
/// been sent: the text stays where it was typed, and greys as the
/// transmission reaches it. Drawn from the box's own text layout, so it
/// follows wrapping and scrolling exactly. Lets every click through.
/// </summary>
public sealed class SentShade : Control
{
    public static readonly StyledProperty<int> CharsProperty = AvaloniaProperty.Register<SentShade, int>(nameof(Chars));
    public static readonly StyledProperty<IBrush?> ShadeProperty = AvaloniaProperty.Register<SentShade, IBrush?>(nameof(Shade));

    /// <summary>How many characters, from the start of the box, are dimmed.</summary>
    public int Chars { get => GetValue(CharsProperty); set => SetValue(CharsProperty, value); }
    /// <summary>Painted over the sent text: the box's background, partly transparent.</summary>
    public IBrush? Shade { get => GetValue(ShadeProperty); set => SetValue(ShadeProperty, value); }

    private TextBox? _box;
    private TextPresenter? _presenter;

    static SentShade() => AffectsRender<SentShade>(CharsProperty, ShadeProperty);

    public SentShade() => IsHitTestVisible = false;

    /// <summary>The text box this lies over.</summary>
    public TextBox? Box
    {
        get => _box;
        set
        {
            _box = value;
            if (value == null) return;
            // Wrapping, scrolling and typing all move the text: draw again after each.
            value.LayoutUpdated += (_, _) => InvalidateVisual();
            value.PropertyChanged += (_, e) => { if (e.Property == TextBox.TextProperty) InvalidateVisual(); };
            value.AddHandler(ScrollViewer.ScrollChangedEvent, (_, _) => InvalidateVisual());
        }
    }

    public override void Render(DrawingContext ctx)
    {
        if (_box == null || Shade == null || Chars <= 0) return;
        _presenter ??= _box.GetVisualDescendants().OfType<TextPresenter>().FirstOrDefault();
        if (_presenter == null || _presenter.TranslatePoint(default, this) is not { } at) return;
        int n = Math.Min(Chars, _box.Text?.Length ?? 0);
        if (n <= 0) return;
        using (ctx.PushClip(new Rect(Bounds.Size).Deflate(2)))
            foreach (var r in _presenter.TextLayout.HitTestTextRange(0, n))
                ctx.FillRectangle(Shade, r.Translate(at));
    }
}
