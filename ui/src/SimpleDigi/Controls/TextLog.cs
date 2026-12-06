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
/// field (<see cref="WordPicked"/>). Calls the engine spotted are underlined
/// (<see cref="MarkCall"/>), and a click on one picks it; what an alert
/// matched is highlighted (<see cref="Highlight"/>).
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
            FontFamily = new FontFamily(TextLook.DefaultFont),
            FontSize = 14,
            Margin = new Thickness(6, 4),
            Inlines = [],
        };
        ApplyLook(new TextLook());
        _scroll = new ScrollViewer { Content = _block, HorizontalScrollBarVisibility = Avalonia.Controls.Primitives.ScrollBarVisibility.Disabled };
        Content = _scroll;

        _block.Tapped += (_, e) =>
        {
            if (_block.SelectedText is { Length: > 0 }) return;   // the end of a selection, not a click
            if (RunAt(e.GetPosition(_block)) is MarkRun { Call.Length: > 0 } m) WordPicked?.Invoke("call", m.Call);
        };
        _block.PointerMoved += (_, e) =>
        {
            bool over = RunAt(e.GetPosition(_block)) is MarkRun { Call.Length: > 0 };
            if (over != _handCursor) { _handCursor = over; _block.Cursor = over ? new Cursor(StandardCursorType.Hand) : Cursor.Default; }
        };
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
    private bool _handCursor;

    /// <summary>The run of text under a point, or null.</summary>
    private Run? RunAt(Point p)
    {
        try
        {
            int i = _block.TextLayout.HitTestPoint(p).TextPosition;
            int at = 0;
            foreach (var r in _block.Inlines!.OfType<Run>())
            {
                int n = r.Text?.Length ?? 0;
                if (i >= at && i < at + n) return r;
                at += n;
            }
        }
        catch (InvalidOperationException) { }
        return null;
    }

    /// <summary>A call the engine spotted: its latest appearance in the recent
    /// text is underlined and can be clicked (alert: highlighted as well).</summary>
    public void MarkCall(string call, bool alert) => Mark(call, call, alert);

    /// <summary>What an alert matched: its latest appearance in the recent text is highlighted.</summary>
    public void Highlight(string text) => Mark(text, "", true);

    private void Mark(string word, string call, bool alert)
    {
        if (word.Length == 0) return;
        Flush();   // the text the spot points at may still be waiting
        var inl = _block.Inlines!;
        var text = string.Concat(inl.OfType<Run>().Select(r => r.Text));
        static bool Part(char c) => char.IsLetterOrDigit(c) || c == '/';
        // the latest whole-word appearance in the last 600 characters that is not marked yet
        int from = Math.Max(0, text.Length - 600), found = -1;
        for (int i = text.LastIndexOf(word, StringComparison.OrdinalIgnoreCase); i >= from; i = i > 0 ? text.LastIndexOf(word, i - 1, StringComparison.OrdinalIgnoreCase) : -1)
        {
            bool whole = (i == 0 || !Part(text[i - 1])) && (i + word.Length >= text.Length || !Part(text[i + word.Length]));
            if (whole && (call.Length == 0 || RunOf(i) is not MarkRun)) { found = i; break; }
        }
        if (found < 0) return;
        // split the run that holds it (a word across two runs is left as it is)
        int at = 0;
        for (int k = 0; k < inl.Count; k++)
        {
            if (inl[k] is not Run r) continue;
            int n = r.Text?.Length ?? 0;
            if (found >= at && found + word.Length <= at + n)
            {
                if (r is MarkRun old)
                {
                    // already a call: an alert only adds the highlight
                    if (alert) { old.Alert = true; old.Background = _alertBg; old.FontWeight = FontWeight.SemiBold; }
                    return;
                }
                var kind = r is KindRun kr ? kr.Kind : TextKind.Rx;
                string before = r.Text![..(found - at)], mid = r.Text.Substring(found - at, word.Length), after = r.Text[(found - at + word.Length)..];
                var mark = new MarkRun(mid)
                {
                    Call = call, Kind = kind, Alert = alert, Foreground = call.Length > 0 ? _callBrush : r.Foreground,
                    TextDecorations = call.Length > 0 ? TextDecorations.Underline : null,
                    Background = alert ? _alertBg : null, FontWeight = alert ? FontWeight.SemiBold : FontWeight.Normal,
                };
                var parts = new List<Inline>();
                if (before.Length > 0) parts.Add(new KindRun(before) { Kind = kind, Foreground = r.Foreground, FontStyle = r.FontStyle });
                parts.Add(mark);
                if (after.Length > 0) parts.Add(new KindRun(after) { Kind = kind, Foreground = r.Foreground, FontStyle = r.FontStyle });
                inl.RemoveAt(k);
                for (int j = 0; j < parts.Count; j++) inl.Insert(k + j, parts[j]);
                return;
            }
            at += n;
        }
    }

    private Run? RunOf(int index)
    {
        int at = 0;
        foreach (var r in _block.Inlines!.OfType<Run>())
        {
            int n = r.Text?.Length ?? 0;
            if (index >= at && index < at + n) return r;
            at += n;
        }
        return null;
    }

    // The colours, from the look (TextLook): SimpleDigi's own until ApplyLook.
    private IBrush _callBrush = null!, _alertBg = null!;
    private readonly Dictionary<TextKind, IBrush> _kindBrush = [];

    /// <summary>The font, size and colours of the received text (Colours…).
    /// The text already shown takes them too. The background is the pane's.</summary>
    public void ApplyLook(TextLook look)
    {
        static IBrush B(string hex) => new SolidColorBrush(Color.TryParse(hex, out var c) ? c : Colors.Magenta);
        _kindBrush[TextKind.Rx] = B(look.RxText);
        _kindBrush[TextKind.Echo] = B(look.RxSent);
        _kindBrush[TextKind.Ctrl] = B(look.RxControl);
        _kindBrush[TextKind.Secondary] = B(look.RxSecondary);
        _kindBrush[TextKind.Gap] = B(look.RxNote);
        _callBrush = B(look.RxCall);
        _alertBg = B(look.RxAlert);
        _block.FontFamily = new FontFamily(look.RxFont.Length > 0 ? look.RxFont + ", " + TextLook.DefaultFont : TextLook.DefaultFont);
        _block.FontSize = look.RxSize;
        _block.SelectionBrush = B(look.Selection);
        _block.Foreground = _kindBrush[TextKind.Rx];
        foreach (var r in _block.Inlines!.OfType<Run>())
        {
            switch (r)
            {
                case MarkRun m:
                    m.Foreground = m.Call.Length > 0 ? _callBrush : BrushFor(m.Kind);
                    if (m.Alert) m.Background = _alertBg;
                    break;
                case KindRun k:
                    k.Foreground = BrushFor(k.Kind);
                    break;
            }
        }
    }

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

    /// <summary>All the text in the pane, as shown (the oldest may have been dropped: the engine keeps more).</summary>
    public string AllText =>
        string.Concat(_block.Inlines!.OfType<Run>().Select(r => r.Text)) + string.Concat(_pending.Select(p => p.text));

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
        foreach (var (raw, kind) in _pending)
        {
            // A backspace (sent to correct a mistake) takes back the last
            // character of the same kind, as it does at the other station.
            var text = raw;
            while (text.Length > 0 && text[0] == '\b')
            {
                text = text[1..];
                if (inl.Count > 0 && inl[^1] is KindRun r0 && r0.Kind == kind && r0.Text is { Length: > 0 } t0 && t0[^1] != '\n')
                {
                    r0.Text = t0[..^1];
                    _chars--;
                }
            }
            for (int b; (b = text.IndexOf('\b')) >= 0;) text = b > 0 ? text.Remove(b - 1, 2) : text[1..];
            if (text.Length == 0) continue;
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

    private IBrush BrushFor(TextKind k) => _kindBrush.TryGetValue(k, out var b) ? b : _kindBrush[TextKind.Rx];
}

/// <summary>A marked piece of the received text: a spotted call (Call set:
/// a click picks it) or what an alert matched. Text that follows is never
/// added to it.</summary>
internal sealed class MarkRun(string text) : Run(text)
{
    public string Call { get; init; } = "";
    /// <summary>The kind of text it was marked in, for its colour when the colours change.</summary>
    public TextKind Kind { get; init; }
    /// <summary>An alert found it: it has the alert background.</summary>
    public bool Alert { get; set; }
}

/// <summary>A run that remembers what kind of text it holds, so the next piece
/// of the same kind is added to it rather than made a run of its own.</summary>
internal sealed class KindRun(string text) : Run(text)
{
    public TextKind Kind { get; init; }
}
