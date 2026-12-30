using System.Globalization;
using System.Text.Json.Nodes;
using System.Xml.Linq;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Logbook;
using SimpleDigi.Macros;
using SimpleDigi.Protocol;

namespace SimpleDigi.ViewModels;

/// <summary>
/// Macros (S5b): fldigi's tag language, run by <see cref="MacroRunner"/>, whose
/// actions become engine commands. The station details the tags stand for that
/// are the operator's (name, antenna, power) live in ui.json; the call and the
/// QTH are the engine's (<c>modem.myCall</c>, <c>modem.myQth</c>), as in fldigi.
/// </summary>
public sealed partial class MainViewModel
{
    private MacroRunner? _runner;
    private MacroRunner Runner => _runner ??= CreateRunner();

    private MacroRunner CreateRunner()
    {
        var r = new MacroRunner(new Host(this));
        r.PendingChanged += () => Ui(() => MacroPending = r.Pending);
        return r;
    }

    /// <summary>What a macro has waiting ("CQ again in 12 s"); "" when nothing.</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(HasMacroPending))] private string _macroPending = "";
    public bool HasMacroPending => MacroPending.Length > 0;

    // The engine's station settings the tags need, kept up to date by settings events.
    private string _engMyCall = "", _engMyQth = "";
    private bool _engTxRsid, _engRxRsid;
    private long? _txId;

    // ---- station details (ui.json) ----
    [ObservableProperty] private string _myName = "";
    [ObservableProperty] private string _myAntenna = "";
    [ObservableProperty] private string _myPower = "";
    [ObservableProperty] private string _myState = "";
    [ObservableProperty] private string _myCounty = "";
    [ObservableProperty] private int _contestCounter = 1;
    [ObservableProperty] private string _stationCall = "";
    [ObservableProperty] private string _stationQth = "";

    private void LoadStation()
    {
        // The fields, not the properties: at load the change handlers would
        // save ui.json back for nothing.
        var s = _settings;
#pragma warning disable MVVMTK0034
        _myName = s.MyName;
        _myAntenna = s.MyAntenna;
        _myPower = s.MyPower;
        _myState = s.MyState;
        _myCounty = s.MyCounty;
        _contestCounter = s.ContestCounter;
#pragma warning restore MVVMTK0034
    }

    partial void OnMyNameChanged(string value) { _settings.MyName = value.Trim(); _settings.Save(); }
    partial void OnMyAntennaChanged(string value) { _settings.MyAntenna = value.Trim(); _settings.Save(); PushStation("engine.antenna", _settings.MyAntenna); }
    partial void OnMyPowerChanged(string value) { _settings.MyPower = value.Trim(); _settings.Save(); }
    partial void OnMyStateChanged(string value) { _settings.MyState = value.Trim(); _settings.Save(); }
    partial void OnMyCountyChanged(string value) { _settings.MyCounty = value.Trim(); _settings.Save(); }

    // The call and QTH are the engine's: typed here, they are set there.
    partial void OnStationCallChanged(string value)
    {
        var v = value.Trim().ToUpperInvariant();
        if (_applying || v == _engMyCall) return;
        _engMyCall = v;
        Send("settings.set", new JsonObject { ["key"] = "modem.myCall", ["value"] = v });
    }

    partial void OnStationQthChanged(string value)
    {
        if (_applying || value.Trim() == _engMyQth) return;
        _engMyQth = value.Trim();
        Send("settings.set", new JsonObject { ["key"] = "modem.myQth", ["value"] = _engMyQth });
    }

    [RelayCommand]
    private void ResetCounter() => ContestCounter = Math.Max(0, _settings.ContestStart);

