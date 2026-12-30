using System.Collections.ObjectModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SimpleDigi.Protocol;

namespace SimpleDigi.ViewModels;

/// <summary>
/// One setting on a settings page. Which editor it gets follows from its type
/// and whether it has choices; nothing here knows what the setting is for.
/// A change is sent at once (a switch, a choice) or when the box is left or
/// Enter is pressed (text, numbers); what is shown is what the engine holds.
/// </summary>
public sealed partial class SettingItem : ObservableObject
{
    private readonly Func<SettingItem, JsonNode, Task<string?>> _apply;
    private bool _loading;

    public SettingInfo Info { get; }
    public string Key => Info.Key;
    public string PageTitle { get; }
    /// <summary>The label; from an older engine its one line of text; else the name.</summary>
    public string Title => Info.Label.Length > 0 ? Info.Label : Info.Doc.Length > 0 ? Info.Doc : Info.Name;
    /// <summary>What it does and when to change it, under the title (and its tooltip).</summary>
    public string Help => Info.Label.Length > 0 ? Info.Doc : "";
    public bool HasHelp => Help.Length > 0;
    public string Unit => Info.Unit;
    public bool HasUnit => IsText && Unit.Length > 0;
    /// <summary>For the editor's tooltip: what the engine takes and what is usual.</summary>
    public string? Range
    {
        get
        {
            var u = Unit.Length > 0 ? " " + Unit : "";
            var parts = new List<string>();
            if (Info.Min is { } lo && Info.Max is { } hi) parts.Add($"From {SettingsList.Number(lo)} to {SettingsList.Number(hi)}{u}.");
            if (Info.CommonLow is { } cl && Info.CommonHigh is { } ch) parts.Add($"Usual: {SettingsList.Number(cl)} to {SettingsList.Number(ch)}{u}.");
            return parts.Count > 0 ? string.Join(" ", parts) : null;
        }
    }
    public JsonNode? Value { get; private set; }

    public bool IsBool => Info.Type == SettingType.Bool && Info.Choices.Count == 0;
    public bool IsChoice => Info.Choices.Count > 0;
    public bool IsText => !IsBool && !IsChoice;
    public bool IsWide => IsText && Info.Type == SettingType.String;
    public IReadOnlyList<SettingChoice> Choices => Info.Choices;

    [ObservableProperty] private bool _boolValue;
    [ObservableProperty] private string _text = "";
    [ObservableProperty] private SettingChoice? _selectedChoice;
    [ObservableProperty] private string _error = "";
    /// <summary>The value is one the engine takes but few stations use.</summary>
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(HasHint))] private string _hint = "";
    public bool HasHint => Hint.Length > 0;
    [ObservableProperty] private bool _canEdit = true;
    [ObservableProperty] [NotifyPropertyChangedFor(nameof(Detail))] private bool _isModified;

    /// <summary>The key, and the default when the value is another.</summary>
    public string Detail => IsModified ? $"{Key}   ·   default: {DefaultText}" : Key;

    private string DefaultText =>
        Info.Choices.FirstOrDefault(c => SettingsList.Same(c.Value, Info.Default))?.Label
        ?? (SettingsList.Format(Info.Default) is { Length: > 0 } s ? s : "empty");

    public SettingItem(SettingInfo info, string pageTitle, Func<SettingItem, JsonNode, Task<string?>> apply)
    {
        Info = info;
        PageTitle = pageTitle;
        _apply = apply;
        Show(info.Value);
    }

    /// <summary>The engine's value, from the list or from a <c>settings</c> event.</summary>
    public void Show(JsonNode? value)
    {
        _loading = true;
        try
        {
            Value = value?.DeepClone();
            if (IsBool) BoolValue = value is JsonValue v && v.TryGetValue<bool>(out var b) && b;
            else if (IsChoice) SelectedChoice = Info.Choices.FirstOrDefault(c => SettingsList.Same(c.Value, value));
            else Text = SettingsList.Format(value);
            IsModified = !SettingsList.Same(value, Info.Default);
            Hint = SettingsList.Unusual(Info, value) ?? "";
        }
        finally { _loading = false; }
    }

    partial void OnBoolValueChanged(bool value)
    {
        if (!_loading) _ = Apply(JsonValue.Create(value));
    }

    partial void OnSelectedChoiceChanged(SettingChoice? value)
    {
        if (!_loading && value != null) _ = Apply(value.Value.DeepClone());
    }

    /// <summary>The text box was left, or Enter pressed.</summary>
    public void CommitText()
    {
        if (!IsText || !CanEdit) return;
        var v = SettingsList.FromText(Info.Type, Text, out var error);
        if (v == null) { Error = error ?? ""; return; }
        if (SettingsList.OutOfLimits(Info, v) is { } limits) { Error = limits; return; }
        if (SettingsList.Same(v, Value) && SettingsList.Format(v) == SettingsList.Format(Value)) { Error = ""; Show(Value); return; }
        _ = Apply(v);
    }

    [RelayCommand]
    private void Reset()
    {
        if (CanEdit && Info.Default is { } d) _ = Apply(d.DeepClone());
    }

    private async Task Apply(JsonNode value)
    {
        var error = await _apply(this, value);
        if (error == null) { Error = ""; Show(value); }
        else { Show(Value); Error = error; }      // back to what the engine holds
    }
}

