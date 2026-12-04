using System.Collections.ObjectModel;
using System.Globalization;
using System.Text.Json.Nodes;
using Avalonia.Threading;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Logbook;
using SimpleDigi.Online;
using SimpleDigi.Protocol;

namespace SimpleDigi.ViewModels;

/// <summary>A spot in the DX cluster window.</summary>
public sealed class SpotRow(DxSpot spot, SpotModes.Guess guess, string country, string status)
{
    public DxSpot Spot { get; } = spot;
    public SpotKind Kind { get; } = guess.Kind;
    /// <summary>The SimpleDigi mode a click switches to; empty: the mode stays.</summary>
    public string ModeName { get; } = guess.Mode;
    public string Time => Spot.TimeUtc.ToString("HH:mm", CultureInfo.InvariantCulture);
    public string Freq => Spot.Khz.ToString("0.0", CultureInfo.InvariantCulture);
    public string Call => Spot.Call;
    public string Mode => guess.Label;
    public string Comment => Spot.Comment;
    public string Spotter => Spot.Spotter;
    public string Country { get; } = country;
    /// <summary>"new" (not in the log), "new band", or empty.</summary>
    public string Status { get; } = status;
    public bool IsNew => Status == "new";
    public bool IsNewBand => Status == "new band";
    public string Band { get; } = Bands.Of(spot.FrequencyHz / 1e6);
    public string Tip => $"{Spot.Call} on {Spot.MhzText} MHz{(guess.Label.Length > 0 ? " " + guess.Label : "")}, spotted by {Spot.Spotter} at {Time} UTC"
                         + (Spot.Comment.Length > 0 ? $": {Spot.Comment}" : "") + ". Click to tune to it.";
}

/// <summary>
/// The DX cluster (S5g): a telnet connection to a cluster, its spots filtered
/// to the digital modes SimpleDigi works, and a click that tunes the radio and
/// sets the mode. All the UI's: the engine has no part in it.
/// </summary>
public sealed partial class MainViewModel
{
    public ObservableCollection<SpotRow> ClusterSpots { get; } = [];
    private readonly List<SpotRow> _allSpots = [];
    private readonly List<string> _clusterLines = [];
    private ClusterClient? _cluster;
    private DispatcherTimer? _clusterTimer;
    private string _clusterBand = "";

    [ObservableProperty] private string _clusterHostText = "";
    [ObservableProperty] private string _clusterPortText = "";
    [ObservableProperty] private string _clusterLoginText = "";
    [ObservableProperty] private string _clusterPasswordText = "";
    [ObservableProperty] private bool _clusterOn;
    [ObservableProperty] private bool _clusterConnected;
    [ObservableProperty] private string _clusterStatusText = "Not connected.";
    [ObservableProperty] private string _clusterText = "";
    [ObservableProperty] private string _clusterCommandText = "";
    [ObservableProperty] private string _clusterCountText = "";
    /// <summary>0: modes SimpleDigi works; 1: all digital; 2: everything.</summary>
    [ObservableProperty] private int _clusterFilterIndex;
    [ObservableProperty] private bool _clusterBandOnly;
    [ObservableProperty] private bool _clusterAlertOn;
    [ObservableProperty] private bool _clusterFillOn;
    [ObservableProperty] private bool _clusterAtStartOn;

    private const string ClusterPasswordKey = "cluster.password";

    /// <summary>Clusters known to take a login, offered in the window.</summary>
    public static IReadOnlyList<(string Host, int Port, string What)> ClusterServers { get; } =
    [
        ("dxc.ve7cc.net", 23, "VE7CC, CC Cluster, Canada"),
        ("dxspots.com", 7300, "AE5E, CC Cluster, USA"),
        ("dxc.nc7j.com", 7373, "NC7J, AR-Cluster, USA"),
        ("w3lpl.net", 7373, "W3LPL, DX Spider, USA"),
        ("telnet.reversebeacon.net", 7000, "Reverse Beacon Network: skimmers, CW and RTTY"),
    ];

