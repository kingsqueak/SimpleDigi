using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Platform.Storage;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

/// <summary>The local log: its contacts, and the file's new, open, merge and
/// export. The work is the view model's; this picks the files.</summary>
public partial class LogWindow : Window
{
    public LogWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Log);
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
    }

    private MainViewModel? Vm => DataContext as MainViewModel;

    private static readonly FilePickerFileType AdifType = new("ADIF logs") { Patterns = ["*.adi", "*.adif", "*.ADI", "*.ADIF"] };

    private async Task<string?> PickSave(string title, string name, string ext, FilePickerFileType type)
    {
        var f = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = title, SuggestedFileName = name, DefaultExtension = ext, FileTypeChoices = [type],
        });
        return f?.TryGetLocalPath();
    }

    private async Task<string?> PickOpen(string title)
    {
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = title, AllowMultiple = false, FileTypeFilter = [AdifType, FilePickerFileTypes.All],
        });
        return files.Count > 0 ? files[0].TryGetLocalPath() : null;
    }

    private async void OnNew(object? sender, RoutedEventArgs e)
    {
        if (await PickSave("A new log", "logbook.adi", "adi", AdifType) is { } p) Vm?.NewLog(p);
    }

    private async void OnOpen(object? sender, RoutedEventArgs e)
    {
        if (await PickOpen("Open a log") is { } p) Vm?.OpenLog(p);
    }

    private async void OnMerge(object? sender, RoutedEventArgs e)
    {
        if (await PickOpen("Merge another log into this one") is { } p) Vm?.MergeLog(p);
    }

    private IReadOnlyCollection<LogRow> Selected => Rows.SelectedItems?.OfType<LogRow>().ToList() ?? [];

    private string ExportName(string ext) => $"simpledigi-log-{DateTime.Now:yyyyMMdd}.{ext}";

    private async void OnExportAdif(object? sender, RoutedEventArgs e)
    {
        if (await PickSave("Export the log as ADIF", ExportName("adi"), "adi", AdifType) is { } p) Vm?.ExportLog(p, "adif", Selected);
    }

    private async void OnExportCsv(object? sender, RoutedEventArgs e)
    {
        if (await PickSave("Export the log as CSV", ExportName("csv"), "csv", new("CSV") { Patterns = ["*.csv"] }) is { } p)
            Vm?.ExportLog(p, "csv", Selected);
    }

    private async void OnExportText(object? sender, RoutedEventArgs e)
    {
        if (await PickSave("Export the log as text", ExportName("txt"), "txt", new("Text") { Patterns = ["*.txt"] }) is { } p)
            Vm?.ExportLog(p, "text", Selected);
    }

    private async void OnExportCabrillo(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        var f = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Export the contest as Cabrillo (the selected contacts, or the contest's)", SuggestedFileName = vm.CabrilloFileName(),
            DefaultExtension = "log", FileTypeChoices = [ContestWindow.CabrilloType],
        });
        if (f?.TryGetLocalPath() is { } p) vm.ExportCabrillo(p, Selected);
    }

    private void OnDelete(object? sender, RoutedEventArgs e)
    {
        var sel = Selected;
        if (sel.Count == 0 || Vm is not { } vm) return;
        // Asked once, in the window: a click on Delete again within 5 s confirms.
        if (_deleteArmed is { } t && DateTime.Now - t < TimeSpan.FromSeconds(5))
        {
            _deleteArmed = null;
            vm.DeleteFromLog(sel);
            return;
        }
        _deleteArmed = DateTime.Now;
        vm.Notify($"Click Delete selected again to remove {sel.Count} contact{(sel.Count == 1 ? "" : "s")} from the log file", error: true);
    }

    private DateTime? _deleteArmed;

    private OnlineWindow? _online;

    private void OnOnline(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_online is { } open) { open.Activate(); return; }
        vm.LoadOnline();
        var w = new OnlineWindow { DataContext = vm };
        _online = w;
        w.Closed += (_, _) => _online = null;
        w.Show(this);
    }

    private async void OnSendSelected(object? sender, RoutedEventArgs e)
    {
        if (Vm is { } vm) await vm.SendSelected(Selected);
    }

    private async void OnUpdateCty(object? sender, RoutedEventArgs e)
    {
        if (Vm is { } vm) await vm.UpdateCountryFile();
    }

    private void OnHelp(object? sender, Avalonia.Interactivity.RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Log);
}
