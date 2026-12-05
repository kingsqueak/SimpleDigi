using Avalonia.Controls;
using Avalonia.Interactivity;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

/// <summary>The Heard list above the signal browser, with a divider between
/// them. It sits at the right of the main window, or in a window of its own
/// (<see cref="HeardWindow"/>).</summary>
public partial class HeardPanel : UserControl
{
    public HeardPanel() => InitializeComponent();

    private MainViewModel? Vm => DataContext as MainViewModel;

    /// <summary>Pressed Undock (in the main window) or Dock (in its own window).</summary>
    public event Action? DockPressed;

    /// <summary>In a window of its own: the button puts it back.</summary>
    public bool Undocked
    {
        get => (string?)DockButton.Content == "Dock";
        set => DockButton.Content = value ? "Dock" : "Undock";
    }

    /// <summary>The share of the height the Heard list takes; the signal browser has the rest.</summary>
    public double Share
    {
        get
        {
            double a = Rows.RowDefinitions[1].ActualHeight, b = Rows.RowDefinitions[3].ActualHeight;
            return a + b > 0 ? a / (a + b) : 0.35;
        }
        set
        {
            double s = double.IsFinite(value) ? Math.Clamp(value, 0.1, 0.9) : 0.35;
            Rows.RowDefinitions[1].Height = new GridLength(s, GridUnitType.Star);
            Rows.RowDefinitions[3].Height = new GridLength(1 - s, GridUnitType.Star);
        }
    }

    private void OnDock(object? sender, RoutedEventArgs e) => DockPressed?.Invoke();

    private void OnTagSelected(object? sender, SelectionChangedEventArgs e)
    {
        if (sender is ListBox lb && lb.SelectedItem is SignalTag t)
        {
            Vm?.GoToTag(t);
            lb.SelectedItem = null;
        }
    }

    private void OnChannelSelected(object? sender, SelectionChangedEventArgs e)
    {
        if (sender is ListBox lb && lb.SelectedItem is ChannelRow r)
        {
            Vm?.TuneAudio(r.AudioHz);
            lb.SelectedItem = null;
        }
    }
}