    /// <summary>A setting event: the ones macros read are kept here.</summary>
    private void NoteMacroSetting(string key, JsonNode? v)
    {
        switch (key)
        {
            case "modem.myCall": _engMyCall = v?.GetValue<string>() ?? ""; StationCall = _engMyCall; MaybeStartClusterAtStart(); break;
            case "modem.myQth": _engMyQth = v?.GetValue<string>() ?? ""; StationQth = _engMyQth; break;
            case "modem.TransmitRSid": _engTxRsid = v?.GetValue<bool>() ?? false; TxIdOn = _engTxRsid; break;
            case "modem.rsid": _engRxRsid = v?.GetValue<bool>() ?? false; RxIdOn = _engRxRsid; break;
            case "modem.rsid_min_bw": _rsidNearHz = v?.GetValue<double>() ?? 200; break;
            case "modem.SweetSpot": if (v is JsonValue sv && sv.TryGetValue<int>(out var hz)) SweetSpotHz = hz; break;
        }
    }

    /// <summary>After connecting: the engine's values macros read.</summary>
    private async Task LoadMacroSettings()
    {
        foreach (var key in new[] { "modem.myCall", "modem.myQth", "modem.TransmitRSid", "modem.rsid", "modem.rsid_min_bw", "modem.SweetSpot" })
        {
            var r = await Ask("settings.get", new JsonObject { ["key"] = key });
            if (r is { Ok: true }) Ui(() => { _applying = true; try { NoteMacroSetting(key, r.Json["value"]); } finally { _applying = false; } });
        }
    }

    // ---- the banks ----

    /// <summary>Four banks of twelve, as fldigi's four rows of macros.</summary>
    public IReadOnlyList<MacroBankVm> MacroBanks { get; }

    /// <summary>The bank under the text box, from 0.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Macros), nameof(CurrentMacroBank), nameof(MacroBankText), nameof(MacroBankTip))]
    private int _macroBank;

    public MacroBankVm CurrentMacroBank => MacroBanks[Math.Clamp(MacroBank, 0, MacroBanks.Count - 1)];
    /// <summary>The twelve buttons of the bank shown; the unused ones are hidden.</summary>
    public IReadOnlyList<MacroButton> Macros => CurrentMacroBank.Slots;
    public string MacroBankText => CurrentMacroBank.Number.ToString(CultureInfo.InvariantCulture);
    public string MacroBankTip =>
        $"Macro bank {CurrentMacroBank.Number} of {MacroBanks.Count} is shown. Click for the next bank: each holds twelve macros, run by F1 to F12. " +
        "Macros ▾ → Edit macros… edits every bank.";

    private List<MacroBankVm> BuildMacroBanks(UiSettings settings)
    {
        settings.NormaliseMacros();
        var banks = new List<MacroBankVm>();
        for (int b = 0; b < settings.MacroBanks!.Count; b++)
        {
            var slots = settings.MacroBanks[b].Select((d, i) => new MacroButton(d, b, i)).ToList();
            // Kept as it is typed, in the editor or a button's own panel.
            foreach (var m in slots)
                m.PropertyChanged += (_, e) => { if (!_macroBulk && e.PropertyName is nameof(MacroButton.Label) or nameof(MacroButton.Text)) _settings.Save(); };
            banks.Add(new MacroBankVm(b, slots));
        }
        return banks;
    }

    partial void OnMacroBankChanged(int value)
    {
        _settings.MacroBank = value;
        _settings.Save();
    }

    [RelayCommand]
    private void NextMacroBank() => MacroBank = (MacroBank + 1) % MacroBanks.Count;

    [RelayCommand]
    private void RunMacro(MacroButton? m)
    {
        if (m == null || m.Text.Length == 0) return;
        _ = Runner.Press(m.Label, m.Text);
    }

    /// <summary>F1 to F12: the twelve macros of the bank shown, as fldigi's row.</summary>
    [RelayCommand]
    private void RunMacroKey(string? n)
    {
        if (int.TryParse(n, out var i) && i >= 1 && i <= Macros.Count && Macros[i - 1].IsAssigned) RunMacro(Macros[i - 1]);
    }

    [RelayCommand] private void CancelMacro() => Runner.Cancel();

