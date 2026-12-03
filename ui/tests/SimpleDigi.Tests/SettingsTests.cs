using System.Text.Json.Nodes;
using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>The reply to settings.list, as the settings window reads it.</summary>
public class SettingsListTests
{
    private static SettingsList Parse(string json) => SettingsList.Parse(JsonNode.Parse(json)!.AsObject());

    [Fact]
    public void PagesAndSettingsComeFromTheReply()
    {
        var l = Parse("""
            {"reply":"settings.list","ok":true,
             "pages":[{"id":"engine","title":"Engine"},{"id":"general","title":"All modes"},{"id":"rtty","title":"RTTY"}],
             "settings":[
              {"key":"engine.port","type":"int","value":52701,"default":52701,"doc":"Port","group":"engine"},
              {"key":"modem.rtty_shift","type":"int","value":3,"default":3,"doc":"Shift","group":"rtty",
               "choices":[{"value":0,"label":"23 Hz"},{"value":3,"label":"170 Hz"}]},
              {"key":"modem.confirmExit","type":"bool","value":true,"default":true,"doc":"","group":"unused"},
              {"key":"modem.later","type":"colour","value":"red","default":"red","doc":"","group":"rtty"},
              {"key":"modem.newmodem_x","type":"double","value":1.5,"default":1,"doc":"X","group":"newmodem"}]}
            """);
        // A page the engine did not list is added; unused is never a page.
        Assert.Equal(["engine", "general", "rtty", "newmodem"], l.Pages.Select(p => p.Id));
        Assert.Equal("NEWMODEM", l.Pages[3].Title);
        // A type this client does not know is left out.
        Assert.Equal(["modem.rtty_shift"], l.On("rtty").Select(s => s.Key));
        var shift = l.On("rtty").Single();
        Assert.Equal("rtty_shift", shift.Name);
        Assert.Equal("170 Hz", shift.Choices.Single(c => SettingsList.Same(c.Value, shift.Value)).Label);
        Assert.Empty(l.On("unused").Where(s => l.Pages.Any(p => p.Id == s.Group)));
    }

    [Fact]
    public void LabelHelpLimitsAndUsualRange()
    {
        var l = Parse("""
            {"settings":[
              {"key":"modem.CWspeed","type":"double","value":18,"default":18,"label":"Sending speed","doc":"How fast you send.",
               "group":"cw","unit":"WPM","min":5,"max":100,"common":[15,30]},
              {"key":"modem.old","type":"int","value":1,"default":1,"doc":"An older engine's one line","group":"cw"}]}
            """);
        var speed = l.Settings[0];
        Assert.Equal("Sending speed", speed.Label);
        Assert.Equal("WPM", speed.Unit);
        Assert.Equal((5.0, 100.0, 15.0, 30.0), (speed.Min, speed.Max, speed.CommonLow, speed.CommonHigh));
        Assert.Null(SettingsList.OutOfLimits(speed, JsonValue.Create(40)));
        Assert.Equal("From 5 to 100 WPM", SettingsList.OutOfLimits(speed, JsonValue.Create(120)));
        Assert.Null(SettingsList.Unusual(speed, JsonValue.Create(25)));
        Assert.Equal("Unusual value: most stations use 15 to 30 WPM.", SettingsList.Unusual(speed, JsonValue.Create(40)));
        // An engine before S4h: no label, and its doc line is the title.
        var old = l.Settings[1];
        Assert.Equal("", old.Label);
        Assert.Null(old.Min);
        Assert.Null(SettingsList.Unusual(old, JsonValue.Create(999)));
    }

    [Fact]
    public void AnOlderEngineWithoutGroupsStillShowsItsSettings()
    {
        var l = Parse("""{"settings":[{"key":"modem.a","type":"bool","value":true,"default":false,"doc":"A"}]}""");
        Assert.Equal([SettingsList.General], l.Pages.Select(p => p.Id));
        Assert.Single(l.On(SettingsList.General));
    }

    [Theory]
    [InlineData(SettingType.Int, " 170 ", "170")]
    [InlineData(SettingType.Int, "-3", "-3")]
    [InlineData(SettingType.Double, "2,5", "2.5")]
    [InlineData(SettingType.Double, "1e3", "1000")]
    [InlineData(SettingType.String, " N0CALL ", "N0CALL")]
    public void TextBecomesAValueOfTheType(SettingType type, string typed, string shown)
    {
        var v = SettingsList.FromText(type, typed, out var error);
        Assert.Null(error);
        Assert.Equal(shown, SettingsList.Format(v));
    }

    [Theory]
    [InlineData(SettingType.Int, "2.5")]
    [InlineData(SettingType.Int, "abc")]
    [InlineData(SettingType.Int, "99999999999")]
    [InlineData(SettingType.Double, "NaN")]
    [InlineData(SettingType.Double, "")]
    public void WhatIsNotAValueIsRefusedHere(SettingType type, string typed)
    {
        Assert.Null(SettingsList.FromText(type, typed, out var error));
        Assert.NotNull(error);
    }

    [Fact]
    public void NumbersCompareByValue()
    {
        Assert.True(SettingsList.Same(JsonNode.Parse("3"), JsonNode.Parse("3.0")));
        Assert.False(SettingsList.Same(JsonNode.Parse("3"), JsonNode.Parse("4")));
        Assert.False(SettingsList.Same(JsonNode.Parse("\"\""), null));
        Assert.True(SettingsList.Same(JsonNode.Parse("\"a\""), JsonNode.Parse("\"a\"")));
    }
}
