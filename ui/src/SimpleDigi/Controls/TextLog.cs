using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Documents;
using Avalonia.Input;
using Avalonia.Media;
using Avalonia.Threading;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Controls;

/// <summary>
/// The receive pane: decoded text in colour by kind (received, our own echo,
/// control characters, gaps). Selectable, so a call can be copied. Follows the
/// end while the view is at the bottom; scrolled back, it stays where it is.
/// Text arriving between two frames is gathered and added once.
/// A double-click on a word, or the right-click menu, puts it into a contact
/// field (<see cref="WordPicked"/>).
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

        _block.DoubleTapped += (_, e) =>
        {
            var w = WordAt(e.GetPosition(_block));
            if (w.Length > 0) WordPicked?.Invoke("auto", w);
        };
        _block.AddHandler(PointerPressedEvent, (_, e) =>
        {
            if (e.GetCurrentPoint(_block).Properties.IsRightButtonPressed) _menuWord = WordAt(e.GetPosition(_block));
        }, Avalonia.Interactivity.RoutingStrategies.Tunnel);

        MenuItem Use(string header, string field) 
        {
            var m = new MenuItem { Header = header };
            m.Click += (_, _) => { var w = Picked(); if (w.Length > 0) WordPicked?.Invoke(field, w); };
            return m;
        }
        var copy = new MenuItem { Header = "Copy" };
        copy.Click += (_, _) => _block.Copy();
        var menu = new ContextMenu
        {
            Items =
            {
                Use("Use as call", "call"), Use("Use as name", "name"), Use("Use as QTH", "qth"),
                Use("Use as locator", "locator"), Use("Use as RST received", "rst"),
                new Separator(), copy,
            },
        };
        menu.Opening += (_, _) =>
        {
            var w = Picked();
            foreach (var item in menu.Items.OfType<MenuItem>().Where(i => i != copy))
                item.IsEnabled = w.Length > 0;
        };
        _block.ContextMenu = menu;
    }

    /// <summary>A word for a contact field: (field, word). Field is "call", "name",
    /// "qth", "locator", "rst", or "auto" (a double-click: a call or a locator).</summary>
    public event Action<string, string>? WordPicked;

    private string _menuWord = "";

    /// <summary>The selection when there is a short one, else the word right-clicked.</summary>
    private string Picked()
    {
        var sel = _block.SelectedText?.Trim() ?? "";
        return sel.Length is > 0 and <= 40 && !sel.Contains('\n') ? sel : _menuWord;
    }

    /// <summary>The word (no spaces) under a point of the text, or "".</summary>
    private string WordAt(Point p)
    {
        try
        {
            int i = _block.TextLayout.HitTestPoint(p).TextPosition;
            var text = string.Concat(_block.Inlines!.OfType<Run>().Select(r => r.Text));
            if (i < 0 || i >= text.Length) return "";
            if (char.IsWhiteSpace(text[i]) && i > 0) i--;
            if (char.IsWhiteSpace(text[i])) return "";
            int a = i, b = i;
            while (a > 0 && !char.IsWhiteSpace(text[a - 1])) a--;
            while (b < text.Length - 1 && !char.IsWhiteSpace(text[b + 1])) b++;
            return text[a..(b + 1)];
        }
        catch (InvalidOperationException) { return ""; }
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