    /// <summary>The operator took over (Abort, Stop, RX, Lock, Send): a macro's
    /// timer, schedule, wait or idle in progress ends.</summary>
    private void OperatorTookOver() => _runner?.Cancel();

    private void NoteTxForMacros(JsonObject e)
    {
        if (e["txId"] is JsonValue v && v.TryGetValue<double>(out var id)) _txId = (long)id;
        _runner?.TxChanged(TxState, _txId, TxReason);
    }

    /// <summary>The contact, the station, the radio and the clock, now.</summary>
    private MacroContext MacroContextNow(bool skipSked)
    {
        var f = ContactFreqMhz();
        return new MacroContext
        {
            Call = Callsign.Clean(ContactCall), Name = ContactName, Qth = ContactQth, Locator = ContactLocator,
            RstSent = ContactRstSent, RstRcvd = ContactRstRcvd, State = ContactState, Province = ContactState, Power = ContactPower,
            TimeOnUtc = _contactTimeOn,
            MyCall = _engMyCall, MyName = MyName, MyQth = _engMyQth, MyLocator = MyLocator, MyState = MyState, MyCounty = MyCounty,
            MyAntenna = MyAntenna, MyPower = MyPower,
            FreqKhz = f is { } mhz ? (mhz * 1000).ToString("0.000", CultureInfo.InvariantCulture) : "",
            Band = f is { } b ? Bands.Of(b) : "",
            Mode = ModeName,
            LogCount = _log?.Records.Count ?? 0,
            Counter = ContestCounter, CounterDigits = _settings.ContestDigits, CounterLeadingZeros = _settings.ContestLeadingZeros,
            ExchangeIn = ContactExchRcvd.Trim(), MyExchange = ContestMyExchange.Trim(),
            Class = ContactClass.Trim().ToUpperInvariant(), Section = ContactSection.Trim().ToUpperInvariant(),
            MyClass = ContestMyClass.Trim().ToUpperInvariant(), MySection = ContestMySection.Trim().ToUpperInvariant(),
            UtcNow = DateTime.UtcNow,
            ReadFile = ReadMacroFile,
            SkipSked = skipSked,
        };
    }

    // <FILE:name>: a text file in the macros folder.
    private string? ReadMacroFile(string name)
    {
        try
        {
            if (MacroFiles.Resolve(Path.Combine(Path.GetDirectoryName(UiSettings.EngineConfig)!, "macros"), name) is not { } path) return null;
            var info = new FileInfo(path);
            if (!info.Exists || info.Length > 16000) return null;
            return File.ReadAllText(path);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or ArgumentException) { return null; }
    }

    // ---- the macro set ----

    /// <summary>A new macro in the first unused slot of the bank shown.</summary>
    [RelayCommand]
    private void AddMacro()
    {
        var bank = CurrentMacroBank;
        if (bank.Slots.FirstOrDefault(m => !m.IsAssigned) is not { } free)
        {
            Notify($"Bank {bank.Number} is full: switch to another bank, or use Macros ▾ → Edit macros…", error: true);
            return;
        }
        free.Text = "<TX>\n\n<RX>";
        free.Label = "New";
        _settings.Save();
        Notify($"Added a macro as {free.Key} of bank {bank.Number}: right-click it to edit it");
    }

    /// <summary>Empties the macro's slot: its button goes away.</summary>
    public void RemoveMacro(MacroButton m)
    {
        m.Label = "";
        m.Text = "";
        _settings.Save();
    }

    private bool _macroBulk;   // many slots change at once: saved once, after

    private IEnumerable<MacroButton> AllMacros => MacroBanks.SelectMany(b => b.Slots);

