using System.Collections.Concurrent;
using System.Net.WebSockets;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace SimpleDigi.Protocol;

/// <summary>A reply to a command (PROTOCOL.md, "Commands and replies").</summary>
public sealed class Reply
{
    public required JsonObject Json { get; init; }
    public bool Ok => Json["ok"]?.GetValue<bool>() == true;
    /// <summary>The error word; one this client does not know counts as <c>failed</c>.</summary>
    public string? Error => Ok ? null : Json["error"]?.GetValue<string>() ?? "failed";
    public string? Message => Json["message"]?.GetValue<string>();

    public override string ToString() => Ok ? "ok" : $"{Error}: {Message}";
}

/// <summary>The connection closed, or a resync lost replies, before the reply came.
/// The outcome of the command is unknown; read it from the state.</summary>
public sealed class ReplyLostException(string why) : Exception(why);

/// <summary>
/// One WebSocket to simpledigi-engine, protocol version 2.
///
/// Events and binary frames are raised on the receive thread, in the order the
/// engine sent them; a UI marshals them itself. Commands may be sent from any
/// thread; each gets a string id and its reply completes the returned task.
/// </summary>
public sealed class EngineConnection : IAsyncDisposable
{
    public const string SubProtocol = "simpledigi-v2";
    public const int ProtocolVersion = 2;
    public const int DefaultPort = 52701;

    private readonly ClientWebSocket _ws = new();
    private readonly SemaphoreSlim _sendLock = new(1, 1);
    private readonly ConcurrentDictionary<string, TaskCompletionSource<Reply>> _pending = new();
    private readonly CancellationTokenSource _cts = new();
    private long _nextId;
    private Task? _receive;

    /// <summary>A JSON event (<c>hello</c> and <c>state</c> included).</summary>
    public event Action<JsonObject>? EventReceived;
    /// <summary>A binary frame this client knows (<see cref="SpectrumRow"/>,
    /// <see cref="ScopeFrame"/>, <see cref="ImageRow"/>).</summary>
    public event Action<object>? FrameReceived;
    /// <summary>The connection ended. The text says why (close status and reason,
    /// or the exception).</summary>
    public event Action<string>? Closed;

    public bool IsOpen => _ws.State == WebSocketState.Open;

    /// <summary>Opens the WebSocket. <paramref name="token"/> may be null: the
    /// connection is then a monitor. Throws on refusal (HTTP 400 for the version,
    /// 401 for a wrong token, 403 for an origin) and when nothing listens.</summary>
    public async Task ConnectAsync(Uri uri, string? token, CancellationToken ct)
    {
        _ws.Options.AddSubProtocol(SubProtocol);
        if (!string.IsNullOrEmpty(token)) _ws.Options.SetRequestHeader("Authorization", "Bearer " + token);
        _ws.Options.KeepAliveInterval = TimeSpan.FromSeconds(20);
        await _ws.ConnectAsync(uri, ct);
        if (_ws.SubProtocol != SubProtocol)
            throw new InvalidOperationException($"the engine speaks '{_ws.SubProtocol}', not {SubProtocol}");
        _receive = Task.Run(ReceiveLoop);
    }

