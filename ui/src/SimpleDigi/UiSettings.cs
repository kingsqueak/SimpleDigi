using System.Text.Json;
using System.Text.Json.Serialization;

namespace SimpleDigi;

/// <summary>Where a window was and how big, kept in ui.json.</summary>
public sealed class WindowPlace
{
    public int X { get; set; }
    public int Y { get; set; }
    public double Width { get; set; }
    public double Height { get; set; }
    public bool Maximized { get; set; }
}

/// <summary>A macro button: a label and its text, in fldigi's macro language
/// (&lt;TX&gt;, &lt;CALL&gt;, &lt;RX&gt;...; SimpleDigi.Macros).</summary>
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

    /// <summary>Each window's place and size when it was last closed, by its class name.</summary>
    public Dictionary<string, WindowPlace> Windows { get; set; } = new();
    /// <summary>The main window's dividers: the waterfall's height, the right
    /// column's width, the transmit panel's height. 0: as designed.</summary>
    public double WaterfallHeight { get; set; }
    public double RightColumnWidth { get; set; }
    public double TransmitHeight { get; set; }
    /// <summary>The Heard list and the signal browser are in a window of their own.</summary>
    public bool HeardUndocked { get; set; }
    /// <summary>The share of that panel the Heard list takes (the rest is the signal browser).</summary>
    public double HeardShare { get; set; } = 0.35;

    public double ViewLoHz { get; set; } = 0;
    public double ViewHiHz { get; set; } = 3000;
    public double WaterfallRangeDb { get; set; } = 50;
    /// <summary>The tuning scope beside the waterfall, in the modes that have one.</summary>
    public bool ShowScope { get; set; } = true;

    /// <summary>The local log (ADIF). Empty: logbook.adi beside this file.</summary>
    public string LogPath { get; set; } = "";
    /// <summary>The operator's own Maidenhead locator, for the log and for distances.</summary>
    public string MyLocator { get; set; } = "";

    // The station, for macros (<MYNAME>, <ANTENNA>, ...). The call and QTH are the engine's.
    public string MyName { get; set; } = "";
    public string MyAntenna { get; set; } = "";
    public string MyPower { get; set; } = "";
    public string MyState { get; set; } = "";
    public string MyCounty { get; set; } = "";
    /// <summary>The contest counter (&lt;CNTR&gt;, &lt;INCR&gt;), as fldigi's: its value,
    /// where it starts again, its digits and leading zeros.</summary>
    public int ContestCounter { get; set; } = 1;
    public int ContestStart { get; set; } = 1;
    public int ContestDigits { get; set; } = 3;
    public bool ContestLeadingZeros { get; set; } = true;

    // ---- contests (S5f) ----
    /// <summary>Contest mode: the exchange fields, the contest's dupe check and its log fields.</summary>
    public bool ContestOn { get; set; }
    /// <summary>The contest's Cabrillo name (SimpleDigi.Logbook.Contests); "" for another contest.</summary>
    public string ContestId { get; set; } = "ARRL-FD";
    /// <summary>The Cabrillo name of a contest not in SimpleDigi's list.</summary>
    public string ContestOtherName { get; set; } = "";
    /// <summary>When this contest began: contacts before it are not dupes, nor in its Cabrillo file.</summary>
    public DateTime? ContestStartUtc { get; set; }
    /// <summary>What the operator sends besides the report and the number (fldigi's &lt;XOUT&gt;).</summary>
    public string ContestMyExchange { get; set; } = "";
    /// <summary>Field Day: the operator's class (2A) and ARRL/RAC section (ENY).</summary>
    public string ContestMyClass { get; set; } = "";
    public string ContestMySection { get; set; } = "";
    public SimpleDigi.Logbook.CabrilloHeader Cabrillo { get; set; } = new();

    // ---- online logs and lookups (S5c). Passwords and keys are in the system's
    // keychain (SimpleDigi.Online.SecretStore), never here. ----
    /// <summary>"none", "qrz" or "hamqth".</summary>
    public string LookupService { get; set; } = "none";
    /// <summary>Look the call up when it is picked from the received text.</summary>
    public bool LookupOnPick { get; set; } = true;
    public string QrzUser { get; set; } = "";
    public string HamQthUser { get; set; } = "";
    /// <summary>Send each logged contact to the QRZ logbook.</summary>
    public bool QrzUpload { get; set; }
    /// <summary>Send each logged contact to eQSL.</summary>
    public bool EqslUpload { get; set; }
    public string EqslUser { get; set; } = "";
    public string EqslNickname { get; set; } = "";
    public string EqslMessage { get; set; } = "Tnx {NAME} for the {MODE} QSO, 73";
    /// <summary>Send each logged contact as WSJT-X's UDP messages, for other loggers.</summary>
    public bool UdpLog { get; set; }
    public string UdpHost { get; set; } = "127.0.0.1";
    public int UdpPort { get; set; } = SimpleDigi.Online.WsjtxUdp.DefaultPort;

    // ---- alerts (S5e): a sound and a highlight when something turns up in the received text ----
    /// <summary>Your own call in the received text.</summary>
    public bool AlertMyCall { get; set; } = true;
    /// <summary>Calls to watch for, separated by spaces or commas: an alert when one is spotted.</summary>
    public string AlertCalls { get; set; } = "";
    /// <summary>A station calling CQ that is not in the log yet.</summary>
    public bool AlertNewCq { get; set; }
    /// <summary>Words or patterns (regular expressions), one a line, matched without regard to case.</summary>
    public string AlertPatterns { get; set; } = "";
    /// <summary>Play the system's alert sound; without it alerts only highlight and show in the notice line.</summary>
    public bool AlertSound { get; set; } = true;

    // ---- the DX cluster (S5g) ----
    /// <summary>The cluster's address and telnet port.</summary>
    public string ClusterHost { get; set; } = "dxc.ve7cc.net";
    public int ClusterPort { get; set; } = 23;
    /// <summary>The call to log in with; empty: the station's call (MYCALL). The password is in the keychain.</summary>
    public string ClusterLogin { get; set; } = "";
    /// <summary>Which spots show: "ours" (modes SimpleDigi works), "digital", "all".</summary>
    public string ClusterFilter { get; set; } = "ours";
    /// <summary>Only spots on the band the radio is on.</summary>
    public bool ClusterBandOnly { get; set; }
    /// <summary>An alert when a call you watch for (Alerts) is spotted.</summary>
    public bool ClusterAlert { get; set; } = true;
    /// <summary>Ask for the last 30 spots (sh/dx 30) once logged in.</summary>
    public bool ClusterFill { get; set; } = true;
    /// <summary>Connect to the cluster when SimpleDigi starts.</summary>
    public bool ClusterAtStart { get; set; }

    // ---- receive and transmit extras (S5h) ----
    /// <summary>Received text is appended to this file while CaptureOn (fldigi's text capture).</summary>
    public string CapturePath { get; set; } = "";
    public bool CaptureOn { get; set; }
    /// <summary>Where the last recording or transmit-to-file went, to start the next file dialog there.</summary>
    public string LastAudioFolder { get; set; } = "";

    /// <summary>The colours and fonts of the received text and the transmit box.</summary>
    public TextLook Look { get; set; } = new();

    public List<string> RecentModes { get; set; } = ["BPSK31", "RTTY", "CW", "MFSK16", "OLIVIA-8/500", "FELDHELL"];

    /// <summary>The macros before banks: a plain list, read from an older ui.json
    /// and laid into the banks in order. Never written.</summary>
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)]
    public List<MacroDef>? Macros { get; set; }

    public const int MacroBankCount = 4, MacrosPerBank = 12;

    /// <summary>Four banks of twelve macros, as fldigi's four rows of F1 to F12
    /// (its slots 0 to 47, in order). A slot with neither label nor text is unused.</summary>
    public List<List<MacroDef>>? MacroBanks { get; set; }

    /// <summary>The bank shown under the text box, from 0.</summary>
    public int MacroBank { get; set; }

    public static List<MacroDef> DefaultMacros() =>
    [
        new() { Label = "CQ", Text = "<TX>\nCQ CQ CQ de <MYCALL> <MYCALL> <MYCALL> pse k\n<RX>" },
        new() { Label = "Answer", Text = "<TX>\n<CALL> <CALL> de <MYCALL> <MYCALL> kn\n<RX>" },
        new() { Label = "QSO", Text = "<TX>\n<CALL> de <MYCALL>\n" },
        new() { Label = "Me", Text = "\nName <MYNAME>, QTH <MYQTH>, locator <MYLOC>.\nRig here is ... running <TX_PWR> watts into <ANTENNA>.\n" },
        new() { Label = "Over", Text = "\nbtu <CALL> de <MYCALL> kn\n<RX>" },
        new() { Label = "73", Text = "\nTnx for the QSO <NAME>, 73 es gud DX\n<CALL> de <MYCALL> sk\n<RX>" },
        new() { Label = "Log", Text = "<LOG>" },
        new() { Label = "T/R", Text = "<TX/RX>" },
    ];

    /// <summary>Banks always four of twelve: an older plain list (or the defaults)
    /// laid in, short banks filled with unused slots, any beyond left out.</summary>
    public void NormaliseMacros()
    {
        if (MacroBanks == null)
        {
            var flat = Macros ?? DefaultMacros();
            MacroBanks = [];
            for (int b = 0; b < MacroBankCount; b++)
                MacroBanks.Add(flat.Skip(b * MacrosPerBank).Take(MacrosPerBank).ToList());
        }
        Macros = null;
        while (MacroBanks.Count < MacroBankCount) MacroBanks.Add([]);
        if (MacroBanks.Count > MacroBankCount) MacroBanks.RemoveRange(MacroBankCount, MacroBanks.Count - MacroBankCount);
        for (int b = 0; b < MacroBankCount; b++)
        {
            var bank = MacroBanks[b] ??= [];
            for (int i = 0; i < bank.Count; i++) bank[i] ??= new();
            while (bank.Count < MacrosPerBank) bank.Add(new());
            if (bank.Count > MacrosPerBank) bank.RemoveRange(MacrosPerBank, bank.Count - MacrosPerBank);
        }
        MacroBank = Math.Clamp(MacroBank, 0, MacroBankCount - 1);
    }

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
        string problem = "";
        bool keep = false;
        try { s = JsonSerializer.Deserialize<UiSettings>(File.ReadAllText(path), Options) ?? new(); }
        catch (Exception e) when (e is FileNotFoundException or DirectoryNotFoundException) { s = new(); }
        catch (JsonException)
        {
            s = new();
            try
            {
                File.Move(path, path + ".bad", overwrite: true);
                problem = $"Your settings file was damaged, so the defaults are in use. It was kept as {path}.bad";
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException)
            {
                keep = true;
                problem = $"Your settings file {path} is damaged and could not be moved aside: changes are not saved";
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            s = new();
            keep = true;
            problem = $"Your settings could not be read ({e.Message}): the defaults are in use and changes are not saved";
        }
        s.Path = path;
        s.LoadProblem = problem;
        s._keepFile = keep;
        s.NormaliseMacros();
        (s.Look ??= new()).Normalise();
        if (Program.EnginePort is { } port)
        {
            s._portInFile = s.EnginePort;
            s._portGiven = s.EnginePort = port;
        }
        return s;
    }

    /// <summary>What went wrong reading the file, for the user; "" when nothing did.</summary>
    [JsonIgnore] public string LoadProblem { get; private set; } = "";
    /// <summary>A save did not work: a sentence for the user.</summary>
    public event Action<string>? SaveFailed;
    private bool _keepFile;             // the file could not be read: never write over it
    private int? _portInFile, _portGiven;   // --port is for this run only

    public void Save()
    {
        if (Path == null || _keepFile) return;
        int port = EnginePort;
        if (port == _portGiven) EnginePort = _portInFile!.Value;
        try
        {
            Directory.CreateDirectory(System.IO.Path.GetDirectoryName(Path)!);
            var tmp = Path + ".tmp";
            File.WriteAllText(tmp, JsonSerializer.Serialize(this, Options));
            File.Move(tmp, Path, overwrite: true);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            SaveFailed?.Invoke($"Your settings could not be saved: {e.Message}");
        }
        finally { EnginePort = port; }
    }
}
