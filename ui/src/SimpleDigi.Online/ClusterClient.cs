using System.Net.Sockets;
using System.Text;
using System.Text.RegularExpressions;

namespace SimpleDigi.Online;

/// <summary>
/// A telnet connection to a DX cluster (DX Spider, AR-Cluster, CC Cluster, the
/// Reverse Beacon Network). It answers the login prompt with the call, a
/// password prompt with the password, refuses every telnet option, and hands
/// on each line. While it is wanted it connects again after a lost connection
/// (30 s, then longer). Events come on a worker thread.
/// </summary>
public sealed partial class ClusterClient : IAsyncDisposable
{
    public sealed record Options(string Host, int Port, string Login, string Password = "");

    /// <summary>A line from the cluster, without its line end and control characters.</summary>
    public event Action<string>? Line;
    /// <summary>What the client sent, for the panel's text (a password shows as stars).</summary>
    public event Action<string>? Sent;
    /// <summary>The state changed: a sentence for the user.</summary>
    public event Action<ClusterState, string>? State;
    /// <summary>The login was sent (and the password, when asked for).</summary>
    public event Action? LoggedIn;

    /// <summary>How long to wait before connecting again, by attempt (the last repeats).</summary>
    public TimeSpan[] RetryDelays { get; set; } = [TimeSpan.FromSeconds(30), TimeSpan.FromSeconds(60), TimeSpan.FromMinutes(2), TimeSpan.FromMinutes(5)];
    public TimeSpan ConnectTimeout { get; set; } = TimeSpan.FromSeconds(10);

    private readonly object _gate = new();
    private readonly object _writing = new();   // one line at a time on the stream
    private CancellationTokenSource? _run;
    private Task? _loop;
    private NetworkStream? _stream;

    public ClusterState Current { get; private set; } = ClusterState.Off;

    /// <summary>Connects, and keeps connecting until <see cref="Stop"/>.</summary>
    public void Start(Options o)
    {
        Stop();
        var cts = new CancellationTokenSource();
        lock (_gate) { _run = cts; _loop = Task.Run(() => Loop(o, cts.Token)); }
    }

    /// <summary>Says goodbye and closes. Nothing more is sent.</summary>
    public void Stop()
    {
        CancellationTokenSource? cts;
        NetworkStream? s;
        lock (_gate) { cts = _run; _run = null; s = _stream; }
        if (cts == null) return;
        try { if (s != null) { var bye = Encoding.ASCII.GetBytes("bye\r\n"); lock (_writing) s.Write(bye); } } catch (Exception e) when (e is IOException or ObjectDisposedException or SocketException) { }
        cts.Cancel();
        try { s?.Dispose(); } catch (IOException) { }
        SetState(ClusterState.Off, "Not connected.");
    }

    /// <summary>Sends a command (sh/dx, set/..., a spot). False when not connected.</summary>
    public bool SendLine(string text)
    {
        NetworkStream? s;
        lock (_gate) s = _stream;
        if (s == null || Current != ClusterState.Connected) return false;
        try
        {
            lock (_writing) s.Write(Encoding.Latin1.GetBytes(text + "\r\n"));
            Sent?.Invoke(text);
            return true;
        }
        catch (Exception e) when (e is IOException or ObjectDisposedException or SocketException) { return false; }
    }

    public async ValueTask DisposeAsync()
    {
        Task? loop;
        lock (_gate) loop = _loop;
        Stop();
        if (loop != null) try { await loop.WaitAsync(TimeSpan.FromSeconds(2)); } catch (Exception) { }
    }

    private void SetState(ClusterState st, string text)
    {
        Current = st;
        State?.Invoke(st, text);
    }

    private async Task Loop(Options o, CancellationToken ct)
    {
        int attempt = 0;
        while (!ct.IsCancellationRequested)
        {
            bool reached = false;
            string why;
            try
            {
                SetState(ClusterState.Connecting, $"Connecting to {o.Host}:{o.Port}…");
                using var tcp = new TcpClient();
                using (var timeout = CancellationTokenSource.CreateLinkedTokenSource(ct))
                {
                    timeout.CancelAfter(ConnectTimeout);
                    try { await tcp.ConnectAsync(o.Host, o.Port, timeout.Token); }
                    catch (OperationCanceledException) when (!ct.IsCancellationRequested)
                    { throw new IOException($"no answer in {ConnectTimeout.TotalSeconds:0} s"); }
                }
                tcp.NoDelay = true;
                var stream = tcp.GetStream();
                lock (_gate) { if (ct.IsCancellationRequested) return; _stream = stream; }
                reached = true;
                attempt = 0;
                SetState(ClusterState.Connected, $"Connected to {o.Host}:{o.Port}.");
                await Read(stream, o, ct);
                why = "the cluster closed the connection";
            }
            catch (OperationCanceledException) when (ct.IsCancellationRequested) { return; }
            catch (Exception e) when (e is IOException or SocketException or ObjectDisposedException)
            {
                if (ct.IsCancellationRequested) return;
                why = e is SocketException se ? se.Message : e.Message;
            }
            finally { lock (_gate) _stream = null; }
            if (ct.IsCancellationRequested) return;
            var wait = RetryDelays[Math.Min(attempt, RetryDelays.Length - 1)];
            attempt++;
            SetState(ClusterState.Waiting,
                (reached ? $"Lost the connection to {o.Host} ({why})." : $"Could not connect to {o.Host}:{o.Port} ({why}).")
                + $" Trying again in {Seconds(wait)}.");
            try { await Task.Delay(wait, ct); } catch (OperationCanceledException) { return; }
        }
    }

