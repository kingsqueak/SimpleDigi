#!/usr/bin/env python3
"""sdcli.py -- command-line client for simpledigi-engine.

Connects to the engine's WebSocket, optionally sets things, then prints what
the engine decodes. Decoded text goes to stdout; everything else (status,
levels, rig state, replies) goes to stderr. Python standard library only.

    sdcli.py                                   watch decodes from a running engine
    sdcli.py --modes                           list the engine's modes
    sdcli.py --mode RTTY --carrier 1500        set mode and carrier, then watch
    sdcli.py --tci 192.168.1.20:50001 -s       take audio from a TCI server, show status lines
    sdcli.py --wav clip.wav --fast --until-ended
    sdcli.py --send '{"cmd":"settings.get","key":"modem.rtty_shift"}'
    sdcli.py -i                                type commands while watching
    sdcli.py --rig-freq 14070000 --rig-mode DIGU --no-watch
    sdcli.py --mode BPSK31 --unlock --tx "CQ CQ de KC2RGW k"
    sdcli.py --mode WEFAX576 --carrier 1900 --unlock --picture chart.pgm
                                               send a fax (a binary PGM or PPM file)
    sdcli.py --tci 127.0.0.1:50001 --iq --rf 14071500 -s
                                               wideband IQ: decode the signal at 14.0715 MHz
    sdcli.py --tci 127.0.0.1:50001 --iq --center 14074000 --iq-swap on --wideband -s
    sdcli.py --devices                         list the sound devices
    sdcli.py --soundcard --input "USB Audio CODEC" --output "USB Audio CODEC" \
             --ptt rigctld --rigctld 127.0.0.1:4532 -s
                                               a radio's sound card, keyed through hamlib's rigctld

With -i, lines on stdin are commands: mode NAME, carrier HZ, afc on|off,
sql on|off|LEVEL, rev on|off, gain DB, modes, state, history, tci HOST:PORT,
wav PATH, soundcard (the devices in the settings), devices, close, json {...}, quit (leave), shutdown (stop the engine);
for the radio: freq HZ, rigmode NAME; with an IQ source (iq HOST:PORT):
rf HZ (tune the decoder by RF frequency), center HZ (move the window),
swap on|off (iq.swap); and to transmit: unlock, lock, send TEXT (queue
text), tx (key and send the queue; "tx hold" stays keyed until stop),
stop, abort, tune on|off, level DB.

With an IQ source (--iq) the engine cuts a 9 kHz window out of the radio's
IQ stream (--center moves it inside the stream; the radio is not retuned)
and transmits on the decoder's RF frequency: it moves
the radio's VFO first, so a transmission retunes the radio's dial.

The engine lets only a client that presents its token send commands that
change anything; without it this client is a monitor (it can watch, and
stop a transmission, nothing else). The engine writes a new token at every
start to a file beside its settings file and names that file in its second
line of output. This client looks for it in --token, --token-file, the
environment (SIMPLEDIGI_TOKEN, SIMPLEDIGI_TOKEN_FILE) and then the engine's
default place, in that order.

TRANSMITTING KEYS A REAL RADIO if the engine is connected to one. The
engine starts with transmit locked; this client opens the lock only when
told to (--unlock, or "unlock" with -i), and --tx and --tune refuse to run
without --unlock. Leaving, or losing the connection, unkeys and locks the
engine again. Before transmitting, make sure the radio is on an antenna or
a dummy load.
"""
import argparse, base64, hashlib, json, os, queue, re, socket, struct, sys, threading, time
from urllib.parse import urlparse

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
PROTOCOL_VERSION = 2
SUBPROTOCOL = "simpledigi-v%d" % PROTOCOL_VERSION   # agreed in the WebSocket handshake