    private void LoadCluster()
    {
        var s = _settings;
#pragma warning disable MVVMTK0034
        _clusterHostText = s.ClusterHost;
        _clusterPortText = s.ClusterPort.ToString(CultureInfo.InvariantCulture);
        _clusterLoginText = s.ClusterLogin;
        _clusterFilterIndex = s.ClusterFilter switch { "digital" => 1, "all" => 2, _ => 0 };
        _clusterBandOnly = s.ClusterBandOnly;
        _clusterAlertOn = s.ClusterAlert;
        _clusterFillOn = s.ClusterFill;
        _clusterAtStartOn = s.ClusterAtStart;
#pragma warning restore MVVMTK0034
    }

    private bool _clusterPasswordRead;

    /// <summary>The window opens (or a connection starts): the password from the keychain.</summary>
    public void LoadClusterWindow()
    {
        if (_clusterPasswordRead) return;
        _clusterPasswordRead = true;
        ClusterPasswordText = Secret(ClusterPasswordKey);
    }

    partial void OnClusterFilterIndexChanged(int value)
    {
        _settings.ClusterFilter = value switch { 1 => "digital", 2 => "all", _ => "ours" };
        _settings.Save();
        RebuildSpots();
    }

    partial void OnClusterBandOnlyChanged(bool value) { _settings.ClusterBandOnly = value; _settings.Save(); RebuildSpots(); }
    partial void OnClusterAlertOnChanged(bool value) { _settings.ClusterAlert = value; _settings.Save(); }
    partial void OnClusterFillOnChanged(bool value) { _settings.ClusterFill = value; _settings.Save(); }
    partial void OnClusterAtStartOnChanged(bool value) { _settings.ClusterAtStart = value; _settings.Save(); }

    public void PickClusterServer(string host, int port)
    {
        ClusterHostText = host;
        ClusterPortText = port.ToString(CultureInfo.InvariantCulture);
    }

    /// <summary>The Connect switch.</summary>
    partial void OnClusterOnChanged(bool value)
    {
        if (value) StartCluster();
        else StopCluster();
    }

    private void StartCluster()
    {
        var host = ClusterHostText.Trim();
        var login = (ClusterLoginText.Trim().Length > 0 ? ClusterLoginText : _engMyCall).Trim().ToUpperInvariant();
        bool portOk = int.TryParse(ClusterPortText.Trim(), out var port) && port is >= 1 and <= 65535;
        string? problem = host.Length == 0 ? "Type the cluster's address."
            : !portOk ? "The port is a number from 1 to 65535."
            : login.Length == 0 ? "Type your call as the login (or set it in Settings)."
            : null;
        if (problem != null)
        {
            ClusterStatusText = problem;
            Dispatcher.UIThread.Post(() => ClusterOn = false);
            return;
        }
        _settings.ClusterHost = host;
        _settings.ClusterPort = port;
        _settings.ClusterLogin = ClusterLoginText.Trim().ToUpperInvariant();
        _settings.Save();
        // The password goes to the keychain, never to ui.json.
        LoadClusterWindow();
        var password = ClusterPasswordText;
        if (Secret(ClusterPasswordKey) != password)
        {
            try
            {
                Secrets.Set(ClusterPasswordKey, password);
                var cache = SecretValues();
                if (password.Length > 0) cache[ClusterPasswordKey] = password; else cache.Remove(ClusterPasswordKey);
            }
            catch (SecretStoreException e) { Notify(e.Message, error: true); }
        }
        if (_cluster == null)
        {
            _cluster = new ClusterClient();
            _cluster.Line += l => Ui(() => OnClusterLine(l));
            _cluster.Sent += t => Ui(() => AddClusterLine("> " + t));
            _cluster.State += (st, text) => Ui(() =>
            {
                ClusterConnected = st == ClusterState.Connected;
                ClusterStatusText = text;
            });
            _cluster.LoggedIn += () => Ui(() =>
            {
                if (!ClusterFillOn) return;
                // Give the cluster a moment to finish its greeting, then ask for the last spots.
                _ = Task.Delay(3000).ContinueWith(_ => Ui(() => _cluster?.SendLine("sh/dx 30")));
            });
        }
        _clusterTimer ??= new DispatcherTimer(TimeSpan.FromSeconds(5), DispatcherPriority.Background, (_, _) => ClusterTick());
        _clusterTimer.Start();
        _cluster.Start(new ClusterClient.Options(host, port, login, password));
    }

