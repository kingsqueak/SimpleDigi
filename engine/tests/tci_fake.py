#!/usr/bin/env python3
# tci_fake.py -- a stand-in TCI server for silent tests
# Copyright (C) 2026
# This file is part of fldigi. GPL-3.0-or-later.
"""A minimal TCI 2.x server on localhost, standard library only.

It lets TCIdigi or simpledigi-engine run with no radio and no sound card.
TX audio that the client sends back for each TX_CHRONO is recorded in
memory, and RX audio is streamed from a WAV file or silence. Nothing is
played on the computer and nothing reaches a radio.

For the engine's transmit tests (engine/tests/e2e.py) it also:
  - keeps a log of every PTT change with its time (ptt_log), and why;
  - stops transmitting when the client that asked for it disconnects, as a
    TCI server does, and logs that as "trx off (client gone)";
  - can ask for transmit audio as fast as the client supplies it
    (pace="asap": the next TX_CHRONO goes out when the answer to the last
    one arrives), so a test of a slow mode does not take the mode's real
    time. The audio itself is the same as in real time;
  - can stop asking for audio while keyed (chrono_enabled = False), to act
    as a radio that has stopped listening;
  - can stop reading its socket altogether (reading = False), to act as a
    radio whose program has hung: the client's sends then fill the socket
    (quickly, with a small rcvbuf) and nothing the client says is heard. It
    notices that the client reset the connection when its own next send fails;
  - can read slowly (read_rate, bytes a second), as a radio on a slow link:
    with a small rcvbuf the client's transmit audio then queues on its side;
  - can send a burst of WebSocket pings (flood_pings), each of which the
    client must answer, to fill the client's queue towards the radio;
  - can go on transmitting when the client that keyed it is gone
    (keep_keyed_when_gone = True), as a radio that does not drop transmit for
    a lost client; it then says "trx:0,true" to the next one in its greeting.

IQ (the engine's wideband input, docs/INTERFACE.md section 3b): after
iq_start it streams the receiver's IQ at 48 kHz around its DDC centre
(dds, apart from the VFO, as ExpertSDR3 has them). What is in the stream is
a list of signals placed by RF frequency (add_tone, add_audio: a recording
of real audio, its band around one audio frequency moved to an RF
frequency), a little noise, and nothing else. iq_swapped = True sends Q
before I, as a source off the usual convention does. key_vfo records the
VFO at every key, so a test can work out the frequency a transmission went
out on; ignore_vfo = True acts as a radio that does not take VFO changes.

Audio on the wire is 48 kHz float32 stereo, 2048 frames per block, one
block every 42.67 ms in real time. TX_CHRONO asks for the same block size.

As a library (see gen_corpus.py):

    srv = FakeTci(port=50701); srv.start()
    srv.start_recording(); ...; samples = srv.stop_recording()

From the shell, to feed a WAV to TCIdigi as receive audio:

    tci_fake.py --port 50701 --play clip.wav [--loop]
"""

import argparse
import array
import base64
import hashlib
import socket
import struct
import sys
import threading
import time
import wave

RATE = 48000
BLOCK = 2048
CATCH_UP = 0.5      # seconds of lateness the pump makes up
IQ_STREAM, RX_AUDIO, TX_AUDIO, TX_CHRONO = 0, 1, 2, 3
IF_LIMIT = 24000   # the VFO stays within this of the DDC centre; beyond it the centre follows
FLOAT32 = 3
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"

GREETING = (
    "protocol:ExpertSDR3,2.0;device:SunSDR2PRO;receive_only:false;"
    "trx_count:1;channels_count:2;vfo_limits:10000,30000000;"
    "if_limits:-24000,24000;"
    "modulations_list:AM,SAM,DSB,LSB,USB,CW,NFM,DIGL,DIGU,WFM,DRM;"
    "vfo:0,0,14070000;dds:0,14071000;modulation:0,DIGU;rx_filter_band:0,100,3000;"
    "audio_samplerate:48000;audio_stream_sample_type:float32;"
    "audio_stream_channels:2;audio_stream_samples:2048;"
    "trx:0,false;"      # as a real server: the state of the transmitter is part of what it says first
    "ready;"
)


