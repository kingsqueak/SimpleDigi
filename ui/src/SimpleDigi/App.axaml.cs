using System.Reflection;
using System.Runtime.InteropServices;
using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Avalonia.Threading;
using SimpleDigi.ViewModels;
using SimpleDigi.Views;

namespace SimpleDigi;

public partial class App : Application
{
    private PosixSignalRegistration[] _signals = [];

    public static string Version { get; } =
        (typeof(App).Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion ?? "")
        .Split('+')[0];

    public override void Initialize()
    {
        AvaloniaXamlLoader.Load(this);
        Name = "SimpleDigi";
    }

    private static Avalonia.Controls.Window? s_about;

    /// <summary>About SimpleDigi, from the application menu: the name, the version and what it is.</summary>
    private void OnAbout(object? sender, EventArgs e)
    {
        if (s_about != null) { s_about.Activate(); return; }
        var icon = new Avalonia.Controls.Image
        {
            Width = 72, Height = 72,
            Source = new Avalonia.Media.Imaging.Bitmap(Avalonia.Platform.AssetLoader.Open(new Uri("avares://SimpleDigi/Assets/icon.png"))),
        };
        var panel = new Avalonia.Controls.StackPanel { Margin = new Thickness(28, 22), Spacing = 6, HorizontalAlignment = Avalonia.Layout.HorizontalAlignment.Center };
        Avalonia.Controls.TextBlock Line(string text, double size, bool bold = false, bool muted = false)
        {
            var t = new Avalonia.Controls.TextBlock
            {
                Text = text, FontSize = size, TextAlignment = Avalonia.Media.TextAlignment.Center,
                FontWeight = bold ? Avalonia.Media.FontWeight.SemiBold : Avalonia.Media.FontWeight.Normal,
            };
            if (muted) t.Classes.Add("muted");
            return t;
        }
        panel.Children.Add(icon);
        panel.Children.Add(Line("SimpleDigi", 18, bold: true));
        panel.Children.Add(Line("Version " + Version, 12.5));
        panel.Children.Add(Line("Digital modes for amateur radio", 12, muted: true));
        var help = new Avalonia.Controls.Button { Content = "Help", HorizontalAlignment = Avalonia.Layout.HorizontalAlignment.Center, Margin = new Thickness(0, 8, 0, 0) };
        help.Click += (_, _) => HelpWindow.Open(SimpleDigi.Help.HelpContext.Main);
        panel.Children.Add(help);
        s_about = new Avalonia.Controls.Window
        {
            Title = "About SimpleDigi", Content = panel, CanResize = false,
            SizeToContent = Avalonia.Controls.SizeToContent.WidthAndHeight,
            WindowStartupLocation = Avalonia.Controls.WindowStartupLocation.CenterScreen,
        };
        s_about.Closed += (_, _) => s_about = null;
        s_about.Show();
    }

    public override void OnFrameworkInitializationCompleted()
    {
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop)
        {
            var settings = UiSettings.Load();
            WindowMemory.Start(settings);
            var vm = new MainViewModel(settings);
            var main = new MainWindow { DataContext = vm };
            WindowMemory.Restore(main);     // before it is shown: no jump
            main.ApplyLayout(settings);
            desktop.MainWindow = main;
            // Closing the window: stop an engine this UI started (unless told to
            // leave it running), so a transmitter is never left with no UI.
            desktop.Exit += (_, _) => vm.Shutdown();
            _signals =
            [
                PosixSignalRegistration.Create(PosixSignal.SIGTERM, ctx => { ctx.Cancel = true; Dispatcher.UIThread.Post(() => desktop.Shutdown()); }),
                PosixSignalRegistration.Create(PosixSignal.SIGINT, ctx => { ctx.Cancel = true; Dispatcher.UIThread.Post(() => desktop.Shutdown()); }),
            ];
            vm.Start();
            if (Program.Smoke) _ = SmokeTest(vm, desktop);
        }
        base.OnFrameworkInitializationCompleted();
    }

    /// <summary>See <see cref="Program.Smoke"/>. The result also goes to standard
    /// output, for a log; the exit code is what a script reads.</summary>
    private static async Task SmokeTest(MainViewModel vm, IClassicDesktopStyleApplicationLifetime desktop)
    {
        var deadline = DateTime.UtcNow.AddSeconds(40);
        string state = "not connected";
        while (DateTime.UtcNow < deadline)
        {
            await Task.Delay(500);
            if (!vm.Connected) { state = "not connected: " + vm.ConnectionText; continue; }
            if (!vm.StartedEngine) { state = "connected to an engine that was already running, not to its own"; continue; }
            if (!vm.IsControl) { state = "connected without the token (monitor)"; continue; }
            if (vm.Modes.Count == 0) { state = "no mode list yet"; continue; }
            int settings = await vm.LoadSettings();
            if (settings == 0) { state = "no settings list"; continue; }
            Console.WriteLine($"smoke: ok: SimpleDigi {Version}, engine {vm.EngineVersion}, {vm.Modes.Count} modes, {settings} settings on {vm.SettingsVm.Pages.Count} pages");
            desktop.Shutdown(0);
            return;
        }
        Console.WriteLine("smoke: FAILED: " + state);
        desktop.Shutdown(1);
    }
}