class WebSocket:
    """A minimal RFC 6455 client: text and binary messages, ping, close."""

    def __init__(self, url, timeout=5, token=None, origin=None, subprotocols=(SUBPROTOCOL,)):
        u = urlparse(url)
        if u.scheme != "ws":
            raise ValueError("only ws:// URLs are supported")
        host, port = u.hostname, u.port or 80
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        key = base64.b64encode(os.urandom(16)).decode()
        extra = ""
        if subprotocols:   # the versions of the protocol this client can speak
            extra += "Sec-WebSocket-Protocol: %s\r\n" % ", ".join(subprotocols)
        if token:
            extra += "Authorization: Bearer %s\r\n" % token
        if origin:      # only a browser sends this; here for testing the engine's check
            extra += "Origin: %s\r\n" % origin
        self.sock.sendall(("GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\n"
                           "Connection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
                           "Sec-WebSocket-Version: 13\r\n%s\r\n" % (u.path or "/", host, port, key, extra)).encode())
        self.buf = b""
        while b"\r\n\r\n" not in self.buf:
            d = self.sock.recv(4096)
            if not d:
                raise ConnectionError("connection closed during the handshake")
            self.buf += d
        head, self.buf = self.buf.split(b"\r\n\r\n", 1)
        lines = head.decode("latin-1").split("\r\n")
        if " 101" not in lines[0]:
            why = self.buf.decode("utf-8", "replace").strip()
            raise ConnectionError("refused: " + lines[0] + (" (" + why + ")" if why else ""))
        want = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
        got = [l.split(":", 1)[1].strip() for l in lines[1:] if l.lower().startswith("sec-websocket-accept:")]
        if got != [want]:
            raise ConnectionError("bad Sec-WebSocket-Accept from the server")
        chosen = [l.split(":", 1)[1].strip() for l in lines[1:] if l.lower().startswith("sec-websocket-protocol:")]
        self.subprotocol = chosen[0] if chosen else None
        if subprotocols and self.subprotocol not in subprotocols:
            raise ConnectionError("the server did not agree to a protocol version this client speaks (%r)" % self.subprotocol)
        self.frag_op, self.frag = None, b""
        self.close_code = None      # the status of the CLOSE frame the engine sent, if it sent one
        self.lock = threading.Lock()

    def _send(self, opcode, payload):
        n, mask = len(payload), os.urandom(4)
        if n < 126:
            hdr = bytes([0x80 | opcode, 0x80 | n])
        elif n <= 0xFFFF:
            hdr = bytes([0x80 | opcode, 0x80 | 126]) + struct.pack(">H", n)
        else:
            hdr = bytes([0x80 | opcode, 0x80 | 127]) + struct.pack(">Q", n)
        body = bytes(b ^ mask[i & 3] for i, b in enumerate(payload))
        with self.lock:
            self.sock.sendall(hdr + mask + body)

    def send_json(self, obj):
        self._send(1, json.dumps(obj).encode())

    def close(self):
        try:
            self._send(8, struct.pack(">H", 1000))
        except OSError:
            pass
        try:
            self.sock.close()
        except OSError:
            pass

    def _frame(self):
        """One frame from the buffer: (fin, opcode, payload), or None if more bytes are needed."""
        b = self.buf
        if len(b) < 2:
            return None
        n, pos = b[1] & 0x7F, 2
        if n == 126:
            if len(b) < 4:
                return None
            n, pos = struct.unpack(">H", b[2:4])[0], 4
        elif n == 127:
            if len(b) < 10:
                return None
            n, pos = struct.unpack(">Q", b[2:10])[0], 10
        masked = b[1] & 0x80
        if masked:
            pos += 4
        if len(b) < pos + n:
            return None
        payload = b[pos:pos + n]
        if masked:
            m = b[pos - 4:pos]
            payload = bytes(x ^ m[i & 3] for i, x in enumerate(payload))
        self.buf = b[pos + n:]
        return bool(b[0] & 0x80), b[0] & 0x0F, payload

    def recv(self, timeout=None):
        """Next message: ("text", str), ("binary", bytes), ("closed", None), or None on timeout."""
        deadline = None if timeout is None else time.monotonic() + timeout
        while True:
            f = self._frame()
            if f is None:
                left = None if deadline is None else deadline - time.monotonic()
                if left is not None and left <= 0:
                    return None
                self.sock.settimeout(left)
                try:
                    d = self.sock.recv(65536)
                except socket.timeout:
                    return None
                except OSError:
                    return ("closed", None)
                if not d:
                    return ("closed", None)
                self.buf += d
                continue
            fin, op, payload = f
            if op == 9:
                self._send(10, payload)
                continue
            if op == 10:
                continue
            if op == 8:
                if len(payload) >= 2:
                    self.close_code = struct.unpack(">H", payload[:2])[0]
                return ("closed", None)
            if op == 0:
                if self.frag_op is None:
                    continue
                self.frag += payload
                if not fin:
                    continue
                op, payload, self.frag_op, self.frag = self.frag_op, self.frag, None, b""
            elif not fin:
                self.frag_op, self.frag = op, payload
                continue
            if op == 1:
                return ("text", payload.decode("utf-8", "replace"))
            if op == 2:
                return ("binary", payload)


def parse_binary(data):
    """Decode a binary frame's headers (docs/PROTOCOL.md). Returns a dict, payload under "data"."""
    if len(data) < 24:
        return None
    typ, flags, hlen, seq, t, decoder, stream, _, disc = struct.unpack_from("<BBHIdHBBI", data, 0)
    out = {"type": typ, "flags": flags, "headerLen": hlen, "seq": seq, "timeMs": t, "decoder": decoder, "stream": stream,
           "discontinuity": disc, "data": data[hlen:]}
    if typ == 1 and hlen >= 52:
        fmt, direction, bins, start, per, ref, step, rf = struct.unpack_from("<BbHffffd", data, 24)
        out.update(format=fmt, rfDirection=direction, bins=bins, startHz=start, hzPerBin=per, refDb=ref, dbPerStep=step, refRfHz=rf)
    elif typ == 3 and hlen >= 36:
        image, row, width, fmt = struct.unpack_from("<IHHB", data, 24)
        out.update(imageId=image, row=row, width=width, format=fmt)
    elif typ == 2 and hlen >= 32:
        kind, f2, count, _ = struct.unpack_from("<BBHI", data, 24)
        out.update(kind=kind, scopeFlags=f2, count=count)
    return out


