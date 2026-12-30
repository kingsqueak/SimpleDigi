using Avalonia;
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
        SentShade.Box = TxBox;
        // What has gone to the transmitter cannot be typed into: typing there goes to the end.
        TxBox.AddHandler(TextInputEvent, (_, _) =>
        {
            int held = Vm?.TxCommittedChars ?? 0, end = TxBox.Text?.Length ?? 0;
            if (held > 0 && Math.Min(TxBox.SelectionStart, TxBox.SelectionEnd) < held) TxBox.SelectionStart = TxBox.SelectionEnd = TxBox.CaretIndex = end;
        }, RoutingStrategies.Tunnel);
        // Calls in capitals as they are typed (rewriting the text afterwards would move the caret).
        CallBox.AddHandler(TextInputEvent, (_, e) => { if (e.Text is { } t) e.Text = t.ToUpperInvariant(); }, RoutingStrategies.Tunnel);
        QsyButton.AddHandler(PointerPressedEvent, OnQsyPointerPressed, RoutingStrategies.Tunnel);
        Picture.CaptionChanged += () => PictureCaption.Text = Picture.Caption;
        // The idle line follows its newest characters, as a ticker does.
        IdleScroll.ScrollChanged += (_, e) =>
        {
            if (e.ExtentDelta.X != 0 || e.ViewportDelta.X != 0)
                IdleScroll.Offset = new Avalonia.Vector(Math.Max(0, IdleScroll.Extent.Width - IdleScroll.Viewport.Width), 0);
        };
    }

    private MainViewModel? Vm => DataContext as MainViewModel;

    protected override void OnDataContextChanged(EventArgs e)
    {
        base.OnDataContextChanged(e);
        if (Vm is not { } vm) return;
        // What is drawn by controls, not bound: text, spectrum rows, pictures.
        vm.TextArrived += RxLog.Append;
        vm.Modes.CollectionChanged += (_, _) => ModeMenuDue();
        vm.PropertyChanged += (_, a) => { if (a.PropertyName == nameof(MainViewModel.ModeName)) ModeMenuDue(); };
        ModeMenuDue();
        vm.TxInputTaken += () => TxBox.CaretIndex = TxBox.Text?.Length ?? 0;
        vm.TextCleared += RxLog.Clear;
        RxLog.WordPicked += vm.PickWord;
        vm.CallSpotted += RxLog.MarkCall;
        vm.AlertMatched += RxLog.Highlight;
        vm.SpectrumArrived += Waterfall.PushRow;
        vm.SpectrumCleared += Waterfall.Clear;
        vm.ScopeArrived += Scope.Push;
        vm.ImageStarted += Picture.Start;
        vm.ImageRowArrived += Picture.Row;
        vm.ImageEnded += Picture.End;
        Waterfall.TuneRequested += vm.TuneView;
        Waterfall.CenterRequested += vm.SetCenter;
        Waterfall.TagClicked += vm.GoToTag;
        _lookVm = new TextLookViewModel(vm.Settings);
        _lookVm.Changed += ApplyLook;
        ApplyLook(vm.Settings.Look);
    }

    // ---- the colours and fonts of the received text and the transmit box ----
    private TextLookViewModel? _lookVm;
    private TextLookWindow? _lookWindow;

    private void OnOpenTextLook(object? sender, RoutedEventArgs e) => OpenTextLook();

    /// <summary>One Colours window; a second click brings it to the front. Also opened from Settings.</summary>
    public void OpenTextLook()
    {
        if (_lookVm is not { } lvm) return;
        if (_lookWindow is { } open) { open.Activate(); return; }
        lvm.LoadFonts();   // before the window, so its font boxes start with their list
        var w = new TextLookWindow { DataContext = lvm };
        _lookWindow = w;
        w.Closed += (_, _) => _lookWindow = null;
        w.Show(this);
    }

    private void ApplyLook(TextLook look)
    {
        static Avalonia.Media.Color C(string hex) => Avalonia.Media.Color.TryParse(hex, out var c) ? c : Avalonia.Media.Colors.Magenta;
        static Avalonia.Media.SolidColorBrush B(Avalonia.Media.Color c, byte a = 255) => new(Avalonia.Media.Color.FromArgb(a, c.R, c.G, c.B));
        RxPane.Background = B(C(look.RxBackground));
        RxLog.ApplyLook(look);
        IdleLine.Foreground = B(C(look.RxSecondary));
        IdleLine.FontFamily = new Avalonia.Media.FontFamily(look.RxFont.Length > 0 ? look.RxFont + ", " + TextLook.DefaultFont : TextLook.DefaultFont);
        IdleLine.FontSize = look.RxSize;
        // The transmit box is Fluent's TextBox: its colours in each state come
        // from these resources, so they are set on the box itself.
        var bg = C(look.TxBackground);
        var fg = C(look.TxText);
        var sel = C(look.Selection);
        var res = TxBox.Resources;
        foreach (var k in new[] { "TextControlBackground", "TextControlBackgroundPointerOver", "TextControlBackgroundFocused" })
            res[k] = B(bg);
        res["TextControlBackgroundDisabled"] = B(bg, 0xA0);
        foreach (var k in new[] { "TextControlForeground", "TextControlForegroundPointerOver", "TextControlForegroundFocused" })
            res[k] = B(fg);
        res["TextControlForegroundDisabled"] = B(fg, 0x80);
        foreach (var k in new[] { "TextControlPlaceholderForeground", "TextControlPlaceholderForegroundPointerOver",
                     "TextControlPlaceholderForegroundFocused", "TextControlPlaceholderForegroundDisabled" })
            res[k] = B(fg, 0x80);
        res["TextControlSelectionHighlightColor"] = B(sel);
        TxBox.SelectionBrush = B(sel);
        TxBox.SelectionForegroundBrush = B(fg);
        TxBox.CaretBrush = B(fg);
        TxBox.FontFamily = TextLookViewModel.FamilyOf(look.TxFont);
        TxBox.FontSize = look.TxSize;
        // What has been sent is dimmed toward the background.
        SentShade.Shade = B(bg, 0xA0);
    }

    /// <summary>Ctrl+Enter (Cmd+Enter on a Mac) sends the text box.</summary>
    // The mode menu: a family with several modes opens onto them, a mode on
    // its own (CW, RTTY) is chosen at once. The one in use is ticked.
    // Filled when the engine's mode list arrives and when the mode changes,
    // not as it opens: a menu with nothing in it does not open at all.
    private bool _modeMenuDue;
    private void ModeMenuDue()
    {
        if (_modeMenuDue) return;
        _modeMenuDue = true;
        Avalonia.Threading.Dispatcher.UIThread.Post(() => { _modeMenuDue = false; FillModeMenu(); });
    }
    private void FillModeMenu()
    {
        if (ModeButton.Flyout is not MenuFlyout menu || Vm is not { } vm) return;
        MenuItem Item(ModeInfo m, string header)
        {
            bool current = string.Equals(m.Name, vm.ModeName, StringComparison.OrdinalIgnoreCase);
            return new MenuItem { Header = (current ? "✓ " : "") + header, Command = vm.SetModeCommand, CommandParameter = m.Name };
        }
        menu.Items.Clear();
        foreach (var (family, modes) in SimpleDigi.Protocol.ModeFamilies.Group(vm.Modes, m => m.Name))
        {
            if (modes.Count == 1) { menu.Items.Add(Item(modes[0], modes[0].Display)); continue; }
            bool holds = modes.Any(m => string.Equals(m.Name, vm.ModeName, StringComparison.OrdinalIgnoreCase));
            var sub = new MenuItem { Header = (holds ? "✓ " : "") + family };
            foreach (var m in modes) sub.Items.Add(Item(m, m.Display));
            menu.Items.Add(sub);
        }
    }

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

    private void OnQsyPointerPressed(object? sender, PointerPressedEventArgs e)
    {
        if (!e.GetCurrentPoint(QsyButton).Properties.IsRightButtonPressed) return;
        e.Handled = true;
        Vm?.QsyUndoCommand.Execute(null);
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
    // The Help menu of the menu bar (a Mac).
    private void OnHelpMenu(object? sender, EventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Start);
    private void OnHelpMainMenu(object? sender, EventArgs e) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Main);
    private void OnHelpModesMenu(object? sender, EventArgs e) => HelpWindow.Open("choosing-a-mode");
    private void OnHelpTroubleMenu(object? sender, EventArgs e) => HelpWindow.Open("troubleshooting");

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
        try
        {
            await using var stream = await file.OpenWriteAsync();
            bmp.Save(stream, new Avalonia.Media.Imaging.PngBitmapEncoderOptions());
        }
        catch (Exception x) { Vm?.Notify($"The picture could not be saved: {x.Message}", error: true); }
    }

    private SettingsWindow? _settingsWindow;

    /// <summary>One settings window; a second click brings it to the front.</summary>
    private void OnSettings(object? sender, RoutedEventArgs e) => OpenSettings();

    private void OnOpenRigSettings(object? sender, RoutedEventArgs e) => OpenSettings(SettingsViewModel.RigPage);

    private void OpenSettings(string? pageId = null)
    {
        if (Vm is not { } vm) return;
        if (_settingsWindow is { } open)
        {
            if (pageId != null) vm.SettingsVm.Want(pageId);
            open.Activate();
            return;
        }
        var w = new SettingsWindow { DataContext = vm.SettingsVm };
        _settingsWindow = w;
        vm.SettingsOpen = true;
        w.Closed += (_, _) => { _settingsWindow = null; vm.SettingsOpen = false; };
        _ = vm.LoadSettings(pageId);
        w.Show(this);
    }

    private LogWindow? _logWindow;

    private SendPictureWindow? _sendPictureWindow;

    /// <summary>One Send a picture window; it follows the mode in use.</summary>
    private void OnSendPicture(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_sendPictureWindow is { } open) { open.Activate(); return; }
        var w = new SendPictureWindow { DataContext = vm };
        _sendPictureWindow = w;
        w.Closed += (_, _) => _sendPictureWindow = null;
        w.Show(this);
    }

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
        // Back to the send box: left on the button, the keyboard's next Enter
        // (Ctrl+Enter too) would press the macro again.
        TxBox.Focus();
    }

    private void OnMacroEdited(object? sender, EventArgs e) => Vm?.SaveMacros();

    private MacroEditorWindow? _macroEditor;

    private void OnEditMacros(object? sender, RoutedEventArgs e)
    {
        if (Vm is not { } vm) return;
        if (_macroEditor is { } open) { open.Activate(); return; }
        var w = new MacroEditorWindow { DataContext = vm };
        _macroEditor = w;
        w.Closed += (_, _) => _macroEditor = null;
        w.Show(this);
    }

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

    // ---- the layout the operator left: dividers, and the Heard panel's window ----
    private UiSettings? _ui;
    private HeardWindow? _heardWindow;
    private GridLength _rightWidth = new(320);
    private bool _closing;

    public void ApplyLayout(UiSettings ui)
    {
        _ui = ui;
        if (ui.WaterfallHeight >= 100) Root.RowDefinitions[2].Height = new GridLength(ui.WaterfallHeight);
        if (ui.TransmitHeight >= 120) Root.RowDefinitions[8].Height = new GridLength(ui.TransmitHeight);
        if (ui.RightColumnWidth >= 200) TextRow.ColumnDefinitions[2].Width = new GridLength(ui.RightColumnWidth);
        Heard.Share = ui.HeardShare;
        Heard.DockPressed += UndockHeard;
        if (ui.HeardUndocked) Opened += (_, _) => UndockHeard();
        Closing += (_, _) =>
        {
            _closing = true;
            ui.WaterfallHeight = Root.RowDefinitions[2].ActualHeight;
            ui.TransmitHeight = Root.RowDefinitions[8].ActualHeight;
            if (_heardWindow == null)
            {
                ui.RightColumnWidth = TextRow.ColumnDefinitions[2].ActualWidth;
                ui.HeardShare = Heard.Share;
            }
            else
            {
                ui.RightColumnWidth = _rightWidth.Value;
                ui.HeardShare = _heardWindow.HeardPanel.Share;
            }
            ui.Save();
        };
    }

    /// <summary>The Heard list and the signal browser move to a window of their
    /// own; the received text takes the whole width.</summary>
    private void UndockHeard()
    {
        if (_heardWindow != null) { _heardWindow.Activate(); return; }
        if (_ui == null || Vm is not { } vm) return;
        _ui.HeardShare = Heard.Share;
        _rightWidth = new GridLength(Math.Max(200, TextRow.ColumnDefinitions[2].ActualWidth));
        Heard.IsVisible = TextSplitter.IsVisible = false;
        TextRow.ColumnDefinitions[1].Width = TextRow.ColumnDefinitions[2].Width = new GridLength(0);
        var w = _heardWindow = new HeardWindow { DataContext = vm };
        w.HeardPanel.Share = _ui.HeardShare;
        w.Closing += (_, _) => { if (_ui != null) _ui.HeardShare = w.HeardPanel.Share; };
        w.Closed += (_, _) =>
        {
            _heardWindow = null;
            if (_closing) return;           // closed with the main window: undocked next time too
            TextRow.ColumnDefinitions[1].Width = new GridLength(5);
            TextRow.ColumnDefinitions[2].Width = _rightWidth;
            Heard.IsVisible = TextSplitter.IsVisible = true;
            Heard.Share = _ui!.HeardShare;
            _ui.HeardUndocked = false;
            _ui.Save();
        };
        w.Show(this);
        _ui.HeardUndocked = true;
        _ui.Save();
    }
}
