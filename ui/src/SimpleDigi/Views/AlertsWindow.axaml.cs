using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;

namespace SimpleDigi.Views;

/// <summary>What makes an alert. The work is the view model's (MainViewModel.Spots).</summary>
public partial class AlertsWindow : Window
{
    public AlertsWindow()
    {
        InitializeComponent();
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
    }

    private void OnClose(object? sender, RoutedEventArgs e) => Close();
}
