using System.Diagnostics;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.Media;
using Avalonia.Threading;
using SimpleDigi.Help;
using Inline = SimpleDigi.Help.Inline;
using Run = Avalonia.Controls.Documents.Run;

namespace SimpleDigi.Views;

/// <summary>
/// The help (section 7 of the engine plan). One window for the whole program,
/// opened by any window's ? button at that window's topic. It belongs to no
/// window, so it can sit beside the main window and go behind it; it closes
/// with the main window.
/// </summary>
public partial class HelpWindow : Window
{
    private static HelpWindow? s_open;

    /// <summary>Shows the help at a topic (an id of <see cref="HelpContext"/>, or any topic's file name without .md).</summary>
    public static void Open(string topicId)
    {
        if (s_open is not { } w)
        {
            w = s_open = new HelpWindow();
            w.Closed += (_, _) => s_open = null;
            if (Application.Current?.ApplicationLifetime is IClassicDesktopStyleApplicationLifetime { MainWindow: { } main })
            {
                void CloseWithMain(object? s, EventArgs e) => w.Close();
                main.Closed += CloseWithMain;
                w.Closed += (_, _) => main.Closed -= CloseWithMain;
            }
            w.Show();
        }
        else
        {
            if (w.WindowState == WindowState.Minimized) w.WindowState = WindowState.Normal;
            w.Activate();
        }
        w.Go(topicId, null, remember: true);
    }

    /// <summary>F1 in <paramref name="window"/> opens the help at its topic.</summary>
    public static void OnF1(Window window, string topicId) =>
        window.KeyDown += (_, e) => { if (e.Key == Key.F1) { e.Handled = true; Open(topicId); } };

    private readonly HelpLibrary _help = HelpLibrary.Embedded;
    private readonly List<string> _back = [], _forward = [];
    private readonly Dictionary<string, Control> _anchors = [];
    private HelpTopic? _topic;
    private bool _filling;

    private static readonly FontFamily Mono = new("Menlo, Consolas, DejaVu Sans Mono, monospace");
    private static readonly IBrush LinkBrush = new SolidColorBrush(Color.Parse("#6CB0FF"));
    private static readonly IBrush Rule = new SolidColorBrush(Color.Parse("#2A303C"));

    public HelpWindow()
    {
        InitializeComponent();
        SearchBox.TextChanged += (_, _) => FillList();
        KeyDown += OnKey;
        FillList();
    }

    private IBrush Brush(string key) => this.TryFindResource(key, out var v) && v is IBrush b ? b : Brushes.Gray;

    private void OnKey(object? sender, KeyEventArgs e)
    {
        bool command = e.KeyModifiers.HasFlag(KeyModifiers.Control) || e.KeyModifiers.HasFlag(KeyModifiers.Meta);
        if (e.Key == Key.Escape)
        {
            if (string.IsNullOrEmpty(SearchBox.Text)) Close(); else SearchBox.Text = "";
        }
        else if (e.Key == Key.F && command) { SearchBox.Focus(); SearchBox.SelectAll(); }
        else if (e.Key == Key.Left && e.KeyModifiers.HasFlag(KeyModifiers.Alt)) OnBack(null, null!);
        else if (e.Key == Key.Right && e.KeyModifiers.HasFlag(KeyModifiers.Alt)) OnForward(null, null!);
        else if (e.Key == Key.F1) Go(HelpContext.Help, null, remember: true);
        else return;
        e.Handled = true;
    }

    // ----- the list on the left: the contents, or what the search found -----

    private void FillList()
    {
        _filling = true;
        TopicList.Items.Clear();
        string query = SearchBox.Text?.Trim() ?? "";
        if (query.Length == 0)
        {
            foreach (var section in _help.Sections)
            {
                TopicList.Items.Add(new ListBoxItem
                {
                    IsEnabled = false,
                    Padding = new Thickness(6, 10, 6, 3),
                    Content = new TextBlock { Text = section.Title.ToUpperInvariant(), FontSize = 11, FontWeight = FontWeight.SemiBold, Foreground = Brush("TextMuted") },
                });
                foreach (var topic in section.Topics) TopicList.Items.Add(Row(topic, null));
            }
        }
        else
        {
            var hits = _help.Search(query);
            foreach (var hit in hits) TopicList.Items.Add(Row(hit.Topic, hit.Snippet));
            if (hits.Count == 0)
                TopicList.Items.Add(new ListBoxItem
                {
                    IsEnabled = false,
                    Content = new TextBlock { Text = "No topic holds all of these words. Try fewer words, or one word.", TextWrapping = TextWrapping.Wrap, Foreground = Brush("TextMuted"), FontSize = 12 },
                });
        }
        SelectCurrent();
        _filling = false;
    }

