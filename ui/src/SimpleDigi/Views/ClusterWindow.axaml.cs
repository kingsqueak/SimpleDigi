using System.ComponentModel;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Threading;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

/// <summary>The DX cluster's spots. The work is the view model's (MainViewModel.Cluster).</summary>
public partial class ClusterWindow : Window
{
    private MainViewModel? Vm => DataContext as MainViewModel;

    public ClusterWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Cluster);
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
        var menu = new MenuFlyout();
        foreach (var (host, port, what) in MainViewModel.ClusterServers)
        {
            var item = new MenuItem { Header = $"{host}:{port}  ({what})" };
            item.Click += (_, _) => Vm?.PickClusterServer(host, port);
            menu.Items.Add(item);
        }
        ServersButton.Flyout = menu;
        Spots.PointerEntered += (_, _) => Vm?.HoldSpots(true);
        Spots.PointerExited += (_, _) => Vm?.HoldSpots(false);
        FilterOurs.IsCheckedChanged += (_, _) => { if (FilterOurs.IsChecked == true && Vm is { } vm) vm.ClusterFilterIndex = 0; };
        FilterDigital.IsCheckedChanged += (_, _) => { if (FilterDigital.IsChecked == true && Vm is { } vm) vm.ClusterFilterIndex = 1; };
        FilterAll.IsCheckedChanged += (_, _) => { if (FilterAll.IsChecked == true && Vm is { } vm) vm.ClusterFilterIndex = 2; };
    }

    protected override void OnDataContextChanged(EventArgs e)
    {
        base.OnDataContextChanged(e);
        if (Vm is not { } vm) return;
        vm.LoadClusterWindow();
        (vm.ClusterFilterIndex switch { 1 => FilterDigital, 2 => FilterAll, _ => FilterOurs }).IsChecked = true;
        vm.PropertyChanged += OnVmChanged;
        ScrollToEnd();
    }

    protected override void OnClosed(EventArgs e)
    {
        if (Vm is { } vm) { vm.PropertyChanged -= OnVmChanged; vm.HoldSpots(false); }
        base.OnClosed(e);
    }

    private void OnVmChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(MainViewModel.ClusterText)) ScrollToEnd();
    }

    /// <summary>The cluster's text keeps its newest line in view.</summary>
    private void ScrollToEnd() =>
        Dispatcher.UIThread.Post(() => ClusterLines.CaretIndex = ClusterLines.Text?.Length ?? 0, DispatcherPriority.Background);

    private void OnSpotTapped(object? sender, TappedEventArgs e)
    {
        if (sender is Control { DataContext: SpotRow r }) Vm?.SpotClicked(r);
    }

    private void OnClose(object? sender, RoutedEventArgs e) => Close();

    private void OnHelp(object? sender, Avalonia.Interactivity.RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Cluster);
}