    /// <summary>Sends a command and waits for its reply. <paramref name="fields"/>
    /// are the command's own fields; <c>cmd</c> and <c>id</c> are added here.</summary>
    public async Task<Reply> SendAsync(string cmd, JsonObject? fields = null, TimeSpan? timeout = null)
    {
        var id = "u" + Interlocked.Increment(ref _nextId);
        var o = new JsonObject { ["cmd"] = cmd, ["id"] = id };
        if (fields != null)
            foreach (var (k, v) in fields) o[k] = v?.DeepClone();
        var tcs = new TaskCompletionSource<Reply>(TaskCreationOptions.RunContinuationsAsynchronously);
        _pending[id] = tcs;
        try
        {
            var bytes = Encoding.UTF8.GetBytes(o.ToJsonString());
            await _sendLock.WaitAsync(_cts.Token);
            try { await _ws.SendAsync(bytes, WebSocketMessageType.Text, true, _cts.Token); }
            finally { _sendLock.Release(); }
        }
        catch (Exception e) when (e is WebSocketException or OperationCanceledException or ObjectDisposedException)
        {
            _pending.TryRemove(id, out _);
            throw new ReplyLostException("not connected");
        }
        using var timer = new CancellationTokenSource(timeout ?? TimeSpan.FromSeconds(15));
        await using var reg = timer.Token.Register(() =>
        {
            if (_pending.TryRemove(id, out var t)) t.TrySetException(new ReplyLostException($"no reply to {cmd}"));
        });
        return await tcs.Task;
    }

    /// <summary>Fire and forget, for commands whose effect shows as an event.
    /// A refusal is passed to <paramref name="onError"/>.</summary>
    public void Post(string cmd, JsonObject? fields = null, Action<Reply>? onError = null)
    {
        _ = Task.Run(async () =>
        {
            try
            {
                var r = await SendAsync(cmd, fields);
                if (!r.Ok) onError?.Invoke(r);
            }
            catch (ReplyLostException) { }
        });
    }

    private async Task ReceiveLoop()
    {
        var buf = new byte[1 << 16];
        var msg = new MemoryStream();
        string why = "closed";
        try
        {
            while (!_cts.IsCancellationRequested)
            {
                msg.SetLength(0);
                ValueWebSocketReceiveResult r;
                do
                {
                    r = await _ws.ReceiveAsync(buf.AsMemory(), _cts.Token);
                    if (r.MessageType == WebSocketMessageType.Close) break;
                    msg.Write(buf, 0, r.Count);
                } while (!r.EndOfMessage);
                if (r.MessageType == WebSocketMessageType.Close)
                {
                    why = $"closed by the engine ({(int?)_ws.CloseStatus} {_ws.CloseStatusDescription})";
                    break;
                }
                var data = msg.GetBuffer().AsSpan(0, (int)msg.Length);
                if (r.MessageType == WebSocketMessageType.Binary)
                {
                    if (Frames.Parse(data) is { } f) FrameReceived?.Invoke(f);
                    continue;
                }
                JsonObject? o;
                try { o = JsonNode.Parse(data) as JsonObject; }
                catch (JsonException) { continue; }
                if (o == null) continue;
                if (o["reply"] != null)
                {
                    var id = o["id"]?.ToString();
                    if (id != null && _pending.TryRemove(id, out var tcs)) tcs.TrySetResult(new Reply { Json = o });
                    continue;
                }
                if (o["event"]?.GetValue<string>() == "resync" && o["repliesLost"] != null)
                    FailPending("the engine lost replies (resync)");
                EventReceived?.Invoke(o);
            }
        }
        catch (OperationCanceledException) { why = "closed"; }
        catch (Exception e) { why = e.Message; }
        FailPending(why);
        Closed?.Invoke(why);
    }

    private void FailPending(string why)
    {
        foreach (var id in _pending.Keys.ToArray())
            if (_pending.TryRemove(id, out var t)) t.TrySetException(new ReplyLostException(why));
    }

    public async ValueTask DisposeAsync()
    {
        try
        {
            // The receive loop reads the engine's answering close frame.
            if (_ws.State == WebSocketState.Open)
            {
                using var t = new CancellationTokenSource(TimeSpan.FromSeconds(1));
                await _ws.CloseOutputAsync(WebSocketCloseStatus.NormalClosure, "bye", t.Token);
            }
            if (_receive != null) await Task.WhenAny(_receive, Task.Delay(1000));
        }
        catch (Exception) { }
        _cts.Cancel();
        if (_receive != null) try { await _receive; } catch { }
        _ws.Dispose();
    }
}
