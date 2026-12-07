using System.Diagnostics;
using System.Runtime.InteropServices;

namespace SimpleDigi.Protocol;

/// <summary>Where the engine keeps its settings and token, as engine/settings.cxx
/// and engine/auth.cxx place them.</summary>
public static class EnginePaths
{
    public static string DefaultConfig
    {
        get
        {
            if (OperatingSystem.IsWindows())
                return Path.Combine(Environment.GetEnvironmentVariable("APPDATA") ?? ".", "SimpleDigi", "engine.json");
            var home = Environment.GetEnvironmentVariable("HOME") ?? ".";
            if (OperatingSystem.IsMacOS())
                return Path.Combine(home, "Library", "Application Support", "SimpleDigi", "engine.json");
            var xdg = Environment.GetEnvironmentVariable("XDG_CONFIG_HOME");
            return Path.Combine(string.IsNullOrEmpty(xdg) ? Path.Combine(home, ".config") : xdg, "simpledigi", "engine.json");
        }
    }

    /// <summary>The token file beside a settings file: engine.json -> engine.token.</summary>
    public static string TokenFor(string config) =>
        config.EndsWith(".json", StringComparison.Ordinal) ? config[..^5] + ".token" : config + ".token";

    /// <summary>The token of a running engine, read from its file; null if there is none.</summary>
    public static string? ReadToken(string tokenFile)
    {
        try
        {
            var t = File.ReadAllText(tokenFile).Trim();
            return t.Length == 64 ? t : null;
        }
        catch (IOException) { return null; }
        catch (UnauthorizedAccessException) { return null; }
    }

    /// <summary>Find simpledigi-engine: $SIMPLEDIGI_ENGINE, beside the app, in a
    /// macOS bundle's Resources, or (development) build/engine above us.</summary>
    public static string? FindEngine()
    {
        var exe = OperatingSystem.IsWindows() ? "simpledigi-engine.exe" : "simpledigi-engine";
        var env = Environment.GetEnvironmentVariable("SIMPLEDIGI_ENGINE");
        if (!string.IsNullOrEmpty(env))
            return File.Exists(env) ? Path.GetFullPath(env) : File.Exists(Path.Combine(env, exe)) ? Path.Combine(env, exe) : null;

        var baseDir = AppContext.BaseDirectory;
        foreach (var c in new[]
                 {
                     Path.Combine(baseDir, exe),
                     Path.Combine(baseDir, "engine", exe),
                     Path.Combine(baseDir, "..", "Resources", "engine", exe),
                 })
            if (File.Exists(c)) return Path.GetFullPath(c);

#if DEBUG
        // Development: ui/src/SimpleDigi/bin/... up to the repository, then build/engine.
        // Not in a release: any folder above the program would do.
        for (var dir = new DirectoryInfo(baseDir); dir is not null; dir = dir.Parent)
        {
            var dev = Path.Combine(dir.FullName, "build", "engine", exe);
            if (File.Exists(dev)) return dev;
        }
#endif
        return null;
    }
}

/// <summary>
/// simpledigi-engine run as a child process. The engine prints two lines when
/// it is ready: "... listening on ws://HOST:PORT" and "... token file: PATH".
/// </summary>
public sealed class EngineProcess : IDisposable
{
    private Process? _p;
    private readonly TaskCompletionSource<Uri> _listening = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private readonly TaskCompletionSource<string> _tokenFile = new(TaskCreationOptions.RunContinuationsAsynchronously);
    private StreamWriter? _log;

    public string Executable { get; }
    public string? LogPath { get; }
    public Uri? Uri { get; private set; }
    public string? TokenFile { get; private set; }
    public bool HasExited => _p is null || _p.HasExited;
    public int? ExitCode => _p is { HasExited: true } p ? p.ExitCode : null;

    /// <summary>The process ended. Raised on a thread-pool thread.</summary>
    public event Action<int>? Exited;

    public EngineProcess(string executable, string? logPath = null)
    {
        Executable = executable;
        LogPath = logPath;
    }

    /// <summary>How long a start waits for the engine to listen.</summary>
    public TimeSpan StartTimeout { get; set; } = TimeSpan.FromSeconds(15);