    private void StopCluster()
    {
        if (_cluster == null || _cluster.Current == ClusterState.Off) return;   // never started: keep what the status says
        _cluster.Stop();
        ClusterConnected = false;
        ClusterStatusText = "Not connected.";
    }

    /// <summary>After the engine has given the station's call: connect when told to at start.</summary>
    private void MaybeStartClusterAtStart()
    {
        if (_clusterStarted || !ClusterAtStartOn || ClusterOn) return;
        if (ClusterLoginText.Trim().Length == 0 && _engMyCall.Length == 0) return;
        _clusterStarted = true;
        ClusterOn = true;
    }

    private bool _clusterStarted;

    private void ShutdownCluster() => _cluster?.Stop();

    // ---- what the cluster sends ----

    private void AddClusterLine(string line)
    {
        _clusterLines.Add(line);
        if (_clusterLines.Count > 400) _clusterLines.RemoveRange(0, _clusterLines.Count - 400);
        ClusterText = string.Join('\n', _clusterLines);
    }

    private void OnClusterLine(string line)
    {
        AddClusterLine(line);
        if (DxSpotParser.Parse(line, DateTime.UtcNow) is not { } spot) return;
        if (DateTime.UtcNow - spot.TimeUtc > SpotLife) return;
        var guess = SpotModes.Classify(spot.Comment, spot.FrequencyHz, Modes.Select(m => m.Name).ToList());
        // The same station near the same frequency: the newer spot replaces the older.
        _allSpots.RemoveAll(r => r.Call == spot.Call && Math.Abs(r.Spot.FrequencyHz - spot.FrequencyHz) < 1000);
        var row = MakeRow(spot, guess);
        int at = 0;
        while (at < _allSpots.Count && _allSpots[at].Spot.TimeUtc > spot.TimeUtc) at++;
        _allSpots.Insert(at, row);
        if (_allSpots.Count > 500) _allSpots.RemoveRange(500, _allSpots.Count - 500);
        RebuildSpots();
        if (ClusterAlertOn && Shows(row) && _watched.Contains(Callsign.Base(spot.Call)))
            RaiseAlert("cluster " + Callsign.Base(spot.Call),
                $"{spot.Call} spotted on {spot.MhzText} MHz{(row.Mode.Length > 0 ? " " + row.Mode : "")} by {spot.Spotter}");
    }

    private static readonly TimeSpan SpotLife = TimeSpan.FromMinutes(60);

    private SpotRow MakeRow(DxSpot spot, SpotModes.Guess guess)
    {
        var country = Cty?.Lookup(spot.Call)?.Name ?? "";
        var band = Bands.Of(spot.FrequencyHz / 1e6);
        var adif = Find(guess.Mode) is { } m ? (m.AdifSubmode.Length > 0 ? m.AdifSubmode : m.AdifMode) : "";
        var w = Log.Worked(spot.Call, band, adif);
        var status = w.Count == 0 ? "new" : band.Length > 0 && !w.OnBand ? "new band" : "";
        return new SpotRow(spot, guess, country, status);
    }

    private bool Shows(SpotRow r) =>
        SpotModes.Shows(r.Kind, (SpotFilter)ClusterFilterIndex) && (!ClusterBandOnly || _clusterBand.Length == 0 || r.Band == _clusterBand);

    /// <summary>The spot picked in the list (a click, or the arrow keys): tuned to.</summary>
    [ObservableProperty] private SpotRow? _selectedSpot;
    private bool _spotsRebuilding;
    private DateTime _spotPicked;

    partial void OnSelectedSpotChanged(SpotRow? value)
    {
        if (_spotsRebuilding || value == null) return;
        _spotPicked = DateTime.Now;
        TuneToSpot(value);
    }