class Client:
    def __init__(self, url, show_status=False, as_json=False, out=sys.stdout, err=sys.stderr, token=None, origin=None):
        self.ws = WebSocket(url, token=token, origin=origin)
        self.show_status, self.as_json, self.out, self.err = show_status, as_json, out, err
        self.next_id = 1
        self.session = None     # the engine's sessionId: another one after the engine was restarted
        self.seq = None         # number of the last event seen
        self.audio_state = None
        self.hello = None
        self.spectrum_rows = 0
        self.wideband_rows = 0
        self.at_line_start = True
        self.decoder = 0        # the decoder whose text is printed
        self.other_text = {}    # the received text of every other decoder, by number
        self.tx = {}            # the engine's transmit state: locked, holder, state, queued, reason
        self.tx_events = []     # the latest "tx" events, in order (at most 200)
        self.tx_count = 0       # how many there have been
        self.unlocked = False   # this client opened the lock

    def note(self, text):
        print(text, file=self.err, flush=True)

    def handle(self, kind, payload):
        """Process one message. Returns the decoded JSON object for text frames."""
        if kind == "binary":
            b = parse_binary(payload)
            if b and b["type"] == 1 and b["stream"] == 1:
                self.wideband_rows += 1
                if self.show_status and self.wideband_rows % 16 == 1:
                    d = b["data"]
                    peak = max(range(len(d)), key=d.__getitem__) if d else 0
                    self.note("[wideband] row %d: %d bins around %.0f Hz, peak at %.1f Hz, %.1f dBFS" % (
                        b["seq"], b["bins"], b["refRfHz"], b["refRfHz"] + b["startHz"] + (peak + 0.5) * b["hzPerBin"],
                        b["refDb"] - (255 - d[peak]) * b["dbPerStep"] if d else 0))
            elif b and b["type"] == 1:
                self.spectrum_rows += 1
                if self.show_status and self.spectrum_rows % 16 == 1:
                    d = b["data"]
                    peak = max(range(len(d)), key=d.__getitem__) if d else 0
                    self.note("[spectrum] row %d: %d bins from %.0f Hz, peak %.0f Hz at %.1f dBFS" % (
                        b["seq"], b["bins"], b["startHz"], b["startHz"] + peak * b["hzPerBin"],
                        b["refDb"] - (255 - d[peak]) * b["dbPerStep"] if d else 0))
            return None
        try:
            j = json.loads(payload)
        except ValueError:
            self.note("not JSON from the engine: %r" % payload[:80])
            return None
        if self.as_json:
            print(payload, file=self.out, flush=True)
        ev = j.get("event")
        if ev and "seq" in j and ev not in ("hello", "state"):
            if self.seq is not None and j["seq"] != self.seq + 1:
                self.note("note: events %s to %s did not arrive" % (self.seq + 1, j["seq"] - 1))
            self.seq = j["seq"]
        if ev == "resync":
            self.note("note: the engine left out %s events (its queue overflowed); the state follows" % j.get("lost"))
        if ev == "hello":
            self.hello = j
            self.session = j.get("sessionId")
            if j.get("version", 0) > PROTOCOL_VERSION:
                self.note("note: the engine speaks protocol %s, this client knows %d" % (j.get("version"), PROTOCOL_VERSION))
        elif ev == "state":
            self.seq = j.get("seq", self.seq)
            self.audio_state = j.get("audio", {}).get("state")
            self.tx = j.get("tx", {})
        elif ev == "tx":
            self.tx = {k: v for k, v in j.items() if k != "event"}
            self.tx_events.append(self.tx)
            self.tx_count += 1
            del self.tx_events[:-200]
        elif ev == "audio":
            self.audio_state = j.get("state")
        if self.as_json:
            return j
        if ev == "rx.text" and j.get("decoder", 0) != self.decoder:
            # Another decoder's text is not mixed into this one's: it is kept
            # (other_text) and, with -s, noted.
            if j.get("channel") == "rx":
                self.other_text[j.get("decoder")] = self.other_text.get(j.get("decoder"), "") + j.get("text", "")
                if self.show_status:
                    self.note("[decoder %s] %s" % (j.get("decoder"), j.get("text", "")))
        elif ev == "rx.text":
            if j.get("channel") == "rx":
                self.out.write(j.get("text", ""))
                self.out.flush()
            elif self.show_status:
                self.note("[%s] %s" % (j.get("channel"), j.get("text", "")))
        elif ev == "rx.message" and j.get("protocol") == "spot":
            # a call spotted in the text: the text itself already has it
            if self.show_status:
                f = j.get("fields", {})
                self.note("[spot] %s after %s%s" % (f.get("call"), f.get("after"), ", confirmed" if f.get("confirmed") == "1" else ""))
        elif ev == "rx.message":
            print("%s %6.1f Hz %+5.1f dB  %s" % (time.strftime("%H:%M:%S", time.gmtime(j.get("timeMs", 0) / 1000)),
                  j.get("audioHz", 0), j.get("snrDb") or 0, j.get("text", "")), file=self.out, flush=True)
        elif self.show_status and ev:
            if ev == "hello":
                self.note("[hello] engine %s, protocol %s, role %s, can: %s" % (j.get("engine"), j.get("version"), j.get("role"), " ".join(j.get("capabilities", []))))
            elif ev == "audio.level" and "postRmsDbfs" in j:
                self.note("level: source %.1f peak / %.1f rms dBFS%s, to modem %.1f / %.1f%s, gain %g dB" % (
                    j.get("peakDbfs", 0), j.get("rmsDbfs", 0), " (clipping)" if j.get("clipping") else "",
                    j.get("postPeakDbfs", 0), j.get("postRmsDbfs", 0), " (CLIPPING)" if j.get("postClipping") else "", j.get("gainDb", 0)))
            elif ev in ("rx.sigidText", "rx.rsidText"):
                self.note("[%s station %s, %s at %s] %s" % (ev[3:-4], j.get("station"), j.get("mode"),
                          "%.0f Hz" % j["rfHz"] if "rfHz" in j else "%.0f Hz audio" % j.get("audioHz", 0), j.get("text", "")))
            elif ev in ("rx.metric", "rx.channelClear"):
                pass   # too many (rx.status has S/N); a scanner channel going quiet is for a UI
            else:
                rest = {k: v for k, v in j.items() if k != "event"}
                self.note("[%s] %s" % (ev, json.dumps(rest)))
        return j

    def pump(self, timeout):
        """Handle messages for up to timeout seconds. False once the connection is closed."""
        deadline = time.monotonic() + timeout
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                return True
            m = self.ws.recv(left)
            if m is None:
                return True
            if m[0] == "closed":
                return False
            self.handle(*m)

    def command(self, cmd, timeout=10, **fields):
        """Send a command and wait for its reply, handling events meanwhile."""
        cid = self.next_id
        self.next_id += 1
        self.ws.send_json(dict(fields, cmd=cmd, id=cid))
        deadline = time.monotonic() + timeout
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                raise TimeoutError("no reply to " + cmd)
            m = self.ws.recv(left)
            if m is None:
                continue
            if m[0] == "closed":
                raise ConnectionError("the engine closed the connection")
            j = self.handle(*m)
            if j and j.get("id") == cid and "reply" in j:
                return j

    def must(self, cmd, **fields):
        r = self.command(cmd, **fields)
        if not r.get("ok"):
            raise RuntimeError("%s: %s (%s)" % (cmd, r.get("message"), r.get("error")))
        return r


