using System.Collections.ObjectModel;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Protocol;

namespace SimpleDigi.ViewModels;

/// <summary>
/// Settings → Rig Control: Hamlib (rigctld started by the engine), an external
/// rigctld, or flrig XML-RPC, plus PTT method/port/delay and live rig status.
/// Modeled on SimpleHPSDR's SettingsViewModel.Rig.cs.
/// </summary>
public sealed partial class SettingsViewModel
{
    public const string RigKindNone = "none";
    public const string RigKindHamlib = "hamlib";
    public const string RigKindRigctld = "rigctld";
    public const string RigKindFlrig = "flrig";
    public const int RigRigctldDefaultPort = 4532;
    public const int RigFlrigDefaultPort = 12345;

    public static readonly (string Kind, string Name)[] RigControlKinds =
    [
        (RigKindNone, "None (no rig control)"),
        (RigKindHamlib, "Hamlib: any rig (rigctld, started here)"),
        (RigKindRigctld, "rigctld already running"),
        (RigKindFlrig, "flrig (XML-RPC)"),
    ];
    public string[] RigControlKindNames { get; } = RigControlKinds.Select(k => k.Name).ToArray();

    public static readonly (string Method, string Name)[] RigPttMethods =
    [
        ("vox", "VOX (the radio keys on the audio)"),
        ("rigctld", "CAT (through rig control)"),
        ("rts", "Serial port RTS"),
        ("dtr", "Serial port DTR"),
    ];
    public string[] RigPttMethodNames { get; } = RigPttMethods.Select(p => p.Name).ToArray();

    public int[] RigBaudRates { get; } = [1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200];

    private static readonly string[] RigSettingKeys =
    [
        "engine.rigControl", "engine.rigHamlibModel", "engine.rigSerialPort", "engine.rigBaud",
        "engine.rigHamlibConf", "engine.rigctldPath", "engine.rigctldHost", "engine.rigctldPort",
        "engine.flrigHost", "engine.flrigPort", "engine.pttMethod", "engine.pttPort", "engine.pttDelayMs",
    ];

    public bool RigCanEdit => _canEdit && RigLoaded;

