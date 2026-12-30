using System.Text.Json.Nodes;
using Avalonia.Threading;
using SimpleDigi.Protocol;

namespace SimpleDigi.ViewModels;

/// <summary>The settings window's link to the engine.</summary>
public sealed partial class MainViewModel
{
    private SettingsViewModel? _settingsVm;
    private DispatcherTimer? _saveTimer;

    /// <summary>The settings window's state: made at first use, loaded again
    /// each time the window opens and after each reconnect while it is open.</summary>
    public SettingsViewModel SettingsVm => _settingsVm ??= new SettingsViewModel(
        _settings, SetSetting, ImportFldigi, GetRigPorts, GetHamlibInfo, ReconnectRig);

    /// <summary>Set while the settings window is open, so a reconnect reloads it.</summary>
    public bool SettingsOpen { get; set; }

    /// <summary>Reads <c>settings.list</c> into the settings window. Returns the
    /// number of engine settings shown (0 when there is no engine).</summary>
    public async Task<int> LoadSettings(string? wantPage = null)
    {
        var vm = SettingsVm;
        PushRigRuntime();
        var reply = await Ask("settings.list");
        if (reply is not { Ok: true })
        {
            vm.Load(null, false, reply == null ? "Not connected to the engine: its settings are not shown."
                : $"The engine did not list its settings: {reply.Message ?? reply.Error}");
            if (wantPage != null) vm.Want(wantPage);
            return 0;
        }
        var list = SettingsList.Parse(reply.Json);
        vm.Load(list, IsControl, IsControl ? "" : "Monitor only: the engine's settings can be read here, not changed.");
        if (wantPage != null)
        {
            vm.Want(wantPage);
        }
        else
        {
            // Open on the running modem's page when it has one.
            var mode = ModeName.ToLowerInvariant();
            vm.Want(list.Pages.Select(p => p.Id).Where(id => id is not ("engine" or SettingsList.General) && mode.Contains(id))
                .OrderByDescending(id => id.Length).FirstOrDefault());
        }
        return list.Settings.Count(s => s.Group != SettingsList.Unused);
    }

    private async Task<IReadOnlyList<string>> GetRigPorts()
    {
        var r = await Ask("rig.ports");
        if (r is not { Ok: true }) return [];
        return (r.Json["ports"] as JsonArray ?? [])
            .Select(n => n?.GetValue<string>() ?? "")
            .Where(s => s.Length > 0)
            .ToList();
    }

    private async Task<JsonObject?> GetHamlibInfo(bool refresh)
    {
        var r = await Ask("rig.hamlib", new JsonObject { ["refresh"] = refresh });
        return r is { Ok: true } ? r.Json : null;
    }

    private async Task<string?> ReconnectRig()
    {
        var r = await Ask("rig.reconnect");
        if (r == null) return "Not connected to the engine";
        return r.Ok ? null : r.Message ?? r.Error;
    }

    /// <summary><c>settings.set</c>; the refusal's text, or null. The settings
    /// file is written a moment after the last change, not only when the engine stops.</summary>
    private async Task<string?> SetSetting(string key, JsonNode value)
    {
        var r = await Ask("settings.set", new JsonObject { ["key"] = key, ["value"] = value });
        if (r == null) return "Not connected to the engine";
        if (!r.Ok) return r.Message ?? r.Error;
        _saveTimer ??= new DispatcherTimer(TimeSpan.FromSeconds(1.5), DispatcherPriority.Background, (_, _) =>
        {
            _saveTimer!.Stop();
            Send("settings.save");
        });
        _saveTimer.Stop();
        _saveTimer.Start();
        return null;
    }

    /// <summary><c>settings.import</c> from the usual places (the engine saves
    /// what it brings over): the reply, or the refusal's text.</summary>
    private async Task<(JsonObject? Reply, string? Error)> ImportFldigi(bool apply, IReadOnlyList<string>? keys)
    {
        var f = new JsonObject { ["apply"] = apply };
        if (keys != null) f["keys"] = new JsonArray(keys.Select(k => (JsonNode?)JsonValue.Create(k)).ToArray());
        var r = await Ask("settings.import", f);
        if (r == null) return (null, "Not connected to the engine");
        return r.Ok ? (r.Json, null) : (null, r.Message ?? r.Error);
    }

    partial void OnConnectedChanged(bool value)
    {
        if (!SettingsOpen) return;
        if (!value) SettingsVm.Load(null, false, "The connection to the engine was lost: its settings are not shown.");
    }
}
