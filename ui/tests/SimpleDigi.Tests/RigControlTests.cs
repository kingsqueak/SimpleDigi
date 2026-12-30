using System.Text.Json.Nodes;
using SimpleDigi.Protocol;
using SimpleDigi.ViewModels;
using Xunit;

namespace SimpleDigi.Tests;

public class RigControlTests
{
    private static SettingsList SampleList(string rigControl = "none", string pttMethod = "vox", int model = 0) =>
        SettingsList.Parse(JsonNode.Parse($$"""
            {
              "pages": [{"id":"engine","title":"Engine"}],
              "settings": [
                {"key":"engine.rigControl","type":"string","value":"{{rigControl}}","default":"none","group":"engine",
                 "choices":[{"value":"none","label":"None"},{"value":"hamlib","label":"Hamlib"},{"value":"rigctld","label":"rigctld"},{"value":"flrig","label":"flrig"}]},
                {"key":"engine.rigHamlibModel","type":"int","value":{{model}},"default":0,"group":"engine"},
                {"key":"engine.rigSerialPort","type":"string","value":"","default":"","group":"engine"},
                {"key":"engine.rigBaud","type":"int","value":115200,"default":115200,"group":"engine"},
                {"key":"engine.rigHamlibConf","type":"string","value":"","default":"","group":"engine"},
                {"key":"engine.rigctldPath","type":"string","value":"","default":"","group":"engine"},
                {"key":"engine.rigctldHost","type":"string","value":"127.0.0.1","default":"127.0.0.1","group":"engine"},
                {"key":"engine.rigctldPort","type":"int","value":4532,"default":4532,"group":"engine"},
                {"key":"engine.flrigHost","type":"string","value":"127.0.0.1","default":"127.0.0.1","group":"engine"},
                {"key":"engine.flrigPort","type":"int","value":12345,"default":12345,"group":"engine"},
                {"key":"engine.pttMethod","type":"string","value":"{{pttMethod}}","default":"vox","group":"engine",
                 "choices":[{"value":"vox","label":"VOX"},{"value":"rigctld","label":"CAT"},{"value":"rts","label":"RTS"},{"value":"dtr","label":"DTR"}]},
                {"key":"engine.pttPort","type":"string","value":"","default":"","group":"engine"},
                {"key":"engine.pttDelayMs","type":"int","value":50,"default":50,"group":"engine"}
              ]
            }
            """)!.AsObject());

    [Theory]
    [InlineData("Kenwood TS-590SG (2037)", false, 2037)]
    [InlineData("Hamlib Dummy (1)", false, 1)]
    [InlineData("Icom IC-7300 (3073)  ", false, 3073)]
    [InlineData("2037", false, null)]
    [InlineData("2037", true, 2037)]
    [InlineData("0", true, 0)]
    [InlineData("IC-7300", true, null)]
    [InlineData("", true, null)]
    public void ParsesHamlibModelId(string text, bool allowBare, int? expected)
    {
        Assert.Equal(expected, SettingsViewModel.ParseHamlibModelId(text, allowBare));
    }

    [Fact]
    public void RigPageIsShownAndTracksKindVisibilityAndStatus()
    {
        var sent = new List<(string Key, string Value)>();
        var vm = new SettingsViewModel(new UiSettings(), (k, v) =>
        {
            sent.Add((k, v.ToJsonString()));
            return Task.FromResult<string?>(null);
        });

        vm.Load(SampleList("hamlib", "rts", 2037), canEdit: true, "");
        Assert.Contains(vm.Pages, p => p.Id == SettingsViewModel.RigPage && p.Title == "Rig Control");

        vm.Want(SettingsViewModel.RigPage);
        Assert.True(vm.ShowRigPage);
        Assert.False(vm.ShowSettingsList);
        Assert.True(vm.RigIsHamlib);
        Assert.False(vm.RigIsRigctld);
        Assert.False(vm.RigIsFlrig);
        Assert.True(vm.PttNeedsPort);
        Assert.Equal(2037, vm.RigHamlibModel);

        // Modified count on Rig Control sidebar badge counts the 3 non-default settings (rigControl, rigHamlibModel, pttMethod).
        Assert.Equal(3, vm.Pages.First(p => p.Id == SettingsViewModel.RigPage).Modified);

        // Runtime status updates accurately across audio/rig states.
        vm.UpdateRigRuntime("none", "closed", false, "hamlib", "off", "", 0, "", false, "");
        Assert.True(vm.RigStateOff);
        Assert.Contains("sound card", vm.RigStateText);

        vm.UpdateRigRuntime("soundcard", "running", true, "hamlib", "connected", "Kenwood TS-590SG", 14070000, "PKTUSB", false, "");
        Assert.True(vm.RigStateOk);
        Assert.Equal("Connected", vm.RigStateText);
        Assert.Contains("14.070000 MHz", vm.RigDetailText);
        Assert.Contains("Kenwood TS-590SG", vm.RigDetailText);

        vm.UpdateRigRuntime("soundcard", "running", false, "hamlib", "notAnswering", "", 0, "", false, "rigctld timeout");
        Assert.True(vm.RigStateWarn);
        Assert.Contains("rigctld timeout", vm.RigDetailText);

        // Switching to flrig updates visibility and sends engine.rigControl.
        vm.RigKindIndex = 3;
        Assert.True(vm.RigIsFlrig);
        Assert.False(vm.RigIsHamlib);
        Assert.Contains(sent, x => x.Key == "engine.rigControl" && x.Value == "\"flrig\"");

        // Searching hides custom Rig Control page and shows the search results list.
        vm.Search = "squelch";
        Assert.False(vm.ShowRigPage);
        Assert.True(vm.ShowSettingsList);
    }

    [Fact]
    public void CatPttWithNoneShowsFallbackNote()
    {
        var vm = new SettingsViewModel(new UiSettings(), (_, _) => Task.FromResult<string?>(null));
        vm.Load(SampleList("none", "rigctld"), canEdit: true, "");
        Assert.True(vm.ShowCatPttFallbackNote);
        vm.RigKindIndex = 2; // rigctld
        Assert.False(vm.ShowCatPttFallbackNote);
    }
}