    [ObservableProperty] [NotifyPropertyChangedFor(nameof(RigCanEdit))] private bool _rigLoaded;
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(RigIsNone), nameof(RigIsHamlib), nameof(RigIsRigctld), nameof(RigIsFlrig), nameof(ShowCatPttFallbackNote))]
    private int _rigKindIndex;
    [ObservableProperty] private int _rigHamlibModel;
    [ObservableProperty] private string? _rigHamlibModelText;
    public ObservableCollection<string> RigHamlibModelNames { get; } = [];
    [ObservableProperty] private string _rigHamlibText = "";
    [ObservableProperty] private bool _rigHamlibMissing;
    public ObservableCollection<string> RigPorts { get; } = [];
    [ObservableProperty] private string? _rigSerialPort;
    [ObservableProperty] private int _rigBaud = 115200;
    [ObservableProperty] private string _rigHamlibConf = "";
    [ObservableProperty] private string _rigctldPath = "";
    [ObservableProperty] private string _rigctldHost = "127.0.0.1";
    [ObservableProperty] private double _rigctldPort = RigRigctldDefaultPort;
    [ObservableProperty] private string _flrigHost = "127.0.0.1";
    [ObservableProperty] private double _flrigPort = RigFlrigDefaultPort;
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(PttNeedsPort), nameof(ShowCatPttFallbackNote))]
    private int _rigPttMethodIndex;
    [ObservableProperty] private string? _rigPttPort;
    [ObservableProperty] private double _rigPttDelayMs = 50;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(HasRigError))] private string _rigError = "";
    public bool HasRigError => RigError.Length > 0;

    // Live status card
    [ObservableProperty] private string _rigStateText = "Off";
    [ObservableProperty] private string _rigDetailText = "";
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(RigStateOk), nameof(RigStateWarn), nameof(RigStateOff))]
    private string _rigStateKind = "off";
    public bool RigStateOk => RigStateKind == "ok";
    public bool RigStateWarn => RigStateKind == "warn";
    public bool RigStateOff => RigStateKind == "off";
    [ObservableProperty] private bool _rigTransmittingNow;

    public string RigKind => RigControlKinds[Math.Clamp(RigKindIndex, 0, RigControlKinds.Length - 1)].Kind;
    public string RigPttMethod => RigPttMethods[Math.Clamp(RigPttMethodIndex, 0, RigPttMethods.Length - 1)].Method;
    public bool RigIsNone => RigKind == RigKindNone;
    public bool RigIsHamlib => RigKind == RigKindHamlib;
    public bool RigIsRigctld => RigKind == RigKindRigctld;
    public bool RigIsFlrig => RigKind == RigKindFlrig;
    public bool PttNeedsPort => RigPttMethod is "rts" or "dtr";
    public bool ShowCatPttFallbackNote => RigPttMethod == "rigctld" && RigKind == RigKindNone;

    private bool _rigPopulating;
    private bool _hamlibLoaded;
    private bool _portsLoaded;
    private List<(int Id, string Mfg, string Model)> _hamlibModels = [];

    // Cached runtime state from MainViewModel
    private string _rtAudioSource = "none";
    private string _rtAudioState = "closed";
    private bool _rtConnected;
    private string _rtProtocol = "";
    private string _rtState = "off";
    private string _rtDevice = "";
    private double _rtFreqHz;
    private string _rtMode = "";
    private bool _rtTx;
    private string _rtWarning = "";

    private void LoadRigFromSettings(SettingsList? list)
    {
        if (list == null)
        {
            RigLoaded = false;
            RefreshRigStatusDisplay();
            return;
        }
        _rigPopulating = true;
        try
        {
            string Str(string key, string fallback = "") =>
                _byKey.TryGetValue(key, out var it) && it.Value is JsonValue v && v.TryGetValue<string>(out var s) ? s : fallback;
            int Int(string key, int fallback) =>
                _byKey.TryGetValue(key, out var it) && SettingsList.AsDouble(it.Value) is { } d ? (int)Math.Round(d) : fallback;

            var kind = Str("engine.rigControl", RigKindNone);
            RigKindIndex = Math.Max(0, Array.FindIndex(RigControlKinds, k => string.Equals(k.Kind, kind, StringComparison.OrdinalIgnoreCase)));
            RigHamlibModel = Math.Max(0, Int("engine.rigHamlibModel", 0));
            RigHamlibModelText = HamlibModelName(RigHamlibModel);

            var ser = Str("engine.rigSerialPort");
            if (ser.Length > 0 && !RigPorts.Contains(ser)) RigPorts.Add(ser);
            RigSerialPort = ser.Length > 0 ? ser : null;

            var baud = Int("engine.rigBaud", 115200);
            RigBaud = RigBaudRates.Contains(baud) ? baud : 115200;
            RigHamlibConf = Str("engine.rigHamlibConf");
            RigctldPath = Str("engine.rigctldPath");

            RigctldHost = Str("engine.rigctldHost", "127.0.0.1");
            RigctldPort = Math.Clamp(Int("engine.rigctldPort", RigRigctldDefaultPort), 1, 65535);
            FlrigHost = Str("engine.flrigHost", "127.0.0.1");
            FlrigPort = Math.Clamp(Int("engine.flrigPort", RigFlrigDefaultPort), 1, 65535);

            var ptt = Str("engine.pttMethod", "vox");
            RigPttMethodIndex = Math.Max(0, Array.FindIndex(RigPttMethods, p => string.Equals(p.Method, ptt, StringComparison.OrdinalIgnoreCase)));
            var pport = Str("engine.pttPort");
            if (pport.Length > 0 && !RigPorts.Contains(pport)) RigPorts.Add(pport);
            RigPttPort = pport.Length > 0 ? pport : null;
            RigPttDelayMs = Math.Clamp(Int("engine.pttDelayMs", 50), 0, 1000);
            RigError = "";
            RigLoaded = true;
        }
        finally { _rigPopulating = false; }
        UpdateRigModifiedCount();
        RefreshRigStatusDisplay();
        if (SelectedPage?.Id == RigPage) OnRigPageShown();
    }

    private void UpdateRigModifiedCount()
    {
        if (_rigPageVm == null) return;
        int n = 0;
        foreach (var k in RigSettingKeys)
            if (_byKey.TryGetValue(k, out var it) && it.IsModified) n++;
        _rigPageVm.Modified = n;
    }

    private void OnRigPageShown()
    {
        if (!RigLoaded) return;
        if (!_portsLoaded && _getRigPorts != null) _ = RefreshRigPortsAsync();
        if (!_hamlibLoaded && _getHamlib != null) _ = LoadHamlibAsync(refresh: false);
        RefreshRigStatusDisplay();
    }

    private void OnRigSettingEvent(string key, JsonNode? value)
    {
        if (!RigLoaded || !RigSettingKeys.Contains(key)) return;
        _rigPopulating = true;
        try
        {
            switch (key)
            {
                case "engine.rigControl":
                    var kind = value?.GetValue<string>() ?? RigKindNone;
                    RigKindIndex = Math.Max(0, Array.FindIndex(RigControlKinds, k => string.Equals(k.Kind, kind, StringComparison.OrdinalIgnoreCase)));
                    break;
                case "engine.rigHamlibModel":
                    RigHamlibModel = Math.Max(0, (int)Math.Round(SettingsList.AsDouble(value) ?? 0));
                    RigHamlibModelText = HamlibModelName(RigHamlibModel);
                    break;
                case "engine.rigSerialPort":
                    var sp = value?.GetValue<string>() ?? "";
                    if (sp.Length > 0 && !RigPorts.Contains(sp)) RigPorts.Add(sp);
                    RigSerialPort = sp.Length > 0 ? sp : null;
                    break;
                case "engine.rigBaud":
                    var b = (int)Math.Round(SettingsList.AsDouble(value) ?? 115200);
                    if (RigBaudRates.Contains(b)) RigBaud = b;
                    break;
                case "engine.rigHamlibConf": RigHamlibConf = value?.GetValue<string>() ?? ""; break;
                case "engine.rigctldPath": RigctldPath = value?.GetValue<string>() ?? ""; break;
                case "engine.rigctldHost": RigctldHost = value?.GetValue<string>() ?? "127.0.0.1"; break;
                case "engine.rigctldPort": RigctldPort = Math.Clamp(SettingsList.AsDouble(value) ?? RigRigctldDefaultPort, 1, 65535); break;
                case "engine.flrigHost": FlrigHost = value?.GetValue<string>() ?? "127.0.0.1"; break;
                case "engine.flrigPort": FlrigPort = Math.Clamp(SettingsList.AsDouble(value) ?? RigFlrigDefaultPort, 1, 65535); break;
                case "engine.pttMethod":
                    var pm = value?.GetValue<string>() ?? "vox";
                    RigPttMethodIndex = Math.Max(0, Array.FindIndex(RigPttMethods, p => string.Equals(p.Method, pm, StringComparison.OrdinalIgnoreCase)));
                    break;
                case "engine.pttPort":
                    var pp = value?.GetValue<string>() ?? "";
                    if (pp.Length > 0 && !RigPorts.Contains(pp)) RigPorts.Add(pp);
                    RigPttPort = pp.Length > 0 ? pp : null;
                    break;
                case "engine.pttDelayMs": RigPttDelayMs = Math.Clamp(SettingsList.AsDouble(value) ?? 50, 0, 1000); break;
            }
        }
        finally { _rigPopulating = false; }
        UpdateRigModifiedCount();
        RefreshRigStatusDisplay();
    }

    // ---- live change handlers ----

    partial void OnRigKindIndexChanged(int value)
    {
        if (!_rigPopulating && RigCanEdit)
        {
            _ = SetRigSettingAsync("engine.rigControl", JsonValue.Create(RigKind));
            if (RigKind == RigKindHamlib && !_hamlibLoaded && _getHamlib != null) _ = LoadHamlibAsync(refresh: false);
            RefreshRigStatusDisplay();
        }
    }

    partial void OnRigSerialPortChanged(string? value)
    {
        if (!_rigPopulating && RigCanEdit) _ = SetRigSettingAsync("engine.rigSerialPort", JsonValue.Create((value ?? "").Trim()));
    }

    partial void OnRigBaudChanged(int value)
    {
        if (!_rigPopulating && RigCanEdit) _ = SetRigSettingAsync("engine.rigBaud", JsonValue.Create(value));
    }

    partial void OnRigctldPortChanged(double value)
    {
        if (!_rigPopulating && RigCanEdit && double.IsFinite(value))
            _ = SetRigSettingAsync("engine.rigctldPort", JsonValue.Create((int)Math.Clamp(Math.Round(value), 1, 65535)));
    }

    partial void OnFlrigPortChanged(double value)
    {
        if (!_rigPopulating && RigCanEdit && double.IsFinite(value))
            _ = SetRigSettingAsync("engine.flrigPort", JsonValue.Create((int)Math.Clamp(Math.Round(value), 1, 65535)));
    }

    partial void OnRigPttMethodIndexChanged(int value)
    {
        if (!_rigPopulating && RigCanEdit)
        {
            _ = SetRigSettingAsync("engine.pttMethod", JsonValue.Create(RigPttMethod));
            RefreshRigStatusDisplay();
        }
    }

    partial void OnRigPttPortChanged(string? value)
    {
        if (!_rigPopulating && RigCanEdit) _ = SetRigSettingAsync("engine.pttPort", JsonValue.Create((value ?? "").Trim()));
    }

    partial void OnRigPttDelayMsChanged(double value)
    {
        if (!_rigPopulating && RigCanEdit && double.IsFinite(value))
            _ = SetRigSettingAsync("engine.pttDelayMs", JsonValue.Create((int)Math.Clamp(Math.Round(value), 0, 1000)));
    }

    partial void OnRigHamlibModelTextChanged(string? value)
    {
        if (_rigPopulating || !RigCanEdit) return;
        if (ParseHamlibModelId(value) is { } id && id != RigHamlibModel)
        {
            RigHamlibModel = id;
            _ = SetRigSettingAsync("engine.rigHamlibModel", JsonValue.Create(id));
        }
    }

    /// <summary>Extracts a Hamlib model number from a picker entry like "Kenwood TS-590SG (2037)"
    /// or from a bare positive integer when <paramref name="allowBare"/> is true.</summary>
    public static int? ParseHamlibModelId(string? text, bool allowBare = false)
    {
        if (string.IsNullOrWhiteSpace(text)) return null;
        var m = Regex.Match(text, @"\((\d+)\)\s*$");
        if (m.Success && int.TryParse(m.Groups[1].Value, out int id) && id > 0) return id;
        if (allowBare && int.TryParse(text.Trim(), out int bare) && bare >= 0) return bare;
        return null;
    }

    /// <summary>Commits Rig Control text fields (host, options, rigctld path, or bare model number).</summary>
    [RelayCommand]
    public async Task CommitRigTextAsync()
    {
        if (!RigCanEdit) return;
        RigError = "";
        string Current(string key) =>
            _byKey.TryGetValue(key, out var it) && it.Value is JsonValue v && v.TryGetValue<string>(out var s) ? s : "";
        async Task SendIfChanged(string key, string val)
        {
            if (val != Current(key)) await SetRigSettingAsync(key, JsonValue.Create(val));
        }
        await SendIfChanged("engine.rigHamlibConf", (RigHamlibConf ?? "").Trim());
        await SendIfChanged("engine.rigctldPath", (RigctldPath ?? "").Trim());
        await SendIfChanged("engine.rigctldHost", (RigctldHost ?? "").Trim());
        await SendIfChanged("engine.flrigHost", (FlrigHost ?? "").Trim());
        if (string.IsNullOrWhiteSpace(RigHamlibModelText))
        {
            if (RigHamlibModel != 0)
            {
                RigHamlibModel = 0;
                await SetRigSettingAsync("engine.rigHamlibModel", JsonValue.Create(0));
            }
        }
        else if (ParseHamlibModelId(RigHamlibModelText, allowBare: true) is { } id && id != RigHamlibModel)
        {
            RigHamlibModel = id;
            await SetRigSettingAsync("engine.rigHamlibModel", JsonValue.Create(id));
        }
    }

    private async Task SetRigSettingAsync(string key, JsonNode value)
    {
        var err = await _setEngine(key, value);
        if (err != null) RigError = err;
        else if (RigError.StartsWith(key, StringComparison.Ordinal) || RigError.Length > 0) RigError = "";
    }

    // ---- ports & Hamlib info ----

    private string? HamlibModelName(int id)
    {
        if (id <= 0) return null;
        var m = _hamlibModels.FirstOrDefault(x => x.Id == id);
        return m.Id > 0 ? $"{m.Mfg} {m.Model} ({m.Id})" : $"Hamlib rig number ({id})";
    }

    private async Task LoadHamlibAsync(bool refresh)
    {
        if (_getHamlib == null) return;
        try
        {
            var info = await _getHamlib(refresh);
            _hamlibLoaded = true;
            if (info == null)
            {
                RigHamlibMissing = true;
                RigHamlibText = "This engine does not report Hamlib models.";
                return;
            }
            bool found = info["found"]?.GetValue<bool>() ?? false;
            _hamlibModels = (info["models"] as JsonArray ?? [])
                .OfType<JsonObject>()
                .Select(o => (
                    o["id"]?.GetValue<int>() ?? 0,
                    o["mfg"]?.GetValue<string>() ?? "",
                    o["model"]?.GetValue<string>() ?? ""))
                .Where(m => m.Item1 > 0)
                .ToList();
            bool was = _rigPopulating;
            _rigPopulating = true;
            try
            {
                RigHamlibModelNames.Clear();
                foreach (var (id, mfg, model) in _hamlibModels)
                    RigHamlibModelNames.Add($"{mfg} {model} ({id})");
                RigHamlibModelText = HamlibModelName(RigHamlibModel);
            }
            finally { _rigPopulating = was; }
            RigHamlibMissing = !found;
            var ver = info["version"]?.GetValue<string>() ?? "";
            var path = info["path"]?.GetValue<string>() ?? "";
            var msg = info["message"]?.GetValue<string>() ?? "rigctld was not found.";
            RigHamlibText = found ? $"{ver} · {path} · {_hamlibModels.Count} rig models" : msg;
        }
        catch (Exception ex)
        {
            RigHamlibMissing = true;
            RigHamlibText = $"Could not query Hamlib: {ex.Message}";
        }
    }

    [RelayCommand]
    private async Task RefreshHamlibAsync()
    {
        if (!RigLoaded) return;
        await CommitRigTextAsync();
        await LoadHamlibAsync(refresh: true);
    }

    [RelayCommand]
    private async Task RefreshRigPortsAsync()
    {
        if (_getRigPorts == null) return;
        try
        {
            var ports = await _getRigPorts();
            _portsLoaded = true;
            var want = ports.ToList();
            if (RigSerialPort is { Length: > 0 } ser && !want.Contains(ser)) want.Add(ser);
            if (RigPttPort is { Length: > 0 } ptt && !want.Contains(ptt)) want.Add(ptt);
            if (want.SequenceEqual(RigPorts)) return;
            bool was = _rigPopulating;
            _rigPopulating = true;
            try
            {
                var keepSer = RigSerialPort;
                var keepPtt = RigPttPort;
                RigPorts.Clear();
                foreach (var p in want) RigPorts.Add(p);
                RigSerialPort = keepSer;
                RigPttPort = keepPtt;
            }
            finally { _rigPopulating = was; }
        }
        catch (Exception ex) { RigError = $"Could not list serial ports: {ex.Message}"; }
    }

    [RelayCommand]
    private async Task ReconnectRigAsync()
    {
        if (!RigCanEdit || _reconnectRig == null) return;
        await CommitRigTextAsync();
        var err = await _reconnectRig();
        RigError = err ?? "";
    }

    // ---- live status card ----

    public void UpdateRigRuntime(string audioSource, string audioState, bool connected, string protocol,
        string state, string device, double freqHz, string mode, bool transmitting, string warning)
    {
        _rtAudioSource = audioSource;
        _rtAudioState = audioState;
        _rtConnected = connected;
        _rtProtocol = protocol;
        _rtState = state;
        _rtDevice = device;
        _rtFreqHz = freqHz;
        _rtMode = mode;
        _rtTx = transmitting;
        _rtWarning = warning;
        RefreshRigStatusDisplay();
    }

    private void RefreshRigStatusDisplay()
    {
        RigTransmittingNow = _rtTx;
        if (_rtAudioSource == "tci")
        {
            RigStateKind = _rtConnected ? "ok" : "warn";
            RigStateText = _rtConnected ? "Connected over TCI" : "Waiting for TCI radio";
            var parts = new List<string>();
            if (_rtConnected)
            {
                if (_rtDevice.Length > 0) parts.Add(_rtDevice);
                if (_rtFreqHz > 0) parts.Add($"{_rtFreqHz / 1e6:0.000000} MHz");
                if (_rtMode.Length > 0) parts.Add(_rtMode);
            }
            if (_rtWarning.Length > 0) parts.Add(_rtWarning);
            RigDetailText = string.Join(" · ", parts);
            return;
        }
        if (RigKind == RigKindNone && RigPttMethod != "rigctld")
        {
            RigStateKind = "off";
            RigStateText = "Off. Choose Hamlib, rigctld or flrig above to read and set your radio's frequency and mode.";
            RigDetailText = "";
            return;
        }
        if (_rtAudioSource != "soundcard" || _rtAudioState != "running")
        {
            RigStateKind = "off";
            RigStateText = "Set up. The link starts when a sound card is opened.";
            RigDetailText = "";
            return;
        }
        (RigStateKind, RigStateText) = _rtConnected
            ? ("ok", _rtTx ? "Connected · transmitting" : "Connected")
            : _rtState switch
            {
                "opening" => ("warn", _rtProtocol == RigKindHamlib ? "Starting rigctld…" : "Connecting…"),
                "notAnswering" => ("warn", "Not answering"),
                "error" => ("warn", "Error"),
                "off" => ("off", "Off"),
                _ => ("warn", "Disconnected"),
            };
        var details = new List<string>();
        if (_rtConnected)
        {
            if (_rtDevice.Length > 0) details.Add(_rtDevice);
            if (_rtFreqHz > 0) details.Add($"{_rtFreqHz / 1e6:0.000000} MHz");
            if (_rtMode.Length > 0) details.Add(_rtMode);
        }
        if (_rtWarning.Length > 0) details.Add(_rtWarning);
        RigDetailText = string.Join(" · ", details);
    }
}
