using Avalonia.Controls;

namespace SimpleDigi.Views;

/// <summary>The Heard list and the signal browser in a window of their own.
/// Closing it, or its Dock button, puts them back in the main window.</summary>
public partial class HeardWindow : Window
{
    public HeardWindow()
    {
        InitializeComponent();
        Panel.Undocked = true;
        Panel.DockPressed += Close;
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Heard);
    }

    public HeardPanel HeardPanel => Panel;

    private void OnHelp(object? sender, Avalonia.Interactivity.RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Heard);
}