    /// <summary>fldigi's or TCIdigi's macro file: its macros replace these. Station
    /// details still empty here are taken from the fldigi_def.xml beside it.</summary>
    public void ImportMdf(string path)
    {
        List<MdfMacro> read;
        try { read = Mdf.Parse(File.ReadAllText(path)); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or Mdf.FormatException)
        {
            Notify($"Could not read {Path.GetFileName(path)}: {e.Message}", error: true);
            return;
        }
        var used = read.Where(m => !m.IsEmpty).ToList();
        if (used.Count == 0) { Notify($"{Path.GetFileName(path)} has no macros", error: true); return; }
        // fldigi's slot 0 to 47 is F1 to F12 of its four rows: here the four banks.
        _macroBulk = true;
        try
        {
        foreach (var m in AllMacros) { m.Label = ""; m.Text = ""; }
        foreach (var m in used)
        {
            int bank = m.Slot / UiSettings.MacrosPerBank, slot = m.Slot % UiSettings.MacrosPerBank;
            if (bank >= MacroBanks.Count) continue;
            var b = MacroBanks[bank].Slots[slot];
            b.Text = m.Text;
            b.Label = Mdf.ButtonLabel(m.Label) is { Length: > 0 } l ? l : $"F{slot + 1}";
        }
        }
        finally { _macroBulk = false; }
        _settings.Save();
        int marked = AllMacros.Count(b => b.HasUnsupported);
        // A file at the top of a drive has no folder above its folder.
        var above = Path.GetDirectoryName(Path.GetDirectoryName(path));
        var station = above == null ? "" : ImportStation(Path.Combine(above, "fldigi_def.xml"));
        Notify($"Imported {used.Count} macros from {Path.GetFileName(path)}" +
               (marked > 0 ? $"; {marked} use tags SimpleDigi does not run yet (marked ⚠)" : "; every tag runs") +
               (station.Length > 0 ? $"; from fldigi's settings: {station}" : ""));
    }

    // fldigi_def.xml: the operator's name, locator, antenna and the contest counter's
    // format, for those still empty here. Never anything else from it.
    private string ImportStation(string xml)
    {
        if (!File.Exists(xml)) return "";
        XElement root;
        try { root = XElement.Load(xml); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.Xml.XmlException) { return ""; }
        string Get(string tag) => root.Element(tag)?.Value.Trim() ?? "";
        var took = new List<string>();
        if (MyName.Length == 0 && Get("MYNAME") is { Length: > 0 } n) { MyName = n; took.Add("name"); }
        if (MyLocator.Length == 0 && Get("MYLOC") is { Length: > 0 } loc && Locator.IsValid(loc)) { MyLocator = Locator.Normalise(loc); took.Add("locator"); }
        if (MyAntenna.Length == 0 && Get("MYANTENNA") is { Length: > 0 } ant) { MyAntenna = ant; took.Add("antenna"); }
        if (int.TryParse(Get("CONTESTDIGITS"), NumberStyles.Integer, CultureInfo.InvariantCulture, out var dg) && dg is >= 1 and <= 9)
            _settings.ContestDigits = dg;
        if (Get("USELEADINGZEROS") is { Length: > 0 } lz) _settings.ContestLeadingZeros = lz == "1";
        if (int.TryParse(Get("CONTESTSTART"), NumberStyles.Integer, CultureInfo.InvariantCulture, out var cs) && cs >= 0)
            _settings.ContestStart = cs;
        _settings.Save();
        return string.Join(", ", took);
    }

    public void ExportMdf(string path)
    {
        try
        {
            var used = AllMacros.Where(m => m.IsAssigned).ToList();
            File.WriteAllText(path, Mdf.Write(used.Select(m => new MdfMacro(m.Bank * UiSettings.MacrosPerBank + m.Slot, m.Label, m.Text))));
            Notify($"Wrote {used.Count} macros to {path}, bank by bank as fldigi's four rows");
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Notify($"Could not write {path}: {e.Message}", error: true); }
    }

