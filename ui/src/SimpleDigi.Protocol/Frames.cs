using System.Buffers.Binary;

namespace SimpleDigi.Protocol;

/// <summary>The 24 bytes every binary frame starts with (PROTOCOL.md, "Binary frames").</summary>
public readonly record struct FrameHeader(
    byte Type, byte Flags, ushort HeaderLen, uint Seq, double TimeMs,
    ushort Decoder, byte Stream, uint Discontinuity)
{
    public const int Size = 24;

    public static bool TryRead(ReadOnlySpan<byte> b, out FrameHeader h)
    {
        h = default;
        if (b.Length < Size) return false;
        h = new FrameHeader(
            b[0], b[1],
            BinaryPrimitives.ReadUInt16LittleEndian(b[2..]),
            BinaryPrimitives.ReadUInt32LittleEndian(b[4..]),
            BinaryPrimitives.ReadDoubleLittleEndian(b[8..]),
            BinaryPrimitives.ReadUInt16LittleEndian(b[16..]),
            b[18],
            BinaryPrimitives.ReadUInt32LittleEndian(b[20..]));
        // headerLen counts the common header; a shorter one is a broken frame.
        return h.HeaderLen >= Size && h.HeaderLen <= b.Length;
    }
}

/// <summary>Type 1. One byte per bin; level in dBFS = RefDb - (255 - value) * DbPerStep.</summary>
public sealed class SpectrumRow
{
    public FrameHeader Header { get; init; }
    public byte Format { get; init; }
    public sbyte RfDirection { get; init; }
    public float StartHz { get; init; }
    public float HzPerBin { get; init; }
    public float RefDb { get; init; }
    public float DbPerStep { get; init; }
    public double RefRfHz { get; init; }
    public byte[] Bins { get; init; } = [];

    /// <summary>Stream 1: the IQ window, a 9 kHz piece of the radio's stream around RefRfHz.
    /// StartHz and BinHz are then signed, from the centre.</summary>
    public bool IsWideband => Header.Stream == 1;

    /// <summary>Flags bit 0: the row shows the signal being transmitted, and is
    /// empty elsewhere; it says nothing about the noise floor.</summary>
    public bool IsTransmit => (Header.Flags & 1) != 0;

    public double BinHz(int i) => StartHz + i * HzPerBin;
    public double LevelDb(int i) => RefDb - (255 - Bins[i]) * DbPerStep;

    /// <summary>Frequency on the air of an audio offset, or null when the dial is not known.</summary>
    public double? RfHz(double audioHz) =>
        RfDirection == 0 || RefRfHz == 0 ? null : RefRfHz + RfDirection * audioHz;
}

/// <summary>Type 2. Kind 1 phase, 2 trace, 3 video, 4 xy (pairs).</summary>
public sealed class ScopeFrame
{
    public FrameHeader Header { get; init; }
    public byte Kind { get; init; }
    public byte ScopeFlags { get; init; }
    public float[] Values { get; init; } = [];
}

/// <summary>Type 3. Format 1 rgb8 (3 bytes a pixel), 2 gray8.</summary>
public sealed class ImageRow
{
    public FrameHeader Header { get; init; }
    public uint ImageId { get; init; }
    public ushort Row { get; init; }
    public ushort Width { get; init; }
    public byte Format { get; init; }
    public byte[] Pixels { get; init; } = [];

    public int BytesPerPixel => Format == 1 ? 3 : 1;
}

public static class Frames
{
    /// <summary>Parses one binary frame. Returns null for a type, stream or format
    /// this client does not know, and for a frame that is too short: those are
    /// ignored, as the compatibility rules say.</summary>
    public static object? Parse(ReadOnlySpan<byte> b)
    {
        if (!FrameHeader.TryRead(b, out var h)) return null;
        // Stream 1 is the IQ window (spectrum rows only); other streams are reserved.
        if (h.Stream != 0 && !(h.Stream == 1 && h.Type == 1)) return null;
        var p = b[h.HeaderLen..];
        switch (h.Type)
        {
            case 1:
            {
                if (h.HeaderLen < 52) return null;
                byte format = b[24];
                if (format != 1) return null;
                int bins = BinaryPrimitives.ReadUInt16LittleEndian(b[26..]);
                if (p.Length < bins) return null;
                return new SpectrumRow
                {
                    Header = h,
                    Format = format,
                    RfDirection = (sbyte)b[25],
                    StartHz = BinaryPrimitives.ReadSingleLittleEndian(b[28..]),
                    HzPerBin = BinaryPrimitives.ReadSingleLittleEndian(b[32..]),
                    RefDb = BinaryPrimitives.ReadSingleLittleEndian(b[36..]),
                    DbPerStep = BinaryPrimitives.ReadSingleLittleEndian(b[40..]),
                    RefRfHz = BinaryPrimitives.ReadDoubleLittleEndian(b[44..]),
                    Bins = p[..bins].ToArray(),
                };
            }
            case 2:
            {
                if (h.HeaderLen < 32) return null;
                byte kind = b[24];
                int count = BinaryPrimitives.ReadUInt16LittleEndian(b[26..]);
                int n = kind == 4 ? count * 2 : count;
                if (p.Length < n * 4) return null;
                var v = new float[n];
                for (int i = 0; i < n; i++) v[i] = BinaryPrimitives.ReadSingleLittleEndian(p[(i * 4)..]);
                return new ScopeFrame { Header = h, Kind = kind, ScopeFlags = b[25], Values = v };
            }
            case 3:
            {
                if (h.HeaderLen < 36) return null;
                byte format = b[32];
                if (format is not (1 or 2)) return null;
                int width = BinaryPrimitives.ReadUInt16LittleEndian(b[30..]);
                int bytes = width * (format == 1 ? 3 : 1);
                if (p.Length < bytes) return null;
                return new ImageRow
                {
                    Header = h,
                    ImageId = BinaryPrimitives.ReadUInt32LittleEndian(b[24..]),
                    Row = BinaryPrimitives.ReadUInt16LittleEndian(b[28..]),
                    Width = (ushort)width,
                    Format = format,
                    Pixels = p[..bytes].ToArray(),
                };
            }
            default:
                return null;
        }
    }
}
