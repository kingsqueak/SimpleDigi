using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>A test against the real engine. Reported as skipped when no engine
/// is built (or SIMPLEDIGI_ENGINE=none). When SIMPLEDIGI_ENGINE names an engine
/// that is not there, the test runs and fails.</summary>
public class EngineFactAttribute : FactAttribute
{
    public EngineFactAttribute()
    {
        var env = Environment.GetEnvironmentVariable("SIMPLEDIGI_ENGINE");
        if (env == "none") Skip = "SIMPLEDIGI_ENGINE=none";
        else if (string.IsNullOrEmpty(env) && EnginePaths.FindEngine() == null) Skip = "simpledigi-engine not built";
    }
}

/// <summary>A test that keys real radios. It needs a go-ahead file, made for
/// this one run: SIMPLEDIGI_ONAIR is its path, it is less than ten minutes old,
/// and the test deletes it before it transmits. A variable left set in a shell
/// therefore keys nothing the next time.</summary>
public sealed class OnAirFactAttribute : FactAttribute
{
    public static string? GoFile =>
        Environment.GetEnvironmentVariable("SIMPLEDIGI_ONAIR") is { Length: > 0 } p && File.Exists(p)
        && DateTime.UtcNow - File.GetLastWriteTimeUtc(p) < TimeSpan.FromMinutes(10) ? p : null;

    public OnAirFactAttribute()
    {
        if (GoFile == null) Skip = "transmits: needs a fresh go-ahead file named by SIMPLEDIGI_ONAIR";
    }
}

/// <summary>A test of the user's own TCIdigi macro file, where there is one.</summary>
public sealed class TciDigiFileFactAttribute : FactAttribute
{
    public TciDigiFileFactAttribute()
    {
        if (!File.Exists(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), ".tcidigi", "macros", "macros.mdf")))
            Skip = "no ~/.tcidigi/macros/macros.mdf";
    }
}