/// <summary>One setting the import from fldigi or TCIdigi would change: ticked
/// ones are brought over.</summary>
public sealed partial class ImportItem(string key, string title, string from, string to) : ObservableObject
{
    public string Key { get; } = key;
    public string Title { get; } = title;
    /// <summary>"what it is here → what fldigi had"</summary>
    public string Change { get; } = $"{from}  →  {to}";
    [ObservableProperty] private bool _selected = true;
}

public sealed partial class SettingsPageVm(string id, string title, string note) : ObservableObject
{
    public string Id { get; } = id;
    public string Title { get; } = title;
    /// <summary>A line above the settings: what changing them does.</summary>
    public string Note { get; } = note;
    public List<SettingItem> Items { get; } = [];
    [ObservableProperty] private int _modified;
    public bool HasModified => Modified > 0;
    public string ModifiedText => Modified.ToString();
    partial void OnModifiedChanged(int value)
    {
        OnPropertyChanged(nameof(ModifiedText));
        OnPropertyChanged(nameof(HasModified));
    }
    public void Count() => Modified = Items.Count(i => i.IsModified);
}

/// <summary>
/// The settings window: a page for this program's own few settings, then the
/// pages the engine lists (<c>settings.list</c>), built from its list alone.
/// </summary>
public sealed partial class SettingsViewModel : ObservableObject
{
    public const string UiPage = "ui";
    public const string RigPage = "rig";
    private const string ModemNote = "A change is sent to the engine at once, and the running modem starts again with it.";
    private const string EngineNote =
        "What the engine starts with. Mode, carrier and audio source follow what you do in the main window; " +
        "changing them here changes the settings file, not the running engine. Port and bind take effect at the next start.";
    private const string UiNote = "This program's own settings. They take effect the next time SimpleDigi starts.";
    private const string RigNote =
        "Read and set your radio's frequency and mode (and optionally key PTT) while using a sound card. " +
        "Changes apply right away while receiving.";

    private readonly UiSettings _ui;
    private readonly Func<string, JsonNode, Task<string?>> _setEngine;
    private readonly Func<bool, IReadOnlyList<string>?, Task<(JsonObject? Reply, string? Error)>>? _import;
    private readonly Func<Task<IReadOnlyList<string>>>? _getRigPorts;
    private readonly Func<bool, Task<JsonObject?>>? _getHamlib;
    private readonly Func<Task<string?>>? _reconnectRig;
    private bool _canEdit;
    private readonly Dictionary<string, SettingItem> _byKey = [];
    private string? _wanted;
    private SettingsPageVm? _rigPageVm;