    private static string Seconds(TimeSpan t) => t.TotalSeconds < 90 ? $"{t.TotalSeconds:0} s" : $"{t.TotalMinutes:0} minutes";

    [GeneratedRegex(@"(?:login|call|callsign)\s*:\s*$", RegexOptions.IgnoreCase)]
    private static partial Regex LoginPromptRe();

    [GeneratedRegex(@"password\s*:\s*$", RegexOptions.IgnoreCase)]
    private static partial Regex PasswordPromptRe();

    private async Task Read(NetworkStream stream, Options o, CancellationToken ct)
    {
        var buf = new byte[4096];
        var telnet = new TelnetFilter();
        var pending = new StringBuilder();
        bool loginSent = false, passwordSent = false;
        // A password is asked for straight after the call. Later, a line ending
        // "password:" is somebody's text, and must not be answered.
        int linesSinceLogin = 0;
        long loginAt = 0;
        while (true)
        {
            int n = await stream.ReadAsync(buf, ct);
            if (n == 0) return;
            var (data, reply) = telnet.Feed(buf.AsSpan(0, n));
            if (reply.Length > 0) await stream.WriteAsync(reply, ct);
            foreach (char ch in Encoding.Latin1.GetString(data))
            {
                if (ch == '\n')
                {
                    var line = pending.ToString().TrimEnd();
                    pending.Clear();
                    Line?.Invoke(line);
                    Prompt(line);
                    if (loginSent) linesSinceLogin++;
                }
                else if (ch == '\t') pending.Append(' ');
                else if (ch >= ' ' && ch != '\x7f' && pending.Length < 4096) pending.Append(ch);
            }
            // A prompt has no line end: look at what is waiting too.
            if (pending.Length > 0) Prompt(pending.ToString());
        }

        void Prompt(string text)
        {
            if (!loginSent && LoginPromptRe().IsMatch(text))
            {
                loginSent = true;
                loginAt = Environment.TickCount64;
                Write(o.Login);
                if (o.Password.Length == 0) LoggedIn?.Invoke();
            }
            else if (loginSent && !passwordSent && o.Password.Length > 0 && PasswordPromptRe().IsMatch(text)
                     && linesSinceLogin <= 8 && Environment.TickCount64 - loginAt < 30_000)
            {
                passwordSent = true;
                Write(o.Password, secret: true);
                LoggedIn?.Invoke();
            }
        }

        void Write(string text, bool secret = false)
        {
            lock (_writing) stream.Write(Encoding.Latin1.GetBytes(text + "\r\n"));
            Sent?.Invoke(secret ? new string('*', text.Length) : text);
        }
    }
}

public enum ClusterState { Off, Connecting, Connected, Waiting }

/// <summary>Takes telnet's commands out of the stream and refuses each option
/// asked for (WONT to DO, DONT to WILL), as a plain line terminal does.</summary>
public sealed class TelnetFilter
{
    private const byte Iac = 255, Dont = 254, Do = 253, Wont = 252, Will = 251, Sb = 250, Se = 240;
    private int _state;   // 0 data, 1 after IAC, 2 option of DO/DONT/WILL/WONT, 3 in SB, 4 IAC in SB
    private byte _verb;

    public (byte[] Data, byte[] Reply) Feed(ReadOnlySpan<byte> input)
    {
        var data = new List<byte>(input.Length);
        var reply = new List<byte>();
        foreach (var b in input)
        {
            switch (_state)
            {
                case 0:
                    if (b == Iac) _state = 1; else data.Add(b);
                    break;
                case 1:
                    if (b == Iac) { data.Add(Iac); _state = 0; }
                    else if (b is Do or Dont or Will or Wont) { _verb = b; _state = 2; }
                    else if (b == Sb) _state = 3;
                    else _state = 0;   // NOP, GA and the like
                    break;
                case 2:
                    if (_verb == Do) reply.AddRange([Iac, Wont, b]);
                    else if (_verb == Will) reply.AddRange([Iac, Dont, b]);
                    _state = 0;
                    break;
                case 3:
                    if (b == Iac) _state = 4;
                    break;
                case 4:
                    _state = b == Se ? 0 : 3;
                    break;
            }
        }
        return (data.ToArray(), reply.ToArray());
    }
}