def default_token_file():
    """Where an engine started without --config writes its token (engine/settings.cxx, engine/auth.cxx)."""
    if os.name == "nt":
        return os.path.join(os.environ.get("APPDATA", "."), "SimpleDigi", "engine.token")
    if sys.platform == "darwin":
        return os.path.expanduser("~/Library/Application Support/SimpleDigi/engine.token")
    base = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    return os.path.join(base, "simpledigi", "engine.token")


def find_token(token=None, token_file=None):
    """The token to present, or None: then the engine treats this client as a monitor."""
    if token:
        return token.strip()
    explicit = token_file or None
    if not explicit and os.environ.get("SIMPLEDIGI_TOKEN"):
        return os.environ["SIMPLEDIGI_TOKEN"].strip()
    path = explicit or os.environ.get("SIMPLEDIGI_TOKEN_FILE") or default_token_file()
    try:
        with open(path) as f:
            return f.read().strip() or None
    except OSError as e:
        if explicit:
            raise ValueError("cannot read the token file %s: %s" % (path, e))
        return None


def read_picture(path):
    """A binary PPM (P6) or PGM (P5) file, 8 bits: (width, height, format, pixels)."""
    with open(path, "rb") as f:
        data = f.read()
    m = re.match(rb"(P[56])\s+(?:#[^\n]*\n\s*)*(\d+)\s+(?:#[^\n]*\n\s*)*(\d+)\s+(?:#[^\n]*\n\s*)*(\d+)\s", data)
    if not m or int(m.group(4)) != 255:
        raise ValueError("%s: not a binary PPM or PGM with 8 bits a sample" % path)
    w, h = int(m.group(2)), int(m.group(3))
    fmt, bpp = ("rgb8", 3) if m.group(1) == b"P6" else ("gray8", 1)
    pix = data[m.end():m.end() + w * h * bpp]
    if len(pix) != w * h * bpp:
        raise ValueError("%s: the file is shorter than %d x %d pixels" % (path, w, h))
    return w, h, fmt, pix