    /// <summary>A click on a row: a second click on the picked spot tunes to it again.</summary>
    public void SpotClicked(SpotRow row)
    {
        if (row == SelectedSpot && (DateTime.Now - _spotPicked).TotalMilliseconds < 500) return;   // the click that picked it
        _spotPicked = DateTime.Now;
        TuneToSpot(row);
    }

    private bool _spotsHeld, _spotsWaiting;

    /// <summary>The pointer is on the list: new spots wait, so the row under it does not move.</summary>
    public void HoldSpots(bool hold)
    {
        _spotsHeld = hold;
        if (!hold && _spotsWaiting) RebuildSpots();
    }

    private void RebuildSpots()
    {
        if (_spotsHeld)
        {
            _spotsWaiting = true;
            ClusterCountText = "New spots wait while the pointer is on the list";
            return;
        }
        _spotsWaiting = false;
        _clusterBand = CurrentBand();
        var shown = _allSpots.Where(Shows).ToList();
        var picked = SelectedSpot;
        _spotsRebuilding = true;
        try
        {
            ClusterSpots.Clear();
            foreach (var r in shown) ClusterSpots.Add(r);
            SelectedSpot = picked != null && shown.Contains(picked) ? picked : null;
        }
        finally { _spotsRebuilding = false; }
        ClusterCountText = _allSpots.Count == 0 ? ""
            : $"{shown.Count} of {_allSpots.Count} spots shown" + (ClusterBandOnly && _clusterBand.Length > 0 ? $" ({_clusterBand})" : "");
    }

    /// <summary>The band the radio is on: the IQ window's, else the dial's.</summary>
    private string CurrentBand()
    {
        double hz = IsIq && CenterRfHz is { } c ? c : RigConnected ? RigFrequencyHz : 0;
        return hz > 0 ? Bands.Of(hz / 1e6) : "";
    }

    private void ClusterTick()
    {
        var old = DateTime.UtcNow - SpotLife;
        int removed = _allSpots.RemoveAll(r => r.Spot.TimeUtc < old);
        if (removed > 0 || CurrentBand() != _clusterBand) RebuildSpots();
        if (_pendingSpotRf != null && DateTime.Now > _pendingSpotUntil) _pendingSpotRf = null;
    }

    // ---- commands to the cluster ----

    [RelayCommand]
    private void SendClusterCommand()
    {
        var t = ClusterCommandText.Trim();
        if (t.Length == 0) return;
        if (_cluster?.SendLine(t) != true) { ClusterStatusText = "Not connected: nothing was sent."; return; }
        ClusterCommandText = "";
    }

    /// <summary>Puts a spot of the contact in the command line, to check and send:
    /// "dx 14070.5 K1ABC PSK31". Nothing goes until Send.</summary>
    [RelayCommand]
    private void SpotContact()
    {
        var call = Callsign.Clean(ContactCall);
        if (call.Length == 0) { ClusterStatusText = "Type the call in the Call box first."; return; }
        if (ContactFreqMhz() is not { } mhz) { ClusterStatusText = "The frequency is not known: no radio, and none typed under More."; return; }
        var mode = CurrentMode is { } m ? (m.AdifSubmode.Length > 0 ? m.AdifSubmode : m.AdifMode) : ModeName;
        ClusterCommandText = string.Create(CultureInfo.InvariantCulture, $"dx {mhz * 1000:0.0} {call} {mode} ");
    }

    // ---- a click on a spot ----

    private double? _pendingSpotRf;
    private DateTime _pendingSpotUntil;
    private bool _pendingCentreSent;