    public ObservableCollection<SettingsPageVm> Pages { get; } = [];
    public ObservableCollection<SettingItem> Shown { get; } = [];

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ShowRigPage), nameof(ShowSettingsList))]
    private SettingsPageVm? _selectedPage;
    [ObservableProperty] private string _search = "";
    [ObservableProperty] private string _heading = "";
    [ObservableProperty] private string _note = "";
    [ObservableProperty] private string _status = "";
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ShowRigPage), nameof(ShowSettingsList))]
    private bool _searching;

    public bool ShowRigPage => !ImportOpen && !Searching && SelectedPage?.Id == RigPage;
    public bool ShowSettingsList => !ImportOpen && !ShowRigPage;

    /// <param name="setEngine">Sends <c>settings.set</c>; the refusal's text, or null when accepted.</param>
    /// <param name="import">Sends <c>settings.import</c> (apply, keys): the reply, or the refusal's text.</param>
    /// <param name="getRigPorts">Sends <c>rig.ports</c>.</param>
    /// <param name="getHamlib">Sends <c>rig.hamlib</c>.</param>
    /// <param name="reconnectRig">Sends <c>rig.reconnect</c>.</param>
    public SettingsViewModel(UiSettings ui, Func<string, JsonNode, Task<string?>> setEngine,
        Func<bool, IReadOnlyList<string>?, Task<(JsonObject? Reply, string? Error)>>? import = null,
        Func<Task<IReadOnlyList<string>>>? getRigPorts = null,
        Func<bool, Task<JsonObject?>>? getHamlib = null,
        Func<Task<string?>>? reconnectRig = null)
    {
        _ui = ui;
        _setEngine = setEngine;
        _import = import;
        _getRigPorts = getRigPorts;
        _getHamlib = getHamlib;
        _reconnectRig = reconnectRig;
        Load(null, canEdit: false, "Not connected to the engine: its settings are not shown.");
    }

    /// <summary>Build the pages again from a new list (at opening, and after a reconnect).</summary>
    public void Load(SettingsList? list, bool canEdit, string status)
    {
        var keep = SelectedPage?.Id ?? _wanted;
        _canEdit = canEdit;
        OnPropertyChanged(nameof(RigCanEdit));
        CanImport = canEdit && _import != null;
        if (!CanImport) ImportOpen = false;
        Pages.Clear();
        _byKey.Clear();
        Pages.Add(BuildUiPage());
        _rigPageVm = new SettingsPageVm(RigPage, "Rig Control", RigNote);
        Pages.Add(_rigPageVm);
        if (list != null)
            foreach (var p in list.Pages)
            {
                var page = new SettingsPageVm(p.Id, p.Title, p.Id == "engine" ? EngineNote : ModemNote);
                foreach (var s in list.On(p.Id))
                {
                    var item = new SettingItem(s, p.Title, (i, v) => _setEngine(i.Key, v)) { CanEdit = canEdit };
                    item.PropertyChanged += (_, e) =>
                    {
                        if (e.PropertyName == nameof(SettingItem.IsModified))
                        {
                            page.Count();
                            UpdateRigModifiedCount();
                        }
                    };
                    page.Items.Add(item);
                    _byKey[s.Key] = item;
                }
                if (page.Items.Count == 0) continue;
                page.Count();
                Pages.Add(page);
            }
        LoadRigFromSettings(list);
        Status = status;
        SelectedPage = Pages.FirstOrDefault(p => p.Id == keep) ?? Pages.FirstOrDefault(p => p.Id == SettingsList.General) ?? Pages[0];
        Refresh();
    }

    /// <summary>Open on this page (a modem's or <see cref="RigPage"/>) when there is one.</summary>
    public void Want(string? pageId)
    {
        _wanted = pageId;
        if (Pages.FirstOrDefault(p => p.Id == pageId) is { } p) SelectedPage = p;
    }

    /// <summary>A <c>settings</c> event: this or another client changed a setting.</summary>
    public void OnChanged(string key, JsonNode? value)
    {
        if (_byKey.TryGetValue(key, out var item)) item.Show(value);
        OnRigSettingEvent(key, value);
    }

    partial void OnSelectedPageChanged(SettingsPageVm? value)
    {
        if (value != null && Search.Length > 0) Search = "";
        else Refresh();
        if (value?.Id == RigPage) OnRigPageShown();
    }

    partial void OnSearchChanged(string value) => Refresh();

    private void Refresh()
    {
        Shown.Clear();
        var words = Search.Split(' ', StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries);
        Searching = words.Length > 0;
        if (Searching)
        {
            foreach (var i in Pages.SelectMany(p => p.Items))
                if (words.All(w => i.Title.Contains(w, StringComparison.OrdinalIgnoreCase) || i.Help.Contains(w, StringComparison.OrdinalIgnoreCase)
                                   || i.Key.Contains(w, StringComparison.OrdinalIgnoreCase)))
                    Shown.Add(i);
            Heading = Shown.Count == 1 ? "1 setting found" : $"{Shown.Count} settings found";
            Note = "";
        }
        else if (SelectedPage is { } page)
        {
            foreach (var i in page.Items) Shown.Add(i);
            Heading = page.Title;
            Note = page.Note;
        }
    }

    // ---- bringing over the settings of fldigi or TCIdigi (settings.import) ----

    public ObservableCollection<ImportItem> ImportItems { get; } = [];
    /// <summary>What is not brought over, and why: one line each.</summary>
    public ObservableCollection<string> ImportNotes { get; } = [];
    [ObservableProperty] private bool _canImport;
    /// <summary>The import panel is shown in place of the settings.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ShowRigPage), nameof(ShowSettingsList))]
    private bool _importOpen;
    [ObservableProperty] private string _importFrom = "";
    [ObservableProperty] private string _importSummary = "";
    [ObservableProperty] private bool _importBusy;
    public bool HasImportItems => ImportItems.Count > 0;
    public bool HasImportNotes => ImportNotes.Count > 0;

    /// <summary>Ask the engine what it would bring over, and show it.</summary>
    [RelayCommand]
    private async Task StartImport()
    {
        if (_import == null || !_canEdit) return;
        ImportBusy = true;
        try
        {
            var (reply, error) = await _import(false, null);
            ImportItems.Clear();
            ImportNotes.Clear();
            if (reply == null)
            {
                ImportFrom = "";
                ImportSummary = error ?? "The engine could not read the settings.";
            }
            else
            {
                ImportFrom = "From " + (reply["path"]?.GetValue<string>() ?? "");
                foreach (var c in reply["changes"]?.AsArray() ?? [])
                {
                    var key = c?["key"]?.GetValue<string>() ?? "";
                    ImportItems.Add(new ImportItem(key, c?["label"]?.GetValue<string>() is { Length: > 0 } l ? l : key,
                        AsShown(key, c?["from"]), AsShown(key, c?["to"])));
                }
                foreach (var r in reply["refused"]?.AsArray() ?? [])
                    ImportNotes.Add($"{r?["label"]?.GetValue<string>() ?? r?["key"]?.GetValue<string>()}: fldigi had \"{r?["text"]?.GetValue<string>()}\", which SimpleDigi does not take ({r?["reason"]?.GetValue<string>()}).");
                foreach (var n in reply["notTaken"]?.AsArray() ?? [])
                    ImportNotes.Add(Capital(n?.GetValue<string>() is { } s && s.IndexOf(": ", StringComparison.Ordinal) is var i and > 0 ? s[(i + 2)..] : n?.ToString() ?? "") + ".");
                var kept = reply["notChosen"]?.GetValue<int>() ?? 0;
                ImportSummary = ImportItems.Count == 0
                    ? "Nothing to bring over: every setting you changed there is already the same here."
                    : $"These are the settings you changed in fldigi or TCIdigi. The {kept} you never changed there keep SimpleDigi's defaults. "
                      + "Untick any you do not want, then choose Bring them over.";
            }
            OnPropertyChanged(nameof(HasImportItems));
            OnPropertyChanged(nameof(HasImportNotes));
            ImportOpen = true;
        }
        finally { ImportBusy = false; }
    }

    /// <summary>Bring the ticked ones over; the settings events update the pages.</summary>
    [RelayCommand]
    private async Task ApplyImport()
    {
        if (_import == null) return;
        var keys = ImportItems.Where(i => i.Selected).Select(i => i.Key).ToList();
        if (keys.Count == 0) { ImportOpen = false; return; }
        ImportBusy = true;
        try
        {
            var (reply, error) = await _import(true, keys);
            if (reply == null) { ImportSummary = "Not brought over: " + (error ?? "the engine refused"); return; }
            var n = reply["changes"]?.AsArray().Count ?? 0;
            ImportOpen = false;
            Status = n == 1 ? "1 setting brought over from fldigi or TCIdigi, and saved." : $"{n} settings brought over from fldigi or TCIdigi, and saved.";
        }
        finally { ImportBusy = false; }
    }

    [RelayCommand]
    private void CloseImport() => ImportOpen = false;

    /// <summary>A value as the settings page shows it: a choice by its name.</summary>
    private string AsShown(string key, JsonNode? v)
    {
        if (_byKey.TryGetValue(key, out var item) && item.Choices.FirstOrDefault(c => SettingsList.Same(c.Value, v)) is { } ch) return ch.Label;
        var s = SettingsList.Format(v);
        if (s.Length == 0) return "empty";
        if (v is JsonValue jv && jv.TryGetValue<bool>(out var b)) return b ? "On" : "Off";
        return _byKey.TryGetValue(key, out var it) && it.Unit.Length > 0 ? $"{s} {it.Unit}" : s;
    }

    private static string Capital(string s) => s.Length > 0 ? char.ToUpperInvariant(s[0]) + s[1..] : s;

    // ---- this program's own settings, shown the same way ----

    private SettingsPageVm BuildUiPage()
    {
        var page = new SettingsPageVm(UiPage, "This program", UiNote);
        var defaults = new UiSettings();
        void Add(string name, string doc, SettingType type, JsonNode value, JsonNode dflt, Action<JsonNode> set)
        {
            var info = new SettingInfo { Key = "ui." + name, Type = type, Value = value, Default = dflt, Doc = doc, Group = UiPage };
            var item = new SettingItem(info, page.Title, (_, v) =>
            {
                if (name == "enginePort" && v.GetValue<int>() is < 1 or > 65535) return Task.FromResult<string?>("A port is from 1 to 65535");
                set(v);
                _ui.Save();
                return Task.FromResult<string?>(null);
            });
            item.PropertyChanged += (_, e) => { if (e.PropertyName == nameof(SettingItem.IsModified)) page.Count(); };
            page.Items.Add(item);
        }
        Add("engineHost", "Address of the engine to connect to", SettingType.String, _ui.EngineHost, defaults.EngineHost, v => _ui.EngineHost = v.GetValue<string>());
        Add("enginePort", "Port of the engine", SettingType.Int, _ui.EnginePort, defaults.EnginePort, v => _ui.EnginePort = v.GetValue<int>());
        Add("startEngine", "Start the engine when none answers on this machine", SettingType.Bool, _ui.StartEngine, defaults.StartEngine, v => _ui.StartEngine = v.GetValue<bool>());
        Add("stopEngineOnExit", "Stop the engine this program started when the window closes", SettingType.Bool, _ui.StopEngineOnExit, defaults.StopEngineOnExit, v => _ui.StopEngineOnExit = v.GetValue<bool>());
        page.Count();
        return page;
    }
}