def send_picture(c, path, grey=None):
    """tx.picture with the picture in this file; it waits for the next transmission."""
    w, h, fmt, pix = read_picture(path)
    f = {"width": w, "height": h, "format": fmt, "data": base64.b64encode(pix).decode()}
    if grey is not None:
        f["grey"] = grey
    c.must("tx.picture", **f)
    return w, h


def transmit(c, text=None, tune_seconds=None, hold=False, rf_hz=None):
    """Send text (or a tune carrier for some seconds) and wait until the engine
    is back on receive. Returns the reason the transmission ended with. The
    lock must be open (c.must("tx.unlock")). rf_hz (IQ sources): the RF
    frequency to send on instead of the decoder's."""
    seen = c.tx_count
    rf = {"rfHz": rf_hz} if rf_hz is not None else {}
    if text is not None:
        if text:   # "": a picture waiting (tx.picture) and no text
            c.must("tx.send", text=text)
        c.must("tx.start", stopWhenEmpty=not hold, **rf)
    else:
        c.must("tx.tune", on=True, **rf)
        end = time.monotonic() + tune_seconds
    started = False
    while True:
        if not c.pump(0.05):
            raise ConnectionError("the engine closed the connection while transmitting")
        new = c.tx_count - seen
        for ev in (c.tx_events[-new:] if new > 0 else []):
            seen += 1
            if ev.get("state") in ("tx", "tune"):
                started = True
            elif started and ev.get("state") == "rx":
                return ev.get("reason")
        if text is None and started and time.monotonic() >= end:
            c.command("tx.tune", on=False)
            end = float("inf")


def on_off(s):
    if s.lower() in ("on", "true", "1", "yes"):
        return True
    if s.lower() in ("off", "false", "0", "no"):
        return False
    raise ValueError("expected on or off, got " + s)


def host_port(s, default_port=50001):
    host, _, port = s.rpartition(":")
    if not host:
        return s, default_port
    return host, int(port)


def wait_center(c, timeout=10):
    """Wait until an IQ source knows its window's centre. Returns it, or None."""
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        centre = c.must("state.get")["state"].get("audio", {}).get("centerRfHz")
        if centre:
            return centre
        c.pump(0.1)
    return None


def interactive_line(c, line):
    """One typed command. Returns False to leave."""
    w = line.split(None, 1)
    if not w:
        return True
    verb, arg = w[0].lower(), (w[1].strip() if len(w) > 1 else "")
    try:
        if verb == "quit":
            return False
        elif verb == "shutdown":
            c.command("engine.quit")
            return False
        elif verb == "mode":
            r = c.command("mode.set", mode=arg)
        elif verb == "carrier":
            r = c.command("rx.set", carrierHz=float(arg))
        elif verb == "afc":
            r = c.command("rx.set", afc=on_off(arg))
        elif verb == "rev":
            r = c.command("rx.set", reverse=on_off(arg))
        elif verb == "sql":
            r = c.command("rx.set", squelchLevel=float(arg)) if arg.replace(".", "").isdigit() else c.command("rx.set", squelch=on_off(arg))
        elif verb == "modes":
            r = c.command("mode.list")
            c.note(" ".join(m["name"] for m in r.get("modes", [])))
        elif verb == "state":
            r = c.command("state.get")
            c.note(json.dumps(r.get("state"), indent=1))
        elif verb == "history":
            r = c.command("rx.history")
            c.note(r.get("text", ""))
        elif verb == "tci":
            h, p = host_port(arg)
            r = c.command("audio.open", source="tci", host=h, port=p)
        elif verb == "iq":
            h, p = host_port(arg)
            r = c.command("audio.open", source="tci", kind="iq", host=h, port=p)
        elif verb == "rf":
            r = c.command("rx.set", rfHz=float(arg))
        elif verb == "center":
            r = c.command("rig.set", centerRfHz=float(arg))
        elif verb == "swap":
            r = c.command("audio.set", iqSwap=on_off(arg))
        elif verb == "wav":
            r = c.command("audio.open", source="wav", path=arg)
        elif verb == "soundcard":
            r = c.command("audio.open", source="soundcard")
        elif verb == "devices":
            r = c.command("audio.devices")
            for d in r.get("devices", []):
                c.note(device_line(d))
        elif verb == "close":
            r = c.command("audio.close")
        elif verb == "gain":
            r = c.command("audio.set", gainDb=float(arg))
        elif verb == "freq":
            r = c.command("rig.set", frequencyHz=float(arg))
        elif verb == "rigmode":
            r = c.command("rig.set", modulation=arg.upper())
        elif verb == "unlock":
            r = c.command("tx.unlock")
            c.unlocked = c.unlocked or bool(r.get("ok"))
        elif verb == "lock":
            r = c.command("tx.lock")
        elif verb == "send":
            r = c.command("tx.send", text=arg + "\n")
        elif verb == "tx":
            r = c.command("tx.start", stopWhenEmpty=arg.lower() != "hold")
        elif verb == "stop":
            r = c.command("tx.stop")
        elif verb == "abort":
            r = c.command("tx.abort")
        elif verb == "tune":
            r = c.command("tx.tune", on=on_off(arg))
        elif verb == "level":
            r = c.command("tx.set", levelDb=float(arg))
        elif verb == "json":
            r = c.command(**json.loads(arg))
            c.note(json.dumps(r))
        else:
            c.note("commands: mode carrier afc sql rev gain modes state history tci iq wav close json quit shutdown\n"
                   "radio: freq rigmode   IQ: rf center swap   transmit: unlock lock send tx stop abort tune level")
            return True
        if not r.get("ok"):
            c.note("error: %s (%s)" % (r.get("message"), r.get("error")))
    except (ValueError, TypeError, TimeoutError) as e:
        c.note("error: %s" % e)
    return True