    /// <summary>Where fldigi keeps its macro files, for the file dialog.</summary>
    public static string? FldigiMacroFolder()
    {
        var home = Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);
        foreach (var d in new[] { ".tcidigi", ".fldigi", "fldigi.files" })
        {
            var p = Path.Combine(home, d, "macros");
            if (Directory.Exists(p)) return p;
        }
        return null;
    }

    /// <summary>The runner's view of this window and the engine.</summary>
    private sealed class Host(MainViewModel vm) : IMacroHost
    {
        public async Task<MacroReply> CommandAsync(string cmd, JsonObject? fields = null)
        {
            var c = vm._conn ?? throw new InvalidOperationException("not connected to the engine");
            // Transmit commands go in the window's chain, after the window's own
            // (MainViewModel.Tx.cs): a macro's text never overtakes typed text,
            // nor its tx.stop a tx.start.
            Reply r = cmd is "tx.send" or "tx.start" or "tx.stop" or "tx.tune"
                ? await vm.TxInOrder(c, cmd, fields)
                : await c.SendAsync(cmd, fields);
            // A macro's text is shown as sent like the box's own.
            if (cmd == "tx.send" && r.Ok && fields?["text"]?.GetValue<string>() is { } sent) Ui(() => vm.NoteQueued(sent));
            // Refused or cancelled (not busy: the text joined the transmission
            // under way): the engine dropped the queue, so the text is the
            // operator's again, in the box, as after a refused TX.
            else if (cmd == "tx.start" && !r.Ok && r.Error != "busy") Ui(vm.Uncommit);
            return new MacroReply(r.Ok, r.Error, r.Message, r.Json);
        }

        public bool CanTransmit => vm.IsHolder;
        public string TxState => vm.TxState;
        public long? TxId => vm._txId;
        public MacroPlan Expand(string text, bool skipSked) => MacroExpander.Expand(text, vm.MacroContextNow(skipSked));
        public string Mode => vm.ModeName;
        public double CarrierHz => vm.CarrierHz;
        // Sweet spot (Settings → All modes, default 1500 Hz).
        public double HomeHz => vm.SweetSpotHz;

        public bool Switch(MacroActionKind kind) => kind switch
        {
            MacroActionKind.Afc => vm.Afc,
            MacroActionKind.Squelch => vm.Squelch,
            MacroActionKind.Reverse => vm.Reverse,
            MacroActionKind.TxRsid => vm._engTxRsid,
            MacroActionKind.RxRsid => vm._engRxRsid,
            _ => false,
        };

        // The caret follows to the end, so what is typed next continues after the macro's text.
        public void AppendToTxBox(string text) { vm.TxInput += text; vm.TxInputTaken?.Invoke(); }
        // The box's unsent rest: what has gone to the transmitter stays in it.
        public string TakeTxBox() { var t = vm.Tail; ClearTxBox(); return t; }
        public void ClearTxBox() { if (vm.Tail.Length > 0) vm.SetBox(vm.TxInput[..vm._committed]); }
        public void ClearRx() { }   // rx.clear follows; its event clears the pane
        public void ClearQso() => vm.ClearContact();

        public void FillFromGet(string name, string qth, string locator)
        {
            if (name.Length > 0) vm.ContactName = name;
            if (qth.Length > 0) vm.ContactQth = qth;
            if (locator.Length > 0 && Locator.IsValid(locator)) vm.ContactLocator = Locator.Normalise(locator);
        }

        public void SetCounter(int value) => vm.ContestCounter = value;

        public Task<bool> LogContact(string note) => LogAt(note, null);
        public Task<bool> LogContact(string note, int counterAtTag) => LogAt(note, counterAtTag);

        private async Task<bool> LogAt(string note, int? counterAtTag)
        {
            if (Callsign.Clean(vm.ContactCall).Length == 0) { vm.Notify("Macro <LOG>: no call to log", error: true); return false; }
            if (note.Length > 0) vm.ContactNotes = vm.ContactNotes.Length > 0 ? vm.ContactNotes + "\n" + note : note;
            await vm.LogContactAt(counterAtTag);
            return true;
        }

        public void ExchangeSent(int? serial, string? exchange) => vm.NoteExchangeSent(serial, exchange);

        public Task<bool> SendEqsl(string message) => vm.SendEqslFromMacro(message);

        public void Notify(string text, bool error = false) => vm.Notify(text, error);
    }
}
