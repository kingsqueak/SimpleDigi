using System.Text.Json;
using System.Text.Json.Serialization;

namespace SimpleDigi;

/// <summary>A macro button: a label and the text it sends. No macro language
/// yet: the text is sent as it is.</summary>
public sealed class MacroDef
{
    public string Label { get; set; } = "";
    public string Text { get; set; } = "";
}

/// <summary>
/// The UI's own settings, in ui.json beside the engine's engine.json. Modem and
/// engine settings are not here: they belong to the engine and are read from it.
/// </summary>
public sealed class UiSettings
{
    /// <summary>The engine to connect to. Loopback unless the engine runs elsewhere.</summary>
    public string EngineHost { get; set; } = "127.0.0.1";
    public int EnginePort { get; set; } = SimpleDigi.Protocol.EngineConnection.DefaultPort;
    /// <summary>Start simpledigi-engine when none answers on loopback.</summary>
    public bool StartEngine { get; set; } = true;
    /// <summary>Stop the engine this UI started when the UI closes.</summary>
    public bool StopEngineOnExit { get; set; } = true;

    public string TciHost { get; set; } = "127.0.0.1";
    public int TciPort { get; set; } = 50001;
    public int TciReceiver { get; set; }
    /// <summary>Take the radio's wideband IQ (a 9 kHz window) rather than its audio.</summary>
    public bool TciIq { get; set; }
    public bool WavFast { get; set; }
    public bool WavLoop { get; set; }
    /// <summary>Decoder 0 follows the signals SigID names.</summary>
    public bool FollowSigid { get; set; }

    public double ViewLoHz { get; set; } = 0;
    public double ViewHiHz { get; set; } = 3000;
    public double WaterfallRangeDb { get; set; } = 50;

    /// <summary>The local log (ADIF). Empty: logbook.adi beside this file.</summary>
    public string LogPath { get; set; } = "";
    /// <summary>The operator's own Maidenhead locator, for the log and for distances.</summary>
    public string MyLocator { get; set; } = "";

    public List<string> RecentModes { get; set; } = ["BPSK31", "RTTY", "CW", "MFSK16", "OLIVIA 8/500", "FELDHELL"];

    public List<MacroDef> Macros { get; set; } =
    [
        new() { Label = "CQ", Text = "CQ CQ CQ de N0CALL N0CALL N0CALL pse k\n" },
        new() { Label = "Answer", Text = "\n de N0CALL N0CALL kn\n" },
        new() { Label = "Rig", Text = "\nRig here is ... running ... watts into ...\n" },
        new() { Label = "Over", Text = " btu  kn\n" },
        new() { Label = "73", Text = "\nTnx for the QSO, 73 es gud DX\n de N0CALL sk\n" },
        new() { Label = "QRZ?", Text = "QRZ? de N0CALL k\n" },
    ];

    [JsonIgnore] public string? Path { get; private set; }

    private static readonly JsonSerializerOptions Options = new() { WriteIndented = true };

    /// <summary>The engine's settings file this UI uses: --config, or the engine's default.</summary>
    public static string EngineConfig => Program.EngineConfig ?? SimpleDigi.Protocol.EnginePaths.DefaultConfig;

    public static string DefaultPath =>
        System.IO.Path.Combine(System.IO.Path.GetDirectoryName(EngineConfig)!, "ui.json");

    public static UiSettings Load(string? path = null)
    {
        path ??= DefaultPath;
        UiSettings s;
        try { s = JsonSerializer.Deserialize<UiSettings>(File.ReadAllText(path), Options) ?? new(); }
        catch (Exception e) when (e is IOException or JsonException or UnauthorizedAccessException) { s = new(); }
        s.Path = path;
        if (Program.EnginePort is { } port) s.EnginePort = port;
        return s;
    }

    public void Save()
    {
        if (Path == null) return;
        try
        {
            Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path)!);
            var tmp = Path + ".tmp";
            File.WriteAllText(tmp, JsonSerializer.Serialize(this, Options));
            File.Move(tmp, Path, overwrite: true);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
    }
}
