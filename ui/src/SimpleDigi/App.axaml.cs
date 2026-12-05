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
