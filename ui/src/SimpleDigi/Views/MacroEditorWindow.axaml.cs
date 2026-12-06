using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using SimpleDigi.Help;
using SimpleDigi.Macros;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

/// <summary>Every macro, a tab for each bank of twelve, with the tags listed by
/// example beside them. The macros are the view model's (MainViewModel.Macros);
/// the tag list is the help's Macro tags page (<see cref="MacroTagGuide"/>).</summary>
public partial class MacroEditorWindow : Window
{
    private readonly IReadOnlyList<MacroTagGroup> _tags = MacroTagGuide.FromHelp(HelpLibrary.Embedded);
    private TextBox? _lastText;   // the macro text box last typed in: where a tag goes

    public MacroEditorWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Macros);
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
        GotFocus += (_, e) => { if (e.Source is TextBox { Name: "MacroText" } tb) _lastText = tb; };
        Opened += (_, _) => { if (Vm is { } vm) Banks.SelectedIndex = vm.MacroBank; };
        Closed += (_, _) => Vm?.SaveMacros();
        TagList.ItemsSource = _tags;
    }

    private MainViewModel? Vm => DataContext as MainViewModel;

    private MacroButton? Editing => (Banks.SelectedItem as MacroBankVm)?.Selected;

    private void OnFind(object? sender, TextChangedEventArgs e) =>
        TagList.ItemsSource = MacroTagGuide.Filter(_tags, Find.Text ?? "");

    /// <summary>The tag, at the cursor of the macro being edited (in place of a
    /// selection), or at its end. An action tag is put on a line of its own, as
    /// the help asks, since the line break before it goes with it.</summary>
    private void OnInsertTag(object? sender, RoutedEventArgs e)
    {
        if (sender is not Button { DataContext: string tag } || Editing is not { } m) return;
        var tb = _lastText != null && _lastText.DataContext == m && TopLevel.GetTopLevel(_lastText) == this ? _lastText : null;
        var text = m.Text;
        int a = text.Length, b = text.Length;
        if (tb != null)
        {
            a = Math.Clamp(Math.Min(tb.SelectionStart, tb.SelectionEnd), 0, text.Length);
            b = Math.Clamp(Math.Max(tb.SelectionStart, tb.SelectionEnd), 0, text.Length);
        }
        var insert = tag;
        if (MacroTags.At(tag, 0) is { EatsNewline: true })
        {
            if (a > 0 && text[a - 1] != '\n') insert = "\n" + insert;
            if (b < text.Length && text[b] != '\n') insert += "\n";
        }
        m.Text = text[..a] + insert + text[b..];
        if (tb != null)
        {
            tb.Focus();
            tb.SelectionStart = tb.SelectionEnd = tb.CaretIndex = a + insert.Length;
        }
    }

    private void OnClearSlot(object? sender, RoutedEventArgs e)
    {
        if (Editing is { } m) Vm?.RemoveMacro(m);
    }

    private void OnClose(object? sender, RoutedEventArgs e) => Close();

    private void OnHelp(object? sender, RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Macros);
}