    private ListBoxItem Row(HelpTopic topic, string? snippet)
    {
        var title = new TextBlock { Text = topic.Title, TextWrapping = TextWrapping.Wrap };
        Control content = title;
        if (!string.IsNullOrEmpty(snippet))
        {
            var panel = new StackPanel { Spacing = 1 };
            panel.Children.Add(title);
            panel.Children.Add(new TextBlock { Text = snippet, TextWrapping = TextWrapping.Wrap, FontSize = 11, Foreground = Brush("TextMuted") });
            content = panel;
        }
        return new ListBoxItem { Tag = topic, Content = content, Padding = new Thickness(14, 3, 6, 3) };
    }

    private void SelectCurrent()
    {
        bool was = _filling;
        _filling = true;
        TopicList.SelectedItem = TopicList.Items.OfType<ListBoxItem>().FirstOrDefault(i => ReferenceEquals(i.Tag, _topic));
        if (TopicList.SelectedItem is ListBoxItem item) Dispatcher.UIThread.Post(() => item.BringIntoView(), DispatcherPriority.Background);
        _filling = was;
    }

    private void OnTopicSelected(object? sender, SelectionChangedEventArgs e)
    {
        if (_filling) return;
        if (TopicList.SelectedItem is ListBoxItem { Tag: HelpTopic topic }) Go(topic.Id, null, remember: true);
    }

    // ----- moving between topics -----

    private void Go(string id, string? anchor, bool remember)
    {
        if (_help.Find(id) is not { } topic) return;
        if (!ReferenceEquals(topic, _topic))
        {
            if (remember && _topic != null) { _back.Add(_topic.Id); _forward.Clear(); }
            _topic = topic;
            Render(topic);
            SelectCurrent();
        }
        BackButton.IsEnabled = _back.Count > 0;
        ForwardButton.IsEnabled = _forward.Count > 0;
        Dispatcher.UIThread.Post(() =>
        {
            if (anchor != null && _anchors.TryGetValue(anchor, out var heading)) heading.BringIntoView();
            else if (anchor == null) Scroller.Offset = default;
        }, DispatcherPriority.Background);
    }

    private void OnBack(object? sender, RoutedEventArgs e) => Step(_back, _forward);
    private void OnForward(object? sender, RoutedEventArgs e) => Step(_forward, _back);

    private void Step(List<string> from, List<string> to)
    {
        if (from.Count == 0) return;
        string id = from[^1];
        from.RemoveAt(from.Count - 1);
        if (_topic != null) to.Add(_topic.Id);
        Go(id, null, remember: false);
    }

    private void Follow(string link)
    {
        if (HelpLibrary.IsWeb(link))
        {
            try { Process.Start(new ProcessStartInfo(link) { UseShellExecute = true }); } catch { /* no browser: nothing to do */ }
            return;
        }
        var (id, anchor) = HelpLibrary.SplitLink(link, _topic?.Id ?? HelpContext.Start);
        Go(id, anchor, remember: true);
    }

    // ----- a topic as controls -----

    private void Render(HelpTopic topic)
    {
        Crumb.Text = topic.Section + "  ›  " + topic.Title;
        Body.Children.Clear();
        _anchors.Clear();
        foreach (var block in topic.Blocks)
        {
            Control c = block switch
            {
                Heading h => HeadingOf(h),
                Paragraph p => Line(p.Text, margin: new Thickness(0, 0, 0, 10)),
                ListBlock l => ListOf(l),
                Table t => TableOf(t),
                Code code => Boxed(new SelectableTextBlock { Text = code.Text, FontFamily = Mono, FontSize = 13, TextWrapping = TextWrapping.Wrap }, Brush("ControlBg")),
                Note n => Boxed(Line(n.Text), Brush("ControlBg"), new Thickness(3, 0, 0, 0), Brush("Accent")),
                Stub => Boxed(new TextBlock { Text = "This topic is still to be written.", Foreground = Brush("WarnText") }, Brush("WarnPanel")),
                _ => new Panel(),
            };
            Body.Children.Add(c);
        }
    }

    private Control HeadingOf(Heading h)
    {
        var (size, top) = h.Level switch { 1 => (26.0, 0.0), 2 => (19.0, 14.0), _ => (15.0, 10.0) };
        var text = Line(h.Text, size, FontWeight.SemiBold, new Thickness(0, top, 0, 8));
        _anchors[h.Anchor] = text;
        return text;
    }

