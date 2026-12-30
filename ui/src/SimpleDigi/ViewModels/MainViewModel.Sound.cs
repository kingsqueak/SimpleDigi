using System.Collections.ObjectModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SimpleDigi.ViewModels;

/// <summary>A sound card as the audio source (docs/ENGINE-PLAN.md section 2b,
/// PROTOCOL.md "Sound card"): the two devices, and a summary of the rig control
/// and PTT configured in Settings → Rig Control.</summary>
public partial class MainViewModel
{
    public ObservableCollection<string> SoundInputs { get; } = [];
    public ObservableCollection<string> SoundOutputs { get; } = [];
    [ObservableProperty] private string? _soundInput;
    [ObservableProperty] private string? _soundOutput;
    [ObservableProperty] private string _soundRigSummary = "Rig control: None · PTT: VOX";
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

    /// <summary>The devices the engine sees, and a summary of the rig control settings.</summary>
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

        var rig = (await Get("engine.rigControl"))?.GetValue<string>() ?? "none";
        var ptt = (await Get("engine.pttMethod"))?.GetValue<string>() ?? "vox";
        var rigLabel = rig switch
        {
            "hamlib" => await FormatHamlibSummary(Get),
            "rigctld" => $"rigctld ({await GetStr(Get, "engine.rigctldHost", "127.0.0.1")}:{await GetInt(Get, "engine.rigctldPort", 4532)})",
            "flrig" => $"flrig ({await GetStr(Get, "engine.flrigHost", "127.0.0.1")}:{await GetInt(Get, "engine.flrigPort", 12345)})",
            _ => "None",
        };
        var pttLabel = ptt switch
        {
            "rigctld" => "CAT",
            "rts" => $"RTS ({await GetStr(Get, "engine.pttPort", "no port")})",
            "dtr" => $"DTR ({await GetStr(Get, "engine.pttPort", "no port")})",
            _ => "VOX",
        };
        SoundRigSummary = $"Rig control: {rigLabel} · PTT: {pttLabel}";
    }

    private static async Task<string> FormatHamlibSummary(Func<string, Task<JsonNode?>> get)
    {
        var model = await GetInt(get, "engine.rigHamlibModel", 0);
        var port = await GetStr(get, "engine.rigSerialPort", "");
        if (model <= 0) return "Hamlib (no model)";
        if (model == 1) return "Hamlib Dummy";
        return port.Length > 0 ? $"Hamlib #{model} on {Path.GetFileName(port)}" : $"Hamlib #{model}";
    }

    private static async Task<string> GetStr(Func<string, Task<JsonNode?>> get, string key, string fallback) =>
        (await get(key))?.GetValue<string>() is { Length: > 0 } s ? s : fallback;

    private static async Task<int> GetInt(Func<string, Task<JsonNode?>> get, string key, int fallback) =>
        (await get(key)) is JsonValue v && v.TryGetValue<int>(out var i) ? i : fallback;

    private static void Replace(ObservableCollection<string> into, List<string> items)
    {
        if (into.SequenceEqual(items)) return;
        into.Clear();
        foreach (var s in items) into.Add(s);
    }

    [RelayCommand]
    private async Task OpenSoundCard()
    {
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
