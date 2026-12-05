using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Platform.Storage;
using SimpleDigi.ViewModels;

namespace SimpleDigi.Views;

public partial class MainWindow : Window
{
    public MainWindow()
    {
        InitializeComponent();
        TxBox.AddHandler(KeyDownEvent, OnTxKey, RoutingStrategies.Tunnel);
        // Calls in capitals as they are typed (rewriting the text afterwards would move the caret).
        CallBox.AddHandler(TextInputEvent, (_, e) => { if (e.Text is { } t) e.Text = t.ToUpperInvariant(); }, RoutingStrategies.Tunnel);
        Picture.CaptionChanged += () => PictureCaption.Text = Picture.Caption;
    }

    private MainViewModel? Vm => DataContext as MainViewModel;

    protected override void OnDataContextChanged(EventArgs e)
    {
        base.OnDataContextChanged(e);
        if (Vm is not { } vm) return;
        // What is drawn by controls, not bound: text, spectrum rows, pictures.
        vm.TextArrived += RxLog.Append;
        vm.TxInputTaken += () => TxBox.CaretIndex = TxBox.Text?.Length ?? 0;
        vm.TextCleared += RxLog.Clear;
        RxLog.WordPicked += vm.PickWord;
        vm.CallSpotted += RxLog.MarkCall;
        vm.AlertMatched += RxLog.Highlight;
        vm.SpectrumArrived += Waterfall.PushRow;
        vm.SpectrumCleared += Waterfall.Clear;
        vm.ImageStarted += Picture.Start;
        vm.ImageRowArrived += Picture.Row;
        vm.ImageEnded += Picture.End;
        Waterfall.TuneRequested += vm.TuneView;
        Waterfall.CenterRequested += vm.SetCenter;
        Waterfall.TagClicked += vm.GoToTag;
    }