    /// <summary>Starts the engine and waits until it listens; a start that fails or
    /// is cancelled leaves no process behind. <paramref name="args"/>
    /// are passed as they are (--config, --port, --token-file).</summary>
    public async Task StartAsync(IEnumerable<string> args, CancellationToken ct, IDictionary<string, string>? env = null)
    {
        var psi = new ProcessStartInfo(Executable)
        {
            UseShellExecute = false,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            RedirectStandardInput = false,
            // The engine writes UTF-8 (the token file's path may hold any letter);
            // Windows would otherwise read it in the console's code page.
            StandardOutputEncoding = System.Text.Encoding.UTF8,
            StandardErrorEncoding = System.Text.Encoding.UTF8,
            CreateNoWindow = true,
            WorkingDirectory = Path.GetDirectoryName(Executable)!,
        };
        foreach (var a in args) psi.ArgumentList.Add(a);
        if (env != null) foreach (var (k, v) in env) psi.Environment[k] = v;

        if (LogPath != null)
        {
            Directory.CreateDirectory(Path.GetDirectoryName(LogPath)!);
            _log = new StreamWriter(LogPath, append: false) { AutoFlush = true };
        }
        _p = new Process { StartInfo = psi, EnableRaisingEvents = true };
        _p.OutputDataReceived += (_, e) => OnLine(e.Data);
        _p.ErrorDataReceived += (_, e) => Log(e.Data);
        _p.Exited += (_, _) =>
        {
            int code = -1;
            try { code = _p.ExitCode; } catch (InvalidOperationException) { }
            _listening.TrySetException(new InvalidOperationException($"the engine exited with code {code}" +
                (LogPath != null ? $"; see {LogPath}" : "")));
            Exited?.Invoke(code);
        };
        _p.Start();
        _p.BeginOutputReadLine();
        _p.BeginErrorReadLine();

        try
        {
            using var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct);
            timeout.CancelAfter(StartTimeout);
            await using (timeout.Token.Register(() => _listening.TrySetCanceled()))
            {
                Uri = await _listening.Task;
                // The token line follows the listening line at once.
                TokenFile = await _tokenFile.Task.WaitAsync(TimeSpan.FromSeconds(5), ct);
            }
        }
        catch (Exception e)
        {
            await StopAsync(TimeSpan.Zero);
            if (e is OperationCanceledException && !ct.IsCancellationRequested)
                throw new TimeoutException($"the engine did not start in {StartTimeout.TotalSeconds:0} s" +
                    (LogPath != null ? $"; see {LogPath}" : ""));
            throw;
        }
    }

    private void OnLine(string? line)
    {
        Log(line);
        if (line == null) return;
        const string listen = " listening on ";
        const string token = " token file: ";
        int i;
        if ((i = line.IndexOf(listen, StringComparison.Ordinal)) >= 0 &&
            Uri.TryCreate(line[(i + listen.Length)..].Trim(), UriKind.Absolute, out var u))
            _listening.TrySetResult(u);
        else if ((i = line.IndexOf(token, StringComparison.Ordinal)) >= 0)
            _tokenFile.TrySetResult(line[(i + token.Length)..].Trim());
    }

    private void Log(string? line)
    {
        if (line == null) return;
        lock (this) _log?.WriteLine(line);
    }

    /// <summary>Waits for the process to end by itself (after <c>engine.quit</c>),
    /// then kills it. SIGTERM first where there is one: the engine unkeys and
    /// saves its settings on it.</summary>
    public async Task StopAsync(TimeSpan grace)
    {
        if (_p is null || _p.HasExited) return;
        using var t = new CancellationTokenSource(grace);
        try { await _p.WaitForExitAsync(t.Token); return; }
        catch (OperationCanceledException) { }
        if (!OperatingSystem.IsWindows())
        {
            try { _ = Kill(_p.Id, 15); } catch { }
            using var t2 = new CancellationTokenSource(TimeSpan.FromSeconds(2));
            try { await _p.WaitForExitAsync(t2.Token); return; }
            catch (OperationCanceledException) { }
        }
        try { _p.Kill(); } catch (InvalidOperationException) { }
    }

    [DllImport("libc", EntryPoint = "kill", SetLastError = true)]
    private static extern int Kill(int pid, int sig);

    public void Dispose()
    {
        // Asked to end first where that can be done: a killed engine cannot unkey.
        try
        {
            if (_p is { HasExited: false })
            {
                if (!OperatingSystem.IsWindows() && Kill(_p.Id, 15) == 0) _p.WaitForExit(3000);
                if (!_p.HasExited) _p.Kill();
            }
        }
        catch (InvalidOperationException) { }
        _p?.Dispose();
        lock (this) { _log?.Dispose(); _log = null; }
    }
}
