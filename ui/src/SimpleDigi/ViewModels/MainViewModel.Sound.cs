using System.Collections.ObjectModel;
using System.Globalization;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SimpleDigi.ViewModels;

/// <summary>A sound card as the audio source (docs/ENGINE-PLAN.md section 2b,
/// PROTOCOL.md "Sound card"): the two devices, how the radio is keyed, and
/// rigctld for its dial. The choices live in the engine's settings
/// (engine.soundInput, engine.pttMethod, ...), so this panel reads them from
/// the engine each time it is shown and writes them back before opening.</summary>
public partial class MainViewModel
{
    /// <summary>The words of engine.pttMethod, in the order of the list in the panel.</summary>
    public static readonly string[] PttMethods = ["vox", "rigctld", "rts", "dtr"];
    public string[] PttMethodNames { get; } =
        ["VOX (the radio keys on the audio)", "rigctld (hamlib CAT)", "Serial port RTS", "Serial port DTR"];

    public ObservableCollection<string> SoundInputs { get; } = [];
    public ObservableCollection<string> SoundOutputs { get; } = [];
    [ObservableProperty] private string? _soundInput;
    [ObservableProperty] private string? _soundOutput;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(PttNeedsPort))] private int _pttMethodIndex;
    [ObservableProperty] private string _pttPort = "";
    [ObservableProperty] private bool _useRigctld;
    [ObservableProperty] private string _rigctldAddress = "127.0.0.1:4532";
    public bool PttNeedsPort => PttMethodIndex >= 2;
    private const string DefaultDevice = "(system default)";
    private bool _micCheckedForSoundCard;

    private void OnSoundCardAudioState(bool running)
    {
        if (!running)
        {
            _micCheckedForSoundCard = false;
            return;
        }
        if (!OperatingSystem.IsMacOS() || _micCheckedForSoundCard) return;
        _micCheckedForSoundCard = true;
        _ = CheckMacMicForRunningSoundCardAsync();
    }

    private async Task CheckMacMicForRunningSoundCardAsync()
    {
        var status = MacAudioPermission.GetStatus();
        if (status == MacMicStatus.Authorized) return;
        if (status == MacMicStatus.NotDetermined && await MacAudioPermission.EnsureAccessAsync())
        {
            // Reopen the sound card so the engine replaces the previously-muted CoreAudio stream.
            if (AudioSource == "soundcard")
                Ui(() => Send("audio.open", new JsonObject { ["source"] = "soundcard" }));
            return;
        }
        Ui(() => Notify("macOS blocked audio input for SimpleDigi. Allow it in System Settings → Privacy & Security → Microphone, then reopen the sound card.", error: true));
    }

    /// <summary>The devices the engine sees, and the sound card settings it has.</summary>
    [RelayCommand]
    private async Task RefreshSoundDevices()
    {
        var r = await Ask("audio.devices");
        if (r is not { Ok: true }) return;
        var ins = new List<string> { DefaultDevice };
        var outs = new List<string> { DefaultDevice };
        foreach (var d in r.Json["devices"]?.AsArray() ?? [])
        {
            if (d is not JsonObject o || o["name"]?.GetValue<string>() is not { } name) continue;
            if (o["input"]?.GetValue<bool>() == true && !ins.Contains(name)) ins.Add(name);
            if (o["output"]?.GetValue<bool>() == true && !outs.Contains(name)) outs.Add(name);
        }
        async Task<JsonNode?> Get(string key) => (await Ask("settings.get", new JsonObject { ["key"] = key }))?.Json["value"];
        var inName = (await Get("engine.soundInput"))?.GetValue<string>() ?? "";
        var outName = (await Get("engine.soundOutput"))?.GetValue<string>() ?? "";
        // A device named in the settings and not plugged in now stays visible, so it is not lost by opening the panel.
        if (inName != "" && !ins.Contains(inName)) ins.Add(inName);
        if (outName != "" && !outs.Contains(outName)) outs.Add(outName);
        Replace(SoundInputs, ins);
        Replace(SoundOutputs, outs);
        SoundInput = inName == "" ? DefaultDevice : inName;
        SoundOutput = outName == "" ? DefaultDevice : outName;
        RestoreMonitorOutput();
        var ptt = (await Get("engine.pttMethod"))?.GetValue<string>() ?? "vox";
        PttMethodIndex = Math.Max(0, Array.IndexOf(PttMethods, ptt));
        PttPort = (await Get("engine.pttPort"))?.GetValue<string>() ?? "";
        UseRigctld = (await Get("engine.rigControl"))?.GetValue<string>() == "rigctld";
        var host = (await Get("engine.rigctldHost"))?.GetValue<string>() ?? "127.0.0.1";
        var port = (await Get("engine.rigctldPort"))?.GetValue<int>() ?? 4532;
        RigctldAddress = $"{host}:{port}";
    }

    private static void Replace(ObservableCollection<string> into, List<string> items)
    {
        if (into.SequenceEqual(items)) return;
        into.Clear();
        foreach (var s in items) into.Add(s);
    }

    [RelayCommand]
    private async Task OpenSoundCard()
    {
        var method = PttMethods[Math.Clamp(PttMethodIndex, 0, PttMethods.Length - 1)];
        if (method is "rts" or "dtr" && string.IsNullOrWhiteSpace(PttPort))
        {
            Notify("PTT on a serial line needs the serial port, such as /dev/cu.usbserial-1420 or COM3", error: true);
            return;
        }
        string host = "127.0.0.1";
        int port = 4532;
        if (UseRigctld || method == "rigctld")
        {
            var a = RigctldAddress.Trim();
            var colon = a.LastIndexOf(':');
            if (colon <= 0 || !int.TryParse(a[(colon + 1)..], NumberStyles.None, CultureInfo.InvariantCulture, out port) || port is < 1 or > 65535)
            {
                Notify("rigctld address: host:port, such as 127.0.0.1:4532", error: true);
                return;
            }
            host = a[..colon];
        }
        var set = new (string Key, JsonNode Value)[]
        {
            ("engine.pttMethod", method), ("engine.pttPort", PttPort.Trim()),
            ("engine.rigControl", UseRigctld ? "rigctld" : "none"),
            ("engine.rigctldHost", host), ("engine.rigctldPort", port),
        };
        foreach (var (key, value) in set)
        {
            var r = await Ask("settings.set", new JsonObject { ["key"] = key, ["value"] = value });
            if (r is not { Ok: true })
            {
                Notify(r == null ? "Not connected to the engine" : $"{key}: {r.Message ?? r.Error}", error: true);
                return;
            }
        }
        if (OperatingSystem.IsMacOS() && !await MacAudioPermission.EnsureAccessAsync())
        {
            Notify("macOS blocked audio input for SimpleDigi. Allow it in System Settings → Privacy & Security → Microphone, then open the sound card again.", error: true);
            return;
        }
        Send("audio.open", new JsonObject
        {
            ["source"] = "soundcard",
            ["input"] = SoundInput is null or DefaultDevice ? "" : SoundInput,
            ["output"] = SoundOutput is null or DefaultDevice ? "" : SoundOutput,
        });
    }
}