def iq_from_audio(samples, audio_hz, rate=RATE, bw=400.0):
    """Complex baseband (I, Q interleaved, in an array of floats) of the band
    of real audio samples around audio_hz: mixed down by audio_hz and
    low-passed to about bw (four one-pole sections), so that the signal
    there is at 0 Hz, with its amplitude, and the rest of the audio is gone.
    For narrow signals (PSK, RTTY): add_audio places it at an RF frequency."""
    import math
    a = math.exp(-2 * math.pi * bw / rate)
    b = 1 - a
    w = -2 * math.pi * audio_hz / rate
    cr, ci = 1.0, 0.0
    sr, si = math.cos(w), math.sin(w)
    s1 = s2 = s3 = s4 = 0.0
    q1 = q2 = q3 = q4 = 0.0
    out = array.array("f", bytes(8 * len(samples)))
    for k, x in enumerate(samples):
        i, q = 2 * x * cr, 2 * x * ci
        s1 += b * (i - s1); s2 += b * (s1 - s2); s3 += b * (s2 - s3); s4 += b * (s3 - s4)
        q1 += b * (q - q1); q2 += b * (q1 - q2); q3 += b * (q2 - q3); q4 += b * (q3 - q4)
        out[2 * k] = s4
        out[2 * k + 1] = q4
        cr, ci = cr * sr - ci * si, cr * si + ci * sr
        if k % 4096 == 0:   # keep the rotor on the unit circle
            m = math.hypot(cr, ci)
            cr, ci = cr / m, ci / m
    return out


def read_wav_mono(path):
    """Return (rate, list of floats in -1..1) from a 16-bit PCM WAV."""
    with wave.open(path, "rb") as w:
        if w.getsampwidth() != 2:
            raise ValueError("%s: only 16-bit PCM is supported" % path)
        ch = w.getnchannels()
        rate = w.getframerate()
        data = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder != "little":
        data.byteswap()
    return rate, [data[i] / 32768.0 for i in range(0, len(data), ch)]


