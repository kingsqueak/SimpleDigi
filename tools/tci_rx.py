#!/usr/bin/env python3
"""tci_rx.py -- record receive audio from a TCI server (Zeus, ExpertSDR3).

RECEIVE ONLY. It sends the stream format and audio_start, the same commands
TCIdigi sends, then only listens. It never sends trx, tune or TX audio.

    tci_rx.py HOST PORT SECONDS out48k.wav
"""
import base64, os, socket, struct, sys, time, wave

host, port, secs, out = sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
s = socket.create_connection((host, port), timeout=5)
key = base64.b64encode(os.urandom(16)).decode()
s.sendall(("GET / HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
           "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (host, port, key)).encode())
buf = b""
while b"\r\n\r\n" not in buf:
    buf += s.recv(4096)
head, buf = buf.split(b"\r\n\r\n", 1)
if b" 101 " not in head.split(b"\r\n")[0]:
    sys.exit("no websocket upgrade: %r" % head[:80])

def send_text(t):
    p = t.encode(); mask = os.urandom(4)
    hdr = bytes([0x81, 0x80 | len(p)]) if len(p) < 126 else bytes([0x81, 0xFE]) + struct.pack(">H", len(p))
    s.sendall(hdr + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(p)))

def frames():
    global buf
    while True:
        while True:
            if len(buf) >= 2:
                op, ln, off = buf[0] & 0x0F, buf[1] & 0x7F, 2
                if ln == 126 and len(buf) >= 4: ln, off = struct.unpack(">H", buf[2:4])[0], 4
                elif ln == 127 and len(buf) >= 10: ln, off = struct.unpack(">Q", buf[2:10])[0], 10
                elif ln >= 126: ln = None
                if ln is not None and len(buf) >= off + ln:
                    p, buf = buf[off:off + ln], buf[off + ln:]
                    yield op, p
                    continue
            break
        d = s.recv(65536)
        if not d: return
        buf += d

s.settimeout(10)
info, pcm, rate, started, t_end, sent = {}, bytearray(), 0, False, None, False
for op, p in frames():
    if op == 1:
        for cmd in p.decode("latin-1").strip().split(";"):
            if not cmd: continue
            name = cmd.split(":")[0].lower()
            if name in ("device", "protocol", "vfo", "dds", "modulation", "trx", "rx_filter_band", "audio_samplerate"):
                info[cmd.lower() if name in ("vfo",) else name] = cmd
            if name == "ready" and not sent:
                send_text("audio_samplerate:48000;audio_stream_sample_type:float32;audio_stream_channels:2;")
                send_text("audio_start:0;")
                sent = True
    elif op == 2 and len(p) >= 64:
        h = struct.unpack("<16I", p[:64])
        if h[6] != 1: continue                      # RX audio only
        if not started:
            started, rate, t_end = True, h[1], time.time() + secs
            print("stream: rate %d format %d channels-field %d length %d" % (h[1], h[2], h[7], h[5]), file=sys.stderr)
            fmt = h[2]
        pcm += p[64:]
        if time.time() >= t_end: break
    elif op == 9:
        s.sendall(bytes([0x8A, 0x80]) + os.urandom(4))
    if not sent and time.time() > 0 and len(info) and False: pass
try: send_text("audio_stop:0;")
except OSError: pass
s.close()
for k in sorted(info): print(info[k], file=sys.stderr)
if not pcm: sys.exit("no audio received")
if fmt != 3: sys.exit("unexpected sample format %d" % fmt)
n = len(pcm) // 8                                  # float32 stereo frames
left = struct.unpack("<%df" % (n * 2), bytes(pcm[:n * 8]))[0::2]
peak = max(1e-9, max(abs(x) for x in left))
print("%.1f s, peak %.4f" % (n / rate, peak), file=sys.stderr)
g = min(1.0, 0.5 / peak) if peak > 1.0 else 1.0
w = wave.open(out, "wb"); w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
w.writeframes(struct.pack("<%dh" % n, *[max(-32768, min(32767, int(x * g * 32767))) for x in left]))
w.close()