    /// <summary>Ctrl+Enter (Cmd+Enter on a Mac) sends the text box.</summary>
    private void OnTxKey(object? sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && (e.KeyModifiers.HasFlag(KeyModifiers.Control) || e.KeyModifiers.HasFlag(KeyModifiers.Meta)))
        {
            Vm?.SendInputCommand.Execute(null);
            e.Handled = true;
        }
        // Ctrl+T transmits, Ctrl+R returns to receive (the Control key on a Mac too).
        else if (e.KeyModifiers == KeyModifiers.Control && e.Key is Key.T or Key.R)
        {
            if (e.Key == Key.T) Vm?.StartTxCommand.Execute(null); else Vm?.ReturnToRxCommand.Execute(null);
            e.Handled = true;
        }
    }

    // The sound devices and the engine's sound card settings, fresh each time the panel opens.
    private void OnSourceFlyoutOpened(object? sender, EventArgs e) => Vm?.RefreshSoundDevicesCommand.Execute(null);

    private async void OnOpenWav(object? sender, RoutedEventArgs e)
    {
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Open a recording",
            AllowMultiple = false,
            FileTypeFilter = [new FilePickerFileType("WAV recordings") { Patterns = ["*.wav", "*.WAV"] }],
        });
        if (files.Count > 0 && files[0].TryGetLocalPath() is { } path) Vm?.OpenWav(path);
    }

    // ---- receive and transmit extras (S5h) ----

    private async Task<IStorageFolder?> AudioFolder() =>
        Vm?.AudioFolder is { Length: > 0 } d ? await StorageProvider.TryGetFolderFromPathAsync(d) : null;

    private async void OnStartRecording(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Record the received audio to",
            SuggestedFileName = $"simpledigi-rx-{DateTime.UtcNow:yyyyMMdd-HHmmss}Z.wav",
            DefaultExtension = "wav",
            SuggestedStartLocation = await AudioFolder(),
            FileTypeChoices = [new FilePickerFileType("WAV recordings") { Patterns = ["*.wav"] }],
        });
        if (file?.TryGetLocalPath() is { } path) vm.StartRecording(path);
    }

    private async void OnTxToWav(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (vm.TxInput.Trim().Length == 0) { vm.Notify("Type the text to put in the file in the transmit box first", error: true); return; }
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Send the text box to a WAV file",
            SuggestedFileName = $"simpledigi-tx-{vm.ModeName.Replace('/', '-')}-{DateTime.UtcNow:yyyyMMdd-HHmmss}Z.wav",
            DefaultExtension = "wav",
            SuggestedStartLocation = await AudioFolder(),
            FileTypeChoices = [new FilePickerFileType("WAV recordings") { Patterns = ["*.wav"] }],
        });
        if (file?.TryGetLocalPath() is { } path) await vm.TxToWav(path);
    }

    private async void OnSaveRxText(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        var text = RxLog.AllText;
        if (text.Trim().Length == 0) { vm.Notify("There is no received text to save"); return; }
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Save the received text",
            SuggestedFileName = $"simpledigi-rx-{DateTime.UtcNow:yyyyMMdd-HHmmss}Z.txt",
            DefaultExtension = "txt",
            FileTypeChoices = [new FilePickerFileType("Text") { Patterns = ["*.txt"] }],
        });
        if (file?.TryGetLocalPath() is not { } path) return;
        try
        {
            File.WriteAllText(path, text.Replace("\n", Environment.NewLine));
            vm.Notify("Received text saved: " + path);
        }
        catch (Exception x) { vm.Notify("Not saved: " + x.Message, error: true); }
    }

    private async void OnStartCapture(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        var last = vm.CapturePath;
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Capture the received text to (added to the end of the file)",
            SuggestedFileName = last.Length > 0 ? Path.GetFileName(last) : "simpledigi-capture.txt",
            DefaultExtension = "txt",
            SuggestedStartLocation = last.Length > 0 && Path.GetDirectoryName(last) is { Length: > 0 } d ? await StorageProvider.TryGetFolderFromPathAsync(d) : null,
            ShowOverwritePrompt = false,
            FileTypeChoices = [new FilePickerFileType("Text") { Patterns = ["*.txt"] }],
        });
        if (file?.TryGetLocalPath() is { } path) vm.StartCapture(path);
    }

    private void OnHelp(object? sender, RoutedEventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Main);

    private EventLogWindow? _eventsWindow;

    private void OnOpenEvents(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_eventsWindow is { } open) { open.Activate(); return; }
        var w = new EventLogWindow { DataContext = vm };
        _eventsWindow = w;
        w.Closed += (_, _) => _eventsWindow = null;
        w.Show(this);
    }

    private async void OnSavePicture(object? sender, RoutedEventArgs e)
    {
        if (Picture.Snapshot() is not { } bmp) return;
        var file = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Save the picture",
            SuggestedFileName = $"simpledigi-{DateTime.Now:yyyyMMdd-HHmmss}.png",
            DefaultExtension = "png",
        });
        if (file == null) return;
        await using var stream = await file.OpenWriteAsync();
        bmp.Save(stream, new Avalonia.Media.Imaging.PngBitmapEncoderOptions());
    }

    private SettingsWindow? _settingsWindow;

    /// <summary>One settings window; a second click brings it to the front.</summary>
    private void OnSettings(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_settingsWindow is { } open) { open.Activate(); return; }
        var w = new SettingsWindow { DataContext = vm.SettingsVm };
        _settingsWindow = w;
        vm.SettingsOpen = true;
        w.Closed += (_, _) => { _settingsWindow = null; vm.SettingsOpen = false; };
        _ = vm.LoadSettings();
        w.Show(this);
    }

    private LogWindow? _logWindow;

    /// <summary>One log window; a second click brings it to the front.</summary>
    private AlertsWindow? _alertsWindow;

    private void OnOpenAlerts(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_alertsWindow is { } open) { open.Activate(); return; }
        var w = new AlertsWindow { DataContext = vm };
        _alertsWindow = w;
        w.Closed += (_, _) => _alertsWindow = null;
        w.Show(this);
    }

    private ContestWindow? _contestWindow;

    private void OnOpenContest(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_contestWindow is { } open) { open.Activate(); return; }
        var w = new ContestWindow { DataContext = vm };
        _contestWindow = w;
        w.Closed += (_, _) => _contestWindow = null;
        w.Show(this);
    }

    private ClusterWindow? _clusterWindow;

    private void OnOpenCluster(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_clusterWindow is { } open) { open.Activate(); return; }
        vm.EnsureLog();
        var w = new ClusterWindow { DataContext = vm };
        _clusterWindow = w;
        w.Closed += (_, _) => _clusterWindow = null;
        w.Show(this);
    }

    private void OnOpenLog(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_logWindow is { } open) { open.Activate(); return; }
        vm.EnsureLog();
        var w = new LogWindow { DataContext = vm };
        _logWindow = w;
        w.Closed += (_, _) => _logWindow = null;
        w.Show(this);
    }

    private void OnModeChip(object? sender, RoutedEventArgs e)
    {
        if (sender is Button { DataContext: string name }) Vm?.SetModeCommand.Execute(name);
    }

    private void OnMacro(object? sender, RoutedEventArgs e)
    {
        if (sender is Button { DataContext: MacroButton m }) Vm?.RunMacroCommand.Execute(m);
    }

    private void OnMacroEdited(object? sender, EventArgs e) => Vm?.SaveMacros();

    private void OnRemoveMacro(object? sender, RoutedEventArgs e)
    {
        if (sender is Button { DataContext: MacroButton m }) Vm?.RemoveMacro(m);
    }

    private static readonly FilePickerFileType MdfType = new("fldigi macros") { Patterns = ["*.mdf"] };

    private async void OnImportMacros(object? sender, RoutedEventArgs e)
    {
        var start = MainViewModel.FldigiMacroFolder() is { } d ? await StorageProvider.TryGetFolderFromPathAsync(d) : null;
        var files = await StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
        {
            Title = "Import fldigi or TCIdigi macros (they replace these)", AllowMultiple = false,
            FileTypeFilter = [MdfType, FilePickerFileTypes.All], SuggestedStartLocation = start,
        });
        if (files.Count > 0 && files[0].TryGetLocalPath() is { } p) Vm?.ImportMdf(p);
    }

    private async void OnExportMacros(object? sender, RoutedEventArgs e)
    {
        var f = await StorageProvider.SaveFilePickerAsync(new FilePickerSaveOptions
        {
            Title = "Export the macros as an fldigi macro file", SuggestedFileName = "simpledigi.mdf", DefaultExtension = "mdf", FileTypeChoices = [MdfType],
        });
        if (f?.TryGetLocalPath() is { } p) Vm?.ExportMdf(p);
    }

    // The station flyout hangs on the Macros button.
    private void OnStationDetails(object? sender, RoutedEventArgs e)
    {
        if (this.FindControl<Button>("MacrosButton") is { } b) Avalonia.Controls.Primitives.FlyoutBase.ShowAttachedFlyout(b);
    }

    private void OnZoom(object? sender, RoutedEventArgs e)
    {
        Vm?.ZoomAroundCarrier();
    }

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