def resample_linear(samples, rate_in, rate_out):
    """Resample for feeding test audio. An integer upsampling ratio (8 kHz
    to 48 kHz) gets a band-limited windowed-sinc interpolator, flat within
    0.2 dB to 0.875 of the input's Nyquist (3.5 kHz for 8 kHz audio); linear interpolation would tilt the
    passband by about 8 dB, which a real receiver does not. Other ratios
    fall back to linear interpolation."""
    if rate_out % rate_in == 0 and rate_out > rate_in:
        return upsample_bandlimited(samples, rate_out // rate_in)
    if rate_in == rate_out or not samples:
        return list(samples)
    step = rate_in / rate_out
    n = int(len(samples) / step)
    out = []
    last = len(samples) - 1
    for i in range(n):
        x = i * step
        k = int(x)
        f = x - k
        a = samples[k]
        b = samples[k + 1] if k < last else a
        out.append(a + (b - a) * f)
    return out


def upsample_bandlimited(samples, factor, taps_per_phase=48):
    """Polyphase windowed-sinc interpolation by an integer factor."""
    import math
    n = taps_per_phase * factor
    cutoff = 0.475 / factor         # of the output rate: 0.95 x input Nyquist
    proto = []
    for i in range(n):
        m = i - (n - 1) / 2.0
        s = 2 * cutoff if m == 0 else math.sin(2 * math.pi * cutoff * m) / (math.pi * m)
        w = 0.42 - 0.5 * math.cos(2 * math.pi * i / (n - 1)) + 0.08 * math.cos(4 * math.pi * i / (n - 1))
        proto.append(s * w * factor)
    phases = [proto[p::factor] for p in range(factor)]
    half = taps_per_phase // 2
    padded = [0.0] * half + list(samples) + [0.0] * half
    out = []
    for k in range(len(samples)):
        window = padded[k:k + taps_per_phase][::-1]
        for p in range(factor):
            out.append(sum(a * b for a, b in zip(phases[p], window)))
    return out



def clamp_filter(av, width):
    """A filter request narrowed to what a radio with a narrow filter takes."""
    try:
        lo, hi = int(float(av[1])), int(float(av[2]))
    except ValueError:
        return av
    if hi - lo > width:
        if lo < 0 and hi <= 0:
            lo = hi - width
        else:
            hi = lo + width
    return [av[0], str(lo), str(hi)]

class FakeTci:
    def __init__(self, host="127.0.0.1", port=50701, rx_source=None, loop=False, log=None, pace="realtime", rcvbuf=None):
        if host not in ("127.0.0.1", "localhost", "::1"):
            raise ValueError("the fake TCI server only listens on localhost")
        self.host, self.port = host, port
        self.rx = rx_source or []  # mono floats at 48 kHz
        self.loop = loop
        self.rx_pos = 0
        self.log = log or (lambda msg: None)
        self.lock = threading.Lock()
        self.conn = None
        self.audio_on = False
        self.tx_on = False
        self.recording = None
        self.tx_frames = 0
        self.state = {"vfo": "0,0,14070000", "modulation": "0,DIGU",
            "rx_filter_band": "0,100,3000", "tx_filter_band_ex": "100,3000"}
        self.quit = False
        self.connected = threading.Event()
        self.pace = pace                # "realtime" or "asap" (transmit audio only)
        self.chrono_enabled = True
        self.chrono_sent = 0.0          # when the last TX_CHRONO went out
        self.ptt_log = []               # (time.monotonic(), on, why)
        self.commands = []              # every command name received, in order
        self.send_lock = threading.Lock()
        self.reading = True             # False: act as a radio that has stopped reading its socket
        self.rcvbuf = rcvbuf            # a small receive buffer makes such a radio's socket fill up quickly
        self.send_failed = None         # the connection on which a send failed (the client reset it)
        self.key_cmds = 0               # how many "trx true" commands arrived, obeyed or not
        self.stuck_on = False           # True: act as a radio that takes the unkey command and goes on transmitting, saying nothing
        self.read_rate = None           # bytes a second it reads at; None: as fast as they come
        self.keep_keyed_when_gone = False   # True: the client that keyed it going away does not unkey it
        self.filter_max = None          # a radio whose receive filter is no wider than this (Hz)
        # IQ
        self.iq_on = False
        self.iq_rate = RATE
        self.iq_swapped = False         # True: Q before I (a mirrored source)
        self.iq_noise = 1e-4            # rms of the noise in each of I and Q
        self.iq_scale = 1.0             # everything in the IQ stream times this
        self.signals = []               # what the IQ stream holds, by RF frequency (add_tone, add_audio)
        self.dds = 14071000             # the receiver's DDC centre: the middle of the IQ stream
        self.ignore_vfo = False         # True: a radio that does not take VFO changes (and does not answer them)
        self.key_vfo = []               # (time.monotonic(), vfo Hz) at every key
        self._rng = __import__("random").Random(1)
        self._noise = (None, None)      # (rms, a long run of noise at it)

    # --- public ---------------------------------------------------------

    def start(self):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        if self.rcvbuf:
            self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, self.rcvbuf)   # accepted sockets inherit it
        self.sock.bind((self.host, self.port))
        self.sock.listen(1)
        threading.Thread(target=self._accept_loop, daemon=True).start()
        threading.Thread(target=self._pump, daemon=True).start()

    def stop(self):
        self.quit = True
        try:
            self.sock.close()
        except OSError:
            pass

    def start_recording(self):
        with self.lock:
            self.recording = array.array("f")

    def stop_recording(self):
        with self.lock:
            rec, self.recording = self.recording, None
        return rec if rec is not None else array.array("f")

    def vfo_hz(self):
        return int(self.state["vfo"].split(",")[2])

    def add_tone(self, rf_hz, amp=0.1):
        """A steady carrier at rf_hz in the IQ stream."""
        with self.lock:
            self.signals.append({"rf": rf_hz, "amp": amp, "ph": 0.0})

    def add_audio(self, baseband, rf_hz, loop=True):
        """A signal from iq_from_audio() at rf_hz in the IQ stream."""
        with self.lock:
            self.signals.append({"rf": rf_hz, "bb": baseband, "pos": 0, "loop": loop, "ph": 0.0})

    def set_filter(self, lo, hi):
        """The radio's filter changes (reported to the engine at once)."""
        with self.lock:
            self.state["rx_filter_band"] = "0,%d,%d" % (lo, hi)
        self._send_text("rx_filter_band:0,%d,%d;" % (lo, hi))

    def clear_signals(self):
        with self.lock:
            self.signals = []

    # --- websocket ------------------------------------------------------

    def _accept_loop(self):
        while not self.quit:
            try:
                conn, _ = self.sock.accept()
            except OSError:
                return
            conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            try:
                self._serve(conn)
            except (OSError, ValueError) as e:
                self.log("connection ended: %s" % e)
            finally:
                with self.lock:
                    self.conn = None
                    self.audio_on = False
                    was_on = self.tx_on and not self.keep_keyed_when_gone
                    if was_on:   # a TCI server stops transmitting when the client that keyed it is gone
                        self.tx_on = False
                        self.ptt_log.append((time.monotonic(), False, "client gone"))
                if was_on:
                    self.log("trx off (client gone)")
                self.connected.clear()
                conn.close()

    def _serve(self, conn):
        req = b""
        while b"\r\n\r\n" not in req:
            chunk = conn.recv(4096)
            if not chunk:
                return
            req += chunk
        head, rest = req.split(b"\r\n\r\n", 1)
        key = None
        for line in head.decode("latin-1").split("\r\n"):
            if line.lower().startswith("sec-websocket-key:"):
                key = line.split(":", 1)[1].strip()
        if not key:
            raise ValueError("no Sec-WebSocket-Key")
        accept = base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()
        conn.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
            "Connection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n" % accept).encode())
        with self.lock:
            self.conn = conn
        self.log("client connected")
        self._send_text(GREETING.replace("trx:0,false;", "trx:0,%s;" % ("true" if self.tx_on else "false")))
        self.connected.set()
        buf = bytearray(rest)
        while not self.quit:
            while not self.reading and not self.quit:
                if self.send_failed is conn:    # not reading, but a send failed: the client is gone
                    return
                time.sleep(0.005)
            frame = self._next_frame(conn, buf)
            if frame is None:
                return
            opcode, payload = frame
            if opcode == 1:
                self._on_text(payload.decode("utf-8", "replace"))
            elif opcode == 2:
                self._on_binary(payload)
            elif opcode == 8:
                return
            elif opcode == 9:
                self._send(0xA, payload)

    def _next_frame(self, conn, buf):
        def need(n):
            while len(buf) < n:
                rate = self.read_rate
                chunk = conn.recv(min(65536, max(256, rate // 50)) if rate else 65536)
                if not chunk:
                    return False
                buf.extend(chunk)
                if rate:
                    time.sleep(len(chunk) / rate)
            return True
        if not need(2):
            return None
        b0, b1 = buf[0], buf[1]
        n = b1 & 0x7F
        pos = 2
        if n == 126:
            if not need(4):
                return None
            n = struct.unpack(">H", buf[2:4])[0]
            pos = 4
        elif n == 127:
            if not need(10):
                return None
            n = struct.unpack(">Q", buf[2:10])[0]
            pos = 10
        masked = b1 & 0x80
        if masked:
            if not need(pos + 4):
                return None
            mask = buf[pos:pos + 4]
            pos += 4
        if not need(pos + n):
            return None
        payload = bytes(buf[pos:pos + n])
        del buf[:pos + n]
        if masked and n:
            # XOR as two big integers: a per-byte loop is too slow for audio frames
            key = (bytes(mask) * (n // 4 + 1))[:n]
            payload = (int.from_bytes(payload, "little") ^ int.from_bytes(key, "little")).to_bytes(n, "little")
        return b0 & 0x0F, payload

    def _send(self, opcode, data):
        n = len(data)
        if n < 126:
            hdr = struct.pack(">BB", 0x80 | opcode, n)
        elif n <= 0xFFFF:
            hdr = struct.pack(">BBH", 0x80 | opcode, 126, n)
        else:
            hdr = struct.pack(">BBQ", 0x80 | opcode, 127, n)
        with self.lock:
            conn = self.conn
        if conn is None:
            return
        try:
            with self.send_lock:   # the pump thread and the reader thread both send
                conn.sendall(hdr + data)
        except OSError:
            self.send_failed = conn

    def _send_text(self, s):
        self._send(1, s.encode())

    def flood_pings(self, n, size=125):
        """n WebSocket pings at once; the client owes a pong for each."""
        for i in range(n):
            self._send(9, (b"%08d" % i) + b"p" * (size - 8))

    # --- TCI ------------------------------------------------------------

    def _on_text(self, msg):
        replies = []
        for cmd in msg.split(";"):
            cmd = cmd.strip()
            if not cmd:
                continue
            name, _, args = cmd.partition(":")
            name = name.lower()
            av = [a.strip() for a in args.split(",")] if args else []
            self.commands.append(name)
            if name == "trx" and len(av) >= 2:
                on = av[1].lower() == "true"
                if on:
                    self.key_cmds += 1
                    if not self.tx_on:
                        self.key_vfo.append((time.monotonic(), self.vfo_hz()))
                if not on and self.stuck_on and self.tx_on:
                    self.log("trx off ignored (stuck)")
                    continue
                with self.lock:
                    changed, self.tx_on = self.tx_on != on, on
                    if changed:
                        self.ptt_log.append((time.monotonic(), on, "command"))
                self.log("trx %s" % ("on" if on else "off"))
                replies.append("trx:%s,%s;" % (av[0], "true" if on else "false"))
                if on and changed and self.pace == "asap":
                    self._chrono()
            elif name in ("audio_start", "line_out_start"):
                with self.lock:
                    self.audio_on = True
                replies.append(cmd + ";")
            elif name in ("audio_stop", "line_out_stop"):
                with self.lock:
                    self.audio_on = False
                replies.append(cmd + ";")
            elif name == "vfo":
                if len(av) >= 3 and self.ignore_vfo:
                    continue                    # neither taken nor answered
                if len(av) >= 3:
                    self.state["vfo"] = ",".join(av[:3])
                    hz = self.vfo_hz()
                    if abs(hz - self.dds) > IF_LIMIT:   # out of the DDC's reach: the centre follows
                        self.dds = hz
                        replies.append("dds:0,%d;" % self.dds)
                replies.append("vfo:%s;" % self.state["vfo"])
            elif name == "dds":
                if len(av) >= 2:
                    self.dds = int(float(av[1]))
                    if abs(self.vfo_hz() - self.dds) > IF_LIMIT:
                        self.state["vfo"] = "0,0,%d" % self.dds
                        replies.append("vfo:%s;" % self.state["vfo"])
                replies.append("dds:0,%d;" % self.dds)
            elif name == "iq_samplerate":
                if av and av[0].isdigit():
                    self.iq_rate = int(av[0])
                replies.append("iq_samplerate:%d;" % self.iq_rate)
            elif name == "iq_start":
                with self.lock:
                    self.iq_on = True
            elif name == "iq_stop":
                with self.lock:
                    self.iq_on = False
            elif name in ("modulation", "rx_filter_band"):
                if len(av) >= (2 if name == "modulation" else 3):
                    if name == "rx_filter_band" and self.filter_max:
                        av = clamp_filter(av, self.filter_max)
                    self.state[name] = ",".join(av)
                replies.append("%s:%s;" % (name, self.state[name]))
            elif name == "tx_filter_band_ex":
                if len(av) >= 2:
                    got = clamp_filter(["0"] + av[:2], self.filter_max) if self.filter_max else ["0"] + av[:2]
                    self.state["tx_filter_band_ex"] = ",".join(got[1:])
                replies.append("tx_filter_band_ex:%s;" % self.state["tx_filter_band_ex"])
            elif name == "modulations_list":
                replies.append("modulations_list:AM,SAM,DSB,LSB,USB,CW,NFM,DIGL,DIGU,WFM,DRM;")
            elif name.startswith("audio_"):
                replies.append(cmd + ";")
        if replies:
            self._send_text("".join(replies))

    def _on_binary(self, data):
        if len(data) < 64:
            return
        hdr = struct.unpack("<16I", data[:64])
        if hdr[6] != TX_AUDIO:
            return
        fmt, chans = hdr[2], hdr[7] or 2
        body = data[64:]
        if fmt == FLOAT32:
            samples = array.array("f")
            samples.frombytes(body[:len(body) - len(body) % 4])
        elif fmt == 0:
            raw = array.array("h")
            raw.frombytes(body[:len(body) - len(body) % 2])
            samples = array.array("f", (v / 32768.0 for v in raw))
        else:
            self.log("TX audio format %d not handled" % fmt)
            return
        if sys.byteorder != "little":
            samples.byteswap()
        mono = samples[0::chans]
        with self.lock:
            self.tx_frames += 1
            tx = self.tx_on
            if self.recording is not None and tx:
                self.recording.extend(mono)
        if tx and self.pace == "asap":
            self._chrono()   # the answer arrived: ask for the next block at once

    def _chrono(self):
        if self.chrono_enabled:
            self.chrono_sent = time.monotonic()
            self._send(2, self._header(TX_CHRONO, BLOCK * 2))

    def _rx_block(self):
        out = array.array("f", bytes(4 * BLOCK * 2))
        if self.rx:
            for i in range(BLOCK):
                if self.rx_pos >= len(self.rx):
                    if not self.loop:
                        break
                    self.rx_pos = 0
                v = self.rx[self.rx_pos]
                self.rx_pos += 1
                out[2 * i] = v
                out[2 * i + 1] = v
        return out

    def _header(self, kind, length):
        return struct.pack("<16I", 0, RATE, FLOAT32, 0, 0, length, kind, 2,
            0, 0, 0, 0, 0, 0, 0, 0)

    def _iq_block(self):
        """BLOCK complex samples: the signals at their offsets from the DDC centre, and noise."""
        import math
        # Noise made once and taken from a random place: making it afresh for
        # every block is more than a slow machine can do in real time.
        nz, pool = self._noise
        if nz != self.iq_noise:
            nz, g = self.iq_noise, self._rng.gauss
            pool = array.array("f", (g(0.0, nz) for _ in range(2 * BLOCK * 64)))
            self._noise = (nz, pool)
        at = 2 * self._rng.randrange(BLOCK * 63)
        out = pool[at:at + 2 * BLOCK]
        with self.lock:
            sigs = list(self.signals)
            dds = self.dds
        for sg in sigs:
            w = 2 * math.pi * (sg["rf"] - dds) / RATE
            ph = sg["ph"]
            cr, ci = math.cos(ph), math.sin(ph)
            sr, si = math.cos(w), math.sin(w)
            bb = sg.get("bb")
            if bb is None:
                a = sg["amp"]
                for k in range(BLOCK):
                    out[2 * k] += a * cr
                    out[2 * k + 1] += a * ci
                    cr, ci = cr * sr - ci * si, cr * si + ci * sr
            else:
                n = len(bb) // 2
                pos = sg["pos"]
                for k in range(BLOCK):
                    if pos >= n:
                        if not sg["loop"]:
                            break
                        pos = 0
                    i, q = bb[2 * pos], bb[2 * pos + 1]
                    pos += 1
                    out[2 * k] += i * cr - q * ci
                    out[2 * k + 1] += i * ci + q * cr
                    cr, ci = cr * sr - ci * si, cr * si + ci * sr
                sg["pos"] = pos
            sg["ph"] = (ph + w * BLOCK) % (2 * math.pi)
        if self.iq_scale != 1.0:      # a radio whose samples are small numbers
            sc = self.iq_scale
            for k in range(2 * BLOCK):
                out[k] *= sc
        if self.iq_swapped:
            out[0::2], out[1::2] = out[1::2], out[0::2]
        return out

    def _pump(self):
        period = BLOCK / RATE
        due = time.monotonic()
        while not self.quit:
            due += period
            with self.lock:
                audio, tx, live, iq = self.audio_on, self.tx_on, self.conn is not None, self.iq_on
            if live and iq:
                block = self._iq_block()
                if sys.byteorder != "little":
                    block.byteswap()
                self._send(2, self._header(IQ_STREAM, BLOCK * 2) + block.tobytes())
            if live and audio:
                block = self._rx_block()
                if sys.byteorder != "little":
                    block.byteswap()
                self._send(2, self._header(RX_AUDIO, BLOCK * 2) + block.tobytes())
            if live and tx and (self.pace != "asap" or time.monotonic() - self.chrono_sent > 0.5):
                self._chrono()   # asap: only if the exchange has stopped for half a second
            delay = due - time.monotonic()
            if delay > 0:
                time.sleep(delay)
            elif delay < -CATCH_UP:
                due = time.monotonic()      # a long stall: no flood of audio after it
            # else late: the next blocks go at once until the schedule is met


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--port", type=int, default=50701)
    ap.add_argument("--play", help="16-bit WAV to stream as receive audio")
    ap.add_argument("--loop", action="store_true", help="repeat the WAV")
    ap.add_argument("--tone", type=float, action="append", default=[], metavar="RF_HZ",
                    help="a -50 dBFS carrier at this RF frequency in the IQ stream (repeatable; the DDC centre starts at 14071000)")
    ap.add_argument("--iq-play", nargs=3, metavar=("WAV", "AUDIO_HZ", "RF_HZ"),
                    help="the narrow signal at AUDIO_HZ in a recording, placed at RF_HZ in the IQ stream, repeated")
    ap.add_argument("--filter-max", type=int, metavar="HZ", help="act as a radio whose receive filter is no wider than HZ")
    ap.add_argument("--swapped", action="store_true", help="send the IQ stream with I and Q swapped (a mirrored radio)")
    args = ap.parse_args()
    rx = []
    if args.play:
        rate, mono = read_wav_mono(args.play)
        rx = resample_linear(mono, rate, RATE)
    srv = FakeTci(port=args.port, rx_source=rx, loop=args.loop,
        log=lambda m: print("tci_fake: " + m, flush=True))
    for rf in args.tone:
        srv.add_tone(rf, 0.003)          # -50 dBFS: on the wideband scale (top -40 dBFS)
    if args.iq_play:
        rate, mono = read_wav_mono(args.iq_play[0])
        srv.add_audio(iq_from_audio(resample_linear(mono, rate, RATE), float(args.iq_play[1])), float(args.iq_play[2]))
    srv.iq_swapped = args.swapped
    srv.filter_max = args.filter_max
    srv.start()
    print("tci_fake: listening on 127.0.0.1:%d" % args.port, flush=True)
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        srv.stop()


if __name__ == "__main__":
    main()
