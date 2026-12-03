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
    private const string ModemNote = "A change is sent to the engine at once, and the running modem starts again with it.";
    private const string EngineNote =
        "What the engine starts with. Mode, carrier and audio source follow what you do in the main window; " +
        "changing them here changes the settings file, not the running engine. Port and bind take effect at the next start.";
    private const string UiNote = "This program's own settings. They take effect the next time SimpleDigi starts.";

    private readonly UiSettings _ui;
    private readonly Func<string, JsonNode, Task<string?>> _setEngine;
    private readonly Dictionary<string, SettingItem> _byKey = [];
    private string? _wanted;

    public ObservableCollection<SettingsPageVm> Pages { get; } = [];
    public ObservableCollection<SettingItem> Shown { get; } = [];

    [ObservableProperty] private SettingsPageVm? _selectedPage;
    [ObservableProperty] private string _search = "";
    [ObservableProperty] private string _heading = "";
    [ObservableProperty] private string _note = "";
    [ObservableProperty] private string _status = "";
    [ObservableProperty] private bool _searching;

    /// <param name="setEngine">Sends <c>settings.set</c>; the refusal's text, or null when accepted.</param>
    public SettingsViewModel(UiSettings ui, Func<string, JsonNode, Task<string?>> setEngine)
    {
        _ui = ui;
        _setEngine = setEngine;
        Load(null, canEdit: false, "Not connected to the engine: its settings are not shown.");
    }

    /// <summary>Build the pages again from a new list (at opening, and after a reconnect).</summary>
    public void Load(SettingsList? list, bool canEdit, string status)
    {
        var keep = SelectedPage?.Id ?? _wanted;
        Pages.Clear();
        _byKey.Clear();
        Pages.Add(BuildUiPage());
        if (list != null)
            foreach (var p in list.Pages)
            {
                var page = new SettingsPageVm(p.Id, p.Title, p.Id == "engine" ? EngineNote : ModemNote);
                foreach (var s in list.On(p.Id))
                {
                    var item = new SettingItem(s, p.Title, (i, v) => _setEngine(i.Key, v)) { CanEdit = canEdit };
                    item.PropertyChanged += (_, e) => { if (e.PropertyName == nameof(SettingItem.IsModified)) page.Count(); };
                    page.Items.Add(item);
                    _byKey[s.Key] = item;
                }
                if (page.Items.Count == 0) continue;
                page.Count();
                Pages.Add(page);
            }
        Status = status;
        SelectedPage = Pages.FirstOrDefault(p => p.Id == keep) ?? Pages.FirstOrDefault(p => p.Id == SettingsList.General) ?? Pages[0];
        Refresh();
    }

    /// <summary>Open on this page (a modem's) when there is one.</summary>
    public void Want(string? pageId)
    {
        _wanted = pageId;
        if (Pages.FirstOrDefault(p => p.Id == pageId) is { } p) SelectedPage = p;
    }

    /// <summary>A <c>settings</c> event: this or another client changed a setting.</summary>
    public void OnChanged(string key, JsonNode? value)
    {
        if (_byKey.TryGetValue(key, out var item)) item.Show(value);
    }

    partial void OnSelectedPageChanged(SettingsPageVm? value)
    {
        if (value != null && Search.Length > 0) Search = "";
        else Refresh();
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
