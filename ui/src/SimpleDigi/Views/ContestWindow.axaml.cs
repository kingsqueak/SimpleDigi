using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Platform.Storage;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

/// <summary>The contest, the exchange sent, the serial number and the Cabrillo
/// header. The work is the view model's (MainViewModel.Contest).</summary>
public partial class ContestWindow : Window
{
    public ContestWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Contest);
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
        Closed += (_, _) => (DataContext as MainViewModel)?.SaveContestHeader();
    }

    private MainViewModel? Vm => DataContext as MainViewModel;

    public static readonly FilePickerFileType CabrilloType = new("Cabrillo logs") { Patterns = ["*.log", "*.cbr", "*.txt"] };

    private async void OnExport(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        vm.EnsureLog();
        var f = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Export the contest as Cabrillo", SuggestedFileName = vm.CabrilloFileName(), DefaultExtension = "log",
            FileTypeChoices = [CabrilloType],
        });
        if (f?.TryGetLocalPath() is { } p) vm.ExportCabrillo(p, null);
    }

    private void OnClose(object? sender, RoutedEventArgs e) => Close();

    private void OnHelp(object? sender, Avalonia.Interactivity.RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Contest);
}
