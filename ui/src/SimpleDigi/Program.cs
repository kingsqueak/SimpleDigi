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

    [STAThread]
    public static void Main(string[] args)
    {
        for (int i = 0; i < args.Length; i++)
        {
            if (args[i] == "--config" && i + 1 < args.Length) EngineConfig = Path.GetFullPath(args[++i]);
            else if (args[i] == "--port" && i + 1 < args.Length && int.TryParse(args[++i], out var p)) EnginePort = p;
        }
        BuildAvaloniaApp().StartWithClassicDesktopLifetime(args);
    }

    public static AppBuilder BuildAvaloniaApp() =>
        AppBuilder.Configure<App>()
            .UsePlatformDetect()
            .WithInterFont()
            .LogToTrace();
}
