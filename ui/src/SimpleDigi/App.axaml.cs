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
            var vm = new MainViewModel(UiSettings.Load());
            desktop.MainWindow = new MainWindow { DataContext = vm };
            // Closing the window: stop an engine this UI started (unless told to
            // leave it running), so a transmitter is never left with no UI.
            desktop.Exit += (_, _) => vm.Shutdown();
            _signals =
            [
                PosixSignalRegistration.Create(PosixSignal.SIGTERM, ctx => { ctx.Cancel = true; Dispatcher.UIThread.Post(() => desktop.Shutdown()); }),
                PosixSignalRegistration.Create(PosixSignal.SIGINT, ctx => { ctx.Cancel = true; Dispatcher.UIThread.Post(() => desktop.Shutdown()); }),
            ];
            vm.Start();
        }
        base.OnFrameworkInitializationCompleted();
    }
}
