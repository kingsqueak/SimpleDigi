using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;

namespace SimpleDigi.Views;

/// <summary>The online logs and lookups: logins, what is sent where. The work is
/// the view model's (MainViewModel.Online).</summary>
public partial class OnlineWindow : Window
{
    public OnlineWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Online);
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
    }

    private void OnClose(object? sender, RoutedEventArgs e) => Close();

    private void OnHelp(object? sender, Avalonia.Interactivity.RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Online);
}
