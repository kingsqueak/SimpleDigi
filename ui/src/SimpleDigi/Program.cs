using Avalonia;

namespace SimpleDigi;

internal static class Program
{
    /// <summary>--config FILE: the engine's settings file (its token sits beside
    /// it, and so does this UI's ui.json). For tests and for a second station:
    /// a throwaway settings file keeps a test away from the real one.
    /// --port N: the engine's port.</summary>
    public static string? EngineConfig { get; private set; } = Environment.GetEnvironmentVariable("SIMPLEDIGI_CONFIG");
    public static int? EnginePort { get; private set; }
    /// <summary>--smoke: the check a package gets after it is installed. The
    /// window opens, the engine that came with the program is started and
    /// connected to with its token, its modes and settings are read, and the
    /// program ends: exit code 0 when all of that worked, 1 when it had not
    /// within 40 seconds. Use it with --config, away from the real settings.</summary>
    public static bool Smoke { get; private set; }

    [STAThread]
    public static int Main(string[] args)
    {
        for (int i = 0; i < args.Length; i++)
        {
            if (args[i] == "--config" && i + 1 < args.Length) EngineConfig = Path.GetFullPath(args[++i]);
            else if (args[i] == "--port" && i + 1 < args.Length && int.TryParse(args[++i], out var p)) EnginePort = p;
            else if (args[i] == "--smoke") Smoke = true;
        }
        return BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
    }

    public static AppBuilder BuildAvaloniaApp() =>
        AppBuilder.Configure<App>()
            .UsePlatformDetect()
            .WithInterFont()
            .LogToTrace();
}