    private Control ListOf(ListBlock list)
    {
        var grid = new Grid { ColumnDefinitions = new ColumnDefinitions("26,*"), Margin = new Thickness(0, 0, 0, 10) };
        for (int i = 0; i < list.Items.Count; i++)
        {
            grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
            var mark = new TextBlock { Text = list.Numbered ? $"{i + 1}." : "•", FontSize = 14, LineHeight = 21, Foreground = Brush("TextMuted"), HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 0, 8, 4) };
            var item = Line(list.Items[i], margin: new Thickness(0, 0, 0, 4));
            Grid.SetRow(mark, i);
            Grid.SetRow(item, i);
            Grid.SetColumn(item, 1);
            grid.Children.Add(mark);
            grid.Children.Add(item);
        }
        return grid;
    }

    private Control TableOf(Table table)
    {
        int columns = Math.Max(table.Header.Count, table.Rows.Count == 0 ? 0 : table.Rows.Max(r => r.Count));
        var grid = new Grid { Margin = new Thickness(0, 2, 0, 12) };
        // Every column but the last is as wide as its text, to a limit; the last takes the rest and wraps.
        for (int c = 0; c < columns; c++) grid.ColumnDefinitions.Add(new ColumnDefinition(c == columns - 1 ? GridLength.Star : GridLength.Auto));
        var rows = new List<IReadOnlyList<IReadOnlyList<Inline>>> { table.Header };
        rows.AddRange(table.Rows);
        for (int r = 0; r < rows.Count; r++)
        {
            grid.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
            for (int c = 0; c < columns; c++)
            {
                var text = Line(c < rows[r].Count ? rows[r][c] : [], weight: r == 0 ? FontWeight.SemiBold : FontWeight.Normal);
                if (c < columns - 1) text.MaxWidth = 280;
                var cell = new Border { Child = text, Padding = new Thickness(c == 0 ? 0 : 12, 5, 12, 5), BorderBrush = Rule, BorderThickness = new Thickness(0, 0, 0, r == 0 ? 2 : 1) };
                Grid.SetRow(cell, r);
                Grid.SetColumn(cell, c);
                grid.Children.Add(cell);
            }
        }
        return grid;
    }

    private static Border Boxed(Control child, IBrush background, Thickness edge = default, IBrush? edgeBrush = null) => new()
    {
        Child = child,
        Background = background,
        BorderBrush = edgeBrush,
        BorderThickness = edge,
        CornerRadius = new CornerRadius(4),
        Padding = new Thickness(12, 8),
        Margin = new Thickness(0, 2, 0, 12),
    };

    /// <summary>A line of the topic's text. A link is a run in the link colour; a click is matched to it by where in the text it fell.</summary>
    private TextBlock Line(IReadOnlyList<Inline> inlines, double size = 14, FontWeight weight = FontWeight.Normal, Thickness margin = default)
    {
        var block = new TextBlock { TextWrapping = TextWrapping.Wrap, FontSize = size, FontWeight = weight, LineHeight = Math.Round(size * 1.5), Margin = margin };
        var links = new List<(int Start, int End, string Link)>();
        int at = 0;
        foreach (var x in inlines)
        {
            var run = new Run(x.Text);
            if (x.Style.HasFlag(InlineStyle.Bold)) run.FontWeight = FontWeight.Bold;
            if (x.Style.HasFlag(InlineStyle.Italic)) run.FontStyle = FontStyle.Italic;
            if (x.Style.HasFlag(InlineStyle.Code)) { run.FontFamily = Mono; run.Background = Brush("ControlBg"); }
            if (x.Link != null)
            {
                run.Foreground = LinkBrush;
                run.TextDecorations = TextDecorations.Underline;
                links.Add((at, at + x.Text.Length, x.Link));
            }
            block.Inlines!.Add(run);
            at += x.Text.Length;
        }
        if (links.Count > 0)
        {
            string? LinkAt(PointerEventArgs e)
            {
                var hit = block.TextLayout.HitTestPoint(e.GetPosition(block));
                if (!hit.IsInside) return null;
                foreach (var l in links) if (hit.TextPosition >= l.Start && hit.TextPosition < l.End) return l.Link;
                return null;
            }
            block.PointerMoved += (_, e) => block.Cursor = LinkAt(e) != null ? new Cursor(StandardCursorType.Hand) : Cursor.Default;
            block.PointerPressed += (_, e) => { if (LinkAt(e) is { } link) { e.Handled = true; Follow(link); } };
        }
        return block;
    }
}
