using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Documents;
using Avalonia.Media;
using Avalonia.Threading;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Controls;

/// <summary>
/// The receive pane: decoded text in colour by kind (received, our own echo,
/// control characters, gaps). Selectable, so a call can be copied. Follows the
/// end while the view is at the bottom; scrolled back, it stays where it is.
/// Text arriving between two frames is gathered and added once.
/// </summary>
public sealed class TextLog : UserControl
{
    private readonly ScrollViewer _scroll;
    private readonly SelectableTextBlock _block;
    private readonly List<(string text, TextKind kind)> _pending = [];
    private int _chars;
    private bool _posted;
    private const int MaxChars = 60_000, TrimTo = 45_000;

    public TextLog()
    {
        _block = new SelectableTextBlock
        {
            TextWrapping = TextWrapping.Wrap,
            FontFamily = new FontFamily("Menlo, Consolas, DejaVu Sans Mono, monospace"),
            FontSize = 14,
            Margin = new Thickness(6, 4),
            Inlines = [],
        };
        _scroll = new ScrollViewer { Content = _block, HorizontalScrollBarVisibility = Avalonia.Controls.Primitives.ScrollBarVisibility.Disabled };
        Content = _scroll;
    }

    public void Append(string text, TextKind kind)
    {
        text = text.Replace("\r\n", "\n").Replace('\r', '\n');
        if (text.Length == 0) return;
        _pending.Add((text, kind));
        if (_posted) return;
        _posted = true;
        Dispatcher.UIThread.Post(Flush, DispatcherPriority.Background);
    }

    public void Clear()
    {
        _pending.Clear();
        _block.Inlines!.Clear();
        _chars = 0;
    }

    private void Flush()
    {
        _posted = false;
        if (_pending.Count == 0) return;
        bool atEnd = _scroll.Offset.Y >= _scroll.Extent.Height - _scroll.Viewport.Height - 24;
        var inl = _block.Inlines!;
        foreach (var (text, kind) in _pending)
        {
            if (inl.Count > 0 && inl[^1] is KindRun last && last.Kind == kind)
                last.Text += text;
            else
                inl.Add(new KindRun(text) { Kind = kind, Foreground = BrushFor(kind), FontStyle = kind == TextKind.Gap ? FontStyle.Italic : FontStyle.Normal });
            _chars += text.Length;
        }
        _pending.Clear();
        // Keep the pane bounded: drop the oldest runs (the engine keeps the text).
        while (_chars > MaxChars && inl.Count > 0)
        {
            if (inl[0] is Run r)
            {
                int over = _chars - TrimTo;
                if (r.Text!.Length <= over) { _chars -= r.Text.Length; inl.RemoveAt(0); }
                else { r.Text = r.Text[over..]; _chars -= over; }
            }
            else inl.RemoveAt(0);
        }
        if (atEnd) Dispatcher.UIThread.Post(() => _scroll.ScrollToEnd(), DispatcherPriority.Background);
    }

    private static IBrush BrushFor(TextKind k) => k switch
    {
        TextKind.Echo => new SolidColorBrush(Color.FromRgb(255, 107, 107)),
        TextKind.Ctrl => new SolidColorBrush(Color.FromRgb(120, 130, 150)),
        TextKind.Secondary => new SolidColorBrush(Color.FromRgb(140, 180, 220)),
        TextKind.Gap => new SolidColorBrush(Color.FromRgb(242, 169, 59)),
        _ => new SolidColorBrush(Color.FromRgb(230, 232, 235)),
    };
}

/// <summary>A run that remembers what kind of text it holds, so the next piece
/// of the same kind is added to it rather than made a run of its own.</summary>
internal sealed class KindRun(string text) : Run(text)
{
    public TextKind Kind { get; init; }
}
