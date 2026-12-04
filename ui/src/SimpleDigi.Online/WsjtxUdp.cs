using System.Buffers.Binary;
using System.Globalization;
using System.Net;
using System.Net.Sockets;
using System.Text;
using SimpleDigi.Logbook;

namespace SimpleDigi.Online;

/// <summary>
/// WSJT-X's UDP messages for a logged contact (WSJT-X's NetworkMessage.hpp,
/// schema 2): "QSO Logged" (type 5) and "Logged ADIF" (type 12), sent one after
/// the other as WSJT-X sends them. Log4OM, MacLoggerDX, N1MM, Wavelog's and
/// Cloudlog's gateways and GridTracker all listen for these; each uses one of
/// the two, as it does for WSJT-X. The default is WSJT-X's own, 127.0.0.1 port
/// 2237; a multicast group works too.
/// </summary>
public sealed class WsjtxUdp : IDisposable
{
    public const uint Magic = 0xadbccbda;
    public const uint Schema = 2;
    public const int DefaultPort = 2237;
    /// <summary>The id loggers show for this sender (WSJT-X's own is "WSJT-X").</summary>
    public string Id { get; set; } = "SimpleDigi";
    public string ProgramVersion { get; set; } = "0";

    private UdpClient? _udp;

    /// <summary>Sends both messages for one contact. Throws <see cref="SocketException"/>
    /// when the address cannot be reached (an unknown host name and the like).</summary>
    public async Task SendLoggedAsync(string host, int port, AdifRecord r, CancellationToken ct = default)
    {
        var addr = await Resolve(host, ct);
        _udp ??= NewSocket(addr);
        if (_udp.Client.AddressFamily != addr.AddressFamily) { _udp.Dispose(); _udp = NewSocket(addr); }
        var to = new IPEndPoint(addr, port);
        await _udp.SendAsync(QsoLogged(r), to, ct);
        await _udp.SendAsync(LoggedAdif(r), to, ct);
    }

    private static UdpClient NewSocket(IPAddress a)
    {
        var u = new UdpClient(a.AddressFamily);
        if (IsMulticast(a)) u.Client.SetSocketOption(a.AddressFamily == AddressFamily.InterNetwork ? SocketOptionLevel.IP : SocketOptionLevel.IPv6,
            SocketOptionName.MulticastTimeToLive, 1);
        return u;
    }

    private static bool IsMulticast(IPAddress a) =>
        a.AddressFamily == AddressFamily.InterNetworkV6 ? a.IsIPv6Multicast : (a.GetAddressBytes()[0] & 0xf0) == 0xe0;

    private static async Task<IPAddress> Resolve(string host, CancellationToken ct)
    {
        host = host.Trim();
        if (host.Length == 0 || host.Equals("localhost", StringComparison.OrdinalIgnoreCase)) return IPAddress.Loopback;
        if (IPAddress.TryParse(host, out var a)) return a;
        var all = await Dns.GetHostAddressesAsync(host, ct);
        return all.FirstOrDefault(x => x.AddressFamily == AddressFamily.InterNetwork) ?? all.First();
    }

    /// <summary>Type 5, "QSO Logged": the contact as fields.</summary>
    public byte[] QsoLogged(AdifRecord r)
    {
        var w = new Writer();
        w.Header(5);
        w.Utf8(Id);
        w.DateTime(Adif.ParseDateTime(r["QSO_DATE_OFF"].Length > 0 ? r["QSO_DATE_OFF"] : r["QSO_DATE"], r["TIME_OFF"]) ?? r.TimeOn);
        w.Utf8(r.Call);
        w.Utf8(r["GRIDSQUARE"]);
        w.U64(r.FreqMhz is { } f ? (ulong)Math.Round(f * 1e6) : 0);
        w.Utf8(r.ModeShown);
        w.Utf8(r["RST_SENT"]);
        w.Utf8(r["RST_RCVD"]);
        w.Utf8(r["TX_PWR"]);
        w.Utf8(r["COMMENT"].Length > 0 ? r["COMMENT"] : r["NOTES"]);
        w.Utf8(r["NAME"]);
        w.DateTime(r.TimeOn);
        w.Utf8(r["OPERATOR"]);
        w.Utf8(r["STATION_CALLSIGN"]);
        w.Utf8(r["MY_GRIDSQUARE"]);
        w.Utf8(r["STX_STRING"].Length > 0 ? r["STX_STRING"] : r["STX"]);
        w.Utf8(r["SRX_STRING"].Length > 0 ? r["SRX_STRING"] : r["SRX"]);
        w.Utf8(r["PROP_MODE"]);
        return w.ToArray();
    }

    /// <summary>Type 12, "Logged ADIF": a header and the one record, as WSJT-X writes it.</summary>
    public byte[] LoggedAdif(AdifRecord r)
    {
        var w = new Writer();
        w.Header(12);
        w.Utf8(Id);
        w.Utf8(AdifText(r));
        return w.ToArray();
    }

    public string AdifText(AdifRecord r) =>
        $"\n<adif_ver:{Adif.Version.Length}>{Adif.Version}\n<programid:{Id.Length}>{Id}\n" +
        $"<programversion:{ProgramVersion.Length}>{ProgramVersion}\n<EOH>\n" + Adif.Write(r);

    public void Dispose() => _udp?.Dispose();

    /// <summary>Qt's QDataStream as WSJT-X uses it: big-endian, a QByteArray as its
    /// length and bytes (0xffffffff for a null one), a QDateTime as the Julian day,
    /// milliseconds since midnight and the time spec (1, UTC).</summary>
    private sealed class Writer
    {
        private readonly MemoryStream _m = new();

        public void Header(uint type) { U32(Magic); U32(Schema); U32(type); }

        public void U32(uint v)
        {
            Span<byte> b = stackalloc byte[4];
            BinaryPrimitives.WriteUInt32BigEndian(b, v);
            _m.Write(b);
        }

        public void U64(ulong v)
        {
            Span<byte> b = stackalloc byte[8];
            BinaryPrimitives.WriteUInt64BigEndian(b, v);
            _m.Write(b);
        }

        public void Utf8(string s)
        {
            var b = Encoding.UTF8.GetBytes(s);
            U32((uint)b.Length);
            _m.Write(b);
        }

        public void DateTime(DateTime? t)
        {
            if (t is not { } d)
            {
                // A null QDateTime: Julian day 0, time -1 (0xffffffff), UTC.
                U64(0); U32(0xffffffff); _m.WriteByte(1);
                return;
            }
            long jd = (long)(d.Date - new DateTime(1970, 1, 1)).TotalDays + 2440588;
            U64((ulong)jd);
            U32((uint)d.TimeOfDay.TotalMilliseconds);
            _m.WriteByte(1);
        }

        public byte[] ToArray() => _m.ToArray();
    }
}
