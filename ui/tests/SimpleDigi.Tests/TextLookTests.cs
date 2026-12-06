using System.Text.Json;
using Xunit;

namespace SimpleDigi.Tests;

/// <summary>The colours and fonts of the received text and the transmit box, as kept in ui.json.</summary>
public class TextLookTests
{
    private static IEnumerable<string> Colours(TextLook l) =>
    [
        l.RxBackground, l.RxText, l.RxSent, l.RxControl, l.RxSecondary, l.RxNote, l.RxCall, l.RxAlert,
        l.TxBackground, l.TxText, l.Selection,
    ];

    [Fact]
    public void DefaultsAreSimpleDigisDarkColours()
    {
        var l = new TextLook();
        Assert.All(Colours(l), c => Assert.True(TextLook.IsColour(c), c));
        Assert.Equal("#171A21", l.RxBackground);   // the panel colour the pane had before
        Assert.Equal("", l.RxFont);
        Assert.Equal(14, l.RxSize);
        Assert.Equal(14, l.TxSize);
    }

    [Fact]
    public void EveryPresetSetsEveryColourAndLeavesTheFonts()
    {
        foreach (var p in TextLook.Presets)
        {
            var l = new TextLook { RxFont = "Courier New", RxSize = 20, TxFont = "Monaco", TxSize = 11 };
            // start from colours no preset uses, so a colour a preset forgets shows
            l.RxBackground = l.RxText = l.RxSent = l.RxControl = l.RxSecondary = l.RxNote = l.RxCall = l.RxAlert =
                l.TxBackground = l.TxText = l.Selection = "#123456";
            p.Apply(l);
            Assert.All(Colours(l), c => Assert.True(TextLook.IsColour(c) && c != "#123456", $"{p.Name}: {c}"));
            Assert.Equal(("Courier New", 20.0, "Monaco", 11.0), (l.RxFont, l.RxSize, l.TxFont, l.TxSize));
            Assert.True(p.Tip.Length > 0);
        }
        // fldigi's own colours: black on cream and on pale blue, sent text red
        var f = new TextLook();
        TextLook.Presets.Single(p => p.Name == "fldigi light").Apply(f);
        Assert.Equal(("#FFF2BE", "#C8EBEB", "#000000", "#FF0000"), (f.RxBackground, f.TxBackground, f.RxText, f.RxSent));
        // and the dark one puts SimpleDigi's back
        TextLook.Presets[0].Apply(f);
        Assert.Equal(Colours(new TextLook()), Colours(f));
    }

    [Fact]
    public void ABadValueGoesBackToItsDefault()
    {
        var l = JsonSerializer.Deserialize<TextLook>("""
            {"RxBackground":"cream","RxText":"#00ff00","TxText":null,"RxSize":500,"TxSize":2,"RxFont":null,"Selection":"#12345"}
            """)!;
        l.Normalise();
        var d = new TextLook();
        Assert.Equal(d.RxBackground, l.RxBackground);
        Assert.Equal("#00FF00", l.RxText);
        Assert.Equal(d.TxText, l.TxText);
        Assert.Equal(d.Selection, l.Selection);
        Assert.Equal(TextLook.MaxSize, l.RxSize);
        Assert.Equal(TextLook.MinSize, l.TxSize);
        Assert.Equal("", l.RxFont);
    }

    [Fact]
    public void ItIsKeptAsWritten()
    {
        var l = new TextLook { RxBackground = "#FFF2BE", RxFont = "Courier New", TxSize = 18 };
        var back = JsonSerializer.Deserialize<TextLook>(JsonSerializer.Serialize(l))!;
        back.Normalise();
        Assert.Equal(("#FFF2BE", "Courier New", 18.0), (back.RxBackground, back.RxFont, back.TxSize));
        // an older ui.json has no look at all: everything as SimpleDigi comes
        var none = JsonSerializer.Deserialize<TextLook>("{}")!;
        none.Normalise();
        Assert.Equal(Colours(new TextLook()), Colours(none));
    }
}