def device_line(d):
    """One line of audio.devices: direction, name, API, default marks."""
    io = ("in " if d.get("input") else "   ") + ("out" if d.get("output") else "   ")
    marks = [m for m, k in (("default input", "defaultInput"), ("default output", "defaultOutput")) if d.get(k)]
    return "%s  %s  [%s]%s" % (io, d.get("name", ""), d.get("api", ""), ("  (" + ", ".join(marks) + ")") if marks else "")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0], epilog="See the top of this file for examples.")
    ap.add_argument("--url", default="ws://127.0.0.1:52701", help="engine address (default %(default)s)")
    ap.add_argument("--token", help="the engine's token (better: --token-file, which keeps it off the command line)")
    ap.add_argument("--token-file", metavar="PATH", help="file holding the engine's token (default: the engine's own place, see above)")
    ap.add_argument("--monitor", action="store_true", help="connect without the token: watch only")
    ap.add_argument("--mode", help="set the mode (a name from --modes)")
    ap.add_argument("--carrier", type=float, help="set the audio carrier, Hz")
    ap.add_argument("--afc", help="on or off")
    ap.add_argument("--squelch", help="on, off, or a level 0-100")
    ap.add_argument("--reverse", help="on or off")
    ap.add_argument("--add-decoder", action="append", default=[], metavar="MODE@HZ",
                    help="run another decoder beside decoder 0 on the same audio, in MODE at audio carrier HZ (repeatable); "
                         "its text is shown with -s and printed when the client leaves")
    ap.add_argument("--gain", type=float, metavar="DB", help="gain on receive audio before the modem, -60 to 60 (negative attenuates)")
    ap.add_argument("--tci", metavar="HOST:PORT", help="take audio and rig state from this TCI server")
    ap.add_argument("--receiver", type=int, default=0, help="TCI receiver number")
    ap.add_argument("--iq", action="store_true", help="with --tci: take the radio's wideband IQ (a 9 kHz window) instead of its audio")
    ap.add_argument("--rf", type=float, metavar="HZ", help="IQ source: tune the decoder to this RF frequency (inside the window)")
    ap.add_argument("--center", type=float, metavar="HZ", help="IQ source: move the window's centre here, inside the radio's IQ stream (the radio is not retuned)")
    ap.add_argument("--iq-swap", metavar="ON|OFF", help="IQ source: swap I and Q (a mirrored stream); remembered for this TCI server")
    ap.add_argument("--wideband", action="store_true", help="IQ source: ask for the window's spectrum rows (summarised with -s)")
    ap.add_argument("--tx-rf", type=float, metavar="HZ", help="IQ source: with --tx or --tune, send on this RF frequency instead of the decoder's")
    ap.add_argument("--wav", metavar="PATH", help="play this recording as the audio source (path as the engine sees it)")
    ap.add_argument("--fast", action="store_true", help="with --wav: as fast as the decoder goes, not real time")
    ap.add_argument("--devices", action="store_true", help="list the sound devices and leave")
    ap.add_argument("--soundcard", action="store_true", help="take audio from a sound card (--input and --output, else the ones in the settings)")
    ap.add_argument("--input", metavar="NAME", help="with --soundcard: the sound input, by name (--devices lists them)")
    ap.add_argument("--output", metavar="NAME", help="with --soundcard: the sound output, by name")
    ap.add_argument("--ptt", choices=["vox", "rigctld", "rts", "dtr"], help="with --soundcard: how to key the radio (saved as engine.pttMethod)")
    ap.add_argument("--ptt-port", metavar="PATH", help="with --ptt rts or dtr: the serial port")
    ap.add_argument("--rigctld", metavar="HOST:PORT", help="with --soundcard: read and set the radio's VFO and mode through hamlib's rigctld")
    ap.add_argument("--rx-ppm", type=int, metavar="PPM", help="sound card input clock correction")
    ap.add_argument("--tx-ppm", type=int, metavar="PPM", help="sound card output clock correction")
    ap.add_argument("--close-audio", action="store_true", help="close the audio source")
    ap.add_argument("--spectrum", action="store_true", help="ask for spectrum rows (summarised with -s)")
    ap.add_argument("--modes", action="store_true", help="list modes and leave")
    ap.add_argument("--state", action="store_true", help="print the engine's state and leave")
    ap.add_argument("--history", action="store_true", help="first print the text the engine already decoded")
    ap.add_argument("--send", action="append", default=[], metavar="JSON", help="send a raw command, print its reply (repeatable)")
    ap.add_argument("--rig-freq", type=float, metavar="HZ", help="tune the radio to this frequency")
    ap.add_argument("--rig-mode", metavar="NAME", help="set the radio's mode (DIGU, USB, ...)")
    ap.add_argument("--unlock", action="store_true", help="open the engine's transmit lock for this client (needed by --tx and --tune)")
    ap.add_argument("--tx", metavar="TEXT", help="TRANSMIT this text in the current mode, wait until it is sent, then go on")
    ap.add_argument("--picture", metavar="PATH", help="with --tx, or alone: TRANSMIT this picture (binary PPM or PGM) in MFSK, THOR, IFKP, FSQ or WEFAX: before the text (in FSQ after it, and the text must be its header, 'allcall%% S')")
    ap.add_argument("--grey", action="store_true", help="with --picture: send it in grey")
    ap.add_argument("--tune", type=float, metavar="SECONDS", help="TRANSMIT a tuning carrier for this long")
    ap.add_argument("--tx-level", type=float, metavar="DB", help="level of transmit audio, -60 to 0")
    ap.add_argument("--until-ended", action="store_true", help="leave when the recording has been played to its end")
    ap.add_argument("--seconds", type=float, help="leave after this many seconds")
    ap.add_argument("--no-watch", action="store_true", help="leave once the options above are done")
    ap.add_argument("--quit-engine", action="store_true", help="stop the engine when leaving")
    ap.add_argument("-s", "--status", action="store_true", help="show status, level, rig and other events on stderr")
    ap.add_argument("--json", action="store_true", help="print every event as a JSON line on stdout instead")
    ap.add_argument("-i", "--interactive", action="store_true", help="read commands from stdin while watching")
    a = ap.parse_args()
    if (a.rf is not None or a.center is not None or a.iq_swap or a.wideband) and not (a.tci and a.iq):
        sys.exit("sdcli: --rf, --center, --iq-swap and --wideband need an IQ source: --tci HOST:PORT --iq")
    if (a.tx is not None or a.tune is not None or a.tx_level is not None) and not a.unlock:
        sys.exit("sdcli: --tx, --tune and --tx-level key or set up the transmitter: add --unlock to say you mean it")

    try:
        token = None if a.monitor else find_token(a.token, a.token_file)
        c = Client(a.url, show_status=a.status, as_json=a.json, token=token)
    except (OSError, ConnectionError, ValueError) as e:
        sys.exit("sdcli: cannot connect to %s: %s" % (a.url, e))
    code = 0
    try:
        c.pump(0.2)   # hello and state
        if a.devices:
            for d in c.must("audio.devices")["devices"]:
                print(device_line(d))
            return 0
        if a.modes:
            for m in c.must("mode.list")["modes"]:
                print(m["name"])
            return 0
        if a.state:
            print(json.dumps(c.must("state.get")["state"], indent=1))
            return 0
        if a.history:
            sys.stdout.write(c.must("rx.history")["text"])
            sys.stdout.flush()
        if a.mode:
            c.must("mode.set", mode=a.mode)
        rx = {}
        if a.carrier is not None:
            rx["carrierHz"] = a.carrier
        if a.afc:
            rx["afc"] = on_off(a.afc)
        if a.reverse:
            rx["reverse"] = on_off(a.reverse)
        if a.squelch:
            if a.squelch.replace(".", "").isdigit():
                rx["squelchLevel"] = float(a.squelch)
            else:
                rx["squelch"] = on_off(a.squelch)
        if rx:
            c.must("rx.set", **rx)
        for spec in a.add_decoder:
            m, _, hz = spec.rpartition("@")
            r = c.must("decoder.create", mode=m, carrierHz=float(hz))
            print("decoder %d: %s at %s Hz" % (r["decoder"], m, hz), file=sys.stderr, flush=True)
        if a.gain is not None:
            c.must("audio.set", gainDb=a.gain)
        if a.spectrum:
            c.must("stream.set", spectrum={"enabled": True})
        for raw in a.send:
            r = c.command(**json.loads(raw))
            print(json.dumps(r), file=sys.stderr if not a.no_watch else sys.stdout, flush=True)
        if a.close_audio:
            c.must("audio.close")
        if a.tci:
            h, p = host_port(a.tci)
            c.must("audio.open", source="tci", host=h, port=p, receiver=a.receiver, **({"kind": "iq"} if a.iq else {}))
        sc = {}
        if a.ptt:
            sc["engine.pttMethod"] = a.ptt
        if a.ptt_port is not None:
            sc["engine.pttPort"] = a.ptt_port
        if a.rigctld:
            h, p = host_port(a.rigctld, 4532)
            sc.update({"engine.rigControl": "rigctld", "engine.rigctldHost": h, "engine.rigctldPort": p})
        if a.rx_ppm is not None:
            sc["engine.rxPpm"] = a.rx_ppm
        if a.tx_ppm is not None:
            sc["engine.txPpm"] = a.tx_ppm
        for k, v in sc.items():
            c.must("settings.set", key=k, value=v)
        if a.soundcard:
            dev = {}
            if a.input is not None:
                dev["input"] = a.input
            if a.output is not None:
                dev["output"] = a.output
            c.must("audio.open", source="soundcard", **dev)
        if a.wav:
            c.audio_state = None
            c.must("audio.open", source="wav", path=os.path.abspath(a.wav), pace="fast" if a.fast else "realtime")

        rig = {}
        if a.rig_freq is not None:
            rig["frequencyHz"] = a.rig_freq
        if a.rig_mode:
            rig["modulation"] = a.rig_mode.upper()
        if a.tci and (rig or a.tx is not None or a.tune is not None):
            end = time.monotonic() + 10   # the radio has to be there first
            while not c.must("state.get")["state"].get("rig", {}).get("connected") and time.monotonic() < end:
                c.pump(0.1)
            c.pump(0.3)
        if rig:
            c.must("rig.set", **rig)
        if a.iq and (a.rf is not None or a.center is not None or a.iq_swap or a.wideband):
            if not wait_center(c):
                sys.exit("sdcli: the IQ source did not report its window's centre within 10 s")
            if a.iq_swap:
                c.must("audio.set", iqSwap=on_off(a.iq_swap))
            if a.center is not None:
                c.must("rig.set", centerRfHz=a.center)
                end = time.monotonic() + 5
                while wait_center(c) != a.center and time.monotonic() < end:
                    c.pump(0.1)
            if a.rf is not None:
                c.must("rx.set", rfHz=a.rf)
            if a.wideband:
                c.must("stream.set", wideband={"enabled": True})
        if a.unlock:
            c.must("tx.unlock")
            c.unlocked = True
        if a.tx_level is not None:
            c.must("tx.set", levelDb=a.tx_level)
        if a.tune is not None:
            c.note("sdcli: tune ended: %s" % transmit(c, tune_seconds=a.tune, rf_hz=a.tx_rf))
        if a.picture:
            w, h = send_picture(c, a.picture, True if a.grey else None)
            c.note("sdcli: a %d x %d picture is waiting to be sent" % (w, h))
        if a.tx is not None or a.picture:
            reason = transmit(c, text=a.tx if a.tx is not None else "", rf_hz=a.tx_rf)
            c.note("sdcli: transmission ended: %s" % reason)
            if reason != "done":
                code = 1

        if not a.no_watch:
            lines = queue.Queue()
            if a.interactive:
                def reader():
                    for line in sys.stdin:
                        lines.put(line)
                    lines.put(None)
                threading.Thread(target=reader, daemon=True).start()
            end = None if a.seconds is None else time.monotonic() + a.seconds
            while True:
                if not c.pump(0.1):
                    c.note("sdcli: the engine closed the connection")
                    code = 1
                    break
                if a.until_ended and c.audio_state in ("ended", "error"):
                    code = 0 if c.audio_state == "ended" else 1
                    break
                if end is not None and time.monotonic() >= end:
                    break
                try:
                    while True:
                        line = lines.get_nowait()
                        if line is None or not interactive_line(c, line):
                            raise EOFError
                except queue.Empty:
                    pass
        if a.quit_engine:
            c.command("engine.quit")
    except EOFError:
        pass
    except KeyboardInterrupt:
        if c.unlocked:   # Ctrl-C while sending: unkey now (closing the connection would too)
            try:
                c.ws.send_json({"cmd": "tx.abort"})
            except OSError:
                pass
    except (RuntimeError, ConnectionError, TimeoutError, ValueError) as e:
        print("sdcli: %s" % e, file=sys.stderr)
        code = 1
    finally:
        for n in sorted(c.other_text):   # --add-decoder: what the others decoded
            print("\ndecoder %s: %s" % (n, c.other_text[n]), file=sys.stderr, flush=True)
        if c.unlocked:
            try:
                c.ws.send_json({"cmd": "tx.lock"})
            except OSError:
                pass
        c.ws.close()
    return code


if __name__ == "__main__":
    sys.exit(main())
