using System.Buffers.Binary;
using SimpleDigi.Protocol;
using Xunit;

namespace SimpleDigi.Tests;

public class FrameTests
{
    private static byte[] Header(byte type, int headerLen, int payload)
    {
        var b = new byte[headerLen + payload];
        b[0] = type;
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(2), (ushort)headerLen);
        BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(4), 7);
        BinaryPrimitives.WriteDoubleLittleEndian(b.AsSpan(8), 1764547215000.5);
        BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(20), 3);
        return b;
    }

    [Fact]
    public void SpectrumRow()
    {
        var b = Header(1, 52, 4);
        b[24] = 1; b[25] = 0xFF; // rfDirection -1
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(26), 4);
        BinaryPrimitives.WriteSingleLittleEndian(b.AsSpan(28), 100f);
        BinaryPrimitives.WriteSingleLittleEndian(b.AsSpan(32), 1f);
        BinaryPrimitives.WriteSingleLittleEndian(b.AsSpan(36), 0f);
        BinaryPrimitives.WriteSingleLittleEndian(b.AsSpan(40), 0.5f);
        BinaryPrimitives.WriteDoubleLittleEndian(b.AsSpan(44), 7_074_000);
        b[52] = 255; b[53] = 0; b[54] = 10; b[55] = 20;
        var r = Assert.IsType<SpectrumRow>(Frames.Parse(b));
        Assert.Equal(7u, r.Header.Seq);
        Assert.Equal(3u, r.Header.Discontinuity);
        Assert.Equal(4, r.Bins.Length);
        Assert.Equal(0, r.LevelDb(0));
        Assert.Equal(-127.5, r.LevelDb(1));
        Assert.Equal(101, r.BinHz(1));
        Assert.Equal(7_074_000 - 1500, r.RfHz(1500));
    }

    /// <summary>Stream 1, the IQ window: signed bins from the centre, refRfHz the centre.</summary>
    [Fact]
    public void WidebandRow()
    {
        var b = Header(1, 52, 3);
        b[18] = 1;
        b[24] = 1; b[25] = 1;
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(26), 3);
        BinaryPrimitives.WriteSingleLittleEndian(b.AsSpan(28), -4500f);
        BinaryPrimitives.WriteSingleLittleEndian(b.AsSpan(32), 1f);
        BinaryPrimitives.WriteSingleLittleEndian(b.AsSpan(40), 0.5f);
        BinaryPrimitives.WriteDoubleLittleEndian(b.AsSpan(44), 14_071_000);
        var r = Assert.IsType<SpectrumRow>(Frames.Parse(b));
        Assert.True(r.IsWideband);
        Assert.Equal(-4498, r.BinHz(2));
        Assert.Equal(14_071_000 - 4498, r.RfHz(r.BinHz(2)));
    }

    [Theory]
    [InlineData("14.074", 14_074_000)]
    [InlineData("14,0715", 14_071_500)]
    [InlineData(" 14074000 ", 14_074_000)]
    [InlineData("7.0385 MHz", 7_038_500)]
    [InlineData("14074123.5", 14_074_123.5)]
    public void FrequenciesAsTyped(string text, double hz)
    {
        Assert.True(Rf.TryParse(text, out var got));
        Assert.Equal(hz, got, 3);
    }

    [Theory]
    [InlineData("")]
    [InlineData("abc")]
    [InlineData("0.005")]      // 5 kHz: below the engine's range
    [InlineData("NaN")]
    public void FrequenciesRefused(string text) => Assert.False(Rf.TryParse(text, out _));

    [Fact]
    public void DraggingTheScaleMovesTheCentreTheOtherWay()
    {
        Assert.Equal("14.071000", Rf.Mhz(14_071_000));
        // The picture pulled 1234 Hz up: the centre goes 1234 Hz down, to 10 Hz steps.
        Assert.Equal(14_069_770, Rf.DragCenter(14_071_000, 1234));
        Assert.Equal(14_072_000, Rf.DragCenter(14_071_000, -1000));
        Assert.Equal(Rf.MinHz, Rf.DragCenter(12_000, 5000));
        // No further than the radio's IQ stream reaches.
        Assert.Equal(14_053_900, Rf.DragCenter(14_071_000, 40_000, minHz: 14_053_900, maxHz: 14_088_100));
        Assert.Equal(14_088_100, Rf.DragCenter(14_071_000, -40_000, minHz: 14_053_900, maxHz: 14_088_100));
    }

    [Fact]
    public void LongerHeaderIsSkipped()
    {
        // A header that grew: the payload starts at headerLen.
        var b = Header(3, 40, 2);
        BinaryPrimitives.WriteUInt32LittleEndian(b.AsSpan(24), 9);
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(28), 5);
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(30), 2);
        b[32] = 2;
        b[40] = 11; b[41] = 22;
        var r = Assert.IsType<ImageRow>(Frames.Parse(b));
        Assert.Equal(9u, r.ImageId);
        Assert.Equal(5, r.Row);
        Assert.Equal(new byte[] { 11, 22 }, r.Pixels);
    }

    [Fact]
    public void UnknownTypesStreamsAndShortFramesAreIgnored()
    {
        Assert.Null(Frames.Parse(Header(9, 24, 0)));
        var s = Header(1, 52, 0); s[24] = 1; s[18] = 2;   // stream 2: reserved
        Assert.Null(Frames.Parse(s));
        var scope = Header(2, 32, 0); scope[18] = 1;      // stream 1 carries spectrum rows only
        Assert.Null(Frames.Parse(scope));
        Assert.Null(Frames.Parse(new byte[10]));
        var img = Header(3, 36, 1); img[32] = 7; // unknown format
        Assert.Null(Frames.Parse(img));
    }

    [Fact]
    public void ScopeXyHasPairs()
    {
        var b = Header(2, 32, 16);
        b[24] = 4;
        BinaryPrimitives.WriteUInt16LittleEndian(b.AsSpan(26), 2);
        for (int i = 0; i < 4; i++) BinaryPrimitives.WriteSingleLittleEndian(b.AsSpan(32 + i * 4), i);
        var r = Assert.IsType<ScopeFrame>(Frames.Parse(b));
        Assert.Equal(new float[] { 0, 1, 2, 3 }, r.Values);
    }
}

