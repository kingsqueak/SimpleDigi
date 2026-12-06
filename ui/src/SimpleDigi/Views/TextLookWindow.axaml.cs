using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

/// <summary>The colours and fonts of the received text and the transmit box.
/// The work is the view model's (TextLookViewModel); the main window draws it.</summary>
public partial class TextLookWindow : Window
{
    public TextLookWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.TextLook);
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
        Closed += (_, _) => (DataContext as TextLookViewModel)?.SaveNow();
    }

    private void OnClose(object? sender, RoutedEventArgs e) => Close();

    private void OnHelp(object? sender, RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.TextLook);
}
