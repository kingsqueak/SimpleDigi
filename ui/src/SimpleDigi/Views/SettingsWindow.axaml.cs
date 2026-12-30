using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

public partial class SettingsWindow : Window
{
    public SettingsWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Settings);
        // Escape closes this window; in the main window it unkeys, and it
        // still does there.
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
    }

    /// <summary>A text or number box is sent when it is left, or on Enter.</summary>
    private void OnEditorLostFocus(object? sender, RoutedEventArgs e)
    {
        if (sender is Control { DataContext: SettingItem item }) item.CommitText();
    }

    private void OnEditorKey(object? sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && sender is Control { DataContext: SettingItem item })
        {
            item.CommitText();
            e.Handled = true;
        }
    }

    private void OnRigFieldLostFocus(object? sender, RoutedEventArgs e)
    {
        if (DataContext is SettingsViewModel vm) vm.CommitRigTextCommand.Execute(null);
    }

    private void OnRigFieldKeyDown(object? sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && DataContext is SettingsViewModel vm)
        {
            vm.CommitRigTextCommand.Execute(null);
            e.Handled = true;
        }
    }

    private void OnTextLook(object? sender, RoutedEventArgs e) => (Owner as MainWindow)?.OpenTextLook();

    private void OnHelp(object? sender, Avalonia.Interactivity.RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Settings);
}