    /// <summary>Tunes to the spot: its mode, the radio's dial (or the IQ window)
    /// and the carrier, so the signal sits where the decoder listens; the call
    /// goes in the Call box.</summary>
    public void TuneToSpot(SpotRow row)
    {
        if (OnAir) { Notify("Not while transmitting: the radio stays where it is", error: true); return; }
        var target = row.ModeName.Length > 0 ? row.ModeName : ModeName;
        if (row.ModeName.Length > 0 && !string.Equals(row.ModeName, ModeName, StringComparison.OrdinalIgnoreCase)) SetMode(row.ModeName);
        // RTTY is spotted on its mark; the decoder sits in the middle.
        double centre = SpotModes.SignalCentreHz(row.Spot.FrequencyHz, target);
        ContactCall = row.Call;
        LookUpPicked();
        var where = $"{row.Call} on {Rf.Mhz(centre)} MHz" + (row.Mode.Length > 0 ? " " + row.Mode : "");
        if (IsIq) { TuneIqToSpot(centre, where); return; }
        if (!RigConnected) { Notify($"No radio to tune: {where}", error: true); return; }

        // Keep the carrier where it is when the signal fits the radio's filter
        // there (about 300 to 2700 Hz), else the middle; put the dial on a round
        // 100 Hz and let the carrier take the rest.
        double bw = Find(target)?.BandwidthHz ?? BandwidthHz;
        double lo = 300 + bw / 2, hi = 2700 - bw / 2;
        double carrier = lo <= hi ? Math.Clamp(CarrierHz, lo, hi) : 1500;
        bool lsb = RigModulation.StartsWith("lsb", StringComparison.OrdinalIgnoreCase)
                || RigModulation.StartsWith("digl", StringComparison.OrdinalIgnoreCase);
        double dial = Math.Round((lsb ? centre + carrier : centre - carrier) / 100) * 100;
        carrier = Math.Round(lsb ? dial - centre : centre - dial);
        OperatorMoved();
        Send("rig.set", new JsonObject { ["frequencyHz"] = dial });
        TuneTo(carrier);
        Notify($"{where}: dial {Rf.Mhz(dial)} MHz, carrier {carrier:0} Hz");
    }

    /// <summary>An IQ source: the decoder goes to the frequency on the air, the
    /// window moves when it must, and the radio is retuned only when the
    /// spot is beyond its stream.</summary>
    private void TuneIqToSpot(double centre, string where)
    {
        if (CenterRfHz is { } c && Math.Abs(centre - c) <= 4000) { TuneRf(centre); Notify(where); return; }
        if (CenterMaxHz > CenterMinHz && centre >= CenterMinHz && centre <= CenterMaxHz)
        {
            // The engine moves the window on its audio thread: the decoder follows
            // when the audio event shows the window there (TryPendingSpot).
            OperatorMoved();
            Send("rig.set", new JsonObject { ["centerRfHz"] = Math.Round(centre) });
            _pendingSpotRf = centre;
            _pendingSpotUntil = DateTime.Now.AddSeconds(5);
            _pendingCentreSent = true;
            Notify(where);
            return;
        }
        if (!RigConnected) { Notify($"No radio to tune: {where}", error: true); return; }
        // Beyond the stream: the radio's dial, then the decoder once the window has come.
        OperatorMoved();
        Send("rig.set", new JsonObject { ["frequencyHz"] = Math.Round((centre - 1500) / 100) * 100 });
        _pendingSpotRf = centre;
        _pendingSpotUntil = DateTime.Now.AddSeconds(10);
        _pendingCentreSent = false;
        Notify($"{where}: tuning the radio");
    }

    /// <summary>An audio event: a spot waiting for the radio's IQ window to reach it.</summary>
    private void TryPendingSpot()
    {
        if (_pendingSpotRf is not { } p || !IsIq || CenterRfHz is not { } c) return;
        if (DateTime.Now > _pendingSpotUntil) { _pendingSpotRf = null; Notify("The radio's IQ window did not reach the spot: tune by hand", error: true); return; }
        if (Math.Abs(p - c) <= 4000) { _pendingSpotRf = null; _pendingCentreSent = false; TuneRf(p); return; }
        // The radio's stream reaches it now (after a retune): the window goes there,
        // and the decoder at the next audio event.
        if (CenterMaxHz > CenterMinHz && p >= CenterMinHz && p <= CenterMaxHz && !_pendingCentreSent)
        {
            _pendingCentreSent = true;
            Send("rig.set", new JsonObject { ["centerRfHz"] = Math.Round(p) });
        }
    }
}