public class TextStoreTests
{
    [Fact]
    public void DuplicatesAreDroppedWhicheverWayTheyCome()
    {
        var s = new TextStore();
        Assert.Equal("CQ CQ", s.Add(0, "rx", 100, "CQ CQ").Text);
        Assert.Equal("", s.Add(0, "rx", 100, "CQ CQ").Text);
        // An rx.history reply that overlaps what the events already gave.
        Assert.Equal(" de", s.Add(0, "rx", 102, " CQ de").Text);
        Assert.Equal(108, s.Next(0, "rx"));
        // Channels are separate streams.
        Assert.Equal("x", s.Add(0, "echo", 0, "x").Text);
    }

    [Fact]
    public void GapsAreReported()
    {
        var s = new TextStore();
        s.Add(0, "rx", 0, "abc");
        var a = s.Add(0, "rx", 10, "z");
        Assert.Equal(7, a.Missed);
        Assert.Equal("z", a.Text);
    }

    [Fact]
    public void OffsetsCountCodePoints()
    {
        var s = new TextStore();
        s.Add(0, "rx", 0, "a\U0001F600b"); // 3 code points, 4 UTF-16 units
        Assert.Equal(3, s.Next(0, "rx"));
        Assert.Equal("c", s.Add(0, "rx", 2, "bc").Text);
    }

    [Fact]
    public void ClearedMovesTheMark()
    {
        var s = new TextStore();
        s.Add(0, "rx", 0, "abc");
        s.Cleared(0, "rx", 5);
        Assert.Equal(5, s.Next(0, "rx"));
        Assert.Equal(0, s.Add(0, "rx", 5, "d").Missed);
    }
}

public class MessageStoreTests
{
    [Fact]
    public void ReplacesRemovesTheEarlier()
    {
        var m = new MessageStore();
        Assert.True(m.Add(System.Text.Json.Nodes.JsonNode.Parse("""{"messageId":1,"text":"a"}""")!.AsObject(), out _));
        Assert.False(m.Add(System.Text.Json.Nodes.JsonNode.Parse("""{"messageId":1,"text":"a"}""")!.AsObject(), out _));
        Assert.True(m.Add(System.Text.Json.Nodes.JsonNode.Parse("""{"messageId":2,"replaces":1}""")!.AsObject(), out var r));
        Assert.Equal(1, r);
        Assert.Single(m.All);
        Assert.Equal(2, m.Last);
    }
}
