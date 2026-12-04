using System.Collections.Specialized;
using System.Diagnostics;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Input.Platform;
using Avalonia.Interactivity;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

/// <summary>The event log (S5h). The lines are the view model's (MainViewModel.Extras).</summary>
public partial class EventLogWindow : Window
{
    public EventLogWindow()
    {
        InitializeComponent();
        HelpWindow.OnF1(this, SimpleDigi.Help.HelpContext.Events);
        KeyDown += (_, e) => { if (e.Key == Key.Escape) { e.Handled = true; Close(); } };
        DataContextChanged += (_, _) =>
        {
            if (DataContext is not MainViewModel vm) return;
            vm.EventLogShown.CollectionChanged += OnChanged;
            Closed += (_, _) => vm.EventLogShown.CollectionChanged -= OnChanged;
            Opened += (_, _) => ScrollToEnd();
        };
    }

    private MainViewModel? Vm => DataContext as MainViewModel;

    private void OnChanged(object? sender, NotifyCollectionChangedEventArgs e)
    {
        if (e.Action == NotifyCollectionChangedAction.Add) ScrollToEnd();
    }

    private void ScrollToEnd() => Dispatcher.UIThread.Post(() =>
    {
        if (Vm is { EventLogShown.Count: > 0 } vm) List.ScrollIntoView(vm.EventLogShown[^1]);
    }, DispatcherPriority.Background);

    private async void OnCopy(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm || Clipboard is not { } cb) return;
        await cb.SetTextAsync(vm.EventLogText());
    }

    private async void OnSave(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Save the events",
            SuggestedFileName = $"simpledigi-events-{DateTime.Now:yyyyMMdd-HHmmss}.txt",
            DefaultExtension = "txt",
        });
        if (file?.TryGetLocalPath() is not { } path) return;
        try { File.WriteAllText(path, vm.EventLogText() + Environment.NewLine); }
        catch (Exception x) { vm.Notify("Not saved: " + x.Message, error: true); }
    }

    private void OnEngineLog(object? sender, RoutedEventArgs e)
    {
        if (Vm?.EngineLogPath is not { } path) return;
        if (!File.Exists(path)) { Vm.Notify("The engine has not written its log yet", error: true); return; }
        try { Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }); }
        catch (Exception x) { Vm.Notify("Cannot open " + path + ": " + x.Message, error: true); }
    }

    private void OnClose(object? sender, RoutedEventArgs e) => Close();

    private void OnHelp(object? sender, Avalonia.Interactivity.RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Events);
}
