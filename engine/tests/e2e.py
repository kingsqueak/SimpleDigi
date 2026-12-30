#!/usr/bin/env python3
"""e2e.py -- end-to-end tests of simpledigi-engine.

    e2e.py --engine BIN --decoder modem_decode --cli sdcli.py --fake tci_fake.py
           --corpus DIR --work DIR  protocol | wav | tci | image | tx | watchdog | safety | txmodes

protocol  greeting, commands, errors, settings file, spectrum frames, history
wav       corpus recordings through the engine's WAV source; the text the
          command-line client prints must equal what modem_decode prints
tci       a corpus recording played by the fake TCI server in real time; the
          text the command-line client prints must match modem_decode's

iq        wideband IQ input over TCI: the 9 kHz window and its spectrum,
          moving its centre, the I/Q swap remembered per server, decoding a
          signal clicked by its RF frequency, and transmitting on the
          frequency received on (measured, within 1 Hz), also from a swapped
          stream
tx        the transmit lock and the holder rule, every tx.* command, rig.set,
          tune, the time limits, and one transmission received back over TCI
watchdog  PTT drops when the client that holds transmit is killed mid-send
          or falls silent, when the radio stops taking audio, when the TCI link breaks, when
          the engine is stopped or crashes, and when the modem thread hangs
safety    a start that waits behind a busy modem thread never keys a later
          radio session; the radio is never retuned while keyed; a radio that
          has stopped reading its socket is unkeyed by resetting the connection;
          with an IQ source, a start whose VFO the radio does not confirm
          never keys, and the VFO is never moved while keyed
nbems     flmsg, flamp and flarq's interfaces (engine.nbems): the ARQ socket and
          the XML-RPC methods, played by this file; two engines on two fake
          radios, the first's transmitted audio fed to the second's receiver,
          pass an ARQ frame and a wrapped flmsg message byte for byte; nothing
          is sent while transmit is locked; text past the transmit queue's
          16000 bytes is all sent
txmodes   every mode transmits a text through the fake TCI server; the audio
          the server received is decoded by a second engine and must hold
          the text (--shard K/N runs every Nth mode)

Every test starts its own engine on a free loopback port with a settings
file of its own under --work. NOTHING HERE CAN REACH A RADIO: the only TCI
server any of these engines is told about is the fake one, which this file
starts itself on 127.0.0.1 (tci_fake.py refuses any other address), and
every settings file is a new one under --work.
"""
import argparse, array, base64, difflib, importlib.util, json, math, os, random, re, signal, socket, struct, subprocess, sys, tempfile, threading, time, wave

A = None

# GitHub's hosted runners are shared and slow: waits and the limits on how long
# something took are wider there. Strict everywhere else (E2E_SLACK overrides).
SLACK = float(os.environ.get("E2E_SLACK") or (3 if os.environ.get("GITHUB_ACTIONS") else 1))


def at_most(seconds):
    return seconds * SLACK


def at_least(seconds):
    """A lower limit measured from when the test saw the start, which may be late."""
    return seconds - 0.5 * (SLACK - 1)


def log(msg):
    print(msg, flush=True)


def fail(msg):
    log("FAIL: " + msg)
    sys.exit(1)


def check(cond, msg):
    if not cond:
        fail(msg)
    log("ok: " + msg)


def manifest():
    rows = {}
    with open(os.path.join(A.corpus, "manifest.jsonl")) as f:
        for line in f:
            if line.strip():
                r = json.loads(line)
                rows[r["mode"]] = r
    return rows


def norm(text):
    """Line ends differ between systems and RTTY wraps lines: compare on single spaces."""
    return re.sub(r"\s+", " ", text).strip()


def reference(mode, carrier, wav, extra=()):
    r = subprocess.run([A.decoder, "rx", mode, str(carrier), wav] + list(extra), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=120)
    if r.returncode != 0:
        fail("modem_decode failed for " + mode)
    return norm(as_engine_text(r.stdout))


def as_engine_text(raw):
    """modem_decode prints the modem's bytes as they come; the engine sends
    them as UTF-8, taking a byte that is not part of a UTF-8 sequence as
    Latin-1 (host.cxx, Utf8). Read them the same way, so a noise character
    such as 0xBC compares as the engine's "\u00bc", not as a replacement."""
    s = raw.decode("utf-8", "surrogateescape")
    return "".join(chr(ord(ch) - 0xDC00) if 0xDC80 <= ord(ch) <= 0xDCFF else ch for ch in s)


TOKENS = {}   # engine url -> (token file, token)


def tok(url):
    return TOKENS[url][1]


class Engine:
    def __init__(self, name, env=None, args=(), keep_log=False, settings=None):
        self.args = list(args)
        # keep_log: what the engine writes to stderr goes to a file the test reads afterwards
        self.log_path = os.path.join(A.work, "e2e-%s-stderr.log" % name) if keep_log else None
        if self.log_path and os.path.exists(self.log_path):
            os.remove(self.log_path)
        self.config = os.path.join(A.work, "e2e-%s-settings.json" % name)
        if os.path.exists(self.config):
            os.remove(self.config)
        if settings:   # a settings file to start with: {"engine": {...}, "modem": {...}}
            with open(self.config, "w") as f:
                json.dump(settings, f)
        self.env = dict(os.environ, **env) if env else None
        self.start()

    def start(self):
        self.proc = subprocess.Popen([A.engine, "--config", self.config, "--port", "0"] + self.args,
                                     stdout=subprocess.PIPE, env=self.env,
                                     stderr=open(self.log_path, "ab") if self.log_path else sys.stderr)
        line = self.proc.stdout.readline().decode()
        m = re.search(r"listening on (ws://\S+)", line)
        if not m:
            fail("the engine did not start: %r" % line)
        self.url = m.group(1)
        # the second line names the file with the token a client needs to send commands
        m = re.match(r"simpledigi-engine token file: (.+)$", self.proc.stdout.readline().decode().rstrip("\r\n"))
        if not m:
            fail("the engine did not say where its token is")
        self.token_file = m.group(1)
        self.token = open(self.token_file).read().strip()
        TOKENS[self.url] = (self.token_file, self.token)
        log("engine at " + self.url)

    def stderr_text(self):
        with open(self.log_path, "rb") as f:
            return f.read().decode("utf-8", "replace")

    def stop(self):
        if self.proc.poll() is None:
            # Windows has no SIGTERM: terminate() there kills the engine where
            # it is, with no unkey and nothing sent. Ask it to quit instead.
            if os.name != "nt" or not self.quit():
                self.proc.terminate()
        try:
            self.proc.wait(10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            fail("the engine did not stop")

    def quit(self):
        try:
            c = load_client_module().Client(self.url, token=self.token, out=open(os.devnull, "w"), err=open(os.devnull, "w"))
            ok = c.command("engine.quit", timeout=5).get("ok")
            c.ws.close()
            return bool(ok)
        except Exception as e:      # a hung engine: stopped the hard way
            log("engine.quit failed: %s" % e)
            return False

    def kill(self):
        """For an engine that was made to hang on purpose."""
        if self.proc.poll() is None:
            self.proc.kill()
        self.proc.wait(10)

    def wait_exit(self):
        try:
            return self.proc.wait(10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            fail("the engine did not exit after engine.quit")


def cli(url, *args, timeout=120):
    """Run the command-line client; return what it printed on stdout."""
    r = subprocess.run([sys.executable, A.cli, "--url", url, "--token-file", TOKENS[url][0]] + list(args),
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
    out, err = r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")
    if r.returncode != 0:
        fail("sdcli %s exited %d: %s" % (" ".join(args), r.returncode, err[-2000:]))
    return out, err


def run_limited(args, timeout=240):
    """Run a tool with its own limits on time and on what it may write: a
    modem_decode that runs away must not fill the disk before the timeout."""
    def limits():
        import resource
        resource.setrlimit(resource.RLIMIT_FSIZE, (400 << 20, 400 << 20))
        resource.setrlimit(resource.RLIMIT_CPU, (timeout, timeout + 5))
    return subprocess.run(args, capture_output=True, timeout=timeout, preexec_fn=limits if os.name != "nt" else None)


def load_client_module():
    spec = importlib.util.spec_from_file_location("sdcli", A.cli)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


# ---------------------------------------------------------------------------

def test_wav():
    rows = manifest()
    eng = Engine("wav")
    try:
        # several modems one after another on the same engine: also checks
        # that changing mode leaves nothing of the previous modem behind
        for mode in ["BPSK31", "RTTY", "MT63-1KL", "DOMX16", "THROB4", "MFSK16", "OLIVIA-8/500", "Cont-16/500",
                     "THOR22", "CW", "QPSK31", "BPSK31"]:
            if mode not in rows:
                fail("no %s recording in %s" % (mode, A.corpus))
            wav = os.path.join(A.corpus, rows[mode]["file"])
            carrier = rows[mode]["carrier_hz"]
            want = reference(mode, carrier, wav)
            out, err = cli(eng.url, "-s", "--mode", mode, "--carrier", str(carrier), "--wav", wav, "--fast", "--until-ended")
            got = norm(out)
            if got != want:
                log("modem_decode: %r" % want)
                log("engine:       %r" % got)
                log("what the client saw (rx.channelText left out):")
                for line in err.splitlines():
                    if "rx.channelText" not in line:
                        log("  " + line[:300])
                fail("%s: the client's text differs from modem_decode's" % mode)
            check(len(got) > 20, "%s: %d characters, same as modem_decode" % (mode, len(got)))
        # a client that connects afterwards can still fetch the text
        out, _ = cli(eng.url, "--history", "--no-watch")
        check(want in norm(out), "rx.history returns the text to a client that connects later")
    finally:
        eng.stop()


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def test_tci():
    rows = manifest()
    mode = "BPSK31"
    wav = os.path.join(A.corpus, rows[mode]["file"])
    carrier, seconds = rows[mode]["carrier_hz"], rows[mode]["seconds"]
    want = reference(mode, carrier, wav)

    port = free_port()
    fake = subprocess.Popen([sys.executable, A.fake, "--port", str(port), "--play", wav],
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    fake_log = []

    def reader():
        for line in fake.stdout:
            fake_log.append(line.decode("utf-8", "replace").strip())
    threading.Thread(target=reader, daemon=True).start()
    t0 = time.time()
    while not any("listening" in l for l in fake_log):   # it resamples the file first, in Python
        if fake.poll() is not None or time.time() - t0 > 180:
            fail("the fake TCI server did not start: %s" % fake_log)
        time.sleep(0.1)
    log("fake TCI server on 127.0.0.1:%d after %.1f s" % (port, time.time() - t0))

    eng = Engine("tci")
    try:
        out, err = cli(eng.url, "-s", "--mode", mode, "--carrier", str(carrier), "--tci", "127.0.0.1:%d" % port,
                       "--seconds", str(seconds + 5), timeout=seconds + 60)
        got = norm(out)
        ratio = difflib.SequenceMatcher(None, want, got, autojunk=False).ratio()
        log("modem_decode: %r" % want)
        log("engine:       %r" % got)
        check(ratio >= 0.9, "text through fake TCI matches modem_decode (similarity %.2f)" % ratio)
        check('"connected": true' in err and '"frequencyHz": 14070000' in err and '"modulation": "DIGU"' in err,
              "rig state arrived: connected, 14070000 Hz, DIGU")
        m = re.search(r'\[audio\] \{"source": "tci", "state": "running".*"sampleRate": 48000', err)
        check(m is not None, "audio event: tci running at 48000 Hz")
        # sdcli -s prints each audio.level as one line: "level: source P peak / R rms dBFS, to modem ..."
        levels = [(float(m.group(1)), float(m.group(2)), "lipping" in l) for l in err.splitlines()
                  for m in [re.match(r"level: source (-?[\d.]+) peak / (-?[\d.]+) rms dBFS", l)] if m]
        check(len(levels) >= 10 and all(not l[2] for l in levels[:15]) and -20 < levels[3][1] < 0,
              "audio.level once a second, not clipping (%d reports, rms %.1f dBFS)" % (len(levels), levels[3][1] if len(levels) > 3 else 0))

        # the saved source comes back when the engine restarts
        state, _ = cli(eng.url, "--state")
        check(json.loads(state)["audio"]["source"] == "tci", "state shows the tci source")
        cli(eng.url, "--no-watch", "--quit-engine")
        check(eng.wait_exit() == 0, "engine.quit stops the engine with status 0")
        saved = json.load(open(eng.config))
        check(saved["engine"]["audioSource"] == "tci" and saved["engine"]["tciPort"] == port and saved["engine"]["mode"] == mode
              and saved["engine"]["carrierHz"] == carrier, "settings file holds the source, mode and carrier")
        old_token = eng.token
        eng.start()
        check(eng.token != old_token, "a restarted engine has a new token")
        time.sleep(2.0)
        st = json.loads(cli(eng.url, "--state")[0])
        check(st["audio"]["source"] == "tci" and st["audio"]["state"] == "running" and st["decoders"][0]["mode"]["mode"] == mode
              and st["decoders"][0]["rx"]["carrierHz"] == carrier, "after a restart the engine is back on TCI in the saved mode")
    finally:
        eng.stop()
        fake.terminate()
        fake.wait(10)
    time.sleep(0.2)
    # nobody unlocked transmit: the fake logs "trx on" if it is ever asked to transmit
    check(not any("trx" in l for l in fake_log), "the engine sent no trx command to the TCI server")
    check(any("client connected" in l for l in fake_log), "the fake TCI server saw the engine connect")


def test_protocol():
    sd = load_client_module()
    rows = manifest()
    eng = Engine("protocol", args=["--allow-origin", "http://localhost:5173"])
    try:
        # plain HTTP gets a plain answer, not a hang
        host, port = re.match(r"ws://(.+):(\d+)", eng.url).groups()
        s = socket.create_connection((host, int(port)), timeout=5)
        s.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n\r\n")
        data = b""
        while True:
            d = s.recv(4096)
            if not d:
                break
            data += d
        s.close()
        check(data.startswith(b"HTTP/1.1 400"), "a plain HTTP request gets 400 and the connection closes")

        # ---- who may connect, and who may command (finding 1 of the design review)
        check(re.fullmatch(r"[0-9a-f]{64}", eng.token) is not None, "the token file holds 64 hex digits")
        if os.name != "nt":
            check(os.stat(eng.token_file).st_mode & 0o777 == 0o600, "the token file can be read by its owner only (mode 0600)")

        def refused(**kw):
            try:
                sd.Client(eng.url, err=open(os.devnull, "w"), **kw).ws.close()
                return None
            except ConnectionError as e:
                return str(e)
        r = refused(origin="http://evil.example")
        check(r and " 403" in r, "a web page (Origin: http://evil.example) is refused on loopback: 403")
        r = refused(origin="http://evil.example", token=eng.token)
        check(r and " 403" in r, "also when it presents the right token")
        r = refused(origin="null")
        check(r and " 403" in r, "Origin: null (a local file in a browser) is refused")
        check(refused(origin="http://localhost:5173", token=eng.token) is None and refused(origin="HTTP://LOCALHOST:5173/") is None,
              "an origin given with --allow-origin may connect")
        r = refused(token="0" * 64)
        check(r and " 401" in r, "a wrong token in the Authorization header: 401, not a quiet monitor")

        mon = sd.Client(eng.url, err=open(os.devnull, "w"))        # no Origin, no token: a monitor
        mon.pump(0.3)
        check(mon.hello["role"] == "monitor", "without the token: hello says role monitor")
        control = [("engine.quit", {}), ("rx.clear", {}), ("mode.set", {"mode": "RTTY"}), ("rx.set", {"carrierHz": 1200}),
                   ("audio.open", {"source": "tci", "host": "127.0.0.1", "port": 1}), ("audio.close", {}), ("audio.set", {"gainDb": -3}),
                   ("settings.set", {"key": "modem.rtty_shift", "value": 5}), ("settings.save", {}), ("rig.set", {"frequencyHz": 7040000}),
                   ("tx.unlock", {}), ("tx.send", {"text": "x"}), ("tx.start", {}), ("tx.stop", {}), ("tx.tune", {"on": True}),
                   ("tx.set", {"levelDb": -10}), ("decoder.create", {}), ("decoder.destroy", {}), ("audio.export", {})]
        bad = [cmd for cmd, f in control if mon.command(cmd, **f).get("error") != "not_authorized"]
        check(not bad, "a monitor gets not_authorized for all %d commands that change something%s" % (len(control), (": NOT " + " ".join(bad)) if bad else ""))
        ok = [cmd for cmd, f in (("ping", {}), ("state.get", {}), ("mode.list", {}), ("rx.history", {}), ("stream.set", {}),
                                 ("settings.list", {"prefix": "engine.tx"}), ("settings.get", {"key": "engine.mode"}),
                                 ("tx.abort", {}), ("tx.lock", {})) if mon.command(cmd, **f).get("ok")]
        check(len(ok) == 9, "a monitor may ask (ping, state.get, mode.list, rx.history, stream.set, settings.list, settings.get) and may stop a transmission (tx.abort, tx.lock)")
        st = mon.must("state.get")["state"]
        check(st["decoders"][0]["mode"]["mode"] == "BPSK31" and st["decoders"][0]["rx"]["carrierHz"] == 1000 and st["audio"]["source"] == "none" and st["tx"]["locked"] is True,
              "and nothing it sent changed anything")
        check(mon.command("auth", token="f" * 64).get("error") == "not_authorized" and mon.command("auth", token=5).get("error") == "bad_request",
              "auth with a wrong token -> not_authorized; with a number -> bad_request")
        r = mon.must("auth", token=eng.token)
        check(r["role"] == "control" and mon.command("rx.set", carrierHz=1000).get("ok"), "auth with the token makes the connection a control one")
        mon.ws.close()
        guess = sd.Client(eng.url, err=open(os.devnull, "w"))
        guess.pump(0.3)
        for _ in range(3):
            guess.command("auth", token="a" * 64)
        m = guess.ws.recv(5)
        check(m and m[0] == "closed", "three wrong tokens on one connection: the engine closes it")

        c = sd.Client(eng.url, token=tok(eng.url), err=open(os.devnull, "w"))
        c.pump(0.3)
        h = c.hello
        check(h["role"] == "control", "with the token in the Authorization header: role control")
        check(h and h["protocol"] == "simpledigi" and h["version"] == 2 and "rx" in h["capabilities"]
              and "tx" in h["capabilities"], "hello: protocol simpledigi, version 2, capabilities with rx and tx")
        st = c.must("state.get")["state"]
        check(all(k in st for k in ("sessionId", "seq", "rev", "audio", "timeline", "rig", "tx", "decoders")) and "mode" not in st
              and st["tx"] == {"locked": True, "holder": None, "state": "rx", "ptt": "off", "decoder": 0, "txId": None, "queued": 0, "picture": None, "levelDb": -6},
              "state has sessionId, seq, rev, audio, timeline, rig, tx, decoders; transmit is locked")
        d0 = st["decoders"][0]
        check(len(st["decoders"]) == 1 and d0["decoder"] == 0 and all(k in d0 for k in ("mode", "rx", "frequency", "metric", "status", "text", "messages", "image"))
              and set(d0["text"]) == {"rx", "echo", "secondary"} and set(d0["status"]) == {"main", "s1", "s2", "mode"} and d0["image"] is None,
              "state.decoders[0] has the decoder's mode, rx, frequency, metric, status slots, text marks, messages and picture")
        modes = [m["name"] for m in c.must("mode.list")["modes"]]
        ml = c.must("mode.list")["modes"]
        check("BPSK31" in modes and "RTTY" in modes and "OLIVIA-8/500" in modes and "CW" in modes and len(modes) >= 60,
              "mode.list: %d modes from the registry" % len(modes))
        b31 = [m for m in ml if m["name"] == "BPSK31"][0]
        check(b31["bandwidthHz"] > 0 and b31["adifMode"] == "PSK" and b31["longName"], "mode.list gives bandwidth, long name and ADIF names")

        def err_of(cmd, **f):
            r = c.command(cmd, **f)
            return None if r.get("ok") else r.get("error")
        check(err_of("nonsense") == "unknown_command", "unknown command -> unknown_command")
        check(err_of("mode.set", mode="BPSK32") == "unknown_mode", "unknown mode -> unknown_mode")
        check(err_of("rx.set", carrierHz=9000) == "out_of_range", "carrier 9000 -> out_of_range")
        check(err_of("rx.set", afc="yes") == "bad_request", "afc as text -> bad_request")
        check(err_of("settings.get", key="modem.nope") == "unknown_setting", "unknown setting -> unknown_setting")
        check(err_of("audio.open", source="wav", path="/no/such/file.wav") == "failed", "missing recording -> failed")
        check(err_of("mode.set", mode="RTTY", decoder=1) == "out_of_range", "decoder 1 -> out_of_range (no such decoder)")
        check(err_of("ping", decoder=0) is None, "decoder 0 is accepted")
        check(isinstance(h.get("clientId"), int), "hello gives this client its id")
        check(err_of("stream.set", events=["rx.text"]) == "not_implemented", "choosing events per client -> not_implemented")
        check(err_of("settings.set", key="modem.rtty_shift", value=2.5) == "bad_request", "a fractional value for an int setting -> bad_request")
        for cmd in ("audio.buffer", "audio.export"):
            if err_of(cmd) != "not_implemented":
                fail(cmd + " should answer not_implemented")
        log("ok: the reserved audio.buffer, audio.export answer not_implemented")
        c.ws._send(1, b"{not json")
        m = c.ws.recv(5)
        check(m and m[0] == "text" and json.loads(m[1]).get("error") == "bad_json", "broken JSON -> bad_json")
        c.ws._send(1, b'{"cmd":"rx.set","carrierHz":1e999}')
        m = c.ws.recv(5)
        check(m and m[0] == "text" and json.loads(m[1]).get("error") == "bad_json", "a number too large to hold -> bad_json")

        # settings: read a default, change it, read it back, find it in the file
        check(c.must("settings.get", key="modem.rtty_shift")["value"] == 3, "settings.get modem.rtty_shift is fldigi's default (3)")
        c.must("settings.set", key="modem.rtty_shift", value=5)
        check(c.must("settings.get", key="modem.rtty_shift")["value"] == 5, "settings.set then get")
        lst = c.must("settings.list", prefix="modem.rtty_")["settings"]
        check(len(lst) > 10 and all(set(e) >= {"key", "type", "value", "default", "label", "doc"} and e["label"] and e["doc"] for e in lst),
              "settings.list modem.rtty_: %d settings with type, default, label and help" % len(lst))
        check({e["group"] for e in lst} == {"rtty"},
              "the modem.rtty_ settings are on the page rtty")
        shift = [e for e in lst if e["key"] == "modem.rtty_shift"][0]
        check(shift["choices"][3] == {"value": 3, "label": "170 Hz"}, "modem.rtty_shift names its positions (3 is 170 Hz)")
        r = c.command("settings.set", key="modem.rtty_shift", value=4.5)
        check(not r.get("ok") and r.get("error") == "bad_request", "modem.rtty_shift 4.5 (not a whole number) -> bad_request")
        r = c.command("settings.set", key="modem.rtty_shift", value=99)
        check(not r.get("ok") and r.get("error") == "out_of_range", "modem.rtty_shift 99 (not one of its choices) -> out_of_range")
        full = c.must("settings.list")
        every = full["settings"]
        check(all(e["label"] and e["doc"] for e in every), "every setting has a label and help (%d)" % len(every))
        bounded = [e for e in every if "min" in e and "max" in e and "choices" not in e and e["type"] in ("int", "double")]
        check(all(e["min"] <= e["default"] <= e["max"] for e in bounded) and
              all(e["common"][0] <= e["common"][1] and e["min"] <= e["common"][0] and e["common"][1] <= e["max"] for e in bounded if "common" in e),
              "%d settings with limits: the default and the usual range lie within them" % len(bounded))
        lim = bounded[0]
        r = c.command("settings.set", key=lim["key"], value=lim["max"] + 1)
        check(not r.get("ok") and r.get("error") == "out_of_range", "%s above its max -> out_of_range" % lim["key"])
        check(c.must("settings.get", key=lim["key"])["value"] == lim["value"], "and the value did not change")
        groups = {e["group"] for e in full["settings"]}
        pages = [p["id"] for p in full["pages"]]
        check(pages[:2] == ["engine", "general"] and groups <= set(pages) and {"psk", "rtty", "cw"} <= groups,
              "settings.list: %d pages, every setting on one of them, none unused" % len(pages))
        check(all(e["group"] == "engine" for e in full["settings"] if e["key"].startswith("engine.")),
              "engine. settings are on the page engine")
        r = c.command("settings.set", key="modem.confirmExit", value=False)
        check(not r.get("ok") and r.get("error") == "unknown_setting",
              "a fldigi setting the engine does not keep (confirmExit) -> unknown_setting")
        c.must("settings.save")
        saved = json.load(open(eng.config))
        check(saved["modem"] == {"rtty_shift": 5}, "the settings file holds only the value that differs from its default")
        c.must("settings.set", key="modem.rtty_shift", value=3)

        # two clients: a change made by one is an event for both
        c2 = sd.Client(eng.url, token=tok(eng.url), err=open(os.devnull, "w"))
        c2.pump(0.3)
        c.must("mode.set", mode="RTTY")
        seen = []
        end = time.time() + 3
        while time.time() < end and not seen:
            m = c2.ws.recv(0.5)
            if m and m[0] == "text" and json.loads(m[1]).get("event") == "mode":
                seen.append(json.loads(m[1]))
        check(seen and seen[0]["mode"] == "RTTY", "a mode change by one client reaches the other as an event")
        c2.ws.close()

        # spectrum: off until asked for; then rows whose peak is the signal
        mode = "BPSK31"
        wav = os.path.join(A.corpus, rows[mode]["file"])
        carrier = rows[mode]["carrier_hz"]
        c.must("mode.set", mode=mode)
        c.must("rx.set", carrierHz=carrier)
        r = c.must("stream.set", spectrum={"enabled": True, "loHz": 2000, "hiHz": 3500})
        check(r["spectrum"] == {"enabled": True, "loHz": 2000, "hiHz": 3500, "every": 1}, "stream.set repeats the settings in force")
        c.must("audio.open", source="wav", path=wav, pace="fast")
        frames, text, ended, texts = [], "", False, []
        scan_shown, scan_clears, scan_bad = set(), 0, 0
        end = time.time() + 30
        while time.time() < end and not ended:
            m = c.ws.recv(0.5)
            if not m:
                continue
            if m[0] == "binary":
                frames.append(sd.parse_binary(m[1]))
            elif m[0] == "text":
                j = json.loads(m[1])
                if j.get("event") == "rx.text" and j["channel"] == "rx":
                    text += j["text"]
                    texts.append(j)
                if j.get("event") == "rx.channelText":
                    scan_shown.add(j["channel"])
                elif j.get("event") == "rx.channelClear":
                    scan_clears += 1
                    if j["channel"] not in scan_shown:
                        scan_bad += 1
                    scan_shown.discard(j["channel"])
                ended = j.get("event") == "audio" and j.get("state") == "ended"
        check(ended, "audio event 'ended' after the recording")
        while True:   # events go before spectrum rows: the last rows can come after "ended"
            m = c.ws.recv(0.5)
            if not m:
                break
            if m[0] == "binary":
                frames.append(sd.parse_binary(m[1]))
        check(scan_bad == 0, "every rx.channelClear (%d) follows text on that scanner channel since its last clear" % scan_clears)
        n_rows = int(rows[mode]["seconds"] * 8000 / 512)
        check(abs(len(frames) - n_rows) <= 2, "one spectrum row per 512 samples (%d rows)" % len(frames))
        f0, f1 = frames[0]["timeMs"], frames[-1]["timeMs"]
        f = frames[len(frames) // 2]
        check(f["type"] == 1 and f["bins"] == 1500 and len(f["data"]) == 1500 and f["startHz"] == 2000 and f["hzPerBin"] == 1
              and f["refDb"] == 0 and f["dbPerStep"] == 0.5, "spectrum header: 1500 one-hertz bins from 2000 Hz, 0.5 dB steps")
        peak = max(range(1500), key=f["data"].__getitem__)
        level = f["refDb"] - (255 - f["data"][peak]) * f["dbPerStep"]
        check(abs(2000 + peak - carrier) <= 20 and -30 < level < 0, "spectrum peak at %d Hz, %.1f dBFS (carrier %d)" % (2000 + peak, level, carrier))
        check([x["seq"] for x in frames] == list(range(len(frames))), "spectrum seq counts up from 0 without gaps")
        dt = [b["timeMs"] - a["timeMs"] for a, b in zip(frames, frames[1:])]
        check(all(abs(x - 64.0) < 0.01 for x in dt), "spectrum rows are stamped 64 ms apart by the audio clock (played fast)")
        check(norm(text) == reference(mode, carrier, wav), "text over the same connection equals modem_decode's")
        pos, good = texts[0]["offset"], True
        for t in texts:
            good = good and t["offset"] == pos and t["decoder"] == 0 and abs(t["audioHz"] - carrier) < 5
            pos += len(t["text"])
        check(good, "rx.text carries decoder 0, the tracked frequency, and offsets that add up")
        t0, t1 = texts[0]["timeMs"], texts[-1]["timeMs"]
        check(f0 - 100 <= t0 <= t1 <= f1 + 100, "rx.text timeMs lies on the audio time line of the recording")
        row_times = [x["timeMs"] for x in frames]
        off = max(min(abs(t["timeMs"] - r) for r in row_times) for t in texts)
        check(any(t["timeMs"] % 1000 for t in texts) and all(t["timeMs"] == int(t["timeMs"]) for t in texts) and off < 70,
              "rx.text timeMs keeps its milliseconds (whole ones) and is within %.0f ms of a spectrum row" % off)
        hist = c.must("rx.history", maxChars=10)
        check(hist["offset"] + len(hist["text"]) == pos and text.endswith(hist["text"]), "rx.history gives the stream offset of what it returns")

        # the receive level control: levels before and after the gain
        def play(gain):
            c.must("audio.set", gainDb=gain)
            c.must("mode.set", mode=mode)             # a fresh decoder, as modem_decode has
            c.must("rx.set", carrierHz=carrier)
            c.must("audio.open", source="wav", path=wav, pace="fast")
            got, lv, done, t_end = "", [], False, time.time() + rows[mode]["seconds"] + 30
            while time.time() < t_end and not done:
                m = c.ws.recv(0.5)
                if m and m[0] == "text":
                    j = json.loads(m[1])
                    if j.get("event") == "rx.text" and j["channel"] == "rx":
                        got += j["text"]
                    elif j.get("event") == "audio.level":
                        lv.append(j)
                    done = j.get("event") == "audio" and j.get("state") == "ended"
            return norm(got), lv
        c.must("stream.set", spectrum={"enabled": False})
        text0, lv0 = play(0)
        text12, lv12 = play(-12)
        check(err_of("audio.set", gainDb=80) == "out_of_range", "audio.set gainDb 80 -> out_of_range")
        c.must("audio.set", gainDb=0)
        a0, a12 = lv0[2], lv12[2]
        check(len(lv0) >= 5 and a0["postRmsDbfs"] == a0["rmsDbfs"] and a0["postPeakDbfs"] == a0["peakDbfs"] and a0["gainDb"] == 0
              and a0["overPct"] == 0 and a0["postClipping"] is False, "audio.level at 0 dB gain: the level to the modem equals the source's")
        check(abs(a12["postRmsDbfs"] - (a12["rmsDbfs"] - 12)) <= 0.3 and abs(a12["postPeakDbfs"] - (a12["peakDbfs"] - 12)) <= 0.3
              and a12["gainDb"] == -12 and abs(a12["peakDbfs"] - a0["peakDbfs"]) <= 0.3 and abs(a12["rmsDbfs"] - a0["rmsDbfs"]) <= 0.5,
              "at -12 dB the level to the modem is 12 dB lower (%.1f dBFS rms) and the source level is unchanged (%.1f)" % (a12["postRmsDbfs"], a12["rmsDbfs"]))
        ref = reference(mode, carrier, wav)
        check(text0 == ref and text12 == ref, "the decode is the same at 0 and at -12 dB, and equals modem_decode's")

        # ---- design review 14, 15, 16, 17, 20: what a command may hold ---------
        def raw(text):
            """Send bytes as one text frame; the next reply."""
            c.ws._send(1, text if isinstance(text, bytes) else text.encode())
            while True:
                m = c.ws.recv(5)
                if m is None or m[0] == "closed":
                    fail("no reply to %r" % text)
                if m[0] == "text" and "reply" in json.loads(m[1]):
                    return json.loads(m[1])
        # 16: an id is a string or a whole number from 0 to 2^53
        for bad in ('{"a":1}', "[1]", "1.5", "-1", "1e300", "true", '"%s"' % ("x" * 129)):
            r = raw('{"cmd":"ping","id":%s}' % bad)
            if r.get("error") != "bad_request" or "id" in r:
                fail("id %s: %r" % (bad[:20], r))
        log("ok: an id that is an object, an array, a fraction, negative, over 2^53, a boolean or too long -> bad_request, and is not echoed")
        check(raw('{"cmd":"ping","id":9007199254740992}').get("id") == 9007199254740992 and raw('{"cmd":"ping","id":"a-1"}').get("id") == "a-1"
              and raw('{"cmd":"ping","id":0}').get("ok") and "id" not in raw('{"cmd":"ping","id":null}'),
              "ids: 2^53, a string and 0 are echoed; null is no id")
        # 20: field types are checked, for every command; nothing turns into false or a default
        wrong = [("stream.set", {"spectrum": {"enabled": "yes"}}), ("stream.set", {"scope": {"enabled": 1}}),
                 ("stream.set", {"images": {"enabled": "true"}}), ("stream.set", {"spectrum": True}),
                 ("stream.set", {"spectrum": {"every": 2.5}}), ("audio.open", {"source": "wav", "path": 5}),
                 ("audio.open", {"source": "wav", "path": "x.wav", "loop": "no"}), ("audio.open", {"source": "tci", "port": "1"}),
                 ("audio.open", {}), ("mode.set", {"mode": 31}), ("mode.set", {}), ("rx.set", {"squelch": 0}),
                 ("rx.set", {"carrierHz": "1500"}), ("rx.history", {"maxChars": 2.5}), ("rx.history", {"maxChars": "10"}),
                 ("settings.get", {"key": 1}), ("settings.set", {"key": "modem.rsid"}), ("settings.list", {"prefix": 1}),
                 ("audio.set", {"gainDb": "3"}), ("auth", {"token": 5}), ("auth", {}), ("ping", {"decoder": "0"}), ("ping", {"decoder": 0.5}),
                 ("tx.stop", {"afterQueue": "yes"}), ("tx.tune", {"on": 1}), ("tx.tune", {}), ("tx.start", {"stopWhenEmpty": 0}),
                 ("tx.send", {"text": 5}), ("tx.set", {"levelDb": "-6"}), ("rig.set", {"frequencyHz": "14070000"})]
        for cmd, f in wrong:
            if err_of(cmd, **f) != "bad_request":
                fail("%s %r should be bad_request, got %r" % (cmd, f, err_of(cmd, **f)))
        log("ok: a field of the wrong JSON type, or a required one missing -> bad_request (%d cases over 14 commands)" % len(wrong))
        check(c.must("stream.set")["spectrum"]["enabled"] is False and c.must("stream.set")["scope"]["enabled"] is False,
              "a refused stream.set changed nothing")
        check(err_of("ping", colour="red") == "bad_request" and err_of("mode.set", mode="RTTY", Mode="CW") == "bad_request"
              and err_of("stream.set", spectrum={"enable": True}) == "bad_request",
              "a field the command does not have -> bad_request (a misspelt option is not quietly ignored)")
        check(err_of("rx.set", afc=None) is None and err_of("ping", id2=None) == "bad_request", "a field given as null counts as not given")
        check(err_of("rx.history", maxChars=-1) == "out_of_range" and err_of("rx.history", fromOffset=-5) == "out_of_range",
              "rx.history: a negative count or offset -> out_of_range")
        # 20: JSON that is not valid Unicode is refused
        for what, text in (("a lone high surrogate", b'{"cmd":"ping","id":"\\ud83d"}'), ("a lone low surrogate", b'{"cmd":"ping","id":"\\ude00x"}'),
                           ("bytes that are not UTF-8", b'{"cmd":"ping","id":"\xff\xfe"}'), ("an overlong form", b'{"cmd":"ping","id":"\xc0\xaf"}'),
                           ("a surrogate in UTF-8", b'{"cmd":"ping","id":"\xed\xa0\x80"}'), ("an escape JSON does not have", b'{"cmd":"ping","id":"\\x41"}'),
                           ("a raw control character", b'{"cmd":"ping","id":"a\x01b"}')):
            if raw(text).get("error") != "bad_json":
                fail(what + " should be bad_json")
        log("ok: lone surrogates, bytes that are not UTF-8, overlong forms, unknown escapes, raw control characters -> bad_json")
        # numbers as JSON writes them, not as strtod reads them (second review)
        for text in (b'{"cmd":"ping","id":01}', b'{"cmd":"ping","id":1.}', b'{"cmd":"ping","id":.5}', b'{"cmd":"ping","id":+1}',
                     b'{"cmd":"ping","id":1e}', b'{"cmd":"ping","id":-}', b'{"cmd":"ping","id":1.5.2}'):
            if raw(text).get("error") != "bad_json":
                fail("%r should be bad_json" % text)
        check(raw(b'{"cmd":"ping","id":120}').get("id") == 120 and raw(b'{"cmd":"ping","id":1.2e2}').get("id") == 120 and raw(b'{"cmd":"ping","id":0}').get("id") == 0,
              "numbers: 01, 1., .5, +1, 1e are bad_json; 120, 1.2e2 and 0 are taken")
        check(raw(b'{"cmd":"ping","id":"\\ud83d\\ude00 \xc3\xa9"}').get("id") == "\U0001F600 \u00e9", "a surrogate pair and UTF-8 are taken, and echoed as UTF-8")
        # 14: an option that is in the protocol and not built does not look as if it worked
        check(err_of("stream.set", decoders=[0]) == "not_implemented", "stream.set decoders -> not_implemented")
        check(err_of("rx.history", annotations=True) == "not_implemented" and err_of("rx.history", annotations=False) is None,
              "rx.history annotations:true -> not_implemented")
        check(err_of("audio.open", source="wav", path=wav, kind="iq") == "not_implemented"
              and err_of("audio.open", source="wav", path=wav, kind="video") == "bad_request"
              and c.must("state.get")["state"]["audio"]["state"] != "running",
              "audio.open kind:iq -> not_implemented, and no ordinary audio is opened in its place")
        for cmd in ("tx.schedule", "tx.cancel"):
            if err_of(cmd) != "not_implemented":
                fail(cmd + " should answer not_implemented")
        log("ok: the reserved tx.schedule and tx.cancel answer not_implemented")

        # 15: rx.history counts characters, not bytes. A transmission with letters of two bytes each.
        sent = "gr\u00fc\u00dfe \u00e4\u00f6\u00fc \u00e9\u00e8\u00ea \u00f1 1234 de sd1test"
        uwav = os.path.join(A.work, "e2e-protocol-utf8.wav")
        r = run_limited([A.decoder, "tx", "BPSK63", "1500", uwav, sent, "-maxtx", "60"])
        if r.returncode != 0:
            fail("modem_decode tx BPSK63 failed: " + r.stderr.decode("utf-8", "replace")[-300:])
        other = make_client(sd, eng.url, monitor=True)   # a second client, to see what is announced
        c.must("rx.clear")
        other.pump(0.3)
        cleared = [j for j in other.events if j.get("event") == "rx.cleared"]
        base = c.must("rx.history")
        check(len(cleared) == 1 and cleared[0]["decoder"] == 0 and cleared[0]["channel"] == "rx" and cleared[0]["offset"] == base["next"]
              and isinstance(cleared[0].get("timeMs"), (int, float))
              and base["text"] == "" and base["offset"] == base["next"],
              "rx.clear is announced to the other clients (rx.cleared with the offset, %d) and offsets do not start again" % base["next"])
        c.must("mode.set", mode="BPSK63")
        c.must("rx.set", carrierHz=1500)
        c.must("audio.open", source="wav", path=uwav, pace="fast")
        got, t_end, last_ms = "", time.time() + 60, None
        while time.time() < t_end:
            m = c.ws.recv(0.5)
            if m and m[0] == "text":
                j = json.loads(m[1])
                if j.get("event") == "rx.text" and j["channel"] == "rx":
                    got += j["text"]
                    last_ms = j["timeMs"]
                if j.get("event") == "audio" and j.get("state") == "ended":
                    break
        at = got.find("gr\u00fc\u00dfe")
        check(at >= 0 and sent in got, "a transmission with two-byte letters is received (%r)" % got.strip()[:40])
        full = c.must("rx.history")
        check(full["text"] == got and full["offset"] == base["next"] and full["next"] == base["next"] + len(got),
              "rx.history: offset and next count characters (%d characters, %d bytes)" % (len(got), len(got.encode())))
        for n in range(0, len(got) + 1):
            hpart = c.must("rx.history", maxChars=n)
            if hpart["text"] != got[len(got) - n:] or hpart["offset"] != full["next"] - n:
                fail("rx.history maxChars=%d gave %r" % (n, hpart))
        log("ok: rx.history maxChars=n gives the last n characters for every n up to %d, also where a letter has two bytes" % len(got))
        mid = full["offset"] + at + 3   # between the two-byte letters of "grüße"
        part = c.must("rx.history", fromOffset=mid)
        check(part["text"] == got[at + 3:] and part["offset"] == mid and "missed" not in part, "rx.history fromOffset gives the text from that character on")
        early = c.must("rx.history", fromOffset=0)
        check(early["offset"] == full["offset"] and early.get("missed") == full["offset"] and early["text"] == got,
              "rx.history from before what is held: what is held, and how many characters were missed (%s)" % early.get("missed"))
        check(c.must("rx.history", fromOffset=full["next"] + 99)["text"] == "" and c.must("rx.history", fromOffset=mid, maxChars=4)["text"] == got[-4:],
              "rx.history: an offset past the end gives nothing; with both, the last maxChars after fromOffset")
        # Third review: rx.cleared says when the last text was, whatever else happened since
        c.must("rx.set", carrierHz=1500)   # a reply from the modem thread, with a later time of its own
        time.sleep(0.3)
        c.must("rx.clear")
        other.pump(0.3)
        c.pump(0.1)   # its own rx.cleared
        cleared = [j for j in other.events if j.get("event") == "rx.cleared"]
        check(len(cleared) == 2 and last_ms is not None and cleared[1]["timeMs"] == last_ms,
              "rx.cleared.timeMs is the time of the last received text (%s), not of a later reply (%s)" % (last_ms, cleared[-1]["timeMs"]))
        other.ws.close()

        # a binary frame from a client is refused
        c.ws._send(2, b"\x00\x01")
        m = c.ws.recv(5)
        check(m and m[0] == "closed", "a binary frame from a client closes that connection")
    finally:
        eng.stop()


def test_image():
    """A picture sent by modem_decode (MFSK16) and received through the engine:
    image.start, the rows as binary frames, image.end; the pixels must equal
    what modem_decode itself receives from the same recording."""
    sd = load_client_module()
    spec = importlib.util.spec_from_file_location("image_check", A.decoder_tests)
    ic = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(ic)
    work = os.path.join(A.work, "e2e-image")
    os.makedirs(work, exist_ok=True)
    card, wav, ref = os.path.join(work, "card.ppm"), os.path.join(work, "mfsk16.wav"), os.path.join(work, "ref.ppm")
    with open(card, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (ic.W, ic.H) + ic.card())
    r = subprocess.run([A.decoder, "tx", "MFSK16", "1500", wav, "test", "-image", card], capture_output=True)
    check(r.returncode == 0, "modem_decode wrote an MFSK16 transmission with a picture")
    r = subprocess.run([A.decoder, "rx", "MFSK16", "1500", wav, "-image", ref], capture_output=True)
    w, h, want = ic.read_ppm(ref)
    eng = Engine("image")
    try:
        c = sd.Client(eng.url, token=tok(eng.url), err=open(os.devnull, "w"))
        c.pump(0.3)
        check("images" in c.hello["capabilities"], "hello lists images")
        c.must("mode.set", mode="MFSK16")
        c.must("rx.set", carrierHz=1500)
        check(c.must("stream.set", images={"enabled": True})["images"] == {"enabled": True}, "stream.set images")
        c.must("audio.open", source="wav", path=wav, pace="fast")
        start, end_ev, rows, ended = None, None, {}, False
        t_end = time.time() + 120
        while time.time() < t_end and not ended:
            m = c.ws.recv(0.5)
            if not m:
                continue
            if m[0] == "binary":
                b = sd.parse_binary(m[1])
                if b and b["type"] == 3:
                    rows[b["row"]] = b
            elif m[0] == "text":
                j = json.loads(m[1])
                if j.get("event") == "image.start":
                    start = j
                elif j.get("event") == "image.end":
                    end_ev = j
                ended = j.get("event") == "audio" and j.get("state") == "ended"
        check(start and start["width"] == w and start["height"] == h and start["format"] == "rgb8" and start["decoder"] == 0,
              "image.start: %dx%d rgb8" % (w, h))
        check(end_ev and end_ev["imageId"] == start["imageId"] and end_ev["rows"] == h, "image.end: all %d rows" % h)
        check(sorted(rows) == list(range(h)) and all(r["imageId"] == start["imageId"] and r["width"] == w and len(r["data"]) == 3 * w
              for r in rows.values()), "one binary frame per row")
        got = b"".join(rows[i]["data"] for i in range(h))
        check(got == want, "the pixels equal what modem_decode receives")

        # RSID: off until the setting is on; then one event naming the mode
        rwav = os.path.join(work, "rsid.wav")
        r = subprocess.run([A.decoder, "tx", "MFSK16", "1500", rwav, "CQ test", "-rsid"], capture_output=True)
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1500)
        c.must("settings.set", key="modem.rsid", value=True)
        c.must("audio.open", source="wav", path=rwav, pace="fast")
        heard, ended = [], False
        t_end = time.time() + 60
        while time.time() < t_end and not ended:
            m = c.ws.recv(0.5)
            if m and m[0] == "text":
                j = json.loads(m[1])
                if j.get("event") in ("rx.rsid", "rx.rsidText"):
                    heard.append(j)
                ended = j.get("event") == "audio" and j.get("state") == "ended"
        check(len(heard) == 1 and heard[0]["event"] == "rx.rsid" and heard[0]["mode"] == "MFSK16" and abs(heard[0]["audioHz"] - 1500) <= 3 and heard[0]["switchRequested"],
              "rx.rsid: MFSK16 heard at 1500 Hz while decoding BPSK31; the engine reports, it does not switch, and starts no decoder on decoder 0's frequency")
        check(c.must("state.get")["state"]["decoders"][0]["mode"]["mode"] == "BPSK31", "the mode is still BPSK31")

        # Decoders started for RSIDs (modem.rsid_decoders, on by default): the
        # RSID above was on decoder 0's frequency, which the client switches
        # to, so none started. One 500 Hz away starts a decoder in its mode
        # there, none of the client's: its text comes as rx.rsidText, and
        # rx.rsidTextEnd once it has been quiet for 45 s of audio.
        rtx = os.path.join(work, "rsid-1000-tx.wav")
        subprocess.run([A.decoder, "tx", "MFSK16", "1000", rtx, "CQ CQ de SD1TEST SD1TEST pse k", "-rsid"], capture_output=True, check=True)
        rquiet = os.path.join(work, "rsid-1000-quiet.wav")
        rwav2 = os.path.join(work, "rsid-1000.wav")
        mix_wavs(rquiet, [rtx], lead_s=0.5, tail_s=55)
        add_noise(rquiet, rwav2, 10)

        def play_rsid(path):
            got = {"rsid": [], "text": [], "end": [], "other": []}
            c.must("audio.open", source="wav", path=path, pace="fast")
            running, ended, t_end = False, False, time.time() + 120
            while time.time() < t_end and not ended:
                m = c.ws.recv(0.5)
                if m and m[0] == "text":
                    j = json.loads(m[1])
                    ev = j.get("event")
                    if ev == "audio" and j.get("state") == "running":
                        running = True
                    if not running:
                        continue        # what the last recording left
                    if ev == "rx.rsid":
                        got["rsid"].append(j)
                    elif ev == "rx.rsidText":
                        got["text"].append(j)
                    elif ev == "rx.rsidTextEnd":
                        got["end"].append(j)
                    elif ev == "decoder.created" or (j.get("decoder", 0) != 0 and ev not in ("audio", "audio.timeline", "audio.level")):
                        got["other"].append(j)
                    ended = ev == "audio" and j.get("state") == "ended"
            return got

        c.must("settings.set", key="modem.rsidWideSearch", value=True)   # RSID hears the whole passband
        got = play_rsid(rwav2)
        said = "".join(x["text"] for x in got["text"])
        stations = {x["station"] for x in got["text"]}
        check(len(got["rsid"]) == 1 and got["rsid"][0]["mode"] == "MFSK16" and abs(got["rsid"][0]["audioHz"] - 1000) <= 6,
              "rx.rsid: MFSK16 at 1000 Hz, 500 Hz from decoder 0: %r" % [(x["mode"], x["audioHz"]) for x in got["rsid"]])
        check(len(stations) == 1 and all(x["mode"] == "MFSK16" and abs(x["audioHz"] - 1000) < 10 for x in got["text"]),
              "rx.rsidText: one station, MFSK16 at 1000 Hz: %r" % [(x["station"], x["mode"], x["audioHz"]) for x in got["text"][:3]])
        check("SD1TEST SD1TEST" in said, "rx.rsidText: the station's text, read without leaving BPSK31: %r" % said)
        check([(x["station"], x["reason"]) for x in got["end"]] == [(min(stations or {0}), "quiet")],
              "rx.rsidTextEnd: once, after 45 s with no text: %r" % got["end"])
        check(got["other"] == [] and len(c.must("state.get")["state"]["decoders"]) == 1,
              "the RSID's decoder is none of the client's: no decoder.created, no events of another decoder, state.get lists decoder 0 alone")
        c.must("settings.set", key="modem.rsid_decoders", value=False)
        got = play_rsid(rwav2)
        check(len(got["rsid"]) == 1 and got["text"] == [] and got["end"] == [], "modem.rsid_decoders off: the RSID is reported, nothing is decoded")
        c.must("settings.set", key="modem.rsid_decoders", value=True)
        c.must("settings.set", key="modem.rsidWideSearch", value=False)
        c.must("settings.set", key="modem.rsid", value=False)

        # SigID's trial decoders (sigid/trials.h): MFSK16 at 0 dB, which SigID
        # alone leaves as "MFSK16 or Cont-16/250", is decoded both ways and
        # then named MFSK16 alone
        swav = os.path.join(work, "sigid-mfsk16.wav")
        stx = os.path.join(work, "sigid-mfsk16-tx.wav")
        subprocess.run([A.decoder, "tx", "MFSK16", "1500", stx,
                        "CQ CQ de KC2RGW KC2RGW pse k. The quick brown fox jumps over the lazy dog 0123456789. " * 2],
                       capture_output=True, check=True)
        with wave.open(stx, "rb") as w:
            sig = [v / 32768.0 for v in array.array("h", w.readframes(w.getnframes()))][:60 * 8000]
        rng = random.Random(5)
        noise_sd = math.sqrt(sum(v * v for v in sig) / len(sig) * 4000 / 2500.0)   # 0 dB in 2500 Hz
        mixed = [v + rng.gauss(0, noise_sd) for v in [0.0] * 32000 + sig + [0.0] * 32000]
        k = 0.1 / math.sqrt(sum(v * v for v in mixed) / len(mixed))
        with wave.open(swav, "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(8000)
            w.writeframes(array.array("h", [max(-32768, min(32767, int(round(v * k * 32767)))) for v in mixed]).tobytes())
        c.must("settings.set", key="modem.sigid", value=True)
        c.must("audio.open", source="wav", path=swav, pace="fast")
        named, texts, ended = [], [], False
        t_end = time.time() + 120
        while time.time() < t_end and not ended:
            m = c.ws.recv(0.5)
            if m and m[0] == "text":
                j = json.loads(m[1])
                if j.get("event") == "rx.sigid":
                    named.append(j)
                elif j.get("event") == "rx.sigidText":
                    texts.append(j)
                ended = j.get("event") == "audio" and j.get("state") == "ended"
        labels = [(x["label"], round(x["audioHz"])) for x in named]
        check(any(x["label"] == "MFSK16" and x["mode"] == "MFSK16" and abs(x["audioHz"] - 1500) < 30 for x in named)
              and all("MFSK16" in x["label"] for x in named if abs(x["audioHz"] - 1500) < 100),
              "rx.sigid: MFSK16 at 0 dB is named MFSK16 alone once its trial decoders have told it from Contestia 16/250: %r" % labels)
        # the decoder that won keeps decoding: its text, as it grows, for the Heard list
        stations = sorted(set(x.get("station") for x in texts))
        said = "".join(x.get("text", "") for x in texts)
        check(len(stations) == 1 and all(x.get("mode") == "MFSK16" and abs(x.get("audioHz", 0) - 1500) < 30 for x in texts)
              and "KC2RGW" in said and "lazy dog" in said and len(texts) > 1,
              "rx.sigidText: the winning MFSK16 decoder's text arrives in parts, one station at 1500 Hz: %d events, stations %r, %r"
              % (len(texts), stations, said[-120:]))
        c.must("settings.set", key="modem.sigid", value=False)

        # ---- Hell and WEFAX (finding 13 of the design review): open-ended grey
        # pictures, through the host and the WebSocket, against modem_decode's own
        def receive(mode, carrier, path, then_mode=None):
            c.must("mode.set", mode=mode)
            c.must("rx.set", carrierHz=carrier)
            c.must("audio.open", source="wav", path=path, pace="fast")
            starts, ends, rows, done, switched = [], [], [], False, False
            t_end = time.time() + 180
            while time.time() < t_end and not done:
                m = c.ws.recv(0.5)
                if not m:
                    continue
                if m[0] == "binary":
                    b = sd.parse_binary(m[1])
                    if b and b["type"] == 3:
                        rows.append(b)
                elif m[0] == "text":
                    j = json.loads(m[1])
                    if j.get("event") == "image.start":
                        starts.append(j)
                    elif j.get("event") == "image.end":
                        ends.append(j)
                    if j.get("event") == "audio" and j.get("state") == "ended":
                        if then_mode and not switched:
                            switched = True
                            c.ws.send_json({"cmd": "mode.set", "mode": then_mode, "id": "then"})
                        else:
                            done = True
                    done = done or (switched and j.get("reply") == "mode.set")
            return starts, ends, rows

        hwav, href = os.path.join(work, "hell.wav"), os.path.join(work, "hell_ref.ppm")
        r = run_limited([A.decoder, "tx", "FELDHELL", "1500", hwav, "TEST DE SD1TEST K", "-maxtx", "120"])
        check(r.returncode == 0, "modem_decode wrote a FELDHELL transmission")
        run_limited([A.decoder, "rx", "FELDHELL", "1500", hwav, "-image", href])
        rw, rh, ref = ic.read_ppm(href)            # rw columns, each rh/2 pixels, stacked twice
        n = rh // 2
        starts, ends, rows = receive("FELDHELL", 1500, hwav, then_mode="BPSK31")
        check(len(starts) == 1 and starts[0]["kind"] == "hell" and starts[0]["format"] == "gray8" and starts[0]["height"] == 0
              and starts[0]["width"] == n, "Hell: image.start with kind hell, format gray8, height 0 (open-ended), width %d" % n)
        check(len(rows) > 100 and abs(len(rows) - rw) <= 0.1 * rw and all(x["format"] == 2 and x["width"] == n and len(x["data"]) == n
              and x["imageId"] == starts[0]["imageId"] for x in rows) and [x["row"] for x in rows] == list(range(len(rows))),
              "Hell: %d columns as grey rows of %d bytes, numbered from 0 (modem_decode: %d)" % (len(rows), n, rw))
        k = min(len(rows), rw)
        same = sum(1 for x in range(k) if all(rows[x]["data"][n - 1 - y] == ref[(y * rw + x) * 3] for y in range(n)))
        check(same == k and len(set(bytes(x["data"]) for x in rows)) > 20, "Hell: the columns equal the ones modem_decode receives (%d of %d)" % (same, k))
        check(len(ends) == 1 and ends[0]["imageId"] == starts[0]["imageId"] and ends[0]["rows"] == len(rows),
              "Hell: changing mode ends the picture (image.end with the number of rows)")

        fwav, fref, fcard = os.path.join(work, "wefax.wav"), os.path.join(work, "wefax_ref.ppm"), os.path.join(work, "wefax_card.ppm")
        with open(fcard, "wb") as f:
            f.write(b"P6\n400 60\n255\n" + bytes(((x * 255 // 399) if (y // 10) % 2 else 255 - (x * 255 // 399)) for y in range(60) for x in range(400) for _ in range(3)))
        r = run_limited([A.decoder, "tx", "WEFAX576", "1900", fwav, "-image", fcard, "-maxtx", "300"])
        check(r.returncode == 0, "modem_decode wrote a WEFAX576 transmission")
        run_limited([A.decoder, "rx", "WEFAX576", "1900", fwav, "-image", fref])
        fw, fh, ref = ic.read_ppm(fref)
        starts, ends, rows = receive("WEFAX576", 1900, fwav)
        # fldigi's WEFAX opens a picture each time it finds a start tone or phasing lines; the last one is the fax
        check(len(starts) >= 1 and all(x["kind"] == "fax" and x["format"] == "gray8" and x["height"] == 0 and x["width"] == fw == 1809 for x in starts),
              "WEFAX: image.start with kind fax, format gray8, height 0, width 1809 (%d starts)" % len(starts))
        check([x["imageId"] for x in ends] == [x["imageId"] for x in starts], "WEFAX: every picture that was started is ended, in order")
        last = [x for x in rows if x["imageId"] == starts[-1]["imageId"]]
        check(len(last) >= 60 and abs(len(last) - fh) <= 2 and all(x["format"] == 2 and len(x["data"]) == fw for x in last)
              and [x["row"] for x in last] == list(range(len(last))), "WEFAX: %d fax lines as grey rows (modem_decode: %d)" % (len(last), fh))
        k = min(len(last), fh)
        same = sum(1 for y in range(k) if last[y]["data"] == ref[y * fw * 3:(y + 1) * fw * 3:3])
        check(same == k, "WEFAX: the lines equal the ones modem_decode receives (%d of %d)" % (same, k))
        check(ends[-1]["rows"] == len(last) and ends[-1]["height"] == len(last), "WEFAX: image.end at the end of the fax, with its height")
    finally:
        eng.stop()


# ---------------------------------------------------------------------------
# Transmit. All of it against the fake TCI server, in this process.

TX_TEXT = "ryry ryry CQ CQ de SD1TEST SD1TEST pse k 73 73 sk sk sk sk sk"
TX_WANT = "CQ CQ DE SD1TEST SD1TEST PSE K"    # block modes do not print their last block: the text ends in filler
# Modes whose own transmission modem_decode cannot read back either (tx to a
# file, rx from it: nothing). They transmit; what comes back is not checked.
# Hell sends pictures of characters: no text comes out of the decoder. The
# recording goes to modem_decode -ocr, which reads the received columns back
# with the transmitter's font (tools/hell_ocr.cxx), as the corpus check does.
TX_HELL = {"FELDHELL", "SLOWHELL", "HELLX5", "HELLX9", "FSKH245", "FSKH105", "HELL80"}
# WEFAX sends pictures only: tx.start with no picture waiting is refused
# (no_picture). test_txpicture sends pictures in it.
TX_PICTURES_ONLY = {"WEFAX576", "WEFAX288"}
# None since SCAMPOOK and SCFSKFST were removed (2026-12-04).
TX_KNOWN_POOR = {}


def mix_wavs(out, paths, lead_s=0.5, tail_s=1.0, starts=None):
    """16-bit mono recordings of one rate added up, each at half scale, with
    very quiet noise before and after (a receiver never delivers exact zeros).
    starts: where each begins, in samples (default: all at once)."""
    import wave
    parts, rate = [], 0
    for path in paths:
        with wave.open(path, "rb") as w:
            if w.getnchannels() != 1 or w.getsampwidth() != 2:
                fail(path + " is not 16-bit mono")
            rate = w.getframerate()
            a = array.array("h", w.readframes(w.getnframes()))
            if sys.byteorder != "little":
                a.byteswap()
            parts.append(a)
    rnd = random.Random(7)
    starts = starts or [0] * len(parts)
    n = max(at + len(a) for at, a in zip(starts, parts))
    lead, tail = int(lead_s * rate), int(tail_s * rate)
    mixed = array.array("h", (rnd.randint(-2, 2) for _ in range(lead + n + tail)))
    for at, a in zip(starts, parts):
        for i, v in enumerate(a):
            mixed[lead + at + i] += v // 2
    if sys.byteorder != "little":
        mixed.byteswap()
    with wave.open(out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(mixed.tobytes())


def add_noise(inp, out, snr_db, seed=11):
    """A 16-bit mono recording with white noise added, the whole signal's
    power snr_db above the noise's over the whole band (0 to rate/2): a band
    has a noise floor, and fldigi's signal search compares a frequency's
    power with its neighbour's, so on a recording with none it stops on the
    first faint skirt of a signal."""
    import wave
    with wave.open(inp, "rb") as w:
        if w.getnchannels() != 1 or w.getsampwidth() != 2:
            fail(inp + " is not 16-bit mono")
        rate = w.getframerate()
        a = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder != "little":
        a.byteswap()
    rms = math.sqrt(sum(v * v for v in a) / max(1, len(a)))
    sigma = rms / (10 ** (snr_db / 20.0))
    rnd = random.Random(seed)
    b = array.array("h", (max(-32768, min(32767, int(round(v * 0.5 + rnd.gauss(0, sigma * 0.5))))) for v in a))
    if sys.byteorder != "little":
        b.byteswap()
    with wave.open(out, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(b.tobytes())


def text_of(c, decoder, since=0):
    return "".join(j["text"] for j in c.events[since:] if j.get("event") == "rx.text" and j.get("channel") == "rx" and j.get("decoder") == decoder)


def rtty_inverted(sd):
    """rx.inverted: an RTTY signal received upside down is reported, one the
    right way up and a PSK signal are not."""
    work = os.path.join(A.work, "e2e-inverted")
    os.makedirs(work, exist_ok=True)
    wav = os.path.join(work, "rtty.wav")
    subprocess.run([A.decoder, "tx", "RTTY", "1500", wav, "RYRYRY THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG RYRYRY " * 3], capture_output=True)
    for path, reverse, want in ((wav, False, []), (wav, True, [True]), (os.path.join(A.corpus, "BPSK31.wav"), False, [])):
        eng = Engine("inverted")
        try:
            c = make_client(sd, eng.url)
            c.must("mode.set", mode="RTTY")
            c.must("rx.set", carrierHz=1500, reverse=reverse, squelch=False)
            n = len(c.events)
            c.must("audio.open", source="wav", path=path, pace="fast")
            wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 60, "the end of " + path, n)
            got = [j["inverted"] for j in c.events[n:] if j.get("event") == "rx.inverted" and j.get("decoder") == 0]
            check(got == want, "rx.inverted for %s with reverse %s: %r" % (os.path.basename(path), reverse, got))
            if want:
                n = len(c.events)
                c.must("rx.set", reverse=not reverse)
                c.must("audio.open", source="wav", path=path, pace="fast")
                wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 60, "the end of " + path, n)
                got = [j["inverted"] for j in c.events[n:] if j.get("event") == "rx.inverted"]
                check(got == [False], "rx.inverted goes back to false once the operator has set reverse: %r" % got)
        finally:
            eng.stop()


def test_decoders():
    """Several decoders in one engine (docs/PROTOCOL.md, "Decoders"):
    two PSK signals in one recording, each decoded by its own decoder exactly
    as modem_decode decodes it alone; then two RTTY signals the same way,
    two SCAMP signals of two SCAMP modes, a Throb and a ThrobX signal,
    two DominoEX signals of modes that run at different sample rates,
    two MT63 signals of a short and a long interleave, a NAVTEX and a
    SITOR-B signal (11025 Hz), an Olivia and a Contestia signal, two
    MFSK signals and two THOR signals, each with a picture, two CW
    signals at two speeds, each decoder measuring its own, two Hell
    signals, each decoder's columns the ones modem_decode receives alone,
    two FSQ and two IFKP signals with their messages, and two faxes, one
    for an IOC 576 decoder and one for an IOC 288 decoder."""
    sd = load_client_module()
    rtty_inverted(sd)
    work = os.path.join(A.work, "e2e-decoders")
    os.makedirs(work, exist_ok=True)
    one, two, both = (os.path.join(work, n) for n in ("one.wav", "two.wav", "both.wav"))
    text1 = "first signal: alpha bravo charlie delta echo foxtrot golf hotel 11111 de SD1TEST"
    text2 = "second signal: zulu yankee xray whiskey victor uniform tango sierra romeo quebec papa 22222 de SD2TEST k"
    for mode, hz, path, text in (("BPSK31", 1000, one, text1), ("BPSK63", 1800, two, text2)):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-maxtx", "120"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(both, [one, two])
    want1, want2 = reference("BPSK31", 1000, both), reference("BPSK63", 1800, both)
    check(text1 in want1 and text2 in want2, "modem_decode decodes each of the two signals in the mixed recording")

    eng = Engine("decoders")
    try:
        c = make_client(sd, eng.url)
        mon = make_client(sd, eng.url, monitor=True)
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1000)

        # what is refused, and how
        check(err_of(c, "decoder.create", mode="NOPE", carrierHz=1500) == "unknown_mode", "an unknown mode -> unknown_mode")
        check(err_of(c, "decoder.create", mode="BPSK63") == "bad_request", "neither carrierHz nor rfHz -> bad_request")
        check(err_of(c, "decoder.create", mode="BPSK63", carrierHz=1800, rfHz=14070000) == "bad_request", "both carrierHz and rfHz -> bad_request")
        check(err_of(c, "decoder.create", mode="BPSK63", carrierHz=9000) == "out_of_range", "a carrier outside the audio -> out_of_range")
        check(err_of(c, "decoder.create", mode="BPSK63", rfHz=14070000) == "no_radio", "rfHz without a dial frequency -> no_radio")
        check(err_of(c, "decoder.create", mode="BPSK63", carrierHz=1800, fromTimeMs=1) == "not_implemented", "a decoder in the past -> not_implemented")
        check(err_of(c, "decoder.create", carrierHz=1800) == "bad_request", "no mode -> bad_request")
        check(err_of(c, "decoder.create", mode="BPSK63", carrierHz=1800, nope=1) == "bad_request", "an unknown field -> bad_request")
        check(err_of(c, "decoder.destroy") == "bad_request", "decoder.destroy without decoder -> bad_request")
        check(err_of(c, "decoder.destroy", decoder=0) == "out_of_range", "decoder 0 cannot be destroyed")
        check(err_of(c, "decoder.destroy", decoder=5) == "out_of_range", "a decoder that does not exist -> out_of_range")
        check(err_of(mon, "decoder.create", mode="BPSK63", carrierHz=1800) == "not_authorized", "a monitor cannot make a decoder")
        check(len(c.must("state.get")["state"]["decoders"]) == 1, "nothing that was refused made a decoder")

        # a second decoder
        n = len(c.events)
        nm = len(mon.events)
        r = c.must("decoder.create", mode="BPSK63", carrierHz=1800)
        check(r.get("decoder") == 1, "decoder.create answers with the new decoder's number: 1")
        made = wait_for(c, lambda j: j.get("event") == "decoder.created", 5, "decoder.created", n)
        check(made["decoder"] == 1 and made["mode"] == "BPSK63" and made["audioHz"] == 1800 and made["origin"] == "client" and "rev" in made,
              "decoder.created says which, its mode, where and who asked")
        of1 = [j for j in c.events[n:] if j.get("decoder") == 1 and "event" in j]
        check(of1 and of1[0]["event"] == "decoder.created" and {"mode", "rx"} <= {j["event"] for j in of1},
              "decoder.created comes before every other event of decoder 1; its mode and rx follow")
        wait_for(mon, lambda j: j.get("event") == "decoder.created" and j.get("decoder") == 1, 5, "decoder.created at the monitor", nm)
        st = c.must("state.get")["state"]
        d = {x["decoder"]: x for x in st["decoders"]}
        check(sorted(d) == [0, 1] and d[0]["mode"]["mode"] == "BPSK31" and d[1]["mode"]["mode"] == "BPSK63"
              and d[0]["rx"]["carrierHz"] == 1000 and d[1]["rx"]["carrierHz"] == 1800 and "text" in d[1] and "status" in d[1],
              "the snapshot lists both decoders, each with its own mode, rx and marks")
        lst = mon.must("decoder.list")["decoders"]
        check([x["decoder"] for x in lst] == [0, 1] and lst[1]["mode"] == "BPSK63" and lst[1]["carrierHz"] == 1800 and lst[1]["origin"] == "client",
              "decoder.list (a monitor may ask) has both")
        modes = {m["name"]: m for m in c.must("mode.list")["modes"]}
        check(modes["BPSK63"]["multiDecoder"] is True and modes["RTTY"]["multiDecoder"] is True and modes["SCFSKSLW"]["multiDecoder"] is True and modes["THRBX2"]["multiDecoder"] is True and modes["MFSK16"]["multiDecoder"] is True and modes["THOR22"]["multiDecoder"] is True and modes["FELDHELL"]["multiDecoder"] is True and modes["WEFAX576"]["multiDecoder"] is True
              and all(m["multiDecoder"] for m in modes.values()), "mode.list says every mode can run beside decoder 0")

        # both decode the same recording at once, each as modem_decode does alone
        n = len(c.events)
        c.must("audio.open", source="wav", path=both, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != want1 or got2 != want2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, want1, got2, want2))
            fail("the two decoders did not decode as modem_decode does")
        log("ok: two PSK decoders at once (BPSK31 at 1000 Hz, BPSK63 at 1800 Hz): %d and %d characters, each the same as modem_decode alone" % (len(got1), len(got2)))
        t1 = [j for j in c.events[n:] if j.get("event") == "rx.text" and j.get("decoder") == 1 and j.get("channel") == "rx"]
        pos, good = t1[0]["offset"], True
        for t in t1:
            good = good and t["offset"] == pos and abs(t["audioHz"] - 1800) < 10
            pos += len(t["text"])
        check(good, "decoder 1's rx.text has its own offsets and its own frequency")
        f1 = [j for j in c.events[n:] if j.get("event") == "rx.frequency" and j.get("decoder") == 1]
        m1 = [j for j in c.events[n:] if j.get("event") == "rx.metric" and j.get("decoder") == 1]
        check(f1 and m1 and abs(f1[-1]["audioHz"] - 1800) < 10, "decoder 1 reports its own frequency and metric")
        wait_for(mon, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 30, "the monitor to hear the recording end", nm)
        check(text_of(mon, 1) == text_of(c, 1) and text_of(mon, 0) == text_of(c, 0), "the monitor heard the same text from both")

        # each has its own history, and is cleared by itself
        h0, h1 = c.must("rx.history"), c.must("rx.history", decoder=1)
        check(norm(h0["text"]).endswith(want1) and norm(h1["text"]) == want2 and h1["next"] == pos, "rx.history keeps each decoder's text apart")
        n = len(c.events)
        c.must("rx.clear", decoder=1)
        cl = wait_for(c, lambda j: j.get("event") == "rx.cleared", 5, "rx.cleared", n)
        check(cl["decoder"] == 1 and c.must("rx.history", decoder=1)["text"] == "" and norm(c.must("rx.history")["text"]).endswith(want1),
              "rx.clear with decoder 1 clears decoder 1's text only")
        late = make_client(sd, eng.url, monitor=True)
        snap = [j for j in late.events if j.get("event") == "state"][0]
        check([x["decoder"] for x in snap["decoders"]] == [0, 1] and {x["decoder"]: x for x in snap["decoders"]}[1]["text"]["rx"]["next"] == pos,
              "a client that connects later is told of both decoders and where decoder 1's text is")
        late.ws.close()

        # its own receive controls and mode; decoder 0's are untouched
        n = len(c.events)
        c.must("rx.set", decoder=1, carrierHz=1200, afc=False)
        e = wait_for(c, lambda j: j.get("event") == "rx", 5, "rx of decoder 1", n)
        st = {x["decoder"]: x for x in c.must("state.get")["state"]["decoders"]}
        check(e["decoder"] == 1 and e["carrierHz"] == 1200 and e["afc"] is False and st[0]["rx"]["carrierHz"] == 1000 and st[0]["rx"]["afc"] is True
              and st[1]["rx"]["carrierHz"] == 1200, "rx.set with decoder 1 changes decoder 1 only")
        n = len(c.events)
        c.must("mode.set", decoder=1, mode="QPSK31")
        e = wait_for(c, lambda j: j.get("event") == "mode", 5, "mode of decoder 1", n)
        check(e["decoder"] == 1 and e["mode"] == "QPSK31" and c.must("state.get")["state"]["decoders"][0]["mode"]["mode"] == "BPSK31",
              "mode.set with decoder 1 changes decoder 1 only")
        check(err_of(c, "tx.start", decoder=1) == "tx_locked", "the transmit lock comes first, whichever decoder is named")
        c.must("tx.unlock")
        check(err_of(c, "tx.start", decoder=1) == "not_implemented" and err_of(c, "tx.tune", decoder=1, on=True) == "not_implemented",
              "only decoder 0 transmits")
        c.must("tx.lock")
        # decoder 0 may be any mode while the other runs, and a setting reaches both
        c.must("mode.set", mode="RTTY")
        c.must("settings.set", key="modem.ACQsn", value=8.0)
        c.must("mode.set", mode="BPSK31")
        c.must("settings.set", key="modem.ACQsn", value=9.0)
        c.must("mode.set", decoder=1, mode="BPSK63")
        c.must("rx.set", decoder=1, carrierHz=1800, afc=True)
        n = len(c.events)
        c.must("audio.open", source="wav", path=both, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the recording to end again", n)
        check(norm(text_of(c, 0, n)) == want1 and norm(text_of(c, 1, n)) == want2,
              "after changes of mode, carrier and settings both decode the recording again as before")

        # gone: nothing after decoder.destroyed, the number is not used again
        n = len(c.events)
        c.must("decoder.destroy", decoder=1)
        gone = wait_for(c, lambda j: j.get("event") == "decoder.destroyed", 5, "decoder.destroyed", n)
        check(gone["decoder"] == 1 and gone["reason"] == "client", "decoder.destroyed says which and why")
        check(err_of(c, "mode.set", decoder=1, mode="BPSK31") == "out_of_range" and err_of(c, "rx.history", decoder=1) == "out_of_range",
              "a destroyed decoder is no decoder")
        r = c.must("decoder.create", mode="BPSK125", carrierHz=2000)
        check(r["decoder"] == 2, "a decoder's number is not used again in a session")
        n2 = len(c.events)
        c.must("audio.open", source="wav", path=both, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the recording to end a third time", n2)
        after = [j for j in c.events[n:] if j.get("decoder") == 1 and j.get("event") != "decoder.destroyed" and "event" in j]
        seen = [j["event"] for j in c.events[n:] if j.get("decoder") == 1 and "event" in j]
        check(not after and seen == ["decoder.destroyed"], "decoder.destroyed was the last event of decoder 1")
        check(norm(text_of(c, 0, n2)) == want1, "decoder 0 goes on decoding")
        st = c.must("state.get")["state"]
        check([x["decoder"] for x in st["decoders"]] == [0, 2], "the snapshot has decoders 0 and 2")
        # many, then all gone
        made = [c.must("decoder.create", mode="BPSK31", carrierHz=500 + 100 * k)["decoder"] for k in range(30)]
        check(err_of(c, "decoder.create", mode="BPSK31", carrierHz=3500) == "busy", "there is a limit to the number of decoders (busy)")
        for k in made + [2]:
            c.must("decoder.destroy", decoder=k)
        check([x["decoder"] for x in c.must("decoder.list")["decoders"]] == [0], "all destroyed: decoder 0 is left")
        c.ws.close()
        mon.ws.close()
    finally:
        eng.stop()

    # RTTY (S4b): two RTTY signals in one recording, decoder 0 on one and
    # decoder 1 on the other, each as modem_decode decodes it alone.
    r1, r2, rboth = (os.path.join(work, n) for n in ("rtty1.wav", "rtty2.wav", "rtty_both.wav"))
    rtext1 = "CQ CQ DE SD1TEST SD1TEST FIRST RTTY SIGNAL 599 12345 K"
    rtext2 = "QRZ DE SD2TEST SECOND RTTY SIGNAL 73 67890 SK"
    for hz, path, text in ((1000, r1, rtext1), (2200, r2, rtext2)):
        r = run_limited([A.decoder, "tx", "RTTY", str(hz), path, text, "-maxtx", "120"])
        if r.returncode != 0:
            fail("modem_decode tx RTTY failed: %s" % r.stderr.decode("utf-8", "replace")[-300:])
    mix_wavs(rboth, [r1, r2])
    rwant1, rwant2 = reference("RTTY", 1000, rboth), reference("RTTY", 2200, rboth)
    check(rtext1 in rwant1 and rtext2 in rwant2, "modem_decode decodes each of the two RTTY signals in the mixed recording")
    eng = Engine("decoders-rtty")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="RTTY")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="RTTY", carrierHz=2200).get("decoder") == 1, "an RTTY decoder beside decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=rboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the RTTY recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != rwant1 or got2 != rwant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, rwant1, got2, rwant2))
            fail("the two RTTY decoders did not decode as modem_decode does")
        log("ok: two RTTY decoders at once (1000 Hz, 2200 Hz): %d and %d characters, each the same as modem_decode alone" % (len(got1), len(got2)))
        c.ws.close()
    finally:
        eng.stop()

    # SCAMP (S4b): SCAMPFSK at 1000 Hz on decoder 0, SCFSKSLW at 2000 Hz on
    # decoder 1, each as modem_decode decodes it alone.
    s1, s2, sboth = (os.path.join(work, n) for n in ("scamp1.wav", "scamp2.wav", "scamp_both.wav"))
    stext1 = "CQ CQ DE SD1TEST FIRST SCAMP 12345 K"
    stext2 = "DE SD2TEST SLOW 67890 SK"
    for mode, hz, path, text in (("SCAMPFSK", 1000, s1, stext1), ("SCFSKSLW", 2000, s2, stext2)):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-maxtx", "300"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(sboth, [s1, s2])
    swant1, swant2 = reference("SCAMPFSK", 1000, sboth), reference("SCFSKSLW", 2000, sboth)
    check(stext1 in swant1 and stext2 in swant2, "modem_decode decodes each of the two SCAMP signals in the mixed recording")
    eng = Engine("decoders-scamp")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="SCAMPFSK")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="SCFSKSLW", carrierHz=2000).get("decoder") == 1, "a SCAMP decoder of another SCAMP mode beside decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=sboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the SCAMP recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != swant1 or got2 != swant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, swant1, got2, swant2))
            fail("the two SCAMP decoders did not decode as modem_decode does")
        log("ok: two SCAMP decoders at once (SCAMPFSK at 1000 Hz, SCFSKSLW at 2000 Hz): %d and %d characters, each the same as modem_decode alone" % (len(got1), len(got2)))
        c.ws.close()
    finally:
        eng.stop()

    # Throb (S4b): THROB2 at 1000 Hz on decoder 0, THRBX2 at 2000 Hz on
    # decoder 1, each as modem_decode decodes it alone.
    t1, t2, tboth = (os.path.join(work, n) for n in ("throb1.wav", "throb2.wav", "throb_both.wav"))
    ttext1 = "CQ DE SD1TEST THROB 12345 K"
    ttext2 = "DE SD2TEST THROBX 67890 SK"
    for mode, hz, path, text in (("THROB2", 1000, t1, ttext1), ("THRBX2", 2000, t2, ttext2)):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-maxtx", "300"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(tboth, [t1, t2])
    twant1, twant2 = reference("THROB2", 1000, tboth), reference("THRBX2", 2000, tboth)
    check(ttext1 in twant1 and ttext2 in twant2, "modem_decode decodes each of the two Throb signals in the mixed recording")
    eng = Engine("decoders-throb")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="THROB2")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="THRBX2", carrierHz=2000).get("decoder") == 1, "a ThrobX decoder beside a Throb decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=tboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the Throb recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != twant1 or got2 != twant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, twant1, got2, twant2))
            fail("the two Throb decoders did not decode as modem_decode does")
        log("ok: two Throb decoders at once (THROB2 at 1000 Hz, THRBX2 at 2000 Hz): %d and %d characters, each the same as modem_decode alone" % (len(got1), len(got2)))
        c.ws.close()
    finally:
        eng.stop()

    # DominoEX (S4b): DOMX16 at 1000 Hz on decoder 0 (8 kHz), DOMX22 at
    # 2000 Hz on decoder 1, which runs at 11025 Hz and resamples for itself;
    # each as modem_decode decodes it alone.
    d1, d2, dboth = (os.path.join(work, n) for n in ("domex1.wav", "domex2.wav", "domex_both.wav"))
    dtext1 = "CQ DE SD1TEST DOMINOEX 16 12345 K"
    dtext2 = "de sd2test dominoex 22 67890 sk"
    for mode, hz, path, text in (("DOMX16", 1000, d1, dtext1), ("DOMX22", 2000, d2, dtext2)):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-maxtx", "300"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(dboth, [d1, d2])
    dwant1, dwant2 = reference("DOMX16", 1000, dboth), reference("DOMX22", 2000, dboth)
    check(dtext1 in dwant1 and dtext2 in dwant2, "modem_decode decodes each of the two DominoEX signals in the mixed recording")
    eng = Engine("decoders-dominoex")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="DOMX16")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="DOMX22", carrierHz=2000).get("decoder") == 1, "a DOMX22 decoder beside a DOMX16 decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=dboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the DominoEX recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != dwant1 or got2 != dwant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, dwant1, got2, dwant2))
            fail("the two DominoEX decoders did not decode as modem_decode does")
        log("ok: two DominoEX decoders at once (DOMX16 at 1000 Hz, DOMX22 at 2000 Hz): %d and %d characters, each the same as modem_decode alone" % (len(got1), len(got2)))
        c.ws.close()
    finally:
        eng.stop()

    # MT63 (S4b): MT63-500S at 1000 Hz on decoder 0, MT63-1KL at 2000 Hz on
    # decoder 1; each as modem_decode decodes it alone. The interleaver holds
    # the last characters until the engine has fed the decoders the mode's
    # trailing silence; one text has a character above 127 (MT63's escape).
    m1, m2, mboth = (os.path.join(work, n) for n in ("mt63_1.wav", "mt63_2.wav", "mt63_both.wav"))
    mtext1 = "CQ DE SD1TEST MT63 500S 12345 K"
    mtext2 = "de sd2test mt63 1kl café 67890 sk"
    for mode, hz, path, text in (("MT63-500S", 1000, m1, mtext1), ("MT63-1KL", 2000, m2, mtext2)):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-maxtx", "300"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(mboth, [m1, m2])
    mwant1, mwant2 = reference("MT63-500S", 1000, mboth), reference("MT63-1KL", 2000, mboth)
    check(mtext1 in mwant1 and mtext2 in mwant2, "modem_decode decodes each of the two MT63 signals in the mixed recording")
    eng = Engine("decoders-mt63")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="MT63-500S")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="MT63-1KL", carrierHz=2000).get("decoder") == 1, "an MT63-1KL decoder beside an MT63-500S decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=mboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the MT63 recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != mwant1 or got2 != mwant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, mwant1, got2, mwant2))
            fail("the two MT63 decoders did not decode as modem_decode does")
        log("ok: two MT63 decoders at once (MT63-500S at 1000 Hz, MT63-1KL at 2000 Hz): %d and %d characters, each the same as modem_decode alone" % (len(got1), len(got2)))
        c.ws.close()
    finally:
        eng.stop()

    # NAVTEX (S4b): NAVTEX at 1000 Hz on decoder 0, SITOR-B at 2000 Hz on
    # decoder 1, both at 11025 Hz and with AFC on; each as modem_decode
    # decodes it alone.
    n1, n2, nboth = (os.path.join(work, n) for n in ("navtex_1.wav", "navtex_2.wav", "navtex_both.wav"))
    ntext1 = "CQ DE SD1TEST NAVTEX 12345 K"
    ntext2 = "DE SD2TEST SITOR B 67890 SK"
    for mode, hz, path, text in (("NAVTEX", 1000, n1, ntext1), ("SITORB", 2000, n2, ntext2)):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-maxtx", "300"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(nboth, [n1, n2])
    nwant1, nwant2 = reference("NAVTEX", 1000, nboth), reference("SITORB", 2000, nboth)
    check(ntext1 in nwant1 and ntext2[:-2] in nwant2, "modem_decode decodes each of the NAVTEX and SITOR-B signals in the mixed recording")
    eng = Engine("decoders-navtex")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="NAVTEX")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="SITORB", carrierHz=2000).get("decoder") == 1, "a SITOR-B decoder beside a NAVTEX decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=nboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the NAVTEX recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != nwant1 or got2 != nwant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, nwant1, got2, nwant2))
            fail("the NAVTEX and SITOR-B decoders did not decode as modem_decode does")
        log("ok: NAVTEX and SITOR-B decoders at once (NAVTEX at 1000 Hz, SITOR-B at 2000 Hz): %d and %d characters, each the same as modem_decode alone" % (len(got1), len(got2)))
        # The NAVTEX transmission ("ZCZC ZI01" ... "NNNN") is one bulletin;
        # SITOR-B has no header or trailer and sends none. audioHz is where
        # the decoder is when the bulletin ends: NAVTEX's AFC wanders within
        # its 170 Hz shift.
        ms = [j for j in c.events[n:] if j.get("event") == "rx.message" and j.get("protocol") != "spot"]
        b = ms[0] if ms else {}
        check(len(ms) == 1 and b["decoder"] == 0 and b["protocol"] == "navtex" and b["kind"] == "bulletin" and b["mode"] == "NAVTEX"
              and b["text"] == ntext1 and abs(b["audioHz"] - 1000) < 85
              and b["fields"] == {"id": "ZI01", "origin": "Z", "subject": "I", "subjectText": "Not used", "number": "01",
                                  "lostHeader": "0", "lostTrailer": "0", "timedOut": "0"},
              "NAVTEX: the bulletin is one rx.message (navtex bulletin) with the header's fields; SITOR-B sends none")
        check([m for m in c.must("rx.history", kind="messages")["messages"] if m.get("protocol") != "spot"] == ms, "NAVTEX: the bulletin is in rx.history")
        c.ws.close()
    finally:
        eng.stop()


    # Olivia and Contestia (S4b): OLIVIA-8/250 at 1000 Hz on decoder 0,
    # Cont-16/500 at 2000 Hz on decoder 1; each as modem_decode decodes it
    # alone. The Olivia text has a character above 127 (the escape); the
    # Contestia text is in capitals, its only letters.
    o1, o2, oboth = (os.path.join(work, n) for n in ("olivia_1.wav", "contestia_2.wav", "olivia_both.wav"))
    otext1 = "CQ DE SD1TEST olivia 8/250 café 12345 K"
    otext2 = "DE SD2TEST CONTESTIA 16/500 67890 SK"
    for mode, hz, path, text in (("OLIVIA-8/250", 1000, o1, otext1), ("Cont-16/500", 2000, o2, otext2)):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-maxtx", "300"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(oboth, [o1, o2])
    owant1, owant2 = reference("OLIVIA-8/250", 1000, oboth), reference("Cont-16/500", 2000, oboth)
    check(otext1 in owant1 and otext2 in owant2, "modem_decode decodes each of the Olivia and Contestia signals in the mixed recording")
    eng = Engine("decoders-olivia")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="OLIVIA-8/250")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="Cont-16/500", carrierHz=2000).get("decoder") == 1, "a Cont-16/500 decoder beside an OLIVIA-8/250 decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=oboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the Olivia recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != owant1 or got2 != owant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, owant1, got2, owant2))
            fail("the Olivia and Contestia decoders did not decode as modem_decode does")
        log("ok: Olivia and Contestia decoders at once (OLIVIA-8/250 at 1000 Hz, Cont-16/500 at 2000 Hz): %d and %d characters, each the same as modem_decode alone" % (len(got1), len(got2)))
        c.ws.close()
    finally:
        eng.stop()

    # MFSK (S4b): MFSK16 at 1000 Hz on decoder 0 and MFSK32 at 2000 Hz on
    # decoder 1, each sending a picture (colour, grey) before its text; each
    # decoder's text as modem_decode decodes it alone, and each its own
    # picture, start to end.
    m1, m2, mboth, mcard = (os.path.join(work, n) for n in ("mfsk_1.wav", "mfsk_2.wav", "mfsk_both.wav", "mfsk_card.ppm"))
    with open(mcard, "wb") as f:
        f.write(b"P6\n24 12\n255\n" + bytes((x * 10) % 256 if c == 0 else (y * 20) % 256 if c == 1 else 128
                                              for y in range(12) for x in range(24) for c in range(3)))
    mtext1 = "  CQ DE SD1TEST mfsk16 café 12345 K"
    mtext2 = "  DE SD2TEST MFSK32 67890 SK"
    for mode, hz, path, text, grey in (("MFSK16", 1000, m1, mtext1, []), ("MFSK32", 2000, m2, mtext2, ["-grey"])):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-image", mcard, "-maxtx", "300"] + grey)
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(mboth, [m1, m2])
    mwant1, mwant2 = reference("MFSK16", 1000, mboth), reference("MFSK32", 2000, mboth)
    check(mtext1.strip()[1:] in mwant1 and mtext2.strip()[1:] in mwant2, "modem_decode decodes each of the two MFSK signals in the mixed recording")
    eng = Engine("decoders-mfsk")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="MFSK16")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="MFSK32", carrierHz=2000).get("decoder") == 1, "an MFSK32 decoder beside an MFSK16 decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=mboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the MFSK recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != mwant1 or got2 != mwant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, mwant1, got2, mwant2))
            fail("the two MFSK decoders did not decode as modem_decode does")
        for d in (0, 1):
            st = [j for j in c.events[n:] if j.get("event") == "image.start" and j.get("decoder") == d]
            en = [j for j in c.events[n:] if j.get("event") == "image.end" and j.get("decoder") == d]
            check(len(st) == 1 and st[0]["width"] == 24 and st[0]["height"] == 12 and len(en) == 1
                  and en[0]["imageId"] == st[0]["imageId"] and en[0]["rows"] == 12,
                  "decoder %d receives its own picture: image.start 24x12, image.end with 12 rows" % d)
        log("ok: two MFSK decoders at once (MFSK16 at 1000 Hz, MFSK32 at 2000 Hz): %d and %d characters, each the same as modem_decode alone, and a picture each" % (len(got1), len(got2)))
        c.ws.close()
    finally:
        eng.stop()

    # THOR (S4b): THOR8 at 1000 Hz on decoder 0 and THOR44 at 2000 Hz on
    # decoder 1, each sending a picture of THOR's smallest size (59 x 74;
    # colour, grey) before its text. THOR8 and THOR44 are modes whose picture
    # lands in place (compat/HOOKS.md, THOR).
    h1, h2, hboth, hcard = (os.path.join(work, n) for n in ("thor_1.wav", "thor_2.wav", "thor_both.wav", "thor_card.ppm"))
    with open(hcard, "wb") as f:
        f.write(b"P6\n59 74\n255\n" + bytes((x * 4) % 256 if c == 0 else (y * 3) % 256 if c == 1 else 128
                                              for y in range(74) for x in range(59) for c in range(3)))
    htext1 = "CQ DE SD1TEST thor8 café 12345 K"
    htext2 = "DE SD2TEST THOR44 67890 SK"
    for mode, hz, path, text, grey in (("THOR8", 1000, h1, htext1, []), ("THOR44", 2000, h2, htext2, ["-grey"])):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-image", hcard, "-maxtx", "300"] + grey)
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(hboth, [h1, h2], tail_s=8.0)   # THOR8's decoder holds the last characters for seconds
    hwant1, hwant2 = reference("THOR8", 1000, hboth), reference("THOR44", 2000, hboth)
    check(htext1 in hwant1 and htext2 in hwant2, "modem_decode decodes each of the two THOR signals in the mixed recording")
    eng = Engine("decoders-thor")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="THOR8")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="THOR44", carrierHz=2000).get("decoder") == 1, "a THOR44 decoder beside a THOR8 decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=hboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the THOR recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != hwant1 or got2 != hwant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, hwant1, got2, hwant2))
            fail("the two THOR decoders did not decode as modem_decode does")
        for d in (0, 1):
            st = [j for j in c.events[n:] if j.get("event") == "image.start" and j.get("decoder") == d]
            en = [j for j in c.events[n:] if j.get("event") == "image.end" and j.get("decoder") == d]
            check(len(st) == 1 and st[0]["width"] == 59 and st[0]["height"] == 74 and len(en) == 1
                  and en[0]["imageId"] == st[0]["imageId"] and en[0]["rows"] == 74,
                  "decoder %d receives its own picture: image.start 59x74, image.end with 74 rows" % d)
        log("ok: two THOR decoders at once (THOR8 at 1000 Hz, THOR44 at 2000 Hz): %d and %d characters, each the same as modem_decode alone, and a picture each" % (len(got1), len(got2)))
        c.ws.close()
    finally:
        eng.stop()

    # CW (S4b): 18 words a minute at 700 Hz on decoder 0 and 25 at 1500 Hz on
    # decoder 1 (not 800 or 1200 Hz: compat/HOOKS.md, CW). Settings are one
    # value for all decoders, so both start tracking from 18; each measures
    # its own signal's speed (rx.cwSpeed, with its decoder).
    w1, w2, wboth = (os.path.join(work, n) for n in ("cw_1.wav", "cw_2.wav", "cw_both.wav"))
    wtext1 = "CQ CQ DE SD1TEST SD1TEST PSE K"
    wtext2 = "SD1TEST DE SD2TEST 5NN 12345 = TU SK"
    for hz, path, text, wpm in ((700, w1, wtext1, 18), (1500, w2, wtext2, 25)):
        r = run_limited([A.decoder, "tx", "CW", str(hz), path, text, "-maxtx", "300", "-set", "CWspeed=%d" % wpm])
        if r.returncode != 0:
            fail("modem_decode tx CW failed: %s" % r.stderr.decode("utf-8", "replace")[-300:])
    mix_wavs(wboth, [w1, w2])
    wwant1, wwant2 = reference("CW", 700, wboth), reference("CW", 1500, wboth)
    check("SD1TEST SD1TEST PSE K" in wwant1 and "SD2TEST 5NN 12345" in wwant2, "modem_decode decodes each of the two CW signals in the mixed recording")
    eng = Engine("decoders-cw")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="CW")
        c.must("rx.set", carrierHz=700)
        check(c.must("decoder.create", mode="CW", carrierHz=1500).get("decoder") == 1, "a second CW decoder beside CW decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=wboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the CW recording to end", n)
        got1, got2 = norm(text_of(c, 0, n)), norm(text_of(c, 1, n))
        if got1 != wwant1 or got2 != wwant2:
            log("decoder 0: %r\nwanted:    %r\ndecoder 1: %r\nwanted:    %r" % (got1, wwant1, got2, wwant2))
            fail("the two CW decoders did not decode as modem_decode does")
        speed = {}
        for j in c.events[n:]:
            if j.get("event") == "rx.cwSpeed":
                speed[j.get("decoder")] = j.get("wpm")
        check(0 in speed and 1 in speed and 15 <= speed[0] <= 21 and 22 <= speed[1] <= 28,
              "each CW decoder reports the speed of its own signal (rx.cwSpeed): %s" % speed)
        log("ok: two CW decoders at once (700 Hz, 1500 Hz): %d and %d characters, each the same as modem_decode alone, at %s wpm" % (len(got1), len(got2), speed))
        c.ws.close()
    finally:
        eng.stop()

    # Hell (S4b): FELDHELL at 1000 Hz on decoder 0 and FSKH245 at 2000 Hz on
    # decoder 1. Hell has no text: each decoder's received columns (rows of
    # an open-ended picture of kind hell) must equal the ones modem_decode
    # receives from the same recording alone (its -image raster).
    spec = importlib.util.spec_from_file_location("image_check", A.decoder_tests)
    ic = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(ic)
    l1, l2, lboth = (os.path.join(work, n) for n in ("hell_1.wav", "hell_2.wav", "hell_both.wav"))
    for mode, hz, path, text in (("FELDHELL", 1000, l1, "CQ DE SD1TEST FELDHELL 12345 K"), ("FSKH245", 2000, l2, "DE SD2TEST FSKH245 67890 SK")):
        r = run_limited([A.decoder, "tx", mode, str(hz), path, text, "-maxtx", "300"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    mix_wavs(lboth, [l1, l2])
    lref = []
    for d, (mode, hz) in enumerate((("FELDHELL", 1000), ("FSKH245", 2000))):
        path = os.path.join(work, "hell_ref%d.ppm" % d)
        run_limited([A.decoder, "rx", mode, str(hz), lboth, "-image", path])
        lref.append(ic.read_ppm(path))   # columns, each height/2 pixels, stacked twice
    eng = Engine("decoders-hell")
    try:
        c = make_client(sd, eng.url)
        rows = {0: [], 1: []}
        plain = c.handle

        def handle(kind, payload):
            j = plain(kind, payload)
            if j is None and kind == "binary":
                b = sd.parse_binary(payload)
                if b and b["type"] == 3 and b["decoder"] in rows:
                    rows[b["decoder"]].append(b)
            return j
        c.handle = handle
        c.must("stream.set", images={"enabled": True})
        c.must("mode.set", mode="FELDHELL")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="FSKH245", carrierHz=2000).get("decoder") == 1, "an FSKH245 decoder beside a FELDHELL decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=lboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the Hell recording to end", n)
        counts = []
        for d in (0, 1):
            rw, rh, ref = lref[d]
            h = rh // 2
            st = [j for j in c.events[n:] if j.get("event") == "image.start" and j.get("decoder") == d]
            check(len(st) == 1 and st[0]["kind"] == "hell" and st[0]["width"] == h and st[0]["height"] == 0,
                  "decoder %d opens one Hell picture, columns of %d pixels" % (d, h))
            got = [x for x in rows[d] if x["imageId"] == st[0]["imageId"]]
            same = sum(1 for x in range(min(len(got), rw)) if all(got[x]["data"][h - 1 - y] == ref[(y * rw + x) * 3] for y in range(h)))
            check(len(got) == rw and same == rw and [x["row"] for x in got] == list(range(rw)),
                  "decoder %d: %d columns, %d of them equal to modem_decode's %d" % (d, len(got), same, rw))
            counts.append(rw)
        log("ok: two Hell decoders at once (FELDHELL at 1000 Hz, FSKH245 at 2000 Hz): %d and %d columns, each the same as modem_decode alone" % tuple(counts))
        c.ws.close()
    finally:
        eng.stop()

    # FSQ (S4b): FSQ transmits at 1500 Hz whatever the carrier, so its two
    # frames follow one another: K1ABC asks KC2RGW for its S/N ('?'), then
    # K9ZZ (3 baud) sends KC2RGW a message. Two FSQ decoders at 1500 Hz, the
    # station's call KC2RGW (settings are one value for all decoders): each
    # decoder's received text (style recv; the monitor's markers are ctrl and
    # altr) the same as modem_decode alone, and each its own messages: the
    # stations heard, the answer the protocol asks the host to send, and the
    # directed lines (rx.message, protocol fsq, with its decoder).
    q1, q2, qboth = (os.path.join(work, n) for n in ("fsq_1.wav", "fsq_2.wav", "fsq_both.wav"))
    for path, text, extra in ((q1, "kc2rgw?", ["-set", "myCall=K1ABC"]), (q2, "kc2rgw hello from k9zz", ["-set", "myCall=K9ZZ", "-set", "fsqbaud=3"])):
        r = run_limited([A.decoder, "tx", "FSQ", "1500", path, text, "-maxtx", "300", "-set", "fsq_directed=1"] + extra)
        if r.returncode != 0:
            fail("modem_decode tx FSQ failed: %s" % r.stderr.decode("utf-8", "replace")[-300:])
    import wave
    with wave.open(q1, "rb") as w1, wave.open(q2, "rb") as w2, wave.open(qboth, "wb") as wo:
        wo.setparams(w1.getparams())
        wo.writeframes(w1.readframes(w1.getnframes()) + b"\0\0" * w1.getframerate() + w2.readframes(w2.getnframes()))
    qmix = os.path.join(work, "fsq_mix.wav")
    mix_wavs(qmix, [qboth])
    rx_sets = ["-set", "myCall=KC2RGW", "-set", "fsq_directed=1", "-set", "fsq_lowercase=1"]
    r = subprocess.run([A.decoder, "rx", "FSQ", "1500", qmix] + rx_sets, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=120)
    qwant = norm(r.stdout.decode("utf-8", "replace"))
    # the senders' calls go out in lower case (fsq_lowercase, on since S4h)
    check("k1abc:" in qwant and "kc2rgw hello from k9zz" in qwant, "modem_decode decodes both FSQ frames in the recording")
    eng = Engine("decoders-fsq")
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="FSQ")
        c.must("rx.set", carrierHz=1500)
        for key, value in (("modem.myCall", "KC2RGW"), ("modem.fsq_directed", True), ("modem.fsq_lowercase", True)):
            c.must("settings.set", key=key, value=value)
        check(c.must("decoder.create", mode="FSQ", carrierHz=1500).get("decoder") == 1, "a second FSQ decoder beside FSQ decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=qmix, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the FSQ recording to end", n)
        for d in (0, 1):
            got = norm("".join(j["text"] for j in c.events[n:] if j.get("event") == "rx.text" and j.get("channel") == "rx"
                               and j.get("decoder") == d and j.get("style") == "recv"))
            if got != qwant:
                log("decoder %d: %r\nwanted:    %r" % (d, got, qwant))
                fail("FSQ decoder %d did not decode as modem_decode does" % d)
            marks = "".join(j["text"] for j in c.events[n:] if j.get("event") == "rx.text" and j.get("decoder") == d and j.get("style") == "ctrl")
            check(marks.count("<bot>") == 2 and marks.count("<eot>") == 2, "FSQ decoder %d: the monitor's markers are rx.text with style ctrl" % d)
            ms = [(j["kind"], j["fields"].get("call", j["fields"].get("to", "")), j["text"]) for j in c.events[n:]
                  if j.get("event") == "rx.message" and j.get("decoder") == d and j.get("protocol") == "fsq"]
            kinds = [m[0] for m in ms]
            check(kinds == ["heard", "reply", "rx", "heard", "rx"] and ms[0][1] == "k1abc" and ms[1][1] == "k1abc" and ms[1][2].startswith("k1abc snr=")
                  and ms[3][1] == "k9zz" and ms[4][2] == "k9zz: hello from k9zz\n",
                  "FSQ decoder %d: its own messages (heard, reply, rx; heard, rx): %s" % (d, ms))
        log("ok: two FSQ decoders at once (both at 1500 Hz): each the same text as modem_decode alone, and its own messages")
        c.ws.close()
    finally:
        eng.stop()

    # IFKP (S4b): with the frequency lock off (settings are one value for all
    # decoders), K1ABC sends text at 1000 Hz and K9ZZ a 160x120 colour
    # picture and then text at 2000 Hz, at the same time. Two IFKP decoders:
    # each the same text as modem_decode alone, the station it heard
    # (rx.message heard, protocol ifkp, with its decoder), and only decoder 1
    # a picture, start to end, row for row the same as modem_decode's.
    k1, k2, kboth, kcard = (os.path.join(work, n) for n in ("ifkp_1.wav", "ifkp_2.wav", "ifkp_both.wav", "ifkp_card.ppm"))
    with open(kcard, "wb") as f:
        f.write(b"P6\n160 120\n255\n" + bytes((x * 255) // 160 if c == 0 else (y * 255) // 120 if c == 1 else ((x + y) * 3) % 256
                                                for y in range(120) for x in range(160) for c in range(3)))
    unlocked = ["-set", "ifkp_freqlock=0"]
    for hz, path, text, extra in ((1000, k1, "  cq cq de K1ABC K1ABC first signal 12345 k  ", []),
                                  (2000, k2, "  de K9ZZ K9ZZ second signal 67890 sk  ", ["-image", kcard])):
        r = run_limited([A.decoder, "tx", "IFKP", str(hz), path, text, "-maxtx", "300"] + unlocked + extra)
        if r.returncode != 0:
            fail("modem_decode tx IFKP failed: %s" % r.stderr.decode("utf-8", "replace")[-300:])
    mix_wavs(kboth, [k1, k2])
    kwant = [reference("IFKP", 1000, kboth, unlocked), reference("IFKP", 2000, kboth, unlocked)]
    kref = os.path.join(work, "ifkp_ref.ppm")
    run_limited([A.decoder, "rx", "IFKP", "2000", kboth, "-image", kref] + unlocked)
    kw, kh, kpix = ic.read_ppm(kref)
    check("first signal 12345" in kwant[0] and "second signal 67890" in kwant[1] and (kw, kh) == (160, 120),
          "modem_decode decodes each of the two IFKP signals in the mixed recording, and the picture")
    eng = Engine("decoders-ifkp")
    try:
        c = make_client(sd, eng.url)
        rows = {0: [], 1: []}
        plain = c.handle

        def handle(kind, payload):
            j = plain(kind, payload)
            if j is None and kind == "binary":
                b = sd.parse_binary(payload)
                if b and b["type"] == 3 and b["decoder"] in rows:
                    rows[b["decoder"]].append(b)
            return j
        c.handle = handle
        c.must("stream.set", images={"enabled": True})
        c.must("settings.set", key="modem.ifkp_freqlock", value=False)
        c.must("mode.set", mode="IFKP")
        c.must("rx.set", carrierHz=1000)
        check(c.must("decoder.create", mode="IFKP", carrierHz=2000).get("decoder") == 1, "a second IFKP decoder beside IFKP decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=kboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 120, "the IFKP recording to end", n)
        for d, call in ((0, "k1abc"), (1, "k9zz")):
            got = norm(text_of(c, d, n))
            if got != kwant[d]:
                log("decoder %d: %r\nwanted:    %r" % (d, got, kwant[d]))
                fail("IFKP decoder %d did not decode as modem_decode does" % d)
            heard = [j["fields"].get("call") for j in c.events[n:] if j.get("event") == "rx.message" and j.get("decoder") == d
                     and j.get("protocol") == "ifkp" and j.get("kind") == "heard"]
            check(heard == [call], "IFKP decoder %d hears its own station: %s" % (d, heard))
            st = [j for j in c.events[n:] if j.get("event") == "image.start" and j.get("decoder") == d]
            en = [j for j in c.events[n:] if j.get("event") == "image.end" and j.get("decoder") == d]
            if d == 0:
                check(not st and not en and not rows[0], "IFKP decoder 0 receives no picture")
                continue
            check(len(st) == 1 and st[0]["width"] == 160 and st[0]["height"] == 120 and len(en) == 1
                  and en[0]["imageId"] == st[0]["imageId"] and en[0]["rows"] == 120,
                  "IFKP decoder 1 receives the picture: image.start 160x120, image.end with 120 rows")
            got = {x["row"]: x["data"] for x in rows[1] if x["imageId"] == st[0]["imageId"]}
            same = sum(1 for y in range(120) if got.get(y) == kpix[y * 160 * 3:(y + 1) * 160 * 3])
            check(same == 120, "IFKP decoder 1: %d of the 120 rows equal to modem_decode's" % same)
        log("ok: two IFKP decoders at once (1000 Hz, 2000 Hz): each the same text as modem_decode alone, its own station heard, and the picture on decoder 1")
        c.ws.close()
    finally:
        eng.stop()

    # WEFAX (S4b): an IOC 576 fax, then an IOC 288 fax that begins as the
    # first one's APT stop does (fldigi sends the APT tones at fixed audio
    # frequencies, so a stop heard during a fax ends it: two faxes cannot
    # overlap there). Both are centred on WEFAX_Center (1900 Hz), where every
    # WEFAX decoder receives: decoder 0 in IOC 576, decoder 1 in IOC 288 (so
    # each reads both faxes, the other one its own way). Each decoder must
    # open the pictures modem_decode opens alone in its mode, with as many
    # lines each, end as many faxes (rx.message, protocol wefax, kind image,
    # with its decoder), and its last picture must be line for line
    # modem_decode's (which keeps only the last).
    f576, f288, fboth, fcard = (os.path.join(work, n) for n in ("wefax_576.wav", "wefax_288.wav", "wefax_both.wav", "wefax_card.ppm"))
    with open(fcard, "wb") as f:
        f.write(b"P6\n300 60\n255\n" + bytes((((x // 25) % 2) * 120 + y * 2) if c == 0 else (x * 255) // 300
                                               for y in range(60) for x in range(300) for c in range(3)))
    for mode, path in (("WEFAX576", f576), ("WEFAX288", f288)):
        r = run_limited([A.decoder, "tx", mode, "1900", path, "-image", fcard, "-maxtx", "300"])
        if r.returncode != 0:
            fail("modem_decode tx %s failed: %s" % (mode, r.stderr.decode("utf-8", "replace")[-300:]))
    import wave
    with wave.open(f576, "rb") as w:
        b_at = w.getnframes() - 15 * w.getframerate()   # the 576 fax's APT stop (5 s) and black (10 s)
    mix_wavs(fboth, [f576, f288], starts=[0, b_at])
    fwant = []
    for mode in ("WEFAX576", "WEFAX288"):
        ref = os.path.join(work, "wefax_%s.ppm" % mode)
        r = subprocess.run([A.decoder, "rx", mode, "1900", fboth, "-v", "-image", ref], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
        err = r.stderr.decode("utf-8", "replace")
        fw, fh, pix = ic.read_ppm(ref)
        lines = [int(x) for x in re.findall(r"^image: end, (\d+) of", err, re.M)]
        if err.count("image: start") > len(lines):
            lines.append(fh)   # the last picture, still open when the recording ended
        fwant.append((err.count("message wefax.image:"), lines, fw, fh, pix))
    check(fwant[0][2] == 1809 and fwant[1][2] == 904 and max(fwant[0][1]) >= 60 and max(fwant[1][1]) >= 60 and fwant[0][0] >= 1 and fwant[1][0] >= 1,
          "modem_decode receives the faxes in the recording in each mode: lines %s, %s" % (fwant[0][1], fwant[1][1]))
    eng = Engine("decoders-wefax")
    try:
        c = make_client(sd, eng.url)
        rows = {0: [], 1: []}
        plain = c.handle

        def handle(kind, payload):
            j = plain(kind, payload)
            if j is None and kind == "binary":
                b = sd.parse_binary(payload)
                if b and b["type"] == 3 and b["decoder"] in rows:
                    rows[b["decoder"]].append(b)
            return j
        c.handle = handle
        c.must("stream.set", images={"enabled": True})
        c.must("mode.set", mode="WEFAX576")
        c.must("rx.set", carrierHz=1900)
        check(c.must("decoder.create", mode="WEFAX288", carrierHz=1900).get("decoder") == 1, "a WEFAX288 decoder beside WEFAX576 decoder 0")
        n = len(c.events)
        c.must("audio.open", source="wav", path=fboth, pace="fast")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 180, "the WEFAX recording to end", n)
        for d, (ends, lines, fw, fh, ref) in enumerate(fwant):
            st = [j for j in c.events[n:] if j.get("event") == "image.start" and j.get("decoder") == d]
            msgs = [j for j in c.events[n:] if j.get("event") == "rx.message" and j.get("decoder") == d
                    and j.get("protocol") == "wefax" and j.get("kind") == "image"]
            got = [sum(1 for x in rows[d] if x["imageId"] == s0["imageId"]) for s0 in st]
            check(st and all(x["kind"] == "fax" and x["width"] == fw and x["height"] == 0 for x in st) and len(msgs) == ends and got == lines,
                  "WEFAX decoder %d: pictures %d pixels wide of %s lines, %d faxes ended (modem_decode: %s, %d)" % (d, fw, got, len(msgs), lines, ends))
            last = [x for x in rows[d] if x["imageId"] == st[-1]["imageId"]]
            same = sum(1 for y in range(min(len(last), fh)) if last[y]["data"] == ref[y * fw * 3:(y + 1) * fw * 3:3])
            check(len(last) == fh and same == fh, "WEFAX decoder %d: %d of its last fax's %d lines equal to modem_decode's (%d)" % (d, same, len(last), fh))
        log("ok: two WEFAX decoders at once (IOC 576 and IOC 288 at 1900 Hz): each fax the same as modem_decode receives alone")
        c.ws.close()
    finally:
        eng.stop()


def test_search():
    """S4j: finding signals and the engine's own settings at work.
    rx.search moves decoder 0 to the next signal above or below (PSK, from the
    spectrum), and answers moved false where there is none; rx.set with snap
    lets PSK move onto a signal near the carrier it was given, and without
    snap it stays put. settings.set of decoder 0's receive controls (engine.afc,
    squelch, squelchLevel, reverse) and engine.gainDb works at once, as rx.set
    and audio.set do; and the engine's own changes of its settings (rx.set,
    mode.set, audio.set) reach the clients as settings events."""
    sd = load_client_module()
    work = os.path.join(A.work, "e2e-search")
    os.makedirs(work, exist_ok=True)
    clean, wav = os.path.join(work, "psk1500-clean.wav"), os.path.join(work, "psk1500.wav")
    text = "search test: alpha bravo charlie delta echo foxtrot golf hotel india juliet kilo lima mike " * 3
    r = run_limited([A.decoder, "tx", "BPSK31", "1500", clean, text, "-maxtx", "120"])
    if r.returncode != 0:
        fail("modem_decode tx failed: %s" % r.stderr.decode("utf-8", "replace")[-300:])
    add_noise(clean, wav, 0.0)   # 0 dB over 4 kHz: about 18 dB in the signal's 60 Hz, a good signal on a quiet band
    eng = Engine("search")
    try:
        c = make_client(sd, eng.url)
        mon = make_client(sd, eng.url, monitor=True)
        check(err_of(mon, "rx.search", direction="up") == "not_authorized", "a monitor cannot search")
        check(err_of(c, "rx.search") == "bad_request" and err_of(c, "rx.search", direction="left") == "bad_request"
              and err_of(c, "rx.search", direction="up", decoder=7) == "out_of_range",
              "rx.search without a direction, with one that is not up or down, or for no decoder -> refused")
        check(err_of(c, "rx.set", carrierHz=1000, snap=1) == "bad_request", "rx.set snap must be true or false")

        # the engine's own settings at work, and its changes heard as settings events
        def setting_event(key, since):
            return wait_for(c, lambda j: j.get("event") == "settings" and j.get("key") == key, 5, "a settings event for " + key, since)
        n = len(c.events)
        c.must("settings.set", key="engine.afc", value=False)
        e = wait_for(c, lambda j: j.get("event") == "rx" and j.get("decoder", 0) == 0, 5, "decoder 0's rx", n)
        check(e["afc"] is False and setting_event("engine.afc", n)["value"] is False and c.must("state.get")["state"]["decoders"][0]["rx"]["afc"] is False,
              "settings.set engine.afc false turns decoder 0's AFC off now (rx event, settings event)")
        n = len(c.events)
        c.must("rx.set", squelch=False, squelchLevel=12.5)
        check(setting_event("engine.squelch", n)["value"] is False and setting_event("engine.squelchLevel", n)["value"] == 12.5,
              "rx.set squelch and squelchLevel: settings events for engine.squelch and engine.squelchLevel")
        check(c.must("settings.get", key="engine.squelchLevel")["value"] == 12.5, "and settings.get has them")
        check(err_of(c, "settings.set", key="engine.squelchLevel", value=101) == "out_of_range"
              and err_of(c, "settings.set", key="engine.reverse", value="yes") == "bad_request"
              and err_of(c, "settings.set", key="engine.gainDb", value=99) == "out_of_range",
              "engine.squelchLevel 101 -> out_of_range, engine.reverse \"yes\" -> bad_request, engine.gainDb 99 -> out_of_range")
        n = len(c.events)
        c.must("settings.set", key="engine.reverse", value=True)
        check(c.must("state.get")["state"]["decoders"][0]["rx"]["reverse"] is True and setting_event("engine.reverse", n)["value"] is True,
              "settings.set engine.reverse true reverses decoder 0 now")
        c.must("settings.set", key="engine.reverse", value=False)
        n = len(c.events)
        c.must("settings.set", key="engine.gainDb", value=-6)
        check(c.must("state.get")["state"]["audio"]["gainDb"] == -6 and setting_event("engine.gainDb", n)["value"] == -6,
              "settings.set engine.gainDb -6 sets the receive gain now")
        c.must("audio.set", gainDb=0)
        n = len(c.events)
        c.must("mode.set", mode="RTTY")
        check(setting_event("engine.mode", n)["value"] == "RTTY", "mode.set: a settings event for engine.mode")

        # rx.search and snap on a BPSK31 signal at 1500 Hz, playing in real time
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1000)
        c.must("audio.open", source="wav", path=wav, pace="realtime")
        wait_for(c, lambda j: j.get("event") == "rx.text", 20, "some text", len(c.events))   # the spectrum has the signal by now
        time.sleep(2)
        n = len(c.events)
        r = c.must("rx.search", direction="up")
        car = c.must("state.get")["state"]["decoders"][0]["rx"]["carrierHz"]
        log("search up from 1000 Hz: moved %s, carrier %s" % (r.get("moved"), car))
        check(r.get("moved") is True and abs(car - 1500) <= 16 and setting_event("engine.carrierHz", n)["value"] == car,
              "rx.search up from 1000 Hz finds the signal at 1500 Hz (carrier %s), with a settings event" % car)
        r = c.must("rx.search", direction="up")
        check(r.get("moved") is False and c.must("state.get")["state"]["decoders"][0]["rx"]["carrierHz"] == car,
              "rx.search up again: nothing above, moved false, the carrier stays")
        c.must("rx.set", carrierHz=2500)
        r = c.must("rx.search", direction="down")
        car = c.must("state.get")["state"]["decoders"][0]["rx"]["carrierHz"]
        check(r.get("moved") is True and abs(car - 1500) <= 16, "rx.search down from 2500 Hz finds it too (carrier %s)" % car)

        def audio_hz():
            return [x for x in c.must("decoder.list")["decoders"] if x["decoder"] == 0][0]["audioHz"]
        c.must("rx.set", carrierHz=1520)
        time.sleep(2)
        stay = audio_hz()
        # The snap looks for a few blocks only, and fldigi's reading of this
        # station (18 dB in its 60 Hz) crosses its 9 dB threshold for only part
        # of the transmission: a fifth of a second earlier or later decided it.
        # Ask again each second, as an operator clicks again.
        c.must("rx.set", carrierHz=1520, snap=True)
        end, got, asked = time.time() + 5, None, time.time()
        while time.time() < end:
            got = audio_hz()
            if abs(got - 1500) <= 3:
                break
            if time.time() - asked >= 1.0:
                c.must("rx.set", carrierHz=1520, snap=True)
                asked = time.time()
            time.sleep(0.2)
        log("tuned to 1520 Hz, AFC off: %s Hz without snap, %s Hz with" % (stay, got))
        check(abs(stay - 1520) <= 1 and abs(got - 1500) <= 3,
              "with AFC off, rx.set 1520 Hz stays at 1520 (%s); with snap it moves onto the signal at 1500 (%s)" % (stay, got))
        c.must("audio.close")
        mon.ws.close()
    finally:
        eng.stop()


FLDIGI_DEF = """<FLDIGI_DEFS>

<!-- type: std::string; default: ""
Callsign -->
<MYCALL>N0CALL &amp; co</MYCALL>

<!-- type: double; default: 18
CW speed (WPM) -->
<CWSPEED>18</CWSPEED>

<!-- type: double; default: 15 -->
<CWFARNSWORTH>12.5</CWFARNSWORTH>

<!-- type: int; default: 0 (45 baud) -->
<RTTYBAUD>0</RTTYBAUD>

<!-- type: bool; default: true -->
<CONTESTIA8BIT>1</CONTESTIA8BIT>

<!-- type: int; default: 3 -->
<RTTYSHIFT>-3</RTTYSHIFT>

<!-- type: bool; default: true -->
<CWTRACK>yes</CWTRACK>

<!-- type: double; default: 245 -->
<HELL_BW0>1225</HELL_BW0>

<!-- type: int; default: 5 (minutes) -->
<TX_TIMEOUT>10</TX_TIMEOUT>

<TCI_HOST>192.168.1.5</TCI_HOST>
<TCI_PORT>50001</TCI_PORT>

<!-- a comment that looks like a setting: <MYCALL>WRONG</MYCALL> -->
<SOMETHING_ELSE>x</SOMETHING_ELSE>
</FLDIGI_DEFS>
"""


def test_import():
    """S2d: fldigi's and TCIdigi's settings (settings.import and
    --import-fldigi). Only what the operator chose in fldigi comes over: a
    value at fldigi's default is left at SimpleDigi's (rtty_baud 0, 45 baud,
    stays 45.45; contestia8bit stays off); a value the settings refuse is
    named and not taken; HELL_BW0 is not taken (its meaning differs); TCIdigi's
    TX_TIMEOUT in minutes becomes engine.txMaxSeconds; a dry run changes
    nothing; keys picks some of the changes; the file is saved; only a file
    named fldigi_def.xml is read."""
    sd = load_client_module()
    work = os.path.join(A.work, "e2e-import", "tcidigi")
    os.makedirs(work, exist_ok=True)
    xml = os.path.join(work, "fldigi_def.xml")
    with open(xml, "w") as f:
        f.write(FLDIGI_DEF)
    eng = Engine("import")
    try:
        c = make_client(sd, eng.url)
        mon = make_client(sd, eng.url, monitor=True)
        check(err_of(mon, "settings.import", path=xml) == "not_authorized", "a monitor cannot import")
        check(err_of(c, "settings.import", path="/etc/passwd") == "bad_request"
              and err_of(c, "settings.import", path=xml, keys="modem.myCall") == "bad_request"
              and err_of(c, "settings.import", path=xml, keys=[1]) == "bad_request",
              "settings.import of a file not named fldigi_def.xml, or keys not a list of names -> bad_request")
        check(err_of(c, "settings.import", path=os.path.join(work, "none", "fldigi_def.xml")) == "failed",
              "settings.import of a file that is not there -> failed")

        r = c.must("settings.import", path=xml)
        log("dry run: %s" % json.dumps({k: r[k] for k in ("changes", "refused", "notTaken", "notChosen", "same")}))
        ch = {x["key"]: x["to"] for x in r["changes"]}
        check(ch == {"modem.myCall": "N0CALL & co", "modem.CWfarnsworth": 12.5, "engine.txMaxSeconds": 600,
                     "engine.tciHost": "192.168.1.5"},
              "the changes: myCall (unescaped, not the comment's), CWfarnsworth, TX_TIMEOUT 10 min as 600 s, the TCI host: %s" % ch)
        check(r["applied"] is False and c.must("settings.get", key="modem.myCall")["value"] == ""
              and c.must("settings.get", key="engine.tciHost")["value"] == "127.0.0.1",
              "without apply nothing changes")
        ref = {x["key"]: x["reason"] for x in r["refused"]}
        check(set(ref) == {"modem.rtty_shift", "modem.CWtrack"} and ref["modem.rtty_shift"].startswith("out of range")
              and ref["modem.CWtrack"] == "not a bool",
              "refused: rtty_shift -3 (out of range), CWtrack \"yes\" (not a bool): %s" % ref)
        check(len(r["notTaken"]) == 1 and r["notTaken"][0].startswith("HELL_BW0"), "HELL_BW0 is not taken, and said so")
        check(r["same"] == 1 and r["notChosen"] == 3 and all(x.get("label") for x in r["changes"]),
              "TCI_PORT 50001 is already the same; CWSPEED, RTTYBAUD, CONTESTIA8BIT at fldigi's default are not chosen; labels given")

        n = len(c.events)
        r = c.must("settings.import", path=xml, apply=True, keys=["modem.myCall", "engine.tciHost", "modem.nothing"])
        check(r["applied"] is True and sorted(x["key"] for x in r["changes"]) == ["engine.tciHost", "modem.myCall"],
              "apply with keys: only those two")
        e = wait_for(c, lambda j: j.get("event") == "settings" and j.get("key") == "modem.myCall", 5, "a settings event for modem.myCall", n)
        check(e["value"] == "N0CALL & co" and c.must("settings.get", key="modem.CWfarnsworth")["value"] == 15
              and c.must("settings.get", key="modem.rtty_baud")["value"] == 1
              and c.must("settings.get", key="modem.contestia8bit")["value"] is False,
              "myCall set with its event; CWfarnsworth not (not in keys); rtty_baud and contestia8bit keep SimpleDigi's defaults")
        saved = json.load(open(eng.config))
        check(saved["modem"].get("myCall") == "N0CALL & co" and saved["engine"]["tciHost"] == "192.168.1.5",
              "the settings file is saved")
        r = c.must("settings.import", path=xml, apply=True)
        check(sorted(x["key"] for x in r["changes"]) == ["engine.txMaxSeconds", "modem.CWfarnsworth"] and r["same"] == 3,
              "apply again: the other two, the first two now the same")
        mon.ws.close()
    finally:
        eng.stop()

    # the command line: --import-fldigi PATH [--dry-run], with no engine running
    cfg = os.path.join(A.work, "e2e-import-cli.json")
    if os.path.exists(cfg):
        os.remove(cfg)
    r = run_limited([A.engine, "--config", cfg, "--import-fldigi", xml, "--dry-run"])
    out = r.stdout.decode()
    check(r.returncode == 0 and "modem.myCall" in out and "4 to change" in out and "dry run" in out and not os.path.exists(cfg),
          "--import-fldigi --dry-run says what would change and writes nothing: %r" % out[-300:])
    r = run_limited([A.engine, "--config", cfg, "--import-fldigi", xml])
    saved = json.load(open(cfg)) if os.path.exists(cfg) else {}
    check(r.returncode == 0 and saved.get("modem", {}).get("CWfarnsworth") == 12.5 and saved["engine"]["txMaxSeconds"] == 600,
          "--import-fldigi saves the changes in the settings file")
    r = run_limited([A.engine, "--config", cfg, "--import-fldigi", os.path.join(work, "nothing.xml")])
    check(r.returncode == 1, "--import-fldigi of a file that is not there fails")


def start_fake(pace="realtime", rcvbuf=None):
    spec = importlib.util.spec_from_file_location("tci_fake", A.fake)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    lines = []
    fake = mod.FakeTci(port=free_port(), pace=pace, log=lines.append, rcvbuf=rcvbuf)
    fake.start()
    fake.lines = lines
    return fake


def make_client(sd, url, monitor=False):
    """A client that keeps every JSON message it receives in c.events.
    monitor: connect without the token."""
    # utf-8: Windows' default console encoding cannot take everything a decoder prints
    c = sd.Client(url, token=None if monitor else tok(url), out=open(os.devnull, "w", encoding="utf-8", errors="replace"), err=open(os.devnull, "w", encoding="utf-8", errors="replace"))
    c.events = []
    c.frames = []           # spectrum rows of stream 1 (the IQ window), kept only when keep_wideband is set
    c.keep_wideband = False
    c.frame_count = 0       # how many have arrived (c.frames keeps the latest 50)
    plain = c.handle

    def handle(kind, payload):
        j = plain(kind, payload)
        if j is not None:
            c.events.append(j)
        elif kind == "binary" and c.keep_wideband:
            b = sd.parse_binary(payload)
            if b and b["type"] == 1 and b["stream"] == 1:
                c.frames.append(b)
                c.frame_count += 1
                del c.frames[:-50]
        return j
    c.handle = handle
    c.pump(0.3)
    return c


def wait_for(c, pred, timeout, what, since=0):
    """The first message from index since on that pred accepts."""
    end, i = time.time() + at_most(timeout), since
    while True:
        while i < len(c.events):
            if pred(c.events[i]):
                return c.events[i]
            i += 1
        if time.time() >= end:
            fail("timed out after %.0f s waiting for %s" % (timeout, what))
        if not c.pump(0.05):
            fail("the engine closed the connection while waiting for " + what)


def is_tx(state=None, **more):
    def pred(j):
        return j.get("event") == "tx" and (state is None or j.get("state") == state) and all(j.get(k) == v for k, v in more.items())
    return pred


def wait_tx_end(c, timeout, what, since):
    """The tx event that ends the transmission (or tune) that began at or after index since."""
    began = wait_for(c, lambda j: j.get("event") == "tx" and j.get("state") in ("tx", "tune"), 10, "a transmission to begin (" + what + ")", since)
    at = next(i for i in range(since, len(c.events)) if c.events[i] is began)   # not index(): equal events repeat
    return wait_for(c, is_tx("rx"), timeout, what, at + 1)


def wait_ptt(fake, on, timeout, what):
    """Wait for the fake radio's PTT; returns the time it took."""
    t0 = time.monotonic()
    while fake.tx_on != on:
        if time.monotonic() - t0 > at_most(timeout):
            fail("timed out after %.0f s waiting for %s" % (timeout, what))
        time.sleep(0.005)
    return time.monotonic() - t0


def open_radio(c, fake):
    n = len(c.events)
    c.must("audio.open", source="tci", host="127.0.0.1", port=fake.port)
    wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the fake radio to connect", n)
    wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "running", 15, "audio from the fake radio", n)


def err_of(c, cmd, **f):
    r = c.command(cmd, **f)
    return None if r.get("ok") else r.get("error")


def echo_since(c, n):
    return "".join(j["text"] for j in c.events[n:] if j.get("event") == "rx.text" and j.get("channel") == "echo")


def rx_since(c, n):
    return "".join(j["text"] for j in c.events[n:] if j.get("event") == "rx.text" and j.get("channel") == "rx")


def frame(obj):
    """One masked WebSocket text frame, for sending several commands in one write."""
    payload, mask = json.dumps(obj).encode(), os.urandom(4)
    assert len(payload) < 126
    return bytes([0x81, 0x80 | len(payload)]) + mask + bytes(b ^ mask[i & 3] for i, b in enumerate(payload))


def send_after_end(c, text, timeout=10):
    """tx.send as soon as the engine takes it: while a transmission is ending
    it answers busy (stage 2 of the 2026-12-07 review). True once taken."""
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout:
        r = c.command("tx.send", text=text)
        if r.get("ok"):
            return True
        if r.get("error") != "busy":
            fail("tx.send after a stop: %r" % r)
        time.sleep(0.01)
    return False


def keys(fake):
    return sum(1 for e in fake.ptt_log if e[1])


def test_safety():
    """Findings 2, 3 and 4 of the design review (2026-12-01): a start that
    waits behind a busy modem thread, rig commands around a transmission, and
    unkeying a radio that has stopped reading."""
    sd = load_client_module()
    long_text = "the quick brown fox jumps over the lazy dog " * 8

    # ---- A. tx.start waits 6 s for the modem thread (a test fault); meanwhile things happen
    fake = start_fake()
    hold = os.path.join(A.work, "e2e-safety-hold")   # while this file exists the modem thread does not get to a start
    if os.path.exists(hold):
        os.remove(hold)
    eng = Engine("safety-slow", env={"SIMPLEDIGI_TEST_FAULT": "slow_start:6000:" + hold})
    try:
        c = make_client(sd, eng.url)
        open_radio(c, fake)
        c.must("tx.unlock")

        def start(cid, cmd="tx.start"):
            n = len(c.events)
            c.ws.send_json(dict({"cmd": cmd, "id": cid}, **({"on": True} if cmd == "tx.tune" else {"stopWhenEmpty": False})))
            ev = wait_for(c, is_tx("starting"), 2, "state starting", n)
            return next(i for i in range(n, len(c.events)) if c.events[i] is ev), ev   # look for what follows from there

        def reply(cid, n):
            return wait_for(c, lambda j: j.get("id") == cid and "reply" in j, 12, "the reply to the start", n)

        # 1. the source is closed and opened again while the start waits
        n, ev = start(9101)
        txid = ev["txId"]
        check(isinstance(txid, int) and txid > 0 and ev["locked"] is False, "tx.start: at once a tx event with state starting and a txId (%s)" % txid)
        check(err_of(c, "rig.set", frequencyHz=7040000) == "busy" and err_of(c, "tx.start") == "busy" and err_of(c, "tx.tune", on=True) == "busy"
              and err_of(c, "audio.open", source="wav", path="x.wav") == "busy",
              "while starting: rig.set, a second tx.start, tx.tune and a recording answer busy")
        c.must("audio.close")
        ev2 = wait_for(c, is_tx("rx"), 2, "the tx event that cancels the start", n)
        check(ev2["reason"] == "radio" and ev2["txId"] == txid, "audio.close cancels the start that was waiting: state rx, reason radio, the same txId")
        open_radio(c, fake)
        r = reply(9101, n)
        check(r["ok"] is False and r["error"] == "failed" and r["txId"] == txid, "its reply, when the modem thread gets to it: failed, with the txId")
        time.sleep(1.0)
        check(keys(fake) == 0 and c.tx["state"] == "rx", "the radio connection that came afterwards was not keyed")

        # 2. the radio link breaks and comes back while the start waits. The
        # start is held until the new connection has been seen, however long
        # that takes on this machine (the engine waits 3 s before it tries).
        open(hold, "w").close()
        n, ev = start(9102)
        txid = ev["txId"]
        t0 = time.monotonic()
        fake.conn.shutdown(socket.SHUT_RDWR)
        ev2 = wait_for(c, is_tx("rx"), 2, "the tx event that cancels the start", n)
        check(ev2["reason"] == "radio" and ev2["txId"] == txid and time.monotonic() - t0 < at_most(1.0),
              "the TCI link broke: the waiting start is cancelled at once, reason radio")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the engine to reconnect", len(c.events))
        back = time.monotonic() - t0
        n_back = len(c.events)
        check(not any(j.get("id") == 9102 and "reply" in j for j in c.events[n:]), "the start is still waiting for the modem thread when the engine is connected again (after %.1f s)" % back)
        os.remove(hold)
        r = reply(9102, n_back)
        check(r["ok"] is False and r["txId"] == txid, "the modem thread gets to the start with the new radio session there: it fails")
        time.sleep(1.0)
        check(keys(fake) == 0 and not fake.tx_on, "the new radio session was not keyed by the old start")

        # 3. nothing happens at all: the start expires
        n, ev = start(9103, "tx.tune")
        t0 = time.monotonic()
        ev2 = wait_for(c, is_tx("rx"), 8, "the start to expire", n)
        dt = time.monotonic() - t0
        r = reply(9103, n)
        check(ev2["reason"] == "timeout" and at_least(4.5) < dt < at_most(6.0) and r["ok"] is False, "a start (here tx.tune) the modem thread has not begun after 5 s is cancelled: reason timeout (%.1f s)" % dt)

        # 4. tx.abort from a monitor while it waits
        mon = make_client(sd, eng.url, monitor=True)
        n, ev = start(9104)
        mon.must("tx.abort")
        ev2 = wait_for(c, is_tx("rx"), 2, "the tx event after tx.abort", n)
        r = reply(9104, n)
        check(ev2["reason"] == "aborted" and ev2["txId"] == ev["txId"] and r["ok"] is False, "tx.abort cancels a waiting start: reason aborted")
        time.sleep(0.5)
        check(keys(fake) == 0 and "trx" not in fake.commands, "in all of that the radio was sent no trx command")
    finally:
        if os.path.exists(hold):
            os.remove(hold)
        eng.stop()
        fake.stop()

    # ---- B. rig commands and a transmission
    fake = start_fake(rcvbuf=8192)
    eng = Engine("safety", keep_log=True)
    try:
        c = make_client(sd, eng.url)
        open_radio(c, fake)
        c.must("mode.set", mode="BPSK31")
        c.must("tx.unlock")
        good = True
        for i in range(5):
            freq = 7040000 + 1000 * i
            mark, n = len(fake.commands), len(c.events)
            c.ws.sock.sendall(frame({"cmd": "rig.set", "frequencyHz": freq, "id": 9200}) + frame({"cmd": "tx.start", "stopWhenEmpty": False, "id": 9201}))
            r1 = wait_for(c, lambda j: j.get("id") == 9200, 5, "the reply to rig.set", n)
            r2 = wait_for(c, lambda j: j.get("id") == 9201, 5, "the reply to tx.start", n)
            wait_ptt(fake, True, 3, "PTT on")
            busy = err_of(c, "rig.set", frequencyHz=14070000)
            time.sleep(0.2)
            c.must("tx.abort")
            wait_ptt(fake, False, 2, "PTT off")
            time.sleep(0.1)
            cmds = fake.commands[mark:]
            first, last = cmds.index("trx"), len(cmds) - 1 - cmds[::-1].index("trx")
            ok = (r1["ok"] and r2["ok"] and busy == "busy" and "vfo" in cmds[:first] and "vfo" not in cmds[first:last + 1]
                  and "modulation" not in cmds[first:last + 1] and fake.state["vfo"].endswith(",%d" % freq))
            if not ok:
                log("round %d: replies %s %s, busy %s, the radio received %s, vfo %s" % (i, r1, r2, busy, cmds, fake.state["vfo"]))
            good = good and ok
        check(good, "rig.set and tx.start in one write, five times: the radio is tuned first and keyed second, never tuned while keyed")
        fake.conn.shutdown(socket.SHUT_RDWR)
        c.command("rig.set", frequencyHz=3573000)        # accepted or no_radio: the engine may not have noticed yet
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the engine to reconnect", len(c.events))
        time.sleep(1.0)
        check("3573000" not in fake.state["vfo"], "a rig.set that was waiting when the link broke is not sent on the next connection")

        # ---- C. unkeying a radio that has stopped reading its socket
        n = len(c.events)
        c.must("tx.send", text=long_text)
        c.must("tx.start")
        wait_ptt(fake, True, 5, "PTT on")
        time.sleep(1.0)
        fake.reading = False                       # its socket fills up within a few blocks of audio
        time.sleep(0.6)
        c.must("tx.abort")
        dt = wait_ptt(fake, False, 3, "the fake radio to see the connection reset")
        ev = wait_tx_end(c, 3, "the tx event after tx.abort", n)
        fake.reading = True
        check(dt < at_most(0.5) and fake.ptt_log[-1][2] == "client gone" and ev["reason"] == "aborted",
              "tx.abort with the radio's socket full: the unkey command cannot be delivered, so the engine resets the connection (%.0f ms; the radio drops transmit for a client that is gone)" % (dt * 1000))
        check("did not take the unkey command" in eng.stderr_text(), "the engine's log says the unkey command was not taken and the connection was reset")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the engine to reconnect", len(c.events))
        time.sleep(0.5)
        check(not fake.tx_on, "after reconnecting the engine does not key again")

        # Second review: a transmission asked for the moment another ends
        # gets its own key. The radio is unkeyed between the two.
        for attempt in range(3):
            k, n = len(fake.ptt_log), len(c.events)
            c.must("tx.send", text="one one one")
            first = c.must("tx.start")["txId"]
            wait_ptt(fake, True, 5, "PTT on")
            c.must("tx.stop")
            second = None
            sent = False
            t0 = time.monotonic()
            while second is None and time.monotonic() - t0 < 10:
                # Text for the next one is refused (busy) while this one ends
                # (stage 2 of the 2026-12-07 review): sent the moment it may be.
                if not sent:
                    r = c.command("tx.send", text="two")
                    if r.get("ok"):
                        sent = True
                    elif r.get("error") != "busy":
                        fail("tx.send right after a stop: %r" % r)
                    continue
                r = c.command("tx.start")
                if r.get("ok"):
                    second = r["txId"]
                elif r.get("error") != "busy":
                    fail("tx.start right after a stop: %r" % r)
            if second is None:
                fail("tx.start stayed busy for 10 s after tx.stop")
            wait_for(c, lambda j: is_tx("rx")(j) and j.get("txId") == second and j.get("ptt") == "off", 30, "the second transmission to end and unkey", n)
            wait_ptt(fake, False, 5, "PTT off")
            seq = [e[1] for e in fake.ptt_log[k:]]
            if seq != [True, False, True, False]:
                fail("two transmissions one after the other: the radio saw %r, wanted on, off, on, off" % seq)
            keyed_for = [j["txId"] for j in c.events[n:] if j.get("event") == "tx" and j.get("ptt") == "key_sent"]
            if first not in keyed_for or second not in keyed_for:
                fail("each transmission should have its own key_sent: %r for %d and %d" % (keyed_for, first, second))
        log("ok: a transmission started the moment another stops: unkeyed between them, each txId has its own key (3 times)")

        # Third review: a radio that confirmed the key and does not confirm
        # the unkey is not keyed again. The next transmission waits; the
        # connection is reset after 2 s, and that ends it.
        k, n = fake.key_cmds, len(c.events)
        c.must("tx.send", text="one one one")
        first = c.must("tx.start")["txId"]
        wait_for(c, lambda j: is_tx()(j) and j.get("ptt") == "on" and j.get("txId") == first, 10, "the radio's confirmation of the key", n)
        fake.stuck_on = True
        c.must("tx.stop")
        send_after_end(c, "two")
        second = None
        t0 = time.monotonic()
        while second is None and time.monotonic() - t0 < 10:
            r = c.command("tx.start")
            if r.get("ok"):
                second = r["txId"]
            elif r.get("error") != "busy":
                break   # the connection was reset before the start was taken: nothing to key, which is the point
        lost = wait_for(c, lambda j: is_tx()(j) and j.get("ptt") == "lost", 10, "ptt lost after the unconfirmed unkey", n)
        n_lost = next(i for i, j in enumerate(c.events) if j is lost)
        wait_ptt(fake, False, 5, "the fake radio to stop when its client is gone")
        fake.stuck_on = False
        if second is not None:
            wait_for(c, lambda j: is_tx("rx")(j) and j.get("txId") == second, 10, "the end of the second transmission", n)
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the engine to reconnect", n_lost)
        wait_for(c, lambda j: is_tx()(j) and j.get("ptt") == "off", 20, "ptt off once the radio is back", n_lost)
        time.sleep(0.5)
        check(fake.key_cmds - k == 1 and not fake.tx_on and "did not confirm the unkey" in eng.stderr_text(),
              "a radio that does not confirm the unkey is not keyed for the next transmission (key commands: %d, second start: %s); the connection is reset" % (fake.key_cmds - k, second))

        n = len(c.events)
        c.must("tx.send", text=long_text)
        c.must("tx.start")
        wait_ptt(fake, True, 5, "PTT on")
        time.sleep(1.0)
        fake.reading = False                       # and this time nobody aborts
        dt = wait_ptt(fake, False, 5, "the fake radio to see the connection reset")
        ev = wait_tx_end(c, 3, "the tx event after the radio stopped reading", n)
        fake.reading = True
        check(at_least(0.8) < dt < at_most(2.5) and fake.ptt_log[-1][2] == "client gone" and ev["reason"] == "radio",
              "the radio stopped reading while keyed: the engine gives up after a second of nothing being taken and resets the connection (%.1f s), reason radio" % dt)
    finally:
        eng.stop()
        fake.stop()

    # ---- D. an IQ source: the VFO is moved before the key, and only a confirmed VFO is keyed
    fake = start_fake()
    centre = fake.dds
    fake.add_tone(centre + 1000, 0.05)
    eng = Engine("safety-iq", keep_log=True)
    try:
        c = make_client(sd, eng.url)
        n = len(c.events)
        c.must("audio.open", source="tci", kind="iq", host="127.0.0.1", port=fake.port)
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("centerRfHz") == centre and j.get("state") == "running", 15, "the IQ source", n)
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", rfHz=centre + 1000, afc=False)
        c.must("tx.unlock")

        def start_tune(cid):
            n = len(c.events)
            c.ws.send_json({"cmd": "tx.tune", "on": True, "id": cid})
            ev = wait_for(c, is_tx("starting"), 2, "state starting", n)
            return n, ev

        def ended(ev):
            # the end of this start (the tx event of an earlier change may still be on its way)
            return lambda j: is_tx("rx")(j) and j.get("txId") == ev.get("txId")

        def reply(cid, n, timeout=10):
            return wait_for(c, lambda j: j.get("id") == cid and "reply" in j, timeout, "the reply to the start", n)

        # 1. a radio that does not take the VFO: the start runs out and never keys
        fake.ignore_vfo = True
        mark, k = len(fake.commands), fake.key_cmds
        n, ev = start_tune(9301)
        t0 = time.monotonic()
        check(ev.get("vfoHz") == centre + 1000 - 1500 or wait_for(c, lambda j: is_tx("starting")(j) and j.get("vfoHz"), 2, "the VFO in the tx event", n)["vfoHz"] == centre + 1000 - 1500,
              "tx.tune with an IQ source: starting, with the VFO it needs (the carrier at engine.txAudioHz)")
        ev2 = wait_for(c, ended(ev), 8, "the start to run out", n)
        dt = time.monotonic() - t0
        r = reply(9301, n)
        time.sleep(0.5)
        cmds = fake.commands[mark:]
        check(ev2["reason"] == "vfo" and at_least(4.5) < dt < at_most(6.0) and r["ok"] is False and fake.key_cmds == k and "trx" not in cmds and cmds.count("vfo") == 1,
              "a VFO the radio never confirms: the start is cancelled after 5 s, reason vfo (%.1f s); the VFO was asked for once and nothing was keyed" % dt)
        check(fake.dds == centre, "the DDC centre was not touched")

        # 2. the link breaks while the start waits for the VFO
        n, ev = start_tune(9302)
        wait_for(c, lambda j: is_tx("starting")(j) and j.get("vfoHz"), 2, "the VFO asked for", n)
        time.sleep(0.3)
        fake.conn.shutdown(socket.SHUT_RDWR)
        ev2 = wait_for(c, ended(ev), 2, "the cancel", n)
        check(ev2["reason"] == "radio" and reply(9302, n)["ok"] is False, "the link breaks while the start waits for its VFO: cancelled at once, reason radio")
        fake.ignore_vfo = False
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the engine to reconnect", n)
        time.sleep(1.0)
        check(fake.key_cmds == k and not fake.tx_on, "the radio that came back was not keyed by that start")

        # 3. tx.abort while it waits
        fake.ignore_vfo = True
        n, ev = start_tune(9303)
        wait_for(c, lambda j: is_tx("starting")(j) and j.get("vfoHz"), 2, "the VFO asked for", n)
        check(err_of(c, "rig.set", centerRfHz=centre + 500) == "busy" and err_of(c, "rx.set", rfHz=centre) == "busy",
              "while a start waits for its VFO: rig.set centerRfHz and rx.set rfHz answer busy")
        c.must("tx.abort")
        ev2 = wait_for(c, ended(ev), 2, "the cancel", n)
        check(ev2["reason"] == "aborted" and reply(9303, n)["ok"] is False, "tx.abort while it waits for the VFO: cancelled, reason aborted")
        fake.ignore_vfo = False
        time.sleep(0.5)
        check(fake.key_cmds == k, "nothing keyed")

        # 4. a tone outside the radio's filter is refused before anything is sent
        mark = len(fake.commands)
        fake.set_filter(100, 1400)
        time.sleep(0.5)
        n, ev = start_tune(9304)
        ev2 = wait_for(c, ended(ev), 3, "the refusal", n)
        r = reply(9304, n)
        check(ev2["reason"] == "tx_filter" and r["ok"] is False and r["error"] == "out_of_range" and "vfo" not in fake.commands[mark:],
              "the tone at 1500 Hz with the radio's filter at 100 to 1400 Hz: refused (out_of_range, reason tx_filter), no VFO sent: %s" % r.get("message"))
        check(fake.state["tx_filter_band_ex"] == "100,1400" and "tx_filter_band_ex" in fake.commands[mark:],
              "the radio's receive filter changed: the engine set its transmit filter the same (tx_filter_band_ex 100,1400)")
        fake.set_filter(100, 3000)
        time.sleep(0.5)

        # 4b. a tone the modem cannot make (above its 3000 Hz limit): placed for the tone it does make
        c.must("settings.set", key="engine.txAudioHz", value=3400)
        keys0 = len(fake.key_vfo)
        n, ev = start_tune(9306)
        wait_ptt(fake, True, 6, "PTT on")
        on = wait_for(c, lambda j: is_tx("tune")(j) and j.get("txId") == ev.get("txId"), 3, "the tune", n)
        c.must("tx.tune", on=False)
        wait_ptt(fake, False, 3, "PTT off")
        vfo = fake.key_vfo[keys0][1]
        check(2950 < centre + 1000 - vfo < 3000 and abs(on["rfHz"] - (centre + 1000)) <= 1,
              "engine.txAudioHz 3400, past the modem's range: the VFO is placed for the tone it clamps to (%.1f Hz), still on the station's frequency (%.2f Hz)" % (centre + 1000 - vfo, on["rfHz"]))
        c.must("settings.set", key="engine.txAudioHz", value=1500)

        # 5. and with a radio that takes the VFO: moved first, keyed after its report, never moved while keyed
        mark, keys0 = len(fake.commands), len(fake.key_vfo)
        n, ev = start_tune(9305)
        wait_ptt(fake, True, 6, "PTT on")
        check(err_of(c, "rig.set", centerRfHz=centre + 500) == "busy", "keyed: rig.set centerRfHz answers busy")
        time.sleep(0.5)
        c.must("tx.tune", on=False)
        wait_ptt(fake, False, 3, "PTT off")
        cmds = fake.commands[mark:]
        check(fake.key_vfo[keys0][1] == centre + 1000 - 1500 and cmds.index("vfo") < cmds.index("trx") and not ptt_between(cmds, ("vfo", "dds", "modulation")),
              "the radio was keyed at the VFO it confirmed (%d), the VFO command before the key, no rig command while keyed" % fake.key_vfo[keys0][1])
    finally:
        eng.stop()
        fake.stop()


def test_tx_stage2():
    """The code review of 2026-12-07, stage 2: what is queued for a start
    that does not happen is dropped with it (S5#1, S6#13, G5.1); text sent
    while a transmission is ending is refused, not kept for the next one; and
    a picture handed to THOR or FSQ for a transmission that was aborted is not
    sent with the next one (S4b#1, S4b#2)."""
    sd = load_client_module()
    long_text = "the quick brown fox jumps over the lazy dog " * 8

    if part(1):
        # ---- 1. A start that is cancelled, or refused for want of a radio,
        # takes its text with it.
        fake = start_fake()
        hold = os.path.join(A.work, "e2e-stage2-hold")
        if os.path.exists(hold):
            os.remove(hold)
        eng = Engine("stage2-slow", env={"SIMPLEDIGI_TEST_FAULT": "slow_start:6000:" + hold})
        try:
            c = make_client(sd, eng.url)
            open_radio(c, fake)
            c.must("tx.unlock")
            c.must("tx.send", text="abc")
            n = len(c.events)
            c.ws.send_json({"cmd": "tx.start", "id": 9201, "stopWhenEmpty": True})
            wait_for(c, is_tx("starting"), 2, "state starting", n)
            c.must("tx.stop")
            ev = wait_for(c, is_tx("rx"), 2, "the tx event that cancels the start", n)
            check(ev["reason"] == "stopped" and ev["queued"] == 0,
                  "a start cancelled before it began drops the text queued for it (reason %s, queued %s)" % (ev["reason"], ev["queued"]))
            wait_for(c, lambda j: j.get("id") == 9201 and "reply" in j, 12, "the reply to the cancelled start", n)
            n = len(c.events)
            c.must("audio.close")
            wait_for(c, lambda j: j.get("event") == "rig" and not j.get("connected"), 5, "the radio to be closed", n)
            c.must("tx.send", text="abc")
            n = len(c.events)
            e = err_of(c, "tx.start")
            wait_for(c, is_tx("rx", queued=0), 2, "a tx event with nothing queued", n)
            check(e == "no_radio" and c.tx["queued"] == 0, "tx.start refused for want of a radio drops the text queued for it (%s)" % e)
            check(keys(fake) == 0, "in all of that the radio was not keyed")
        finally:
            eng.stop()
            fake.stop()

    fake = start_fake()
    eng = Engine("stage2")
    try:
        c = make_client(sd, eng.url)
        open_radio(c, fake)
        c.must("tx.unlock")

        if part(2):
            # ---- 2. Text sent while a transmission is ending is refused (busy)
            # and not kept: it would go out unasked at the head of the next one.
            c.must("mode.set", mode="BPSK31")
            n = len(c.events)
            c.must("tx.send", text=long_text)
            c.must("tx.start")
            wait_for(c, is_tx("tx"), 5, "the transmission to begin", n)
            c.must("tx.stop")
            e = err_of(c, "tx.send", text="late")
            ev = wait_tx_end(c, 30, "the stopped transmission", n)
            check(e == "busy" and ev["queued"] == 0, "tx.send while the transmission is ending: busy, and nothing is left queued (%s, queued %s)" % (e, ev["queued"]))
            r = c.must("tx.send", text="next")
            check(r["queued"] == 4, "text sent once it has ended waits for the next start (queued %s)" % r["queued"])
            c.must("tx.abort")
            wait_for(c, is_tx("rx", ptt="off", queued=0), 10, "the queue emptied")

        if part(3):
            # ---- 3. THOR and FSQ: a picture handed to the modem for a
            # transmission aborted before the picture went out is not sent with
            # the next one (the modem kept it, armed, until S2).
            def timed(text):
                n = len(c.events)
                c.must("tx.send", text=text)
                t0 = time.monotonic()
                c.must("tx.start")
                wait_tx_end(c, 120, "a transmission of %r" % text, n)
                wait_for(c, is_tx("rx", ptt="off"), 10, "PTT off", n)
                return time.monotonic() - t0

            for mode, w, h in (("THOR16", 59, 74), ("FSQ", 160, 120)):
                c.must("mode.set", mode=mode)
                c.must("tx.picture", **picture_fields(w, h, test_card(w, h)))
                n = len(c.events)
                c.must("tx.send", text=long_text)
                c.must("tx.start")
                wait_for(c, is_tx(ptt="key_sent"), 10, "the radio to be keyed", n)
                c.must("tx.abort")
                ev = wait_tx_end(c, 10, "the abort", n)
                wait_for(c, is_tx("rx", ptt="off"), 10, "PTT off", n)
                check(ev["reason"] == "aborted" and ev["picture"] is None, "%s: the transmission with a picture aborted at its start" % mode)
                after = timed("hi")
                alone = timed("hi")
                check(after < alone + 3, "%s: the next transmission sends its text only, no picture from the aborted one (%.1f s; the same text alone %.1f s)" % (mode, after, alone))
    finally:
        eng.stop()
        fake.stop()


def part(n):
    """E2E_PARTS=1,3 runs only those numbered parts of a test that has them."""
    want = os.environ.get("E2E_PARTS")
    return not want or str(n) in want.split(",")


def ws_raw(url, token=None, origin=None):
    """A WebSocket connection with nothing read yet but the handshake: (sock, buffered bytes)."""
    host, port = re.match(r"ws://(.+):(\d+)", url).groups()
    s = socket.create_connection((host, int(port)), timeout=10)
    key = base64.b64encode(os.urandom(16)).decode()
    extra = "Authorization: Bearer %s\r\n" % token if token else ""
    s.sendall(("GET / HTTP/1.1\r\nHost: %s:%s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
               "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Protocol: simpledigi-v2\r\n%s\r\n" % (host, port, key, extra)).encode())
    buf = b""
    while b"\r\n\r\n" not in buf:
        d = s.recv(65536)
        if not d:
            return None, buf
        buf += d
    head, rest = buf.split(b"\r\n\r\n", 1)
    if b" 101" not in head.split(b"\r\n")[0]:
        s.close()
        return None, head
    return s, rest


def ws_frame(opcode, payload, length=None):
    """One masked frame. length: the length to announce in the header (to
    announce more than is sent); the payload is masked fast, by whole words."""
    n = len(payload) if length is None else length
    if n < 126:
        hdr = bytes([0x80 | opcode, 0x80 | n])
    elif n <= 0xFFFF:
        hdr = bytes([0x80 | opcode, 0xFE]) + struct.pack(">H", n)
    else:
        hdr = bytes([0x80 | opcode, 0xFF]) + struct.pack(">Q", n)
    mask = os.urandom(4)
    k = len(payload)
    m = (mask * ((k + 3) // 4))[:k]
    body = (int.from_bytes(payload, "big") ^ int.from_bytes(m, "big")).to_bytes(k, "big") if k else b""
    return hdr + mask + body


def ws_until_close(s, buf, timeout):
    """Read frames until the server's CLOSE or the end of the connection:
    (close status or None, the text messages before it)."""
    texts, end = [], time.monotonic() + timeout
    while time.monotonic() < end:
        while len(buf) >= 2:
            n, pos = buf[1] & 0x7F, 2
            if n == 126:
                if len(buf) < 4:
                    break
                n, pos = struct.unpack(">H", buf[2:4])[0], 4
            elif n == 127:
                if len(buf) < 10:
                    break
                n, pos = struct.unpack(">Q", buf[2:10])[0], 10
            if len(buf) < pos + n:
                break
            op, payload, buf = buf[0] & 0x0F, buf[pos:pos + n], buf[pos + n:]
            if op == 8:
                return (struct.unpack(">H", payload[:2])[0] if len(payload) >= 2 else None), texts
            if op == 1:
                texts.append(json.loads(payload))
        s.settimeout(max(0.01, end - time.monotonic()))
        try:
            d = s.recv(1 << 20)
        except socket.timeout:
            continue
        except OSError:
            return None, texts
        if not d:
            return None, texts
        buf += d
    fail("the engine neither closed the connection nor sent CLOSE in %.0f s" % timeout)


def test_robustness():
    """The code review of 2026-12-07, stage 3: what a client, a radio or a
    file can do to the engine. Messages up to 16 MiB for a client with the
    token, 1 MiB for a monitor, and CLOSE 1009 past that (S1#3); an object
    with very many keys (S1#5); sockets that never finish the handshake and
    monitors that take every place (S1#7); audio.devices and a stream.set that
    is refused (S1#11, S1#10); numbers too large for the integer they become
    (S1#9); NaN from the radio (K2.7, S2#14); a file that cannot be read is
    not taken for a missing one (K1.3)."""
    sd = load_client_module()

    if part(1):
        # ---- 1. Large messages (S1#3)
        eng = Engine("stage3-big")
        try:
            c = make_client(sd, eng.url)
            c.must("mode.set", mode="MFSK16")
            c.must("tx.unlock")
            w, h = 640, 480
            data = base64.b64encode(bytes((x * 3 + y) & 0xFF for y in range(h) for x in range(w * 3))).decode()
            check(len(data) > (1 << 20), "a 640x480 colour picture is more than 1 MiB in base64 (%d bytes)" % len(data))
            n = len(c.events)
            c.ws.sock.sendall(ws_frame(1, json.dumps({"cmd": "tx.picture", "id": 3001, "width": w, "height": h, "format": "rgb8", "data": data}).encode()))
            r = wait_for(c, lambda j: j.get("reply") == "tx.picture", 20, "the reply to a 640x480 colour picture", n)
            check(r.get("ok") is True and r.get("id") == 3001, "tx.picture with a 640x480 colour picture from the holder is taken: %r" % {k: r.get(k) for k in ("ok", "error", "message")})
            check(c.must("ping").get("ok"), "and the holder is still connected")

            # A monitor: 1 MiB at most; past it, CLOSE 1009 (message too big)
            s, buf = ws_raw(eng.url)
            try:
                s.sendall(ws_frame(1, b'{"cmd":"ping","pad":"' + b"x" * (1 << 20) + b'"}'))
            except OSError as e:
                log("sending the message: %s" % e)
            code, _ = ws_until_close(s, buf, 10)
            s.close()
            check(code == 1009, "a monitor's message over 1 MiB: CLOSE 1009 (got %r)" % code)
            # ... until it presents the token with auth
            s, buf = ws_raw(eng.url)
            s.sendall(ws_frame(1, json.dumps({"cmd": "auth", "id": 1, "token": eng.token}).encode()))
            s.sendall(ws_frame(1, b'{"cmd":"ping","id":2,"pad":"' + b"x" * (3 << 20) + b'"}'))
            s.sendall(ws_frame(1, b'{"cmd":"ping","id":3}'))
            s.settimeout(10)
            got = b""
            while b'"id":3' not in got:
                d = s.recv(65536)
                if not d:
                    break
                got += d
            s.close()
            check(b'"id":3' in got and b'"no field named pad' in got, "after auth, a 3 MiB message is read (and answered)")
            # A client with the token: 16 MiB at most. The header alone is enough to refuse.
            s, buf = ws_raw(eng.url, token=eng.token)
            s.sendall(ws_frame(1, b"{", length=(16 << 20) + 1))
            code, _ = ws_until_close(s, buf, 10)
            s.close()
            check(code == 1009, "a message over 16 MiB from a client with the token: CLOSE 1009 (got %r)" % code)
            check(c.must("ping").get("ok"), "the other clients stay connected")
        finally:
            eng.stop()

    if part(2):
        # ---- 2. An object with very many keys is refused at once (S1#5)
        eng = Engine("stage3-keys")
        try:
            mon = make_client(sd, eng.url, monitor=True)
            keys = ",".join('"k%06d":0' % i for i in range(80000))
            f = ws_frame(1, ('{"cmd":"ping","id":7,' + keys + '}').encode())
            t0 = time.monotonic()
            mon.ws.sock.sendall(f)
            r = wait_for(mon, lambda j: j.get("reply") is not None and j.get("id", 7) == 7, 30, "the reply to an object with 80000 keys")
            took = time.monotonic() - t0
            check(r.get("error") == "bad_json" and took < at_most(2), "an object with 80000 keys -> bad_json in %.2f s (%r)" % (took, r.get("message")))
            check(mon.must("ping").get("ok"), "and the engine goes on")
        finally:
            eng.stop()

    if part(3):
        # ---- 3. Places: sockets that never finish the handshake; monitors in every place (S1#7)
        eng = Engine("stage3-places", keep_log=True)
        idle = []
        try:
            host, port = re.match(r"ws://(.+):(\d+)", eng.url).groups()
            for _ in range(40):
                idle.append(socket.create_connection((host, int(port)), timeout=5))
            time.sleep(0.3)
            try:
                c = make_client(sd, eng.url)
                ok = c.must("ping").get("ok")
                c.ws.close()
            except Exception as e:
                ok = False
                log("connecting with 40 idle sockets open: %s" % e)
            check(ok, "40 sockets that say nothing do not keep a client with the token out")
            t0 = time.monotonic()
            gone = 0
            for s in idle:
                s.settimeout(max(0.1, 15 - (time.monotonic() - t0)))
                try:
                    gone += s.recv(10) == b""
                except OSError:
                    gone += 1
            check(gone == len(idle) and time.monotonic() - t0 < at_most(15),
                  "the engine closes sockets that have not finished the handshake within a few seconds (%d of %d in %.1f s)" % (gone, len(idle), time.monotonic() - t0))
            for s in idle:
                s.close()
            idle = []
            mons = []
            for _ in range(40):
                s, _ = ws_raw(eng.url)
                if s:
                    mons.append(s)
            log("%d monitors connected of 40 tried" % len(mons))
            try:
                c = make_client(sd, eng.url)
                ok = c.must("ping").get("ok")
                c2 = make_client(sd, eng.url)
                ok = ok and c2.must("ping").get("ok")
                c.ws.close(); c2.ws.close()
            except Exception as e:
                ok = False
                log("connecting with the monitors in every place: %s" % e)
            check(ok and len(mons) < 32, "monitors cannot take the last places: two clients with the token still connect (%d monitors)" % len(mons))
            for s in mons:
                s.close()
        finally:
            for s in idle:
                s.close()
            eng.stop()

    if part(4):
        # ---- 4. Commands: audio.devices needs the token (S1#11); a refused
        # stream.set changes nothing (S1#10); numbers out of an integer's range (S1#9)
        eng = Engine("stage3-cmds")
        try:
            mon = make_client(sd, eng.url, monitor=True)
            c = make_client(sd, eng.url)
            check(mon.command("audio.devices").get("error") == "not_authorized", "audio.devices from a monitor: not_authorized")
            check(err_of(c, "stream.set", spectrum={"enabled": True, "loHz": 5000}) == "out_of_range"
                  and c.must("stream.set")["spectrum"]["enabled"] is False, "a stream.set refused for its range does not switch the spectrum on")
            check(err_of(c, "stream.set", wideband={"enabled": True, "loHz": 9000}) == "out_of_range"
                  and c.must("stream.set")["wideband"]["enabled"] is False, "nor the wideband stream")
            wav = os.path.join(A.work, "e2e-stage3-rate.wav")
            for rate in (1e15, -1e15, 4294967296 + 8000):
                e = err_of(c, "tx.wav", text="x", path=wav, sampleRate=rate)
                check(e == "out_of_range", "tx.wav sampleRate %g: out_of_range (got %r)" % (rate, e))
            check(c.must("ping").get("ok"), "the engine goes on")
            # 5. Many commands at once from a monitor: each gets an answer, ok or busy
            many = b"".join(frame({"cmd": "settings.get", "id": i, "key": "engine.mode"}) for i in range(3000))
            n = len(mon.events)
            mon.ws.sock.sendall(many)
            end = time.monotonic() + 60
            while time.monotonic() < end and sum(1 for j in mon.events[n:] if j.get("reply") == "settings.get") < 3000:
                if not mon.pump(0.2):
                    break
            rs = [j for j in mon.events[n:] if j.get("reply") == "settings.get"]
            busy = sum(1 for j in rs if j.get("error") == "busy")
            check(len(rs) == 3000 and all(j.get("ok") or j.get("error") == "busy" for j in rs),
                  "3000 settings.get at once from a monitor: every one answered (%d of them busy)" % busy)
        finally:
            eng.stop()

    if part(5):
        # ---- 5. NaN from the radio (K2.7, S2#14): not a frequency, and not
        # audio that leaves the modem's filters broken
        spec = importlib.util.spec_from_file_location("tci_fake", A.fake)
        tf = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(tf)
        rows = manifest()
        mode = "BPSK31"
        wav = os.path.join(A.corpus, rows[mode]["file"])
        carrier = rows[mode]["carrier_hz"]
        want = reference(mode, carrier, wav)
        rate, s8 = tf.read_wav_mono(wav)
        k = 48000 // rate
        s48 = [s8[i // k] for i in range(len(s8) * k)]   # held: enough for BPSK31 at its carrier
        fake = start_fake()
        fake.rx = [float("nan")] * 24000 + [float("inf"), float("-inf")] * 1000 + s48
        fake.loop = False
        eng = Engine("stage3-nan")
        try:
            c = make_client(sd, eng.url)
            c.must("mode.set", mode=mode)
            c.must("rx.set", carrierHz=carrier, afc=False)
            n = len(c.events)
            open_radio(c, fake)
            fake._send_text("vfo:0,0,nan;")
            fake._send_text("vfo:0,0,inf;")
            time.sleep(0.5)
            rig = c.must("state.get")["state"]["rig"]
            check(rig.get("frequencyHz") == 14070000, "vfo nan and inf from the radio are not taken as a frequency (%r)" % rig.get("frequencyHz"))
            end = time.monotonic() + rows[mode]["seconds"] + 10
            while time.monotonic() < end:
                c.pump(0.2)
            got = norm(rx_since(c, n))
            ratio = difflib.SequenceMatcher(None, want, got, autojunk=False).ratio()
            check(ratio >= 0.8, "after half a second of NaN and infinities the signal decodes (similarity %.2f): %r" % (ratio, got[:80]))
        finally:
            eng.stop()
            fake.stop()

    if part(6) and os.name != "nt" and os.geteuid() != 0:
        # ---- 6. A file that is there but cannot be read is there (K1.3)
        eng = Engine("stage3-files")
        path = os.path.join(A.work, "e2e-stage3-writeonly.wav")
        try:
            c = make_client(sd, eng.url)
            if os.path.exists(path):
                os.chmod(path, 0o600)
                os.remove(path)
            with open(path, "wb") as f:
                f.write(b"keep me" * 100)
            os.chmod(path, 0o200)
            e1 = err_of(c, "audio.record", on=True, path=path)
            e2 = err_of(c, "tx.wav", text="x", path=path)
            os.chmod(path, 0o600)
            check(e1 == "busy" and e2 == "busy" and os.path.getsize(path) == 700,
                  "audio.record and tx.wav without overwrite leave a file they cannot read alone: %r %r, %d bytes" % (e1, e2, os.path.getsize(path)))
            fresh = os.path.join(A.work, "e2e-stage3-fresh.wav")
            if os.path.exists(fresh):
                os.remove(fresh)
            c.must("tx.wav", text="e", path=fresh)
            check(os.path.getsize(fresh) > 44, "a new file is still written")
        finally:
            eng.stop()


def test_safety_queue():
    """The code review of 2026-12-07, stage 1, TCI: the queue of frames to
    the radio around a key and an unkey (K2.1 = S2#2, K2.4), and a radio that
    still transmits after the link to it was lost (S2#9)."""
    sd = load_client_module()
    long_text = "the quick brown fox jumps over the lazy dog " * 8
    fake = start_fake(rcvbuf=8192)
    eng = Engine("safety-queue", keep_log=True)
    try:
        c = make_client(sd, eng.url)
        open_radio(c, fake)
        c.must("mode.set", mode="BPSK31")
        c.must("tx.unlock")

        if part(1):
            # ---- 1. K2.1: the key command waits in the queue behind frames the
            # radio has not read yet, and the transmission is aborted before it
            # has gone. The unkey goes to the front of the queue; the key command
            # must not follow it to the radio.
            fake.reading = False
            fake.flood_pings(8000)                 # 1 MB of pings: the socket fills with pongs (the engine keeps one waiting at most, K2.6)
            time.sleep(0.5)
            k, n = fake.key_cmds, len(c.events)
            c.must("tx.send", text=long_text)
            c.must("tx.start")
            wait_for(c, is_tx(ptt="key_sent"), 5, "the key command to be queued", n)
            c.must("tx.abort")
            fake.reading = True                    # the radio reads again: everything queued reaches it
            wait_tx_end(c, 5, "the abort", n)
            time.sleep(1.5)
            if "did not take the unkey command" in eng.stderr_text():
                wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the engine to reconnect", n)
            check(fake.key_cmds == k and not fake.tx_on,
                  "a key command still queued behind pongs when the transmission was aborted is taken out of the queue: the radio never got it (key commands %d, transmitting %s)" % (fake.key_cmds - k, fake.tx_on))
            wait_for(c, is_tx(ptt="off"), 10, "PTT off", n)

        if part(2):
            # ---- 2. K2.4: a radio on a slow link reads the transmit audio more
            # slowly than it asks for it, so audio waits in the engine's queue.
            # A transmission that ends by itself sends all of it before the unkey.
            fake.read_rate = 250000                # bytes a second; the audio is about 385000
            time.sleep(0.5)
            with fake.lock:
                fake.tx_frames = 0
            mark, n = len(eng.stderr_text()), len(c.events)
            c.must("tx.send", text="SD2E the end of this text must reach the radio")
            c.must("tx.start")
            ev = wait_tx_end(c, 60, "the transmission over a slow link to end", n)
            wait_ptt_off_after(c, ev, 10)
            time.sleep(0.5)
            fake.read_rate = None
            m = re.search(r"transmit audio: \d+ requests of \d+ frames at \d+ Hz, (\d+) answered, (\d+) left unanswered", eng.stderr_text()[mark:])
            check(m is not None and int(m.group(2)) > 0,
                  "the slow link filled the engine's queue (requests left unanswered: %s)" % (m.group(2) if m else "no log line"))
            answered = int(m.group(1))
            check(ev.get("reason") == "done" and fake.tx_frames == answered,
                  "a transmission that ends by itself over a slow link: every block of audio the engine answered reached the radio before the unkey (%d of %d)" % (fake.tx_frames, answered))

        if part(3):
            # ---- 3. S2#9: the link breaks while keyed and the radio goes on
            # transmitting; when the engine is back it hears "trx true" and has
            # PTT lost: it unkeys the radio.
            n = len(c.events)
            c.must("tx.send", text=long_text)
            c.must("tx.start")
            wait_for(c, is_tx(ptt="on"), 10, "the radio's confirmation of the key", n)
            fake.keep_keyed_when_gone = True
            fake.conn.shutdown(socket.SHUT_RDWR)
            wait_for(c, is_tx(ptt="lost"), 5, "PTT lost when the link broke", n)
            check(fake.tx_on, "the fake radio goes on transmitting without its client")
            wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the engine to reconnect", n)
            wait_ptt(fake, False, 5, "the radio, which says trx true after the reconnect, to be unkeyed")
            wait_for(c, is_tx(ptt="off"), 5, "PTT off once the radio confirms", n)
            fake.keep_keyed_when_gone = False
            check(not fake.tx_on and "still transmits" in eng.stderr_text(),
                  "a radio that still transmits after the link was lost is unkeyed when the engine is back (PTT lost, then off)")
    finally:
        fake.keep_keyed_when_gone = False
        eng.stop()
        fake.stop()


def test_tx():
    sd = load_client_module()
    fake = start_fake()
    eng = Engine("tx")
    try:
        c = make_client(sd, eng.url)
        me = c.hello["clientId"]
        check("tx" in c.hello["capabilities"] and "rig" in c.hello["capabilities"], "hello lists tx and rig")
        st = c.must("state.get")["state"]["tx"]
        check(st["locked"] is True and st["holder"] is None and st["state"] == "rx" and st["queued"] == 0,
              "the engine starts with transmit locked, no holder")

        # ---- locked: nothing that transmits is obeyed -----------------------
        open_radio(c, fake)
        for cmd, f in (("tx.send", {"text": "x"}), ("tx.start", {}), ("tx.stop", {}), ("tx.tune", {"on": True}), ("tx.set", {"levelDb": -10})):
            if err_of(c, cmd, **f) != "tx_locked":
                fail(cmd + " should answer tx_locked while locked")
        log("ok: tx.send, tx.start, tx.stop, tx.tune and tx.set answer tx_locked while locked")
        check(err_of(c, "tx.abort") is None and err_of(c, "tx.lock") is None, "tx.abort and tx.lock are accepted while locked")
        time.sleep(0.3)
        check(not fake.ptt_log and "trx" not in fake.commands, "locked: the radio was sent no trx command at all")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("filterHiHz") == 9000 and j.get("txFilterHiHz") == 9000, 5, "the filters set at open", 0)
        check(fake.state["rx_filter_band"] == "0,0,9000" and fake.state["tx_filter_band_ex"] == "0,9000",
              "at open the engine set the radio's receive filter to 0 to 9000 Hz and its transmit filter the same")

        # rig.set needs no unlock: it keys nothing
        n = len(c.events)
        c.must("rig.set", frequencyHz=7040000, modulation="DIGL")
        ev = wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 7040000 and j.get("modulation") == "DIGL", 5, "the rig event after rig.set", n)
        check(ev["sideband"] == "lsb", "rig.set tuned the fake radio to 7040000 Hz DIGL (rig event: lsb)")
        check(err_of(c, "rig.set") == "bad_request" and err_of(c, "rig.set", frequencyHz=5) == "out_of_range"
              and err_of(c, "rig.set", modulation="DIGU;trx:0,true") == "bad_request" and err_of(c, "rig.set", frequencyHz="14070000") == "bad_request",
              "rig.set refuses no fields, 5 Hz, a mode name with a command in it, a frequency as text")
        c.must("rig.set", frequencyHz=14070000, modulation="DIGU")
        check("trx" not in fake.commands, "rig.set sent the radio no trx command")

        # A radio that does not follow (its VFO locked, as ExpertSDR3 with the
        # lock on): after 2 s the rig event carries rigWarning, which goes at
        # the next rig.set; one the radio follows brings no warning
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 14070000 and j.get("modulation") == "DIGU", 5, "the radio back at 14070000 DIGU", n)
        n = len(c.events)
        fake.ignore_vfo = True
        c.must("rig.set", frequencyHz=7040000)
        ev = wait_for(c, lambda j: j.get("event") == "rig" and "rigWarning" in j, 5, "a warning that the radio did not follow", n)
        w = ev["rigWarning"]
        check(ev["frequencyHz"] == 14070000 and "7.040000 MHz" in w and "14.070000 MHz" in w and "locked" in w,
              "a VFO the radio does not take: rigWarning names the frequency asked for, the one it reports, and its VFO lock (%s)" % w)
        fake.ignore_vfo = False
        n = len(c.events)
        c.must("rig.set", frequencyHz=7040000)
        ev = wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 7040000, 5, "the radio at 7040000", n)
        check("rigWarning" not in ev, "the next rig.set clears the warning")
        c.must("rig.set", frequencyHz=14070000)
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 14070000, 5, "the radio at 14070000", n)
        c.pump(2.5)
        check(not any("rigWarning" in j for j in c.events[n:] if j.get("event") == "rig"), "rig.set that the radio follows: no warning")

        # ---- unlock: one holder ---------------------------------------------
        n = len(c.events)
        c.must("tx.unlock")
        ev = wait_for(c, is_tx(), 5, "the tx event after unlock", n)
        check(ev["locked"] is False and ev["holder"] == me and ev["state"] == "rx", "tx.unlock: event says unlocked, holder is this client")
        time.sleep(0.2)
        check(not fake.ptt_log, "unlocking keys nothing")
        c2 = make_client(sd, eng.url)
        check(c2.tx.get("locked") is False and c2.tx.get("holder") == me, "a client that connects later sees who holds transmit")
        check(err_of(c2, "tx.send", text="x") == "not_holder" and err_of(c2, "tx.start") == "not_holder"
              and err_of(c2, "tx.tune", on=True) == "not_holder" and err_of(c2, "tx.unlock") == "not_holder",
              "another client gets not_holder for tx.send, tx.start, tx.tune and tx.unlock")

        mon = make_client(sd, eng.url, monitor=True)
        check(err_of(mon, "tx.unlock") == "not_authorized" and err_of(mon, "tx.send", text="x") == "not_authorized"
              and err_of(mon, "tx.start") == "not_authorized" and err_of(mon, "tx.tune", on=True) == "not_authorized"
              and err_of(mon, "rig.set", frequencyHz=7040000) == "not_authorized",
              "a connection without the token gets not_authorized for tx.unlock, tx.send, tx.start, tx.tune and rig.set")

        # ---- the text queue is bounded --------------------------------------
        check(err_of(c, "tx.send", text="x" * 16001) == "out_of_range", "16001 bytes of text -> out_of_range")
        check(c.must("tx.send", text="x" * 16000)["queued"] == 16000, "16000 bytes fit")
        check(err_of(c, "tx.send", text="y") == "out_of_range", "one more byte -> out_of_range, nothing added")
        check(err_of(c, "tx.send", text="") == "bad_request" and err_of(c, "tx.send", text=5) == "bad_request"
              and err_of(c, "tx.send", text="a\x00b") == "bad_request", "empty text, a number, text with NUL -> bad_request")
        n = len(c.events)
        c2.must("tx.abort")
        ev = wait_for(c, is_tx(), 5, "the tx event after abort", n)
        check(ev["queued"] == 0 and ev["locked"] is False, "tx.abort from another client empties the queue and leaves the lock as it was")

        # ---- a carrier outside the radio's filters is not sent -----------------
        c.must("mode.set", mode="BPSK250")
        n, mark = len(c.events), len(fake.commands)
        fake.set_filter(100, 2000)     # the operator narrows the filter on the radio
        rig = wait_for(c, lambda j: j.get("event") == "rig" and j.get("filterHiHz") == 2000 and j.get("txFilterHiHz") == 2000, 5, "the transmit filter following", n)
        check(fake.state["tx_filter_band_ex"] == "100,2000" and rig["txFilterLoHz"] == 100,
              "the receive filter narrowed to 100 to 2000 Hz on the radio: the engine set the transmit filter the same")
        c.must("rx.set", carrierHz=2100)
        for cmd, f in (("tx.tune", {"on": True}), ("tx.start", {})):
            r = c.command(cmd, **f)
            check(r["ok"] is False and r["error"] == "out_of_range" and "filter" in r.get("message", ""),
                  "%s with the carrier at 2100 Hz, outside the filter: out_of_range (%s)" % (cmd, r.get("message")))
        time.sleep(0.3)
        check(not fake.ptt_log and "trx" not in fake.commands, "nothing was keyed")
        n = len(c.events)
        fake.set_filter(0, 9000)
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("txFilterHiHz") == 9000, 5, "the transmit filter back to 9000", n)

        # ---- a transmission --------------------------------------------------
        c.must("rx.set", carrierHz=1500)
        fake.start_recording()
        n = len(c.events)
        c.must("tx.send", text=TX_TEXT + "\n")
        t0 = time.monotonic()
        c.must("tx.start")
        wait_for(c, is_tx("tx"), 5, "state tx", n)
        wait_ptt(fake, True, 3, "PTT on")
        check(err_of(c, "mode.set", mode="RTTY") == "busy" and err_of(c, "rig.set", frequencyHz=7040000) == "busy"
              and err_of(c, "rx.set", carrierHz=1000) == "busy" and err_of(c, "settings.set", key="modem.rtty_shift", value=3) == "busy"
              and err_of(c, "tx.start") == "busy" and err_of(c, "audio.open", source="wav", path="x.wav") == "busy",
              "while transmitting: mode.set, rig.set, carrier, modem settings, tx.start and a recording answer busy")
        ev = wait_tx_end(c, 60, "the end of the transmission", n)
        took = time.monotonic() - t0
        wait_ptt(fake, False, 2, "PTT off")
        rec = fake.stop_recording()
        check(ev["reason"] == "done" and ev["locked"] is False and ev["queued"] == 0, "the transmission ended by itself: reason done, still unlocked")
        check(TX_WANT in norm(echo_since(c, n)).upper(), "the text came back as rx.text on channel echo")
        secs = len(rec) / 48000.0
        peak = max(abs(v) for v in rec)
        check(1.0 < secs < 30 and abs(took - secs) < at_most(1.5), "%.1f s of audio reached the radio in %.1f s: paced by the radio" % (secs, took))
        check(0.4 < peak < 0.6, "transmit level -6 dB: peak %.2f of full scale (0.50, plus what band-limited resampling adds)" % peak)
        check([e[1:] for e in fake.ptt_log] == [(True, "command"), (False, "command")], "the radio saw PTT on once and off once")

        # the same audio back over TCI: the engine decodes its own transmission
        n = len(c.events)
        fake.rx_pos, fake.rx = 0, rec
        end = time.time() + secs + 8
        while time.time() < end and TX_WANT not in norm(rx_since(c, n)).upper():
            c.pump(0.2)
        fake.rx = []
        check(TX_WANT in norm(rx_since(c, n)).upper(), "played back by the fake radio as receive audio, the engine decodes the text it sent")

        # ---- the identifications go out after the reply ----------------------
        # A pretone and an opening RSID are audio paced by the radio. The reply
        # to tx.start comes when the transmission is taken up, not after them
        # (until S4d it waited for them: ten seconds of IDs and a client gave up).
        c.must("mode.set", mode="BPSK63")       # BPSK31 sends no RSID (fldigi's default)
        c.must("settings.set", key="modem.pretone", value=4.0)
        c.must("settings.set", key="modem.TransmitRSid", value=True)
        fake.start_recording()
        n = len(c.events)
        c.must("tx.send", text="ids\n")
        t0 = time.monotonic()
        c.must("tx.start")
        took = time.monotonic() - t0
        ev = wait_tx_end(c, 60, "the end of the transmission with IDs", n)
        wait_ptt(fake, False, 2, "PTT off")
        rec = fake.stop_recording()
        c.must("settings.set", key="modem.pretone", value=0.0)
        c.must("settings.set", key="modem.TransmitRSid", value=False)
        secs = len(rec) / 48000.0
        check(took < at_most(1.5) and ev["reason"] == "done" and secs > 4 + 1.8,
              "a 4 s pretone and an RSID: the reply to tx.start came in %.2f s; the transmission (%.1f s) carried both" % (took, secs))

        # ---- tx.start modeId and cwId (S5b: a macro's <ID> and <CWID>) -------
        # This transmission only, with modem.sendid and modem.CWid off.
        call_before = c.must("settings.get", key="modem.myCall")["value"]
        c.must("settings.set", key="modem.myCall", value="N0CALL")
        def ids_run(**f):
            fake.start_recording()
            n = len(c.events)
            c.must("tx.send", text="id\n")
            c.must("tx.start", **f)
            ev = wait_tx_end(c, 60, "the end of a transmission (%r)" % (f,), n)
            wait_ptt(fake, False, 2, "PTT off")
            return ev, len(fake.stop_recording()) / 48000.0, echo_since(c, n)
        ev1, secs1, echo1 = ids_run(modeId=True, cwId=True)
        ev2, secs2, echo2 = ids_run()
        c.must("settings.set", key="modem.myCall", value=call_before)
        check(ev1["reason"] == "done" and "DE N0CALL" in echo1.upper() and "DE N0CALL" not in echo2.upper() and secs1 > secs2 + 3,
              "tx.start modeId and cwId: the mode's name and the Morse ID go with that transmission only (%.1f s against %.1f s)" % (secs1, secs2))
        check(err_of(c, "tx.start", modeId="yes") == "bad_request", "tx.start modeId \"yes\" -> bad_request")

        # ---- tx.stop ---------------------------------------------------------
        c.must("mode.set", mode="BPSK31")
        n = len(c.events)
        c.must("tx.send", text="this text is long enough that it will not all be sent " * 4)
        c.must("tx.start", stopWhenEmpty=False)
        wait_ptt(fake, True, 3, "PTT on")
        time.sleep(1.5)
        c.must("tx.stop")
        ev = wait_tx_end(c, 10, "the end after tx.stop", n)
        wait_ptt(fake, False, 2, "PTT off")
        check(ev["reason"] == "stopped" and ev["queued"] == 0, "tx.stop: the modem ends cleanly, reason stopped, the unsent text is dropped")

        # ---- the time limit --------------------------------------------------
        c.must("settings.set", key="engine.txMaxSeconds", value=3)
        n = len(c.events)
        c.must("tx.start", stopWhenEmpty=False)     # nothing queued: the modem idles and would never stop
        wait_ptt(fake, True, 3, "PTT on")
        t0 = time.monotonic()
        ev = wait_tx_end(c, 10, "the time limit", n)
        wait_ptt(fake, False, 1, "PTT off")
        took = time.monotonic() - t0
        check(ev["reason"] == "timeout" and at_least(2.2) < took < at_most(4.5), "engine.txMaxSeconds 3: unkeyed after %.1f s, reason timeout" % took)
        check(err_of(c, "settings.set", key="engine.txMaxSeconds", value=99999) == "out_of_range",
              "engine.txMaxSeconds 99999 -> out_of_range (the most is 1800; S4h: it was accepted and cut to 1800)")
        c.must("settings.set", key="engine.txMaxSeconds", value=1800)
        n = len(c.events)
        c.must("tx.start", stopWhenEmpty=False)
        wait_ptt(fake, True, 3, "PTT on")
        c.must("tx.abort")
        ev = wait_tx_end(c, 5, "the end after tx.abort", n)
        check(ev["reason"] == "aborted", "tx.abort: reason aborted (with the longest limit, 1800 s)")
        n = len(c.events)
        c.must("tx.start", stopWhenEmpty=False)
        wait_ptt(fake, True, 3, "PTT on")
        mon.must("tx.abort")
        dt = wait_ptt(fake, False, 2, "PTT off after a monitor's tx.abort")
        ev = wait_tx_end(c, 5, "the end after a monitor's tx.abort", n)
        check(ev["reason"] == "aborted" and dt < at_most(0.5) and not [e for e in fake.ptt_log[-2:] if e[2] != "command"],
              "a monitor (no token) may stop a transmission: tx.abort unkeys %.0f ms later" % (dt * 1000))
        mon.ws.close()
        c.must("settings.set", key="engine.txMaxSeconds", value=300)

        # ---- tune, level -----------------------------------------------------
        c.must("tx.set", levelDb=-20)
        check(err_of(c, "tx.set", levelDb=3) == "out_of_range", "tx.set levelDb 3 -> out_of_range")
        fake.start_recording()
        n = len(c.events)
        c.must("tx.tune", on=True)
        wait_for(c, is_tx("tune"), 5, "state tune", n)
        wait_ptt(fake, True, 3, "PTT on")
        time.sleep(2.0)
        c.must("tx.tune", on=False)
        ev = wait_tx_end(c, 5, "the end of the tune", n)
        wait_ptt(fake, False, 2, "PTT off")
        rec = fake.stop_recording()
        mid = rec[len(rec) // 2 - 24000:len(rec) // 2 + 24000]
        crossings = sum(1 for a, b in zip(mid, mid[1:]) if (a < 0) != (b < 0))
        peak = max(abs(v) for v in mid)
        check(ev["reason"] == "stopped" and ev["levelDb"] == -20, "tx.tune off: reason stopped; the tx event carries levelDb -20")
        check(abs(crossings / 2.0 - 1500) < 3 and abs(peak - 0.1) < 0.01, "tune: a %.0f Hz carrier at %.3f of full scale (carrier 1500, -20 dB)" % (crossings / 2.0, peak))
        c.must("settings.set", key="engine.txTuneMaxSeconds", value=2)
        n = len(c.events)
        c.must("tx.tune", on=True)
        wait_ptt(fake, True, 3, "PTT on")
        t0 = time.monotonic()
        ev = wait_tx_end(c, 8, "the tune limit", n)
        wait_ptt(fake, False, 1, "PTT off")
        check(ev["reason"] == "timeout" and at_least(1.2) < time.monotonic() - t0 < at_most(3.5), "engine.txTuneMaxSeconds 2: the carrier stops by itself, reason timeout")
        c.must("tx.set", levelDb=-6)

        # ---- the transmit frequency held while the receiver moves (txLock) ----
        def tune_tone(what):
            fake.start_recording()
            n = len(c.events)
            c.must("tx.tune", on=True)
            wait_ptt(fake, True, 3, "PTT on (%s)" % what)
            time.sleep(1.0)
            c.must("tx.tune", on=False)
            wait_tx_end(c, 5, "the end of the tune (%s)" % what, n)
            wait_ptt(fake, False, 2, "PTT off (%s)" % what)
            rec = fake.stop_recording()
            mid = rec[len(rec) // 2 - 12000:len(rec) // 2 + 12000]
            return sum(1 for a, b in zip(mid, mid[1:]) if (a < 0) != (b < 0)) / 1.0
        c.must("rx.set", carrierHz=1500)
        check(c.must("state.get")["state"]["decoders"][0]["rx"].get("txLock") is False, "the transmit frequency is not held at the start")
        check(err_of(c, "rx.set", txLock="yes") == "bad_request", "rx.set txLock \"yes\" -> bad_request")
        n = len(c.events)
        c.must("rx.set", txLock=True)
        ev = wait_for(c, lambda j: j.get("event") == "rx" and j.get("txLock") is True, 3, "the rx event with txLock", n)
        check(ev.get("txCarrierHz") == 1500 and abs(ev.get("txRfHz", 0) - (fake.vfo_hz() + 1500)) < 1,
              "txLock: the rx event holds the transmit carrier 1500 Hz and its rfHz")
        c.must("rx.set", carrierHz=1800)
        f = tune_tone("held")
        st = c.must("state.get")["state"]["decoders"][0]["rx"]
        check(abs(f - 1500) < 3 and st["carrierHz"] == 1800 and st["txLock"] is True and st["txCarrierHz"] == 1500,
              "held: the receiver moved to 1800 Hz, the tune went out at %.0f Hz (held 1500), receive is back on 1800" % f)
        c.must("rx.set", txLock=True)   # again: stays where it is held
        check(c.must("state.get")["state"]["decoders"][0]["rx"]["txCarrierHz"] == 1500, "txLock true again keeps the held 1500 Hz")
        c.must("rx.set", txLock=False)
        f = tune_tone("released")
        st = c.must("state.get")["state"]["decoders"][0]["rx"]
        check(abs(f - 1800) < 3 and st["txLock"] is False and "txCarrierHz" not in st,
              "released: the tune goes out at the receive carrier again (%.0f Hz)" % f)
        c.must("rx.set", carrierHz=1500)

        # ---- tx.lock from another client stops a transmission -----------------
        n = len(c.events)
        c.must("tx.send", text="locked out in the middle of this text " * 5)
        c.must("tx.start")
        wait_ptt(fake, True, 3, "PTT on")
        time.sleep(1.0)
        t0 = time.monotonic()
        c2.must("tx.lock")
        dt = wait_ptt(fake, False, 2, "PTT off after tx.lock")
        ev = wait_tx_end(c, 5, "the end after tx.lock", n)
        check(dt < at_most(0.5) and ev["reason"] == "locked" and ev["locked"] is True and ev["holder"] is None and ev["queued"] == 0,
              "tx.lock from another client: PTT off %.0f ms later, reason locked, queue empty, no holder" % (dt * 1000))
        check(err_of(c, "tx.start") == "tx_locked", "after that the old holder gets tx_locked")
        check(err_of(c2, "tx.unlock") is None and err_of(c, "tx.send", text="x") == "not_holder", "the other client may now unlock and becomes the holder")

        # ---- no radio ----------------------------------------------------------
        c2.must("audio.close")
        check(err_of(c2, "tx.start") == "no_radio" and err_of(c2, "tx.tune", on=True) == "no_radio" and err_of(c2, "rig.set", frequencyHz=7040000) == "no_radio",
              "with no TCI source: tx.start, tx.tune and rig.set answer no_radio")

        # ---- a restart locks again ---------------------------------------------
        open_radio(c2, fake)
        ptt_before = len(fake.ptt_log)
        cli(eng.url, "--no-watch", "--quit-engine")
        check(eng.wait_exit() == 0, "engine.quit while unlocked")
        saved = json.load(open(eng.config))
        check("lock" not in json.dumps(saved).lower() and saved["engine"]["txMaxSeconds"] == 300 and saved["engine"]["txLevelDb"] == -6,
              "the settings file holds the transmit limits and level, and nothing about the lock")
        eng.start()
        c = make_client(sd, eng.url)
        check(c.tx["locked"] is True and c.tx["holder"] is None, "after a restart transmit is locked again")
        time.sleep(1.5)   # the saved TCI source reconnects
        check(err_of(c, "tx.start") == "tx_locked" and len(fake.ptt_log) == ptt_before, "and tx.start is refused; the radio saw no PTT change")

        # ---- the command-line client -------------------------------------------
        r = subprocess.run([sys.executable, A.cli, "--url", eng.url, "--token-file", eng.token_file, "--tx", "hello"], capture_output=True, timeout=30)
        check(r.returncode != 0 and b"--unlock" in r.stderr and len(fake.ptt_log) == ptt_before, "sdcli --tx without --unlock refuses and keys nothing")
        fake.start_recording()
        out, err = cli(eng.url, "--mode", "BPSK250", "--unlock", "--tx", TX_TEXT, "--no-watch", timeout=60)
        rec = fake.stop_recording()
        wait_ptt(fake, False, 3, "PTT off after sdcli left")   # "ended" is the engine's word; the radio takes the unkey a moment later
        check("transmission ended: done" in err and len(rec) > 48000,
              "sdcli --unlock --tx sends the text and leaves with the radio unkeyed (%d samples; sdcli said: %s)" % (len(rec), err.strip().splitlines()[-1:] ))
        time.sleep(0.3)
        st = json.loads(cli(eng.url, "--state")[0])["tx"]
        check(st["locked"] is True and st["holder"] is None, "when sdcli leaves, the engine is locked again")
    finally:
        eng.stop()
        fake.stop()


def test_watchdog():
    sd = load_client_module()
    fake = start_fake()
    posix = os.name != "nt"
    long_text = "the quick brown fox jumps over the lazy dog " * 8     # more than a minute of BPSK31
    eng = Engine("watchdog")
    try:
        obs = make_client(sd, eng.url)     # an onlooker: never the holder
        open_radio(obs, fake)
        obs.must("mode.set", mode="BPSK31")

        # ---- 1. the client that holds transmit is killed in the middle of sending
        n = len(obs.events)
        p = subprocess.Popen([sys.executable, A.cli, "--url", eng.url, "--token-file", eng.token_file, "--unlock", "--tx", long_text],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        wait_ptt(fake, True, 15, "sdcli to key the radio")
        ev = wait_for(obs, is_tx("tx"), 5, "state tx", n)
        holder = ev["holder"]
        time.sleep(2.0)
        check(fake.tx_on and p.poll() is None and holder not in (None, obs.hello["clientId"]), "sdcli (client %s) is transmitting" % holder)
        p.kill()
        t0 = time.monotonic()
        dt = wait_ptt(fake, False, 5, "PTT off after the client was killed")
        p.wait(10)
        ev = wait_tx_end(obs, 5, "the tx event after the client was killed", n)
        check(dt < at_most(1.0), "the holder was killed mid-send: PTT off %.0f ms later" % (dt * 1000))
        check(fake.ptt_log[-1][2] == "command", "the engine unkeyed the radio itself (a trx off command)")
        check(ev["reason"] == "client_gone" and ev["locked"] is True and ev["holder"] is None and ev["queued"] == 0,
              "tx event: reason client_gone, locked, no holder, queue empty")
        check(err_of(obs, "tx.start") == "tx_locked", "the engine stays locked until someone unlocks it again")
        time.sleep(1.0)
        check(not fake.tx_on and fake.ptt_log[-1][1] is False, "and the radio stays unkeyed")

        # ---- 1b. the holder closes its connection in the ordinary way mid-send
        c = make_client(sd, eng.url)
        n = len(obs.events)
        c.must("tx.unlock")
        c.must("tx.send", text=long_text)
        c.must("tx.start")
        wait_ptt(fake, True, 5, "PTT on")
        time.sleep(1.0)
        c.ws.close()
        dt = wait_ptt(fake, False, 5, "PTT off after the holder left")
        ev = wait_tx_end(obs, 5, "the tx event after the holder left", n)
        check(dt < at_most(1.0) and ev["reason"] == "client_gone" and ev["locked"] is True, "the holder disconnected mid-send: PTT off %.0f ms later, locked" % (dt * 1000))

        # ---- 1c. the holder stays connected but falls silent (a machine that lost power or network)
        c = make_client(sd, eng.url)
        n = len(obs.events)
        c.must("settings.set", key="engine.txMaxSeconds", value=120)
        c.must("tx.unlock")
        c.must("tx.start", stopWhenEmpty=False)      # idles until stopped
        wait_ptt(fake, True, 5, "PTT on")
        c.pump(12.0)                                 # reading: the client answers the engine's pings
        check(fake.tx_on, "a holder that answers pings is still transmitting after 12 s")
        t0 = time.monotonic()                        # from here it reads nothing and so answers nothing
        dt = wait_ptt(fake, False, 15, "PTT off after the holder fell silent")
        ev = wait_tx_end(obs, 5, "the tx event after the holder fell silent", n)
        check(at_least(8.0) < dt < at_most(12.5) and ev["reason"] == "client_gone" and ev["locked"] is True,
              "the holder fell silent without disconnecting: PTT off after %.1f s (10 s of silence), reason client_gone, locked" % dt)
        obs.must("settings.set", key="engine.txMaxSeconds", value=300)

        # ---- 2. the radio stops asking for audio while keyed
        c = make_client(sd, eng.url)
        n = len(c.events)
        c.must("tx.unlock")
        c.must("tx.send", text=long_text)
        c.must("tx.start")
        wait_ptt(fake, True, 5, "PTT on")
        time.sleep(1.0)
        fake.chrono_enabled = False
        t0 = time.monotonic()
        ev = wait_tx_end(c, 10, "the end after the radio stopped taking audio", n)
        took = time.monotonic() - t0
        wait_ptt(fake, False, 1, "PTT off")
        fake.chrono_enabled = True
        check(ev["reason"] == "radio" and at_least(2.5) < took < at_most(6), "the radio took no audio for 3 s: unkeyed after %.1f s, reason radio" % took)

        # ---- 2b. the same while the modem idles and writes nothing (CW waiting for text)
        c.must("mode.set", mode="CW")
        n = len(c.events)
        c.must("tx.start", stopWhenEmpty=False)
        wait_ptt(fake, True, 5, "PTT on")
        time.sleep(1.0)
        fake.chrono_enabled = False
        t0 = time.monotonic()
        ev = wait_tx_end(c, 10, "the end after the radio stopped taking audio from an idle modem", n)
        took = time.monotonic() - t0
        wait_ptt(fake, False, 1, "PTT off")
        fake.chrono_enabled = True
        check(ev["reason"] == "radio" and at_least(2.5) < took < at_most(6), "the same with a modem that idles and writes nothing (CW): unkeyed after %.1f s, reason radio" % took)
        c.must("mode.set", mode="BPSK31")

        # ---- 2c. tx.stop sent right behind tx.start, before the start has begun
        keys = sum(1 for e in fake.ptt_log if e[1])
        n = len(c.events)
        c.ws.sock.sendall(frame({"cmd": "tx.start", "stopWhenEmpty": False, "id": 9001})
                          + frame({"cmd": "tx.stop", "id": 9002}))   # both commands in one write
        wait_for(c, lambda j: j.get("id") == 9001, 5, "the reply to tx.start", n)
        wait_for(c, lambda j: j.get("id") == 9002, 5, "the reply to tx.stop", n)
        end = time.monotonic() + 6
        while time.monotonic() < end and (fake.tx_on or c.tx.get("state") != "rx"):
            c.pump(0.1)
        check(not fake.tx_on and c.tx.get("state") == "rx",
              "tx.stop in the same write as tx.start (which would idle for ever): the radio is not left keyed (keyed %d time(s))"
              % (sum(1 for e in fake.ptt_log if e[1]) - keys))

        # ---- 3. the TCI connection breaks while keyed
        n = len(c.events)
        c.must("tx.send", text=long_text)
        c.must("tx.start")
        wait_ptt(fake, True, 5, "PTT on")
        time.sleep(1.0)
        keys = sum(1 for e in fake.ptt_log if e[1])
        fake.conn.shutdown(socket.SHUT_RDWR)
        ev = wait_tx_end(c, 5, "the end after the TCI link broke", n)
        check(ev["reason"] == "radio", "the TCI link broke mid-send: the transmission ends, reason radio")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 15, "the engine to reconnect", len(c.events))
        time.sleep(1.0)
        check(sum(1 for e in fake.ptt_log if e[1]) == keys and not fake.tx_on, "after reconnecting the engine does not key again")
        c.must("tx.lock")
        c.ws.close()

        # ---- 4. the engine is told to stop (SIGTERM) while keyed
        if posix:
            c = make_client(sd, eng.url)
            c.must("tx.unlock")
            c.must("tx.send", text=long_text)
            c.must("tx.start")
            wait_ptt(fake, True, 5, "PTT on")
            time.sleep(1.0)
            eng.proc.send_signal(signal.SIGTERM)
            dt = wait_ptt(fake, False, 5, "PTT off after SIGTERM")
            check(eng.wait_exit() == 0 and fake.ptt_log[-1][2] == "command",
                  "SIGTERM mid-send: the engine unkeyed the radio (trx off, %.0f ms) before it closed the connection, exit status 0" % (dt * 1000))
        else:
            log("skipped on Windows: SIGTERM mid-send (no such signal; the process is ended outright)")
            eng.stop()

        # ---- 5. the engine crashes (SIGSEGV) while keyed
        if posix:
            eng = Engine("watchdog-crash")
            c = make_client(sd, eng.url)
            open_radio(c, fake)
            c.must("mode.set", mode="BPSK31")
            c.must("tx.unlock")
            c.must("tx.send", text=long_text)
            c.must("tx.start")
            wait_ptt(fake, True, 5, "PTT on")
            time.sleep(1.0)
            os.kill(eng.proc.pid, signal.SIGSEGV)
            dt = wait_ptt(fake, False, 5, "PTT off after the crash")
            code = eng.proc.wait(10)
            check(fake.ptt_log[-1][2] == "command" and code == -signal.SIGSEGV,
                  "a crash (SIGSEGV) mid-send: the handler's trx off reached the radio (%.0f ms), then the engine died of the signal" % (dt * 1000))
        else:
            log("skipped on Windows: the crash handler test (no way to send a process SIGSEGV)")

        # ---- 6. the modem thread hangs: the TCI thread unkeys without it
        eng = Engine("watchdog-hang", env={"SIMPLEDIGI_TEST_FAULT": "hang_tx"})
        try:
            c = make_client(sd, eng.url)
            open_radio(c, fake)
            c.must("settings.set", key="engine.txMaxSeconds", value=2)
            c.must("tx.unlock")
            c.ws.send_json({"cmd": "tx.start", "stopWhenEmpty": False})   # no reply will come: the modem thread hangs
            wait_ptt(fake, True, 5, "PTT on")
            dt = wait_ptt(fake, False, 12, "the PTT watchdog")
            check(at_least(6.0) < dt < at_most(9.0) and fake.ptt_log[-1][2] == "command",
                  "modem thread hung, limit 2 s: the TCI thread's own watchdog unkeyed after %.1f s (limit + 5 s grace)" % dt)
        finally:
            eng.kill()
        eng = Engine("watchdog-hang2", env={"SIMPLEDIGI_TEST_FAULT": "hang_tx"})
        try:
            c = make_client(sd, eng.url)
            open_radio(c, fake)
            c.must("tx.unlock")
            c.ws.send_json({"cmd": "tx.start", "stopWhenEmpty": False})
            wait_ptt(fake, True, 5, "PTT on")
            time.sleep(0.5)
            c.ws.send_json({"cmd": "tx.abort"})
            dt = wait_ptt(fake, False, 3, "PTT off after tx.abort")
            check(dt < at_most(0.5) and fake.ptt_log[-1][2] == "command", "modem thread hung: tx.abort still unkeys, %.0f ms later" % (dt * 1000))
        finally:
            eng.kill()
    finally:
        if eng.proc.poll() is None:
            eng.stop()
        fake.stop()


def float_wav(path, rec, rate=48000):
    """The fake radio's recording as a 32-bit float WAV, with the silence
    before and after the transmission replaced by a second of very quiet
    noise: a receiver never delivers exact zeros (and Olivia divides by them)."""
    body = rec.tobytes()
    if sys.byteorder != "little":
        a = array.array("f", rec)
        a.byteswap()
        body = a.tobytes()
    lead = len(body) - len(body.lstrip(b"\x00"))
    body = body[lead - lead % 4:]
    body = body[:len(body.rstrip(b"\x00")) + 3 & ~3]
    rnd = random.Random(1)
    noise = array.array("f", (rnd.uniform(-1e-5, 1e-5) for _ in range(rate)))
    if sys.byteorder != "little":
        noise.byteswap()
    data = noise.tobytes() + body + noise.tobytes()
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " + struct.pack("<IHHIIHH", 16, 3, 1, rate, rate * 4, 4, 32)
                + b"data" + struct.pack("<I", len(data)))
        f.write(data)
    return len(body) // 4 / float(rate)


def test_txmodes():
    """Every mode: the transmit engine sends TX_TEXT through the fake radio,
    which asks for audio as fast as the engine supplies it; what the radio
    received is then played to a second engine, which must print the text."""
    sd = load_client_module()
    k, n_shards = [int(x) for x in A.shard.split("/")]
    fake = start_fake(pace="asap")
    tx_eng, rx_eng = Engine("txmodes%d-tx" % k), Engine("txmodes%d-rx" % k)
    work = os.path.join(A.work, "e2e-txmodes")
    os.makedirs(work, exist_ok=True)
    wav, wav8 = os.path.join(work, "shard%d.wav" % k), os.path.join(work, "shard%d-8k.wav" % k)
    failed, total_s, t_start = [], 0.0, time.time()
    try:
        a, b = make_client(sd, tx_eng.url), make_client(sd, rx_eng.url)
        modes = [m["name"] for m in a.must("mode.list")["modes"] if m["transmits"]]
        mine = modes[k - 1::n_shards]
        log("shard %d of %d: %d of %d modes" % (k, n_shards, len(mine), len(modes)))
        open_radio(a, fake)
        a.must("tx.unlock")
        a.must("rx.set", carrierHz=1500)
        keyed = 0
        for mode in mine:
            a.must("mode.set", mode=mode)
            if mode in TX_PICTURES_ONLY:
                before = len(fake.ptt_log)
                check(err_of(a, "tx.start") == "no_picture" and len(fake.ptt_log) == before,
                      "%s sends pictures only: tx.start without a picture answers no_picture and keys nothing" % mode)
                continue
            keyed += 1
            fake.start_recording()
            n = len(a.events)
            a.must("tx.send", text=TX_TEXT)
            a.must("tx.start")
            ev = wait_tx_end(a, 240, mode + " to finish transmitting", n)
            wait_ptt(fake, False, 2, "PTT off")
            rec = fake.stop_recording()
            if a.tx.get("queued"):
                a.must("tx.abort")   # a mode that did not take all the text: not into the next one
            if ev.get("reason") != "done":
                failed.append(mode)
                log("FAIL: %s: the transmission ended with reason %s" % (mode, ev.get("reason")))
                continue
            secs = float_wav(wav, rec)
            total_s += secs
            if secs < 0.2:   # the shortest (PSK125C12, 12 carriers) is under half a second
                failed.append(mode)
                log("FAIL: %s: only %.2f s of audio reached the radio" % (mode, secs))
                continue
            if mode in TX_HELL:
                r = subprocess.run([A.wav8k, wav, wav8], capture_output=True, timeout=60)
                if r.returncode != 0:
                    fail("wav8k: " + r.stderr.decode("utf-8", "replace"))
                r = subprocess.run([A.decoder, "rx", mode, "1500", wav8, "-ocr"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=240)
                got = norm(r.stdout.decode("utf-8", "replace")).upper()
                if TX_WANT not in got:
                    # HELLX5, HELLX9 and HELL80 do not read back cleanly from their
                    # own transmission (tests/baseline.json, known_poor: fldigi's
                    # receive raster is blurred). Then the engine's transmission
                    # must read as modem_decode's own does.
                    subprocess.run([A.decoder, "tx", mode, "1500", wav8, TX_TEXT], capture_output=True, timeout=240)
                    r = subprocess.run([A.decoder, "rx", mode, "1500", wav8, "-ocr"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=240)
                    native = norm(r.stdout.decode("utf-8", "replace")).upper()
                    ratio = difflib.SequenceMatcher(None, native, got, autojunk=False).ratio()
                    if len(got) > 20 and ratio >= 0.8:
                        log("ok: %-14s %5.1f s on the air; the columns read as those of modem_decode's own transmission do (similarity %.2f; the text itself is not readable either way)" % (mode, secs, ratio))
                        continue
                    log("modem_decode's own transmission reads %r (similarity %.2f)" % (native[:200], ratio))
            else:
                b.must("mode.set", mode=mode)
                b.must("rx.set", carrierHz=1500)
                n = len(b.events)
                b.must("audio.open", source="wav", path=wav, pace="fast")
                wait_for(b, lambda j: j.get("event") == "audio" and j.get("state") in ("ended", "error"), 240, mode + " to be decoded", n)
                got = norm(rx_since(b, n)).upper()
            if TX_WANT in got:
                log("ok: %-14s %5.1f s on the air, decoded%s" % (mode, secs, " (columns read back by modem_decode -ocr)" if mode in TX_HELL else ""))
            elif mode in TX_KNOWN_POOR:
                log("known poor: %-14s %5.1f s on the air, not decoded: %s" % (mode, secs, TX_KNOWN_POOR[mode]))
            else:
                failed.append(mode)
                log("FAIL: %-14s %5.1f s on the air; decoded %r" % (mode, secs, got[:200]))
        check([e[1] for e in fake.ptt_log] == [True, False] * keyed, "PTT went on and off exactly once per transmission (%d)" % keyed)
    finally:
        for name, e in (("transmit", tx_eng), ("receive", rx_eng)):
            if e.proc.poll() is not None:
                log("the %s engine had already ended, status %s" % (name, e.proc.returncode))
        tx_eng.stop()
        rx_eng.stop()
        fake.stop()
    log("%d modes, %.0f s of transmit audio, in %.0f s" % (len(mine), total_s, time.time() - t_start))
    if failed:
        fail("%d of %d modes did not come back: %s" % (len(failed), len(mine), " ".join(failed)))


# ---------------------------------------------------------------------------
# Sending pictures (S4g): tx.picture, then a transmission in MFSK, THOR, IFKP,
# FSQ and WEFAX through the fake radio; a second engine receives what the
# radio got and must show the picture.

def test_card(w, h):
    """RGB: colour bars on the top half, a grey ramp below."""
    bars = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0), (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0)]
    d = bytearray()
    for y in range(h):
        for x in range(w):
            if y < h // 2:
                d += bytes(bars[x * 8 // w])
            else:
                v = x * 255 // max(1, w - 1)
                d += bytes((v, v, v))
    return bytes(d)


def grey_of(rgb):
    return bytes((31 * rgb[i] + 61 * rgb[i + 1] + 8 * rgb[i + 2]) // 100 for i in range(0, len(rgb), 3))


def picture_fields(w, h, rgb, fmt="rgb8", **more):
    data = rgb if fmt == "rgb8" else grey_of(rgb)
    f = {"width": w, "height": h, "format": fmt, "data": base64.b64encode(data).decode()}
    f.update(more)
    return f


def receive_pictures(sd, url, mode, carrier, wav, timeout=300):
    """Plays wav to the engine at url in mode; returns (image.start events,
    image.end events, rows as parsed binary frames, the text received)."""
    c = sd.Client(url, token=tok(url), out=open(os.devnull, "w"), err=open(os.devnull, "w"))
    try:
        c.pump(0.3)
        c.must("mode.set", mode=mode)
        c.must("rx.set", carrierHz=carrier)
        c.must("stream.set", images={"enabled": True})
        c.must("audio.open", source="wav", path=wav, pace="fast")
        starts, ends, rows, text, done = [], [], [], "", False
        t_end = time.time() + timeout
        while time.time() < t_end and not done:
            m = c.ws.recv(0.5)
            if not m:
                continue
            if m[0] == "binary":
                b = sd.parse_binary(m[1])
                if b and b["type"] == 3:
                    rows.append(b)
            elif m[0] == "text":
                j = json.loads(m[1])
                ev = j.get("event")
                if ev == "image.start":
                    starts.append(j)
                elif ev == "image.end":
                    ends.append(j)
                elif ev == "rx.text" and j.get("channel") == "rx":
                    text += j["text"]
                done = ev == "audio" and j.get("state") in ("ended", "error")
        return starts, ends, rows, text
    finally:
        c.ws.close()


def mean_difference(a, b):
    n = min(len(a), len(b))
    return sum(abs(a[i] - b[i]) for i in range(n)) / float(max(1, n)) + 255.0 * abs(len(a) - len(b)) / max(1, len(b))


def same_as_modem_decode(mode, carrier, wav48, w, h, rgb, work, text="", extra=()):
    """The engine's transmission (wav48, from the fake radio) against
    modem_decode's own of the same picture: the relative difference of the
    two signals once the engine's is brought to 8 kHz and lined up (0: the
    same). For THOR, whose receiver places a picture by where the signal
    falls in its receive blocks: the same audio from modem_decode lands just
    as far sideways, so the received picture says nothing about the engine.
    Likewise FSQ, whose received picture is poor in modem_decode's own
    loopback too (fldigi's manual phase and slant controls are left out)."""
    card, md, e8 = (os.path.join(work, mode + x) for x in (".card.ppm", ".md.wav", ".8k.wav"))
    with open(card, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (w, h) + rgb)
    run_limited([A.decoder, "tx", mode, str(carrier), md, text, "-image", card] + list(extra))
    r = subprocess.run([A.wav8k, wav48, e8], capture_output=True, timeout=60)
    if r.returncode != 0:
        fail("wav8k: " + r.stderr.decode("utf-8", "replace"))

    def samples(path):
        with wave.open(path) as f:
            return array.array("h", f.readframes(f.getnframes()))
    a, b = samples(md), samples(e8)
    first = lambda x: next(i for i, v in enumerate(x) if abs(v) > 30)
    fa, fb = first(a), first(b)
    best = max(range(fb - fa - 40, fb - fa + 40), key=lambda off: sum(a[i] * b[i + off] for i in range(fa, min(fa + 6000, len(a), len(b) - off)) if 0 <= i + off))
    n = min(len(a), len(b) - best)
    ea = sum(float(a[i]) ** 2 for i in range(fa, n))
    k = sum(float(a[i]) * b[i + best] for i in range(fa, n)) / ea
    last = lambda x: len(x) - first(x[::-1])
    return sum((a[i] * k - b[i + best]) ** 2 for i in range(fa, n)) / (ea * k * k), abs((last(a) - fa) - (last(b) - fb)) / 8000.0


def test_txpicture():
    sd = load_client_module()
    fake = start_fake(pace="asap")
    tx_eng, rx_eng = Engine("txpic-tx"), Engine("txpic-rx")
    work = os.path.join(A.work, "e2e-txpicture")
    os.makedirs(work, exist_ok=True)
    try:
        a = make_client(sd, tx_eng.url)
        check("tx.picture" in a.hello["capabilities"], "hello lists tx.picture")
        check(a.must("state.get")["state"]["tx"].get("picture", "absent") is None, "the tx state says no picture is waiting (picture: null)")
        open_radio(a, fake)
        card = test_card(40, 30)
        check(err_of(a, "tx.picture", **picture_fields(40, 30, card)) == "tx_locked", "tx.picture while locked: tx_locked")
        mon = make_client(sd, tx_eng.url, monitor=True)
        check(err_of(mon, "tx.picture", **picture_fields(40, 30, card)) == "not_authorized", "tx.picture from a monitor: not_authorized")
        mon.ws.close()
        # estimate: timed, not kept, and allowed while transmit is locked
        a.must("mode.set", mode="MFSK16")
        r = a.must("tx.picture", estimate=True, **picture_fields(40, 30, card))
        check(3.6 < r.get("seconds", 0) < 40 and a.must("state.get")["state"]["tx"]["picture"] is None,
              "tx.picture estimate while locked: %.1f s for 40 x 30 colour in MFSK16, and nothing waits" % r.get("seconds", 0))
        a.must("tx.unlock")
        a.must("rx.set", carrierHz=1500)

        # ---- what is refused, and nothing waits after it ----------------------
        a.must("mode.set", mode="BPSK31")
        check(err_of(a, "tx.picture", **picture_fields(40, 30, card)) == "not_implemented", "BPSK31 sends no pictures: not_implemented")
        a.must("mode.set", mode="MFSK16")
        bad = [
            (dict(picture_fields(40, 30, card), data="not base64!"), "bad_request", "data that is not base64"),
            (dict(picture_fields(40, 30, card), data=base64.b64encode(card[:-3]).decode()), "bad_request", "data one pixel short"),
            (dict(picture_fields(40, 30, card), data=base64.b64encode(card).decode()[:-4] + "AA=="), "bad_request", "data with the wrong length after padding"),
            (picture_fields(40, 30, card, fmt="rgb16"), "bad_request", "format rgb16"),
            (dict(picture_fields(40, 30, card), width=0), "out_of_range", "width 0"),
            (dict(picture_fields(40, 30, card), width=4096), "out_of_range", "width 4096"),
            (dict(picture_fields(40, 30, card), height=2.5), "bad_request", "a height that is not whole"),
            (dict(picture_fields(40, 30, card), colour=True), "bad_request", "a field tx.picture does not have"),
        ]
        for f, want, what in bad:
            f = {k: v for k, v in f.items() if k != "format" or v is not None}
            got = err_of(a, "tx.picture", **f)
            check(got == want, "tx.picture with %s: %s (got %s)" % (what, want, got))
        check(a.must("state.get")["state"]["tx"]["picture"] is None, "after the refusals no picture waits")
        a.must("mode.set", mode="THOR16")
        check(err_of(a, "tx.picture", **picture_fields(40, 30, card)) == "out_of_range", "THOR takes only its own sizes: 40 x 30 is out_of_range")

        # ---- a picture waiting is announced, and tx.abort drops it --------------
        a.must("mode.set", mode="MFSK16")
        n = len(a.events)
        a.must("tx.picture", **picture_fields(40, 30, card))
        wait_for(a, lambda j: j.get("event") == "tx" and j.get("picture") == {"width": 40, "height": 30, "grey": False}, 5,
                 "the tx event announcing the picture waiting", n)
        n = len(a.events)
        a.must("tx.abort")
        wait_for(a, lambda j: j.get("event") == "tx" and j.get("picture") is None, 5, "the tx event after tx.abort: no picture", n)

        # ---- the picture waiting must fit the mode at tx.start ----------------
        a.must("tx.picture", **picture_fields(40, 30, card))
        a.must("mode.set", mode="THOR16")
        before = len(fake.ptt_log)
        check(err_of(a, "tx.start") == "out_of_range" and len(fake.ptt_log) == before,
              "a 40 x 30 picture waiting, then THOR16: tx.start answers out_of_range and keys nothing")
        a.must("tx.abort")

        # ---- WEFAX: no picture, no transmission -------------------------------
        a.must("mode.set", mode="WEFAX576")
        check(err_of(a, "tx.start") == "no_picture" and len(fake.ptt_log) == before, "WEFAX576 without a picture: no_picture, nothing keyed")

        # ---- send, receive, compare ---------------------------------------------
        # (mode, carrier, w, h, format, text, received size, what the picture must look like)
        thor = test_card(59, 74)
        fsqcard = test_card(160, 120)
        cases = [
            # stopWhenEmpty with no text: the picture, then the transmission ends by itself
            ("MFSK16", 1500, 40, 30, "rgb8", None, card, False),
            # text and a grey picture: the picture first, then all of the text
            ("MFSK32", 1500, 40, 30, "gray8", TX_TEXT, grey_of(card), True),
            # THOR44: of the THOR modes with pictures (CAP_IMG), the one whose received picture lands in place (tests/CMakeLists.txt, image_thor)
            ("THOR44", 1500, 59, 74, "rgb8", None, thor, False),
            ("IFKP", 1500, 160, 120, "rgb8", None, fsqcard, False),
            # FSQ: the header is the text; the picture follows its end
            ("FSQ", 1500, 160, 120, "rgb8", "allcall% S", fsqcard, False),
        ]
        keyed = 0
        # FSQ sends a picture as a directed message: a call on both sides (fsq_ref.sh)
        for c_, call in ((a, "K1ABC"), (make_client(sd, rx_eng.url), "KC2RGW")):
            c_.must("settings.set", key="modem.myCall", value=call)
            c_.must("settings.set", key="modem.fsq_directed", value=True)
        for mode, carrier, w, h, fmt, text, want, grey_rows in cases:
            src = thor if mode == "THOR44" else fsqcard if w == 160 else card
            a.must("mode.set", mode=mode)
            a.must("rx.set", carrierHz=carrier)
            fake.start_recording()
            n = len(a.events)
            est = a.must("tx.picture", **picture_fields(w, h, src, fmt=fmt)).get("seconds", -1)
            if text:
                a.must("tx.send", text=text)
            r = a.must("tx.start")
            ev = wait_tx_end(a, 600, mode + " to send its picture", n)
            keyed += 1
            wait_ptt(fake, False, 2, "PTT off")
            rec = fake.stop_recording()
            check(ev.get("reason") == "done" and ev.get("txId") == r["txId"],
                  "%s: the transmission with the picture ended by itself (reason %s)" % (mode, ev.get("reason")))
            check(ev.get("picture") is None and ev.get("queued") == 0, "%s: nothing is left waiting" % mode)
            wav = os.path.join(work, mode + ".wav")
            secs = float_wav(wav, rec)
            starts, ends, rows, got_text = receive_pictures(sd, rx_eng.url, mode, carrier, wav)
            pics = [s for s in starts if s["kind"] == "picture" and s["width"] == w and s["height"] == h]
            check(len(pics) == 1, "%s: one %d x %d picture received (%s)" % (mode, w, h, [(s["width"], s["height"]) for s in starts]))
            mine = sorted((r for r in rows if r["imageId"] == pics[0]["imageId"]), key=lambda r: r["row"])
            check(len(mine) == h, "%s: all %d rows (got %d)" % (mode, h, len(mine)))
            pix = b"".join(bytes(r["data"]) for r in mine)
            if grey_rows:
                pix = pix[::3] if pics[0]["format"] == "rgb8" else pix
            if mode.startswith("THOR") or mode == "FSQ":
                extra = ["-set", "myCall=K1ABC", "-set", "fsq_directed=1"] if mode == "FSQ" else []
                d, dt = same_as_modem_decode(mode, carrier, wav, w, h, src, work, text or "", extra)
                check(d < 0.001 and dt < 0.01, "%s: the engine sent what modem_decode sends with the same picture (relative difference %.5f, lengths %.3f s apart)" % (mode, d, dt))
            else:
                d = mean_difference(pix, want)
                check(d < 40, "%s: the picture received is the one sent (mean difference %.1f of 255)" % (mode, d))
            if text and mode != "FSQ":
                check(TX_WANT in norm(got_text).upper(), "%s: all of the text came after the picture: %r" % (mode, norm(got_text)[:120]))
            if text and mode != "FSQ":
                check(0 < est < secs, "%s: tx.picture said %.1f s for the picture, less than the %.1f s with the text" % (mode, est, secs))
            else:
                check(abs(est - secs) < max(1.5, 0.03 * secs), "%s: tx.picture said %.1f s, it took %.1f s on the air" % (mode, est, secs))
            log("ok: %-7s %5.1f s on the air, %d x %d picture received, difference %.1f" % (mode, secs, w, h, d))

        # WEFAX: grey, open ended, 1809 pixels a line; bands of ramps that turn
        # every 10 lines, so the received lines can be told apart
        fw, fh = 400, 60
        fax = bytes(((x * 255 // (fw - 1)) if (y // 10) % 2 else 255 - (x * 255 // (fw - 1))) for y in range(fh) for x in range(fw) for _ in range(3))
        a.must("mode.set", mode="WEFAX576")
        a.must("rx.set", carrierHz=1900)
        fake.start_recording()
        n = len(a.events)
        est = a.must("tx.picture", **picture_fields(fw, fh, fax)).get("seconds", -1)
        a.must("tx.start")
        ev = wait_tx_end(a, 600, "WEFAX576 to send its fax", n)
        keyed += 1
        wait_ptt(fake, False, 2, "PTT off")
        rec = fake.stop_recording()
        check(ev.get("reason") == "done", "WEFAX576: the fax ended by itself (reason %s)" % ev.get("reason"))
        wav = os.path.join(work, "WEFAX576.wav")
        secs = float_wav(wav, rec)
        starts, ends, rows, _ = receive_pictures(sd, rx_eng.url, "WEFAX576", 1900, wav)
        check(starts and all(s["kind"] == "fax" and s["width"] == 1809 for s in starts), "WEFAX576: a fax received, 1809 pixels a line")
        # fldigi's WEFAX opens a picture at each start tone or phasing it finds,
        # and here one more, empty, after the stop tone: the fax is the one with the lines
        per = {}
        for r in rows:
            per.setdefault(r["imageId"], []).append(r)
        last = max(per.values(), key=len) if per else []
        check(abs(len(last) - fh) <= 8, "WEFAX576: %d lines received of %d sent (%d pictures opened)" % (len(last), fh, len(starts)))
        # each line rising or falling, against the bands sent, from the line
        # where they fit best (the receiver's first lines are phasing)
        rising = [sum(bytes(r["data"])[1100:1300]) > sum(bytes(r["data"])[500:700]) for r in last]
        right, first = max((sum(rising[k + y] == bool((y // 10) % 2) for y in range(fh) if k + y < len(rising)), k) for k in range(0, 12))
        check(right >= 0.9 * fh, "WEFAX576: the ramps run the way they were sent in %d of %d lines (the picture from line %d)" % (right, fh, first))
        check(abs(est - secs) < max(1.5, 0.03 * secs), "WEFAX576: tx.picture said %.1f s, it took %.1f s on the air" % (est, secs))
        log("ok: WEFAX576 %5.1f s on the air, %d lines received" % (secs, len(last)))
        check([e[1] for e in fake.ptt_log] == [True, False] * keyed, "PTT went on and off exactly once per transmission (%d)" % keyed)
    finally:
        tx_eng.stop()
        rx_eng.stop()
        fake.stop()

    # ---- tx.stop reaches a fax in the middle (one tx_process() call of minutes)
    fake = start_fake()   # real time
    eng = Engine("txpic-stop")
    try:
        c = make_client(sd, eng.url)
        open_radio(c, fake)
        c.must("tx.unlock")
        c.must("settings.set", key="engine.txMaxSeconds", value=600)
        c.must("mode.set", mode="WEFAX576")
        c.must("rx.set", carrierHz=1900)
        c.must("tx.picture", **picture_fields(400, 400, test_card(400, 400)))   # 200 s of fax lines
        n = len(c.events)
        c.must("tx.start")
        wait_ptt(fake, True, 10, "PTT on")
        time.sleep(3)
        t0 = time.monotonic()
        c.must("tx.stop")
        ev = wait_for(c, is_tx("rx"), 10, "the fax to stop", n)
        took = time.monotonic() - t0
        check(ev.get("reason") == "stopped" and took < at_most(5), "tx.stop in the middle of a fax ends it in %.1f s (reason %s)" % (took, ev.get("reason")))
        wait_ptt(fake, False, 3, "PTT off")
    finally:
        eng.stop()
        fake.stop()


def test_flow():
    """Design review 5 and 6: nothing a client needs is left out without a
    word, and a slow client neither holds anything up nor is left wrong."""
    sd = load_client_module()
    rows = manifest()
    ended = lambda j: j.get("event") == "audio" and j.get("state") == "ended"

    def play(c, mode, pace="fast"):
        c.must("mode.set", mode=mode)
        c.must("rx.set", carrierHz=rows[mode]["carrier_hz"])
        n = len(c.events)
        c.must("audio.open", source="wav", path=os.path.join(A.corpus, rows[mode]["file"]), pace=pace)
        return n

    def slow_client(url):
        """A client with the spectrum on that then reads nothing."""
        w = sd.WebSocket(url, token=tok(url))
        w.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 65536)
        w.send_json({"cmd": "stream.set", "id": "s", "spectrum": {"enabled": True}})
        while True:
            m = w.recv(5)
            if m is None or m[0] == "closed":
                fail("no reply to stream.set")
            if m[0] == "text" and json.loads(m[1]).get("id") == "s":
                return w

    # ---- the queue from the modem thread overflows (5) ---------------------
    # The engine's queue holds 40 events here, and its network thread is
    # made to sleep 1.5 s while a recording is decoded at full speed.
    eng = Engine("flow1", env={"SIMPLEDIGI_TEST_LIMITS": "queue=40,stall=1500"}, keep_log=True)
    try:
        c = make_client(sd, eng.url)
        n = play(c, "BPSK31")
        c.ws.send_json({"cmd": "ping", "id": "stall"})
        wait_for(c, ended, 60, "the end of the recording", n)
        c.pump(0.5)
        ev = c.events[n:]
        at = [i for i, j in enumerate(ev) if j.get("event") == "resync"]
        check(len(at) >= 1 and all(ev[i].get("lost", 0) >= 1 and ev[i].get("reason") == "overflow" for i in at),
              "overflow: the client is told (resync, %s events left out)" % "+".join(str(ev[i].get("lost")) for i in at))
        check(all(i + 1 < len(ev) and ev[i + 1].get("event") == "state" for i in at), "overflow: a new snapshot follows each resync")
        # The snapshot is the state after the last event before it, not later
        # (second review): the text stream in it ends where the text sent so
        # far ends or beyond a hole, and the next text starts at or after it.
        for i in at:
            snap = ev[i + 1]
            nx = snap["decoders"][0]["text"]["rx"]["next"]
            before = [j for j in ev[:i] if j.get("event") == "rx.text" and j.get("channel") == "rx"]
            after = [j for j in ev[i + 2:] if j.get("event") == "rx.text" and j.get("channel") == "rx"]
            if before and nx < before[-1]["offset"] + len(before[-1]["text"]):
                fail("the snapshot after resync is behind the text already sent: next %d" % nx)
            if after and after[0]["offset"] < nx:
                fail("the snapshot after resync is ahead of the events: next %d, then text at %d" % (nx, after[0]["offset"]))
            if snap["seq"] != ev[i]["seq"]:
                fail("the snapshot after resync has seq %r, the resync event %r" % (snap["seq"], ev[i]["seq"]))
        log("ok: overflow: each snapshot is the state exactly after the events sent before it (text offsets, seq)")
        check(any(j.get("id") == "stall" and j.get("ok") for j in ev), "overflow: a reply is not among what is left out")
        texts = [j for j in ev if j.get("event") == "rx.text" and j.get("channel") == "rx"]
        nxt, holes = None, 0
        for j in texts:
            if nxt is not None:
                if j["offset"] < nxt:
                    fail("text offsets went back: %r after %d" % (j, nxt))
                holes += j["offset"] > nxt
            nxt = j["offset"] + len(j["text"])
        got = sum(len(j["text"]) for j in texts)
        want = len(reference("BPSK31", rows["BPSK31"]["carrier_hz"], os.path.join(A.corpus, rows["BPSK31"]["file"])))
        check(texts and got < want, "overflow: text was left out (%d of about %d characters arrived, %d holes in the offsets)" % (got, want, holes))
        h = c.must("rx.history")
        check(h["offset"] + len(h["text"]) == nxt, "overflow: rx.history ends where the stream is (%d), and holds no text from before a hole" % nxt)
        c.must("mode.set", mode="RTTY")
        st = c.must("state.get")["state"]
        check(st["decoders"][0]["mode"]["mode"] == "RTTY" and st["audio"]["state"] == "ended" and st["tx"]["state"] == "rx",
              "overflow: the state afterwards is right (mode, audio, tx)")
        check("overflowed" in eng.stderr_text(), "overflow: the engine says so on stderr")
        c.ws.close()
    finally:
        eng.stop()

    # ---- a client that does not read (6) ----------------------------------
    # 200 kB of spectrum may wait for it; the recording makes 2.5 MB.
    eng = Engine("flow2", env={"SIMPLEDIGI_TEST_LIMITS": "bulk=200000"})
    try:
        slow = slow_client(eng.url)
        c = make_client(sd, eng.url)
        n = play(c, "NAVTEX")
        wait_for(c, ended, 60, "the end of the recording", n)
        c.pump(0.3)
        # nothing new is made from here on: what arrives was waiting
        slow.send_json({"cmd": "ping", "id": "after"})
        order, t_end = [], time.time() + 20
        while time.time() < t_end:
            m = slow.recv(1.0)
            if m is None:
                break
            if m[0] == "closed":
                fail("the slow client was dropped (close code %s): only its spectrum should have gone" % slow.close_code)
            if m[0] == "binary":
                b = sd.parse_binary(m[1])
                if b["type"] == 1:
                    order.append(b["seq"])
            elif json.loads(m[1]).get("id") == "after":
                order.append("reply")
        check("reply" in order, "slow client: it is still connected and gets its reply")
        seqs = [x for x in order if x != "reply"]
        behind = len(order) - 1 - order.index("reply")
        check(behind > 10, "slow client: the reply overtook %d spectrum rows that were waiting (control goes first)" % behind)
        missing = (seqs[-1] - seqs[0] + 1) - len(seqs)
        check(all(b > a for a, b in zip(seqs, seqs[1:])) and missing > 50,
              "slow client: %d rows arrived, %d were left out, and the row numbers show where" % (len(seqs), missing))
        ev = c.events[n:]
        check(not any(j.get("event") == "resync" for j in ev), "slow client: the other client noticed nothing")
        slow.close()
        c.ws.close()
    finally:
        eng.stop()

    # ---- a client too slow even for the events (6) ----------------------------
    eng = Engine("flow3", env={"SIMPLEDIGI_TEST_LIMITS": "control=8000,bulk=200000"}, keep_log=True)
    try:
        slow = slow_client(eng.url)
        c = make_client(sd, eng.url)
        n = play(c, "NAVTEX")
        t_end = time.time() + 60
        while "4001" not in eng.stderr_text():
            if time.time() > t_end:
                fail("the engine never gave up on a client that reads nothing")
            c.pump(0.05)
        t_end = time.time() + 10
        while True:
            m = slow.recv(1.0)
            if m is not None and m[0] == "closed":
                break
            if time.time() > t_end:
                fail("the slow client was not closed")
        check(slow.close_code == 4001, "too slow: the client is closed with code 4001 (got %s), not left with a hole" % slow.close_code)
        wait_for(c, ended, 60, "the end of the recording", n)
        check(c.must("ping").get("ok") and not any(j.get("event") == "resync" for j in c.events[n:]),
              "too slow: the other client is not affected")
        # it connects again and starts from a snapshot
        again = make_client(sd, eng.url)
        check(any(j.get("event") == "state" for j in again.events), "too slow: it reconnects and gets the state")
        again.ws.close()
        c.ws.close()
    finally:
        eng.stop()


def test_v2():
    """Design review 7, 8, 10, 11, 12, 18, 19: the version handshake, the
    session and its numbers, time, frequencies, messages, the radio's PTT."""
    sd = load_client_module()
    rows = manifest()
    ended = lambda j: j.get("event") == "audio" and j.get("state") == "ended"
    quiet = dict(out=open(os.devnull, "w", encoding="utf-8"), err=open(os.devnull, "w", encoding="utf-8"))
    eng = Engine("v2", env={"SIMPLEDIGI_TEST_LIMITS": "stall=0"})
    try:
        # ---- 7: the version is agreed in the handshake -------------------------
        def offer(protos):
            try:
                w = sd.WebSocket(eng.url, token=tok(eng.url), subprotocols=protos)
                got = w.subprotocol
                w.close()
                return got
            except ConnectionError as e:
                return str(e)
        none, old, both = offer(()), offer(("simpledigi-v1",)), offer(("simpledigi-v9", "simpledigi-v2"))
        check("400" in none and "simpledigi-v2" in none, "a request that offers no subprotocol is refused (400), and told which one the engine speaks")
        check("400" in old, "a client that speaks only simpledigi-v1 is refused, not left to carry on")
        check(both == "simpledigi-v2", "a client that offers several gets simpledigi-v2")

        # ---- 11: session, seq, rev ----------------------------------------------
        c = make_client(sd, eng.url)
        h, st = c.hello, [j for j in c.events if j.get("event") == "state"][0]
        check(re.fullmatch(r"[0-9a-f]{32}", h["sessionId"]) is not None and st["sessionId"] == h["sessionId"] and st["seq"] == h["seq"],
              "hello and state carry the sessionId (32 hex digits) and the seq of the last event")
        # Counted from the snapshot itself, not from here: an engine that is
        # still starting sends events between the snapshot and this line
        # (make_client reads for 0.3 s), and those have their numbers too.
        n = next(i for i, j in enumerate(c.events) if j is st) + 1
        n_cmd = len(c.events)   # what follows is the answer to these three commands
        c.must("mode.set", mode="RTTY")
        c.must("rx.set", carrierHz=1200)
        c.must("mode.set", mode="BPSK31")
        c.pump(0.3)
        ev = [j for j in c.events[n:] if "event" in j]
        seqs = [j.get("seq") for j in ev]
        check(seqs == list(range(st["seq"] + 1, st["seq"] + 1 + len(seqs))) and len(seqs) >= 3,
              "every event has seq, counting up by one from the snapshot's (%d events after seq %s: %s)" % (len(seqs), st["seq"], " ".join("%s:%s" % (j.get("event"), j.get("seq")) for j in ev)))
        check(not any("seq" in j for j in c.events[n:] if "reply" in j), "replies carry no seq")
        modes = [j for j in c.events[n_cmd:] if j.get("event") == "mode"]
        rxs = [j for j in c.events[n_cmd:] if j.get("event") == "rx"]
        check([j["mode"] for j in modes][-2:] == ["RTTY", "BPSK31"] and all(j["decoder"] == 0 for j in modes + rxs) and rxs,
              "mode and rx events say which decoder (10): %d mode events for two mode.set, %d rx" % (len(modes), len(rxs)))
        revs = [j["rev"] for j in ev if "rev" in j]
        snap = c.must("state.get")["state"]
        check(revs == sorted(set(revs)) and snap["rev"] == revs[-1] and snap["seq"] == seqs[-1] and snap["rev"] > st["rev"],
              "state events carry rev; the snapshot has the latest rev and seq")
        check(snap["decoders"][0]["mode"]["mode"] == "BPSK31" and snap["decoders"][0]["rx"]["carrierHz"] == 1200, "the snapshot's decoder has the mode and carrier just set")

        # ---- 8: time. A recording played fast, spectrum and scope on -----------
        mode = "BPSK31"
        wav, carrier = os.path.join(A.corpus, rows[mode]["file"]), rows[mode]["carrier_hz"]
        c.must("rx.set", carrierHz=carrier)
        c.must("stream.set", spectrum={"enabled": True}, scope={"enabled": True})
        wall0 = time.time() * 1000
        c.must("audio.open", source="wav", path=wav, pace="fast")
        frames, scopes, texts, lines, js = [], [], [], [], []
        t_end = time.time() + 60
        while time.time() < t_end:
            m = c.ws.recv(0.5)
            if not m:
                continue
            if m[0] == "binary":
                b = sd.parse_binary(m[1])
                (frames if b["type"] == 1 else scopes).append(b)
            elif m[0] == "text":
                j = json.loads(m[1])
                js.append(j)
                if j.get("event") == "rx.text" and j["channel"] == "rx":
                    texts.append(j)
                if j.get("event") == "audio.timeline":
                    lines.append(j)
                if ended(j):
                    break
        wall = time.time() * 1000 - wall0
        # Events go before spectrum rows (class 0 before class 2), so the
        # last rows can still be on their way when "ended" is here.
        while True:
            m = c.ws.recv(0.5)
            if not m:
                break
            if m[0] == "binary":
                b = sd.parse_binary(m[1])
                (frames if b["type"] == 1 else scopes).append(b)
            elif m[0] == "text":
                js.append(json.loads(m[1]))
        row_at = {round(f["timeMs"]) for f in frames}
        # The end of a recording is seldom a whole row (512 samples): what is
        # decoded from the rest has the time of that last, short block, one
        # row's length after the last row. It has scope frames and no row.
        row_at.add(max(row_at) + round(frames[1]["timeMs"] - frames[0]["timeMs"]))
        check(len(texts) > 5 and all(t["timeMs"] in row_at for t in texts),
              "every rx.text carries exactly the time of a block of audio: the one it was decoded from (%d events): not on a row: %s)" % (len(texts), [t["timeMs"] for t in texts if t["timeMs"] not in row_at][:6]))
        span = texts[-1]["timeMs"] - texts[0]["timeMs"]
        check(span > 10000 and wall < span, "played fast (%.1f s), the text's times still span the recording (%.1f s)" % (wall / 1000, span / 1000))
        # one event's text is from one block: no event may hold text that a later block made
        per_block = {}
        for t in texts:
            per_block.setdefault(t["timeMs"], []).append(t)
        check(all(len(v) == 1 or len({x["audioHz"] for x in v}) > 1 or len({x["style"] for x in v}) > 1 for v in per_block.values()),
              "text of one block at one frequency is one event; text of different blocks is never joined")
        check(len(scopes) > 20 and all(round(s["timeMs"]) in row_at for s in scopes) and scopes[-1]["timeMs"] - scopes[0]["timeMs"] > 10000,
              "scope frames carry the audio time of their block, not the time they were sent (%d frames; not on a row: %s; rows to %s; span %s)" % (len(scopes), [round(x["timeMs"]) for x in scopes if round(x["timeMs"]) not in row_at][:5], max(row_at), scopes[-1]["timeMs"] - scopes[0]["timeMs"]))
        stat = [j for j in js if j.get("event") in ("rx.status", "rx.metric", "rx.frequency") and frames[0]["timeMs"] <= j["timeMs"] <= frames[-1]["timeMs"]]
        check(stat and all(j["timeMs"] in row_at for j in stat), "status, metric and frequency events carry a block's time too")
        # the time line
        check(lines and lines[0]["reason"] == "source" and lines[0]["sample"] == 0 and lines[0]["sampleRate"] == 8000
              and abs(lines[0]["timeMs"] - frames[0]["timeMs"]) < 0.001,
              "audio.timeline at the start of a source: sample 0 is the time of the first block")
        per = [l for l in lines if l["reason"] == "periodic"]
        check(len(per) >= 2 and all(abs(l["timeMs"] - (lines[0]["timeMs"] + l["sample"] / 8.0)) < 0.01 and l["discontinuity"] == lines[0]["discontinuity"] for l in per),
              "audio.timeline every ten seconds of audio ties a sample number to its time (%d of them)" % len(per))
        # 10: binary headers
        f = frames[len(frames) // 2]
        check(f["headerLen"] == 52 and f["decoder"] == 0 and f["stream"] == 0 and f["discontinuity"] == lines[0]["discontinuity"]
              and f["refRfHz"] == 0 and f["rfDirection"] == 0 and scopes[0]["headerLen"] == 32 and scopes[0]["decoder"] == 0
              and scopes[0]["discontinuity"] == f["discontinuity"],
              "binary headers carry decoder, stream and discontinuity; a recording has no RF reference")
        check(not any("rfHz" in t for t in texts), "no rfHz without a radio; audioHz is always there (12)")
        # 11: the snapshot after decoding
        snap = c.must("state.get")["state"]
        d0 = snap["decoders"][0]
        end = texts[-1]["offset"] + len(texts[-1]["text"])
        check(d0["text"]["rx"]["next"] == end and abs(d0["frequency"]["audioHz"] - carrier) < 5 and d0["metric"] is not None
              and any(v["text"] for v in d0["status"].values()) and snap["timeline"]["discontinuity"] == lines[0]["discontinuity"],
              "the snapshot has the text mark (%d), the tracked frequency, the metric, the status lines and the time line" % end)
        # joining late: a second client fills in from its own offset
        late = make_client(sd, eng.url, monitor=True)
        lst = [j for j in late.events if j.get("event") == "state"][0]
        have = "".join(t["text"] for t in texts)
        part = late.must("rx.history", fromOffset=lst["decoders"][0]["text"]["rx"]["next"] - 10)
        check(lst["sessionId"] == h["sessionId"] and lst["decoders"][0]["text"]["rx"]["next"] == end and part["text"] == have[-10:] and part["next"] == end,
              "a client that joins late learns where the text is from the snapshot and fetches from an offset")
        late.ws.close()
        c.must("stream.set", spectrum={"enabled": False}, scope={"enabled": False})

        # ---- 8: a 48 kHz recording: the resampler's held-back audio is allowed for
        import wave
        w = wave.open(wav)
        raw8 = array.array("h", w.readframes(w.getnframes()))
        w.close()
        wav48 = os.path.join(A.work, "e2e-v2-48k.wav")
        up = array.array("h", (v for v in raw8 for _ in range(6)))
        w = wave.open(wav48, "wb")
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(48000)
        w.writeframes(up.tobytes())
        w.close()
        n = len(c.events)
        c.must("audio.open", source="wav", path=wav48, pace="fast")
        wait_for(c, ended, 60, "the end of the 48 kHz recording", n)
        lines = [j for j in c.events[n:] if j.get("event") == "audio.timeline"]
        per = [l for l in lines if l["reason"] == "periodic"]
        worst = max(abs(l["timeMs"] - (lines[0]["timeMs"] + l["sample"] / 8.0)) for l in per)
        check(len(per) >= 2 and worst < 0.5 and lines[0]["discontinuity"] > snap["timeline"]["discontinuity"],
              "through the 48 kHz resampler the clock stays on the source's time (off by %.3f ms at most; a new source is a new discontinuity)" % worst)

        # ---- 18: messages ------------------------------------------------------------
        n = len(c.events)
        c.must("ping")
        c.ws.send_json({"cmd": "ping", "id": "test-messages"})
        slot = wait_for(c, lambda j: j.get("event") == "rx.slot", 10, "the end of the slot", n)
        ms = [j for j in c.events[n:] if j.get("event") == "rx.message"]
        a, b = ms[0], ms[1]
        check(len(ms) == 2 and b["messageId"] == a["messageId"] + 1 and a["protocol"] == "slottest" and a["kind"] == "text" and a["mode"] == "BPSK31"
              and a["decoder"] == 0 and isinstance(a["timeMs"], int) and a["text"] == "CQ SD1TEST FN42"
              and a["fields"] == {"from": "SD1TEST", "to": "CQ", "grid": "FN42"},
              "rx.message: messageId, protocol, kind, mode, text and fields")
        sl = a["slot"]
        check(sl["periodMs"] == 15000 and sl["startMs"] % 15000 == 0 and sl["id"] == sl["startMs"] // 15000 and a["audioHz"] == 1234.5
              and a["snrDb"] == -12 and a["dtS"] == 0.3 and "replaces" not in a and "rfHz" not in a,
              "rx.message: the slot (id, startMs, periodMs), audioHz, snrDb, dtS")
        check(b["replaces"] == a["messageId"] and b["fields"]["grid"] == "FN43", "a corrected message is a new one that names the one it replaces")
        check(slot["complete"] is True and slot["lastMessageId"] == b["messageId"] and slot["slot"] == sl and slot["protocol"] == "slottest"
              and slot["seq"] > b["seq"], "rx.slot says the slot is complete, after its messages")
        hist = c.must("rx.history", kind="messages")
        hist["messages"] = [m for m in hist["messages"] if m.get("protocol") != "spot"]   # calls spotted in the recording before
        check(hist["messages"] == ms and hist["last"] == b["messageId"] and c.must("rx.history", kind="messages", max=1)["messages"] == [b]
              and c.must("state.get")["state"]["decoders"][0]["messages"]["last"] == b["messageId"]
              and err_of(c, "rx.history", kind="pictures") == "bad_request",
              "messages can be fetched afterwards (rx.history kind messages), and the snapshot has the latest messageId")
        c.ws.close()

        # ---- 11: another run is another session -----------------------------------
        eng.stop()
        eng.start()
        c = make_client(sd, eng.url)
        check(c.hello["sessionId"] != h["sessionId"] and c.hello["seq"] < 20, "after a restart the sessionId is another one and seq starts again")
        c.ws.close()
    finally:
        eng.stop()

    # ---- with a radio: RF frequencies (12) and the radio's PTT (19) ---------------
    fake = start_fake()
    eng = Engine("v2radio", keep_log=True)
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1500)
        c.must("stream.set", spectrum={"enabled": True, "every": 8})
        n = len(c.events)
        open_radio(c, fake)   # the fake radio is on 14070000 Hz DIGU
        fr = wait_for(c, lambda j: j.get("event") == "rx.frequency" and j.get("rfHz") == 14070000 + j["audioHz"], 10, "rx.frequency with rfHz on USB", n)
        check(abs(fr["audioHz"] - 1500) < 20, "USB: rfHz is the dial frequency plus audioHz (%s)" % fr["rfHz"])

        def spectrum_ref(want_dir):
            t_end = time.time() + 10
            while time.time() < t_end:
                m = c.ws.recv(0.5)
                if m and m[0] == "binary":
                    b = sd.parse_binary(m[1])
                    if b["type"] == 1 and b["rfDirection"] == want_dir:
                        return b
                elif m:
                    c.handle(*m)
            fail("no spectrum row with rfDirection %d" % want_dir)
        b = spectrum_ref(1)
        check(b["refRfHz"] == 14070000, "the spectrum row says where it is on the air: refRfHz 14070000, direction +1")
        n = len(c.events)
        c.must("rig.set", frequencyHz=7040000, modulation="DIGL")
        fr = wait_for(c, lambda j: j.get("event") == "rx.frequency" and j.get("rfHz") == 7040000 - j["audioHz"], 10, "rx.frequency with rfHz on LSB", n)
        b = spectrum_ref(-1)
        check(b["refRfHz"] == 7040000, "LSB: rfHz is the dial frequency minus audioHz (%s), and the spectrum row's direction is -1" % fr["rfHz"])
        check(c.must("state.get")["state"]["decoders"][0]["frequency"]["rfHz"] == fr["rfHz"], "the snapshot's frequency has rfHz too")
        c.must("stream.set", spectrum={"enabled": False})

        # 19: one transmission, and what the tx events say of it
        c.must("tx.unlock")
        c.must("tx.send", text="de sd1test k")
        n = len(c.events)
        r = c.must("tx.start")
        wait_for(c, lambda j: j.get("event") == "tx" and j.get("state") == "rx" and j.get("ptt") == "off" and j.get("txId") == r["txId"], 40, "the end of the transmission and the radio's word", n)
        tx = [j for j in c.events[n:] if j.get("event") == "tx"]
        def in_order(seq, want):
            it = iter(seq)
            return all(any(x == w for x in it) for w in want)
        check(in_order([j["state"] for j in tx], ["starting", "tx", "stopping", "rx"]), "tx states in order: starting, tx, stopping, rx (%s)" % " ".join(dict.fromkeys(j["state"] for j in tx)))
        check(in_order([j["ptt"] for j in tx], ["off", "key_sent", "on", "unkey_sent", "off"]) and all(j["decoder"] == 0 and j["txId"] == r["txId"] for j in tx),
              "ptt in order: off, key_sent, on, unkey_sent, off; every tx event has txId and decoder")
        first_on = next(i for i, j in enumerate(tx) if j["ptt"] in ("key_sent", "on"))
        check(all(j["state"] in ("tx", "tune", "stopping", "rx") for j in tx[first_on:]) and tx[first_on]["state"] == "tx",
              "the radio is keyed in state tx, never in starting")
        done = next(j for j in tx if j["state"] == "rx")
        check(done["reason"] == "done" and done["ptt"] != "off" and tx[-1]["ptt"] == "off",
              "state rx comes first (ptt still %s): the radio's confirmation is a later event" % done["ptt"])

        # a radio that confirmed the key and then does not unkey: the engine drops the connection
        c.must("tx.send", text="de sd1test k")
        n = len(c.events)
        r = c.must("tx.start", stopWhenEmpty=False)
        wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "on", 15, "the radio's confirmation of the key", n)
        fake.stuck_on = True
        t0 = time.monotonic()
        c.must("tx.abort")
        wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "unkey_sent", 5, "unkey_sent", n)
        lost = wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "lost", 10, "ptt lost", n)
        took = wait_ptt(fake, False, 10, "the fake radio to stop when its client is gone") + (time.monotonic() - t0)
        check(lost["state"] == "rx" and at_least(1.5) < took < at_most(6) and "did not confirm the unkey" in eng.stderr_text(),
              "a radio that does not confirm the unkey: connection reset after 2 s, ptt lost (radio off after %.1f s)" % took)
        fake.stuck_on = False
        wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "off", 20, "ptt off once the radio is back and says so",
                 next(i for i, j in enumerate(c.events) if j is lost))   # from "lost" on: the transmission's first event says "off" too
        check(True, "ptt returns to off when the radio is connected again and reports that it does not transmit")
        c.must("tx.lock")
        c.ws.close()
    finally:
        eng.stop()
        fake.stop()


# ---------------------------------------------------------------------------
# Wideband IQ input (docs/INTERFACE.md section 3b). All against the fake TCI
# server, whose IQ holds signals placed by RF frequency around its DDC centre.

def tone_hz(rec, f0, rate=48000, square=False, skip=0.3):
    """The frequency of the strongest signal near f0 in a recording, to a
    small fraction of a hertz: the phase of the recording mixed down by f0,
    averaged over 10 ms blocks, turns at the difference. square: a PSK
    signal, squared first (its phase reversals are gone at twice f0)."""
    import cmath, math
    x = rec[int(skip * rate):len(rec) - int(skip * rate)]
    if square:
        x = [v * v for v in x]
        f0 *= 2
    w = -2 * math.pi * f0 / rate
    blk = rate // 100
    zs = []
    acc, rot, step = 0j, 1 + 0j, cmath.exp(1j * w)
    for k, v in enumerate(x):
        acc += v * rot
        rot *= step
        if k % blk == blk - 1:
            zs.append(acc)
            acc = 0j
            rot /= abs(rot)
    turn = sum(b * a.conjugate() for a, b in zip(zs, zs[1:]))
    f = f0 + cmath.phase(turn) / (2 * math.pi * blk / rate)
    return f / 2 if square else f


def wideband_peak(c, since, timeout=5, what="a wideband row"):
    """Offset from the window's centre of the strongest bin in the newest stream 1 row, once more than since have come."""
    end = time.time() + timeout
    while c.frame_count <= since:
        if time.time() > end:
            fail("timed out waiting for " + what)
        c.pump(0.05)
    b = c.frames[-1]
    d = b["data"]
    peak = max(range(len(d)), key=d.__getitem__)
    return b["startHz"] + peak * b["hzPerBin"], b


def at_level(bb, amp):
    """Complex baseband (from iq_from_audio) scaled so that its RMS is amp."""
    ms = sum(v * v for v in bb) / max(1, len(bb) // 2)
    k = amp / math.sqrt(ms) if ms > 0 else 1.0
    return array.array("f", (v * k for v in bb))


def make_psk_recording(sd, text):
    """BPSK31 at 1000 Hz, made by an engine transmitting into a fake radio (audio source), as 48 kHz samples."""
    fake = start_fake(pace="asap")
    eng = Engine("iq-src")
    try:
        c = make_client(sd, eng.url)
        open_radio(c, fake)
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1000, afc=False)
        c.must("tx.unlock")
        fake.start_recording()
        n = len(c.events)
        c.must("tx.send", text=text)
        c.must("tx.start")
        wait_tx_end(c, 120, "the source recording", n)
        rec = fake.stop_recording()
    finally:
        eng.stop()
        fake.stop()
    return rec


def ptt_between(cmds, names):
    """True when none of names was sent between a trx command and the next one (keyed spans)."""
    keyed = False
    for i, nm in enumerate(cmds):
        if nm == "trx":
            keyed = not keyed
        elif keyed and nm in names:
            return True
    return False


def test_iq_decoders():
    """Decoders other than 0 on an IQ source: each on a channel of its own,
    anywhere in the window (code review 2026-12-07, IQ#6)."""
    sd = load_client_module()
    centre = 14071000
    rec = make_psk_recording(sd, TX_TEXT + " " + TX_TEXT)
    bb = sd_fake_mod().iq_from_audio(rec, 1000.0)
    sig = centre - 3200.4          # outside decoder 0's channel (centre - 1500 to + 2500)
    fake = start_fake()
    fake.add_audio(bb, sig)
    eng = Engine("iq-decoders")
    try:
        c = make_client(sd, eng.url)
        n = len(c.events)
        c.must("audio.open", source="tci", kind="iq", host="127.0.0.1", port=fake.port)
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("centerRfHz") == centre and j.get("state") == "running", 15, "the IQ source", n)
        c.must("mode.set", mode="BPSK31")
        z = [x for x in c.must("decoder.list")["decoders"] if x["decoder"] == 0][0]
        dial0 = z["rfHz"] - z["audioHz"]            # decoder 0's channel's 0 Hz
        check(not (dial0 <= sig <= dial0 + 4000), "the station (%.1f) is outside decoder 0's channel (%.0f to %.0f)" % (sig, dial0, dial0 + 4000))

        check(err_of(c, "decoder.create", mode="BPSK31", rfHz=centre + 4600) == "out_of_range",
              "decoder.create: rfHz outside the window -> out_of_range")
        n = len(c.events)
        d1 = c.must("decoder.create", mode="BPSK31", rfHz=sig + 2)["decoder"]
        made = wait_for(c, lambda j: j.get("event") == "decoder.created" and j.get("decoder") == d1, 5, "decoder.created", n)
        check(abs(made.get("rfHz", 0) - (sig + 2)) < 0.01 and made.get("audioHz") == 2000,
              "a decoder made outside decoder 0's channel: rfHz as asked (%r), carrier in the middle of its own channel (%r)" % (made.get("rfHz"), made.get("audioHz")))
        c.must("rx.set", decoder=d1, afc=True, squelch=False)
        end = time.time() + 40
        while "SD1TEST" not in text_of(c, d1, n):
            if time.time() > end:
                fail("decoder %d: nothing decoded in 40 s: %r" % (d1, text_of(c, d1, n)[-200:]))
            c.pump(0.1)
        c.pump(1.0)
        f = [j for j in c.events[n:] if j.get("event") == "rx.frequency" and j.get("decoder") == d1 and "rfHz" in j][-1]
        check(abs(f["rfHz"] - sig) < 1, "decoder %d decodes a station 3.2 kHz below the centre; AFC put it at %.2f Hz, the station is at %.2f" % (d1, f["rfHz"], sig))
        check("SD1TEST" not in text_of(c, 0, n), "decoder 0, whose channel does not hold the station, does not decode it")

        # A carrierHz still means a carrier in decoder 0's channel.
        n = len(c.events)
        d2 = c.must("decoder.create", mode="BPSK31", carrierHz=1800)["decoder"]
        made = wait_for(c, lambda j: j.get("event") == "decoder.created" and j.get("decoder") == d2, 5, "decoder.created", n)
        check(abs(made.get("rfHz", 0) - (dial0 + 1800)) < 0.01, "decoder.create carrierHz 1800: on decoder 0's channel, rfHz %r" % made.get("rfHz"))

        # Decoder 0 moves; the others stay where they are on the air.
        def listed():
            return {x["decoder"]: x for x in c.must("decoder.list")["decoders"]}
        before = listed()
        c.must("rx.set", rfHz=centre + 3000)
        after = listed()
        check(abs(after[0]["rfHz"] - (centre + 3000)) < 1 and all(abs(after[k]["rfHz"] - before[k]["rfHz"]) < 1 for k in (d1, d2)),
              "decoder 0 moved to +3000 Hz; decoders %d and %d stayed on their frequencies (%r)" % (d1, d2, {k: after[k]["rfHz"] for k in (d1, d2)}))

        # rx.set rfHz moves the decoder's own channel: anywhere in the window.
        check(err_of(c, "rx.set", decoder=d2, rfHz=centre - 4600) == "out_of_range", "rx.set rfHz of decoder %d outside the window -> out_of_range" % d2)
        n = len(c.events)
        c.must("rx.set", decoder=d2, rfHz=sig - 2)
        rx = [j for j in c.events[n:] if j.get("event") == "rx" and j.get("decoder") == d2][-1]
        check(abs(rx.get("rfHz", 0) - (sig - 2)) < 0.01 and rx.get("carrierHz") == 1800,
              "rx.set rfHz moves decoder %d's channel, its carrier stays 1800 (rfHz %r)" % (d2, rx.get("rfHz")))
        c.must("rx.set", decoder=d2, afc=True, squelch=False)
        end = time.time() + 40
        while "SD1TEST" not in text_of(c, d2, n):
            if time.time() > end:
                fail("decoder %d: nothing decoded in 40 s after it moved: %r" % (d2, text_of(c, d2, n)[-200:]))
            c.pump(0.1)
        check(True, "decoder %d decodes the station after rx.set rfHz moved it there" % d2)

        # The window moves: a decoder still inside keeps its frequency, one
        # left outside goes to the nearest edge.
        n = len(c.events)
        c.must("rig.set", centerRfHz=centre + 2000)
        c.pump(1.0)
        now = listed()
        check(abs(now[d1]["rfHz"] - (centre + 2000 - 4500)) < 1,
              "the window moved up 2 kHz: decoder %d, now below it, is at its lower edge (%.1f)" % (d1, now[d1]["rfHz"]))
        check(abs(now[0]["rfHz"] - after[0]["rfHz"]) < 1, "decoder 0, still inside, kept its frequency")
        check("trx" not in fake.commands, "nothing here asked the radio to transmit")
    finally:
        eng.stop()
        fake.stop()


def test_iq():
    sd = load_client_module()
    centre = 14071000

    # ---- A. the window, its centre, the swap ----------------------------------
    fake = start_fake()
    fake.add_tone(centre + 2000, 0.001)
    fake.add_tone(centre + 12000, 0.001)   # outside the window until it is moved there
    other = start_fake()
    other.filter_max = 2700                # a radio that will not open its filter to 9 kHz
    eng = Engine("iq-a")
    try:
        c = make_client(sd, eng.url)
        check("audio.iq" in c.hello["capabilities"], "hello lists audio.iq")
        check(err_of(c, "audio.open", source="wav", kind="iq", path="x.wav") == "not_implemented"
              and err_of(c, "audio.open", source="tci", kind="nope", port=fake.port) == "bad_request",
              "audio.open: kind iq with a recording is not_implemented; an unknown kind is bad_request")
        n = len(c.events)
        c.must("audio.open", source="tci", kind="iq", host="127.0.0.1", port=fake.port)
        ev = wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "running" and j.get("centerRfHz") == centre, 15, "the IQ source running, centre known", n)
        check(ev["kind"] == "iq" and ev["spanHz"] == 9000 and ev["iqSwap"] is False and ev["sampleRate"] == 48000,
              "audio: kind iq, centre %d (the DDC centre, not the VFO), span 9000 Hz, iqSwap false, 48 kHz" % centre)
        check({"iq_samplerate", "iq_start", "audio_start"} <= set(fake.commands), "the engine asked for the IQ stream (and the audio stream, for transmit audio)")
        reach = int(0.45 * 48000 - 4500)
        check(ev.get("centerMinHz") == centre - reach and ev.get("centerMaxHz") == centre + reach,
              "audio: the centre may move %d to %d Hz, as far as the 48 kHz stream reaches clean" % (ev.get("centerMinHz", 0), ev.get("centerMaxHz", 0)))
        rig = wait_for(c, lambda j: j.get("event") == "rig" and j.get("filterHiHz") == 9000 and j.get("txFilterHiHz") == 9000, 5, "the radio's filters opened to 9 kHz", n)
        check(fake.state["rx_filter_band"] == "0,0,9000" and rig["filterLoHz"] == 0 and rig["txFilterLoHz"] == 0 and "filterWarning" not in rig,
              "the engine asked the radio for a 0 to 9000 Hz receive filter at open (engine.tciFilterHz), and the transmit filter the same; taken, no warning")
        rx = wait_for(c, lambda j: j.get("event") == "rx" and "rfHz" in j, 5, "the decoder placed in the window", n)
        check(abs(rx["rfHz"] - centre) < 0.01, "a new window starts with the decoder at its centre (rx.rfHz %.1f)" % rx["rfHz"])

        r = c.must("stream.set", wideband={"enabled": True})
        check(r["wideband"] == {"enabled": True, "loHz": -4500, "hiHz": 4500, "every": 1}, "stream.set wideband: -4500 to 4500 Hz")
        check(err_of(c, "stream.set", wideband={"loHz": -5000}) == "out_of_range" and err_of(c, "stream.set", wideband={"loHz": 100, "hiHz": 50}) == "out_of_range",
              "stream.set wideband refuses a slice outside the window, or upside down")
        c.keep_wideband = True
        c.pump(1.5)
        peak, b = wideband_peak(c, 0)
        check(b["flags"] == 0 and b["bins"] == 9000 and b["startHz"] == -4500 and b["refRfHz"] == centre and b["rfDirection"] == 1 and b["hzPerBin"] == 1,
              "stream 1 rows: 9000 bins of 1 Hz from -4500 Hz, refRfHz the centre, rfDirection +1")
        check(abs(peak - 2000) <= 1, "a carrier 2000 Hz above the centre shows at +2000 Hz (%+.0f)" % peak)
        level = b["refDb"] - (255 - b["data"][int(peak + 4500)]) * b["dbPerStep"]
        check(b["refDb"] == -40 and -63 < level < -57, "its level: magnitude 0.001 reads -60 dBFS on a scale from -40 dBFS (%.1f)" % level)
        c.must("stream.set", wideband={"loHz": 1000, "hiHz": 3000})
        k = c.frame_count
        peak, b = wideband_peak(c, k + 1)
        check(b["bins"] == 2000 and b["startHz"] == 1000 and abs(peak - 2000) <= 1, "a slice of the window: 2000 bins from +1000 Hz, the carrier still at +2000")
        c.must("stream.set", wideband={"loHz": -4500, "hiHz": 4500})

        # the window moves inside the radio's stream; nothing is sent to the radio
        vfo = fake.vfo_hz()
        check(err_of(c, "rx.set", rfHz=centre + 4600) == "out_of_range", "rx.set rfHz outside the window: out_of_range")
        n, mark = len(c.events), len(fake.commands)
        c.must("rig.set", centerRfHz=centre + 11000)
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("centerRfHz") == centre + 11000, 5, "the new centre", n)
        k = c.frame_count
        c.pump(1.5)
        peak, b = wideband_peak(c, k + 1)
        check(fake.dds == centre and fake.vfo_hz() == vfo and b["refRfHz"] == centre + 11000 and abs(peak - 1000) <= 1,
              "rig.set centerRfHz moves the window, not the radio (DDC %d, VFO %d unchanged); the carrier at +12000 now shows at +1000 Hz" % (fake.dds, vfo))
        check(not fake.commands[mark:], "moving the window sent the radio nothing (%s)" % fake.commands[mark:])
        r = c.command("rig.set", centerRfHz=centre + reach + 1)
        check(r["ok"] is False and r["error"] == "out_of_range" and str(centre + reach) in r.get("message", ""),
              "a centre beyond the stream's reach: out_of_range, naming the range (%s)" % r.get("message"))
        c.must("rig.set", centerRfHz=centre)
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("centerRfHz") == centre, 5, "the centre back", n)

        # the swap
        fake.iq_swapped = True
        k = c.frame_count
        c.pump(1.5)
        peak, _ = wideband_peak(c, k + 1)
        check(abs(peak + 2000) <= 1, "a swapped stream mirrors the window: the carrier shows at -2000 Hz (%+.0f)" % peak)
        n = len(c.events)
        c.must("audio.set", iqSwap=True)
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("iqSwap") is True, 5, "iqSwap in the audio event", n)
        k = c.frame_count
        c.pump(1.5)
        peak, _ = wideband_peak(c, k + 1)
        check(abs(peak - 2000) <= 1, "audio.set iqSwap true: the carrier is back at +2000 Hz (%+.0f)" % peak)
        c.must("settings.save")
        saved = json.load(open(eng.config))["engine"]
        who = "127.0.0.1:%d/SunSDR2PRO" % fake.port
        check(saved["iqSwapServers"] == who and saved["tciKind"] == "iq", "the swap is kept for this server: %r" % saved["iqSwapServers"])

        n = len(c.events)
        c.must("audio.open", source="tci", kind="iq", host="127.0.0.1", port=other.port)
        ev = wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "running" and j.get("detail", "").endswith(":%d" % other.port), 15, "the other server", n)
        check(c.must("state.get")["state"]["audio"]["iqSwap"] is False, "another server (another port) starts with the swap off")
        rig = wait_for(c, lambda j: j.get("event") == "rig" and "filterWarning" in j, 5, "a warning about the narrow filter", n)
        check(rig["filterHiHz"] == 2700 and "2700" in rig["filterWarning"] and "transmission" in rig["filterWarning"],
              "a radio that keeps its filter at 0 to 2700 Hz: the rig event warns that a transmission must fit inside it (IQ)")
        n = len(c.events)
        c.must("audio.open", source="tci", host="127.0.0.1", port=other.port)
        rig = wait_for(c, lambda j: j.get("event") == "rig" and "filterWarning" in j, 15, "the warning for an audio source", n)
        check("waterfall" in rig["filterWarning"], "with its audio instead, the warning says the waterfall shows only what passes the filter")
        n = len(c.events)
        c.must("audio.open", source="tci", kind="iq", host="127.0.0.1", port=fake.port)
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("iqSwap") is True, 15, "the swap applied again", n)
        log("ok: the first server opened again: its swap is applied again")
        c.must("engine.quit")
        eng.wait_exit()
        eng.start()
        c = make_client(sd, eng.url)
        c.keep_wideband = True
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("iqSwap") is True and j.get("state") == "running", 15, "the saved IQ source with its swap", 0)
        c.must("stream.set", wideband={"enabled": True})
        c.pump(1.5)
        peak, _ = wideband_peak(c, 1)
        check(abs(peak - 2000) <= 1, "after a restart the engine opens the saved IQ source with its swap: the carrier at +2000 Hz")
        n = len(c.events)
        c.must("audio.set", iqSwap=False)
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("iqSwap") is False, 5, "iqSwap off", n)
        c.must("settings.save")
        check(json.load(open(eng.config))["engine"]["iqSwapServers"] == "", "switching it off forgets the server")
        check("trx" not in fake.commands and "trx" not in other.commands, "nothing in part A asked a radio to transmit")
    finally:
        eng.stop()
        fake.stop()
        other.stop()

    # ---- B. decode a signal clicked by its RF frequency, answer on it -----------
    rec = make_psk_recording(sd, TX_TEXT + " " + TX_TEXT)
    t0 = time.time()
    bb = sd_fake_mod().iq_from_audio(rec, 1000.0)
    log("BPSK31 recording: %.1f s, made into IQ in %.1f s" % (len(rec) / 48000, time.time() - t0))
    sig = centre + 1234.4          # the station: not on a whole hertz
    fake = start_fake()
    fake.add_audio(bb, sig)
    eng = Engine("iq-b", keep_log=True)
    try:
        c = make_client(sd, eng.url)
        n = len(c.events)
        c.must("audio.open", source="tci", kind="iq", host="127.0.0.1", port=fake.port)
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("centerRfHz") == centre and j.get("state") == "running", 15, "the IQ source", n)
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", afc=True, squelch=False)

        def hear(rf, what, since=None):
            """Tune to rf, wait for SD1TEST; return the decoder's RF frequency then."""
            n = len(c.events) if since is None else since
            c.must("rx.set", rfHz=rf)
            end = time.time() + 40
            while "SD1TEST" not in rx_since(c, n):
                if time.time() > end:
                    fail("%s: nothing decoded in 40 s: %r" % (what, rx_since(c, n)[-200:]))
                c.pump(0.1)
            c.pump(1.0)
            f = [j for j in c.events[n:] if j.get("event") == "rx.frequency" and "rfHz" in j][-1]
            return f["rfHz"]

        def answer(what, tune=True, held=None):
            """Transmit (a tune, or text); return (RF it went out on, decoder RF, tx event).
            held: the transmit frequency is held there (txLock), not on the decoder's."""
            dec = [j for j in c.events if j.get("event") == "rx.frequency" and "rfHz" in j][-1]["rfHz"]
            cmds0, keys0, vfo0 = len(fake.commands), len(fake.key_vfo), fake.vfo_hz()
            n = len(c.events)
            fake.start_recording()
            if tune:
                r = c.must("tx.tune", on=True)
                wait_ptt(fake, True, 6, "PTT on (%s)" % what)
                time.sleep(1.5)
                c.must("tx.tune", on=False)
            else:
                c.must("tx.send", text="SD1TEST de SD2TEST k")
                r = c.must("tx.start")
            ev = wait_tx_end(c, 60, "the end of the transmission (%s)" % what, n)
            wait_ptt(fake, False, 3, "PTT off")
            rec = fake.stop_recording()
            began = [j for j in c.events[n:] if is_tx()(j) and j.get("state") in ("tx", "tune")][0]
            check(len(fake.key_vfo) == keys0 + 1, "%s: keyed once" % what)
            vfo = fake.key_vfo[-1][1]
            tone = tone_hz(rec, 1500, square=not tune)
            cmds = fake.commands[cmds0:]
            moved = "vfo" in cmds and cmds.index("vfo") < cmds.index("trx")
            check((moved or vfo0 == vfo) and not ptt_between(cmds, ("vfo", "dds", "modulation")),
                  "%s: %s, and no rig command while keyed" % (what, "the VFO command went to the radio before the key" if moved else "the radio was already at that VFO"))
            check(fake.dds == centre and began.get("vfoHz") == vfo and abs(began.get("rfHz", 0) - (dec if held is None else held)) < 0.01,
                  "%s: the DDC centre did not move; the tx event names the VFO (%d) and the rfHz (%.2f)" % (what, vfo, began.get("rfHz", 0)))
            return vfo + tone, dec, ev, tone

        dec = hear(sig + 3, "IQ, a click 3 Hz off the station")
        check(abs(dec - sig) < 1, "decoded from the window; AFC put the decoder at %.2f Hz, the station is at %.2f" % (dec, sig))
        c.must("tx.unlock")
        txrf, dec, ev, tone = answer("tune")
        check(abs(txrf - dec) <= 1 and abs(txrf - sig) <= 1 and abs(tone - 1500) < 1,
              "tune: out on %.2f Hz (VFO %d + tone %.2f), the decoder's %.2f, the station's %.2f: within 1 Hz" % (txrf, fake.key_vfo[-1][1], tone, dec, sig))
        txrf, dec, ev, tone = answer("text", tune=False)
        check(abs(txrf - dec) <= 1 and abs(txrf - sig) <= 1 and ev["reason"] == "done",
              "BPSK31 text: out on %.2f Hz (tone %.2f), the decoder's %.2f, the station's %.2f: within 1 Hz" % (txrf, tone, dec, sig))
        c.pump(1.0)
        after = [j for j in c.events if j.get("event") == "rx.frequency" and "rfHz" in j][-1]["rfHz"]
        check(abs(after - dec) < 2, "after the transmission the decoder is where it was (%.2f)" % after)

        # the transmit frequency held (txLock) while the decoder goes elsewhere
        n = len(c.events)
        c.must("rx.set", txLock=True)
        ev = wait_for(c, lambda j: j.get("event") == "rx" and j.get("txLock") is True, 3, "the rx event with txLock (IQ)", n)
        held = ev["txRfHz"]
        check(abs(held - after) <= 1.5 and held == round(held), "IQ txLock: held on the air at %d Hz (whole hertz), where the decoder was" % held)
        c.must("rx.set", rfHz=sig + 400)
        c.pump(1.0)
        txrf, dec, ev, tone = answer("tune, held", held=held)
        check(abs(txrf - held) <= 1 and abs(dec - (sig + 400)) < 50,
              "IQ held: the decoder moved 400 Hz up (%.2f), the tune went out on %.2f Hz, the held %d" % (dec, txrf, held))
        c.must("rx.set", txLock=False)
        dec = hear(sig + 3, "IQ, back on the station after the hold")

        # the transmitted signal is drawn in the window while keyed (modem.viewXmtSignal)
        c.keep_wideband = True
        c.must("stream.set", wideband={"enabled": True})

        def keyed_rows(what):
            n = len(c.events)
            c.must("tx.tune", on=True)
            wait_ptt(fake, True, 6, "PTT on (%s)" % what)
            c.pump(0.5)
            k = c.frame_count
            c.pump(1.5)
            rows, last = c.frame_count - k, c.frames[-1]
            c.must("tx.tune", on=False)
            wait_tx_end(c, 20, "the end of the tune (%s)" % what, n)
            wait_ptt(fake, False, 3, "PTT off")
            return rows, last

        rows, b = keyed_rows("signal shown")
        d = b["data"]
        peak = b["startHz"] + max(range(len(d)), key=d.__getitem__) * b["hzPerBin"]
        level = b["refDb"] - (255 - max(d)) * b["dbPerStep"]
        check(rows >= 15 and abs(centre + peak - dec) <= 2 and -60 < level < -30 and min(d) == 0 and b["flags"] == 1,
              "while keyed the window shows the transmitted signal, marked as such: %d rows in 1.5 s, peak at %+.0f Hz (the decoder is at %+.0f), %.1f dB, nothing elsewhere, flags %d" % (rows, peak, dec - centre, level, b["flags"]))
        c.must("settings.set", key="modem.viewXmtSignal", value=False)
        rows, _ = keyed_rows("signal not shown")
        check(rows == 0, "modem.viewXmtSignal off: no rows while keyed (%d)" % rows)
        c.must("settings.set", key="modem.viewXmtSignal", value=True)
        c.must("stream.set", wideband={"enabled": False})
        c.keep_wideband = False
        c.pump(1.0)

        # ---- C. the same station from a swapped stream -------------------------------
        fake.iq_swapped = True
        n = len(c.events)
        c.must("rx.set", rfHz=sig)
        c.pump(8.0)
        check("SD1TEST" not in rx_since(c, n), "a swapped stream, swap off: nothing at the station's frequency (it is mirrored to the other side)")
        c.must("audio.set", iqSwap=True)
        dec = hear(sig + 3, "swapped stream, iqSwap on")
        check(abs(dec - sig) < 1, "swapped stream with iqSwap on: decoded on the right side, at %.2f Hz" % dec)
        txrf, dec, ev, tone = answer("tune, swapped stream")
        check(abs(txrf - sig) <= 1, "swapped stream with iqSwap on: the answer goes out on %.2f Hz, the station's side (%.2f)" % (txrf, sig))

        # ---- D. RSID across the whole window ------------------------------------------
        # One RSID far below the decoder's channel, then one inside it (which
        # the decoder's own detector and an extra channel's both hear).
        work = os.path.join(A.work, "e2e-iq")
        os.makedirs(work, exist_ok=True)
        rwav = os.path.join(work, "rsid.wav")
        subprocess.run([A.decoder, "tx", "MFSK16", "1500", rwav, "CQ", "-rsid"], capture_output=True)
        fm = sd_fake_mod()
        rate, au = fm.read_wav_mono(rwav)
        burst = fm.iq_from_audio(fm.resample_linear(au[:3 * rate], rate, 48000), 1500.0)
        dial = [j for j in c.events if j.get("event") == "rx.frequency" and "rfHz" in j][-1]
        dial = dial["rfHz"] - dial["audioHz"]          # the decoder channel's 0 Hz
        far, near = centre - 3000.0, dial + 2600.0
        check(far < dial - 500 and abs(near - centre) < 4300, "the test's RSIDs: one outside the decoder's channel (dial %.0f), one inside" % dial)

        def rsids(rf, wide):
            c.must("settings.set", key="modem.rsidWideSearch", value=wide)
            n = len(c.events)
            fake.add_audio(burst, rf, loop=False)
            c.pump(6.0)
            return [j for j in c.events[n:] if j.get("event") == "rx.rsid"]

        c.must("settings.set", key="modem.rsid", value=True)
        got = rsids(far, False)
        check(got == [], "narrow search: an RSID elsewhere in the window is not reported")
        got = rsids(far, True)
        check(len(got) == 1 and got[0]["mode"] == "MFSK16" and abs(got[0]["rfHz"] - far) <= 6 and got[0]["audioHz"] < 0 and got[0]["switchRequested"],
              "wide search: an RSID 3 kHz below the centre, outside the decoder's channel, is reported once at its RF frequency: %r" % got)
        got = rsids(near, True)
        check(len(got) == 1 and abs(got[0]["rfHz"] - near) <= 6 and got[0]["switchRequested"],
              "wide search: an RSID inside the decoder's channel, heard by two detectors, is reported once: %r" % got)

        # A decoder started for an RSID (modem.rsid_decoders): far outside
        # decoder 0's channel, on a channel of its own, it reads the station
        # while decoder 0 stays where it is.
        ltx = os.path.join(work, "rsid-text.wav")
        subprocess.run([A.decoder, "tx", "MFSK16", "1500", ltx, "CQ CQ de SD1TEST SD1TEST pse k", "-rsid"], capture_output=True, check=True)
        rate, au = fm.read_wav_mono(ltx)
        far2 = centre - 3700.0
        before = [j for j in c.events if j.get("event") == "rx.frequency" and j.get("decoder") == 0][-1]
        n = len(c.events)
        fake.add_audio(fm.iq_from_audio(fm.resample_linear(au, rate, 48000), 1500.0), far2, loop=False)
        c.pump(len(au) / rate + 3.0)
        texts = [j for j in c.events[n:] if j.get("event") == "rx.rsidText" and abs(j["rfHz"] - far2) < 200]   # (the test's earlier RSIDs started decoders too)
        said = "".join(j["text"] for j in texts)
        check(texts and all(j["mode"] == "MFSK16" and abs(j["rfHz"] - far2) < 10 for j in texts) and len({j["station"] for j in texts}) == 1,
              "IQ: an RSID 3.7 kHz below the centre starts a decoder there: rx.rsidText MFSK16 at %r" % sorted({round(j["rfHz"]) for j in texts}))
        check("SD1TEST SD1TEST" in said, "IQ: the RSID's decoder reads the station on its own channel: %r" % said)
        after = [j for j in c.events if j.get("event") == "rx.frequency" and j.get("decoder") == 0][-1]
        check(abs(after["rfHz"] - before["rfHz"]) < 5, "IQ: decoder 0 stayed where it was (%.0f, %.0f)" % (before["rfHz"], after["rfHz"]))
        c.must("settings.set", key="modem.rsid", value=False)

        # ---- E. the signal browser across the whole window ----------------------------
        # The decoder's own scanner sees about 3 kHz of its 4 kHz channel. Two
        # more stations near the window's edges, far outside that, are listed
        # too, each once, by their frequency on the air.
        # They come in at an ordinary strong level, S9 or so: 30 dB over the
        # fake's noise in 2.5 kHz. At the recording's own level (about 100 dB
        # over the noise in a PSK31 channel) the scanners also read a station's
        # keying sidebands, up to a few hundred hertz out, and the fake's image
        # of it 2 kHz below (56 dB down), and list them as stations too. The
        # two near the edges sit where two scanner channels meet (600 and 2600
        # Hz in theirs): either may take one, and it is listed once.
        low, high = centre - 3900.0, centre + 4100.0
        st = at_level(bb, 1e-3)
        fake.clear_signals()
        fake.add_audio(st, sig)
        n = len(c.events)
        fake.add_audio(st, low)
        fake.add_audio(st, high)
        rows = {}

        def listed(j):
            if j.get("event") == "rx.channelText" and "rfHz" in j:
                rows.setdefault(j["channel"], []).append(j)
            elif j.get("event") == "rx.channelClear":
                rows.pop(j.get("channel"), None)
            return all(any(abs(r[-1]["rfHz"] - f) < 20 and len("".join(x["text"] for x in r)) >= 8 for r in rows.values()) for f in (low, sig, high))

        def diag():   # on a failure: every row's text as it came, ms from the first
            t0 = None
            for j in c.events[n:]:
                if j.get("event") in ("rx.channelText", "rx.channelClear") and j.get("channel", 0) >= 1000:
                    t0 = t0 or j.get("timeMs")
                    log("DIAG %6d %s %d %s %r" % ((j.get("timeMs") or 0) - t0, j["event"][3:], j["channel"], "%+.0f" % (j["rfHz"] - centre) if "rfHz" in j else "-", j.get("text")))
        try:
            wait_for(c, listed, 60, "three stations in the signal browser", n)
        except BaseException:
            diag()
            raise
        log("the browser's rows: %r" % [(ch, "%+.0f" % (rows[ch][-1]["rfHz"] - centre), "".join(x["text"] for x in rows[ch])[:40]) for ch in sorted(rows)])
        stations = set()
        for f in (low, sig, high):
            chans = [ch for ch, r in rows.items() if abs(r[-1]["rfHz"] - f) < 40]
            stations.update(chans)
            if len(chans) != 1:
                diag()
            check(len(chans) == 1 and chans[0] >= 1000, "browser: the station at %+.0f Hz from the centre is listed once, by a window scanner (channels %r)" % (f - centre, chans))
        check(all(ch >= 1000 for ch in rows), "browser: with an IQ source the decoder's own scanner is not reported as well (channels %r)" % sorted(rows))
        r = [x for x in rows.values() if abs(x[-1]["rfHz"] - low) < 40][0][-1]
        check(r["audioHz"] < 0, "browser: a row outside the decoder's channel has an audio frequency outside 0 to 4000 (%r) and its rfHz" % r["audioHz"])
        # its squelch is a setting, and setting it does not empty the browser:
        # the three stations' rows stay (other rows, a moment of a sideband or
        # of noise, clear of themselves at any time and are not counted)
        n = len(c.events)
        c.must("settings.set", key="modem.VIEWER_psksquelch", value=4.5)
        c.pump(2.0)
        cleared = [j.get("channel") for j in c.events[n:] if j.get("event") == "rx.channelClear"]
        check(not stations & set(cleared), "browser: moving its squelch clears no station's row (cleared %r, stations %r)" % (cleared, sorted(stations)))
        check(err_of(c, "settings.set", key="modem.VIEWER_psksquelch", value=99) is not None, "browser squelch: out of range is refused")
        c.must("settings.set", key="modem.VIEWER_psksquelch", value=-3)
        # A weak station, 12 dB under the noise in 2.5 kHz, where the decoder
        # still reads nearly all of it: with the squelch as it comes, listed
        # once, and not taken for a ghost of anything.
        weak = centre + 2500.0
        noise_25k = 2 * fake.iq_noise ** 2 * 2500.0 / fake.iq_rate
        fake.add_audio(at_level(bb, math.sqrt(noise_25k * 10 ** (-12 / 10))), weak)
        n = len(c.events)
        wrows = {}

        def weak_found(j):
            if j.get("event") == "rx.channelText" and "rfHz" in j and abs(j["rfHz"] - weak) < 40:
                wrows.setdefault(j["channel"], []).append(j["text"])
            return any(len("".join(t)) >= 8 for t in wrows.values())

        try:
            wait_for(c, weak_found, 60, "a station 12 dB under the noise in 2.5 kHz, in the signal browser", n)
        except BaseException:
            diag()
            raise
        c.pump(5.0)
        wrows = {}
        for j in c.events[n:]:
            weak_found(j)
            if j.get("event") == "rx.channelClear":
                wrows.pop(j.get("channel"), None)
        log("the weak station's rows: %r" % {ch: "".join(t)[:40] for ch, t in wrows.items()})
        check(len(wrows) == 1, "browser: a station 12 dB under the noise in 2.5 kHz is listed, once (channels %r)" % sorted(wrows))
        fake.clear_signals()
        for f in (sig, low, high):
            fake.add_audio(st, f)
        # A radio's IQ samples are small numbers: 80 dB down, noise and all, a
        # station that comes up then is found like the others.
        c.must("settings.set", key="modem.VIEWER_psksquelch", value=-3)
        fake.iq_scale = 1e-4
        c.pump(3.0)
        quiet = centre - 2000.0
        n = len(c.events)
        fake.add_audio(st, quiet)
        qrows = {}

        def found(j):
            if j.get("event") == "rx.channelText" and "rfHz" in j and abs(j["rfHz"] - quiet) < 20:
                qrows.setdefault(j["channel"], []).append(j["text"])
            return any(len("".join(t)) >= 8 for t in qrows.values())

        try:
            wait_for(c, found, 60, "a station in an IQ stream 80 dB down, in the signal browser", n)
        except BaseException:
            diag()
            raise
        # listed once: the rows it has a moment later (a neighbouring channel
        # that took it too is let go, and its row cleared)
        c.pump(5.0)
        qrows = {}
        for j in c.events[n:]:
            found(j)
            if j.get("event") == "rx.channelClear":
                qrows.pop(j.get("channel"), None)
        if len(qrows) != 1:
            diag()
        check(len(qrows) == 1, "browser: in an IQ stream 80 dB down (noise at about -120 dBFS) a new station is listed, once (channels %r)" % sorted(qrows))
        # SigID hears the whole window too, at that level: the stations far from
        # the decoder are named by their frequency on the air, each once, and
        # the one the decoder is receiving in this mode is not.
        n = len(c.events)
        c.must("settings.set", key="modem.sigid", value=True)
        hits = []

        def named(j):
            if j.get("event") == "rx.sigid":
                hits.append(j)
            return all(any(abs(h.get("rfHz", 0) - f) < 30 for h in hits) for f in (low, quiet, high))

        wait_for(c, named, 90, "SigID names the stations across the window", n)
        c.pump(5.0)
        hits = [j for j in c.events[n:] if j.get("event") == "rx.sigid"]
        for f in (low, quiet, high):
            h = [x for x in hits if abs(x.get("rfHz", 0) - f) < 30]
            check(len(h) == 1 and h[0]["mode"].startswith("PSK") or len(h) == 1 and "PSK" in h[0]["label"], "SigID: the station at %+.0f Hz from the centre is named once, by its frequency on the air: %r" % (f - centre, [(x["label"], x["audioHz"]) for x in h]))
        check(any(not 0 <= x["audioHz"] <= 4000 for x in hits), "SigID: a hit outside the decoder's channel has an audio frequency outside 0 to 4000 and its rfHz")
        check(not [x for x in hits if abs(x.get("rfHz", 0) - sig) < 30], "SigID: the signal the decoder is receiving in its own mode is not named")
        c.must("settings.set", key="modem.sigid", value=False)
        fake.iq_scale = 1.0
        c.must("settings.set", key="modem.VIEWER_psksquelch", value=-3.0)
        # a window that moves: the rows go, and come back at the same frequencies on the air
        n = len(c.events)
        c.must("rig.set", centerRfHz=centre + 300)
        rows.clear()
        wait_for(c, lambda j: j.get("event") == "rx.channelClear" and j.get("channel", 0) >= 1000, 10, "rows cleared when the window moves", n)
        wait_for(c, lambda j: listed(j) and False or any(abs(r[-1]["rfHz"] - low) < 20 for r in rows.values()), 60, "the low station listed again after the window moved", n)
        c.must("rig.set", centerRfHz=centre)

        # RTTY's scanner and JTTY's search look at a stretch of the decoder's
        # channel in the same way: they cover the window too.
        def window_rows(mode, lo_rf, hi_rf, tol, what, secs):
            n = len(c.events)
            c.must("mode.set", mode=mode)
            got = {}

            def seen(j):
                if j.get("event") == "rx.channelText" and "rfHz" in j and j["channel"] >= 1000:
                    got[j["channel"]] = got.get(j["channel"], "") + j["text"]
                    got[("rf", j["channel"])] = j["rfHz"]
                texts = [(got[("rf", k)], v) for k, v in got.items() if not isinstance(k, tuple) and len(v.strip()) >= 6]
                return any(abs(rf - lo_rf) < tol for rf, _ in texts) and any(abs(rf - hi_rf) < tol for rf, _ in texts)

            try:
                wait_for(c, seen, secs, what, n)
            except BaseException:
                log("the browser's rows: %r" % sorted((k, "%+.0f" % (got[("rf", k)] - centre), v[:60]) for k, v in got.items() if not isinstance(k, tuple)))
                raise
            log("ok: %s" % what)

        fake.clear_signals()
        twav = os.path.join(work, "rtty.wav")
        subprocess.run([A.decoder, "tx", "RTTY", "1500", twav, "RYRYRY THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG RYRYRY " * 3], capture_output=True)
        rate, au = fm.read_wav_mono(twav)
        tty = fm.iq_from_audio(fm.resample_linear(au, rate, 48000), 1500.0)
        fake.add_audio(tty, centre - 3800.0)
        fake.add_audio(tty, centre + 3800.0)
        # At the browser's own squelch, as it comes (until December 2026 the
        # test lowered it: RTTY's scanner held each tone against 66 times the
        # power between the two, and a clean signal was only just over).
        window_rows("RTTY", centre - 3800.0, centre + 3800.0, 60, "RTTY: stations 3.8 kHz below and above the centre are in the signal browser", 90)

        # CW's scanner finds its signals itself, between the two cutoffs.
        fake.clear_signals()
        cwav = os.path.join(work, "cw.wav")
        subprocess.run([A.decoder, "tx", "CW", "1500", cwav, "CQ CQ CQ DE K1ABC K1ABC K1ABC PSE K   " * 3, "-set", "CWspeed=25"], capture_output=True)
        rate, au = fm.read_wav_mono(cwav)
        morse = fm.iq_from_audio(fm.resample_linear(au, rate, 48000), 1500.0)
        fake.add_audio(morse, centre - 3800.0)
        fake.add_audio(morse, centre + 3800.0)
        window_rows("CW", centre - 3800.0, centre + 3800.0, 60, "CW: stations 3.8 kHz below and above the centre are in the signal browser", 90)

        fake.clear_signals()
        jwav = os.path.join(os.path.expanduser(os.environ.get("SIGID_CORPUS") or "~/src/sigid-corpus"), "jtty", "wav", "wsjtx-sample_261105_101915_567.wav")
        if not os.path.exists(jwav):
            log("SKIPPED: no %s" % jwav)
        else:
            rate, au = fm.read_wav_mono(jwav)
            jt = fm.iq_from_audio(fm.resample_linear(au, rate, 48000), 1500.0)
            # the recording's signals lie between 200 and 2800 Hz: put at both ends of the window
            fake.add_audio(jt, centre - 3000.0)
            fake.add_audio(jt, centre + 3000.0)
            n = len(c.events)
            c.must("mode.set", mode="JTTY")
            sides = set()

            def both(j):
                if j.get("event") == "rx.channelText" and "rfHz" in j and j["channel"] >= 1000 and j["text"].strip():
                    if j["rfHz"] < centre - 1700: sides.add("low")
                    if j["rfHz"] > centre + 3100: sides.add("high")
                return len(sides) == 2

            wait_for(c, both, 120, "JTTY: signals at both ends of the window in the signal browser", n)
            log("ok: JTTY: signals at both ends of the window are in the signal browser")
        c.must("mode.set", mode="BPSK31")
    finally:
        eng.stop()
        fake.stop()


class FakeRigctld:
    """hamlib's rigctld as far as the engine uses it (f, m, F, M, T, t), on
    127.0.0.1. Keeps every command with its time; kill() drops the link and
    stops listening, as rigctld does when it dies. Commands in mute are
    neither carried out nor answered, as a rigctld that hangs on them.
    accepted counts the connections; conn_cmds keeps (connection, command)."""

    def __init__(self):
        self.lsock = socket.socket()
        self.lsock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.lsock.bind(("127.0.0.1", 0))
        self.lsock.listen(4)
        self.port = self.lsock.getsockname()[1]
        self.freq, self.mode, self.ptt = 14070000, "PKTUSB", False
        self.cmds = []          # (time, command)
        self.conns = []
        self.dead = False
        self.lock = threading.Lock()
        self.mute = set()
        self.accepted = 0
        self.conn_cmds = []
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while not self.dead:
            try:
                s, _ = self.lsock.accept()
            except OSError:
                return
            self.conns.append(s)
            self.accepted += 1
            threading.Thread(target=self.serve, args=(s, self.accepted), daemon=True).start()

    def serve(self, s, number=0):
        buf = b""
        while not self.dead:
            try:
                d = s.recv(4096)
            except OSError:
                return
            if not d:
                return
            buf += d
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                cmd = line.decode().strip()
                with self.lock:
                    self.cmds.append((time.monotonic(), cmd))
                    self.conn_cmds.append((number, cmd))
                    if cmd in self.mute:
                        continue
                    w = cmd.split()
                    if cmd == "f":
                        out = "%d\n" % self.freq
                    elif cmd == "m":
                        out = "%s\n3000\n" % self.mode
                    elif cmd == "t":
                        out = "%d\n" % self.ptt
                    elif w and w[0] == "F" and len(w) == 2:
                        self.freq, out = int(w[1]), "RPRT 0\n"
                    elif w and w[0] == "M" and len(w) >= 2:
                        self.mode, out = w[1], "RPRT 0\n"
                    elif w and w[0] == "T" and len(w) == 2:
                        self.ptt, out = w[1] == "1", "RPRT 0\n"
                    else:
                        out = "RPRT -1\n"
                try:
                    s.sendall(out.encode())
                except OSError:
                    return

    def since(self, t0=0):
        with self.lock:
            return [c for t, c in self.cmds if t >= t0]

    def kill(self):
        self.dead = True
        for s in [self.lsock] + self.conns:
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
            s.close()


def read_float_wav(path):
    """A mono WAV as a list of floats (32-bit float or 16-bit) and its rate."""
    with open(path, "rb") as f:
        data = f.read()
    pos, fmt, rate, bits = 12, 1, 48000, 16
    while pos + 8 <= len(data):
        cid, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b"fmt ":
            fmt, _, rate = struct.unpack("<HHI", body[:8])
            bits = struct.unpack("<H", body[14:16])[0]
        elif cid == b"data":
            if size == 0 or pos + 8 + size > len(data):   # still being written
                body = data[pos + 8:]
            if fmt == 3 or (fmt == 0xFFFE and bits == 32):
                a = array.array("f")
                a.frombytes(body[:len(body) // 4 * 4])
            else:
                a = array.array("h")
                a.frombytes(body[:len(body) // 2 * 2])
                a = array.array("f", (v / 32768.0 for v in a))
            if sys.byteorder != "little":
                a.byteswap()
            return list(a), rate
        pos += 8 + size + (size & 1)
    fail("no audio in " + path)


def to_8k(src, dst):
    r = subprocess.run([A.wav8k, src, dst], stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=60)
    if r.returncode != 0:
        fail("wav8k failed: " + r.stderr.decode("utf-8", "replace"))


def wait_ptt_off_after(c, ev, timeout=5):
    """PTT off in a tx event after the event ev (the end of a transmission)."""
    at = next(i for i in range(len(c.events) - 1, -1, -1) if c.events[i] is ev)
    if ev.get("ptt") == "off":
        return ev
    return wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "off", timeout, "PTT off after the end", at + 1)


def test_soundcard():
    """S2e (docs/ENGINE-PLAN.md section 2b): a sound card as the audio source,
    through the engine's test device (SIMPLEDIGI_TEST_SOUNDCARD; no real
    sound card is opened, nothing is keyed but a fake rigctld). audio.devices;
    a device that is not there; VOX: a transmission recorded by the device
    decodes; the recording played back as the input decodes; txPpm moves the
    tone as fldigi's TX correction does; rigctld: PTT on and off around the
    audio, no rig polling while keyed, rig.set, the dial in the rig event;
    rigctld dying while keyed ends the transmission; tx.lock unkeys; a card
    that stops taking audio is noticed (stall); the engine stopped while
    keyed sends T 0."""
    sd = load_client_module()
    work = os.path.join(A.work, "e2e-soundcard")
    os.makedirs(work, exist_ok=True)
    text = "CQ CQ de SD2E sound card test k"
    rec1 = os.path.join(work, "vox.wav")
    for f in (rec1,):
        if os.path.exists(f):
            os.remove(f)

    # ---- 1. VOX: devices, a missing device, a transmission into the card
    eng = Engine("soundcard-vox", env={"SIMPLEDIGI_TEST_SOUNDCARD": "out=" + rec1})
    try:
        c = make_client(sd, eng.url)
        check("audio.soundcard" in c.hello.get("capabilities", []), "the capability audio.soundcard is announced")
        devs = c.must("audio.devices")["devices"]
        check(any(d["name"] == "test" and d["input"] and d["output"] for d in devs), "audio.devices lists the test device")
        check(err_of(c, "audio.open", source="soundcard", input="no such card here", output="test") == "not_found", "a sound input that is not there: not_found")
        check(err_of(c, "audio.open", source="soundcard", kind="iq") == "not_implemented", "kind iq with a sound card: not_implemented")
        # fldigi's sound card settings come over (S2d's import, S2e's rows)
        xd = os.path.join(work, "fldigi")
        os.makedirs(xd, exist_ok=True)
        with open(os.path.join(xd, "fldigi_def.xml"), "w") as f:
            f.write("<FLDIGI_DEFS>\n<PORTINDEVICE>USB Audio CODEC</PORTINDEVICE>\n<PORTOUTDEVICE>USB Audio CODEC</PORTOUTDEVICE>\n"
                    "<RXCORR>-12</RXCORR>\n<TXCORR>0</TXCORR>\n<TTYPTT>1</TTYPTT>\n<RTSPTT>0</RTSPTT>\n<DTRPTT>1</DTRPTT>\n"
                    "<PTTDEV>/dev/cu.usbserial-1420</PTTDEV>\n</FLDIGI_DEFS>\n")
        r = c.must("settings.import", path=os.path.join(xd, "fldigi_def.xml"))
        ch = {x["key"]: x["to"] for x in r["changes"]}
        check(ch == {"engine.soundInput": "USB Audio CODEC", "engine.soundOutput": "USB Audio CODEC", "engine.rxPpm": -12,
                     "engine.pttPort": "/dev/cu.usbserial-1420", "engine.pttMethod": "dtr"},
              "fldigi's devices, RX correction and DTR PTT on its port come over (TXCORR 0 is fldigi's default): %s" % ch)
        c.must("audio.open", source="soundcard", input="test", output="test")
        st = c.must("state.get")["state"]
        check(st["audio"]["source"] == "soundcard" and st["audio"]["state"] == "running", "the state says a sound card is running: %r" % st["audio"])
        check(c.must("settings.get", key="engine.audioSource")["value"] == "soundcard", "the sound card is remembered as the start-up source")
        # Its own receive gain and transmit level (engine.soundGainDb, engine.soundTxLevelDb)
        c.pump(0.3)
        st = c.must("state.get")["state"]
        check(st["tx"]["levelDb"] == -30 and st["audio"]["gainDb"] == 0, "a sound card transmits at its own level, -30 dB, and receives at its own gain: %r %r" % (st["tx"]["levelDb"], st["audio"]["gainDb"]))
        c.must("tx.unlock")   # tx.set needs the lock open
        c.must("tx.set", levelDb=-33)
        c.must("audio.set", gainDb=-4)
        check(c.must("settings.get", key="engine.soundTxLevelDb")["value"] == -33 and c.must("settings.get", key="engine.txLevelDb")["value"] == -6,
              "tx.set with a sound card open changes engine.soundTxLevelDb, not txLevelDb")
        check(c.must("settings.get", key="engine.soundGainDb")["value"] == -4 and c.must("settings.get", key="engine.gainDb")["value"] == 0,
              "audio.set gainDb with a sound card open changes engine.soundGainDb, not gainDb")
        c.must("settings.set", key="engine.txLevelDb", value=-9)
        check(c.must("state.get")["state"]["tx"]["levelDb"] == -33, "the TCI level set meanwhile is kept, not put in force")
        c.must("audio.close")
        c.pump(0.3)
        check(err_of(c, "rig.qsy") == "bad_request", "rig.qsy with no sound card open: bad_request")
        st = c.must("state.get")["state"]
        check(st["tx"]["levelDb"] == -9 and st["audio"]["gainDb"] == 0, "with the sound card closed, txLevelDb and gainDb are in force again: %r %r" % (st["tx"]["levelDb"], st["audio"]["gainDb"]))
        c.must("audio.open", source="soundcard", input="test", output="test")
        c.pump(0.3)
        st = c.must("state.get")["state"]
        check(st["tx"]["levelDb"] == -33 and st["audio"]["gainDb"] == -4, "reopened, the sound card's own level and gain are back: %r %r" % (st["tx"]["levelDb"], st["audio"]["gainDb"]))
        c.must("tx.set", levelDb=-30)
        c.must("audio.set", gainDb=0)
        check(err_of(c, "rig.set", frequencyHz=14070000) == "no_radio", "rig.set without rigctld: no_radio")
        check(err_of(c, "rig.qsy") == "no_radio", "rig.qsy without rigctld: no_radio")
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1500)
        c.must("tx.unlock")
        n = len(c.events)
        c.must("tx.send", text=text)
        c.must("tx.start")
        ev = wait_tx_end(c, 60, "the VOX transmission to end", n)
        check(ev.get("reason") == "done", "the VOX transmission ended by itself: %r" % ev.get("reason"))
        wait_ptt_off_after(c, ev)
        c.must("audio.close")
        w8 = os.path.join(work, "vox8k.wav")
        to_8k(rec1, w8)
        got = reference("BPSK31", 1500, w8)
        check(norm(text) in got, "the card's recording decodes to the text sent: %r" % got)
    finally:
        eng.stop()

    # ---- 2. the recording as the card's input: receive
    eng = Engine("soundcard-rx", env={"SIMPLEDIGI_TEST_SOUNDCARD": "in=" + rec1})
    try:
        c = make_client(sd, eng.url)
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1500)
        n = len(c.events)
        c.must("audio.open", source="soundcard", input="test", output="test")
        end = time.time() + 30
        while time.time() < end and norm(text) not in norm(rx_since(c, n)):
            c.pump(0.2)
        check(norm(text) in norm(rx_since(c, n)), "the card's input decodes: %r" % rx_since(c, n))
    finally:
        eng.stop()

    # ---- 3. txPpm: the card plays at its rate * (1 + ppm/1e6), as fldigi's TX correction
    rec2 = os.path.join(work, "ppm.wav")
    if os.path.exists(rec2):
        os.remove(rec2)
    eng = Engine("soundcard-ppm", env={"SIMPLEDIGI_TEST_SOUNDCARD": "out=" + rec2})
    try:
        c = make_client(sd, eng.url)
        c.must("settings.set", key="engine.txPpm", value=10000)
        c.must("audio.open", source="soundcard", input="test", output="test")
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1500)
        c.must("tx.unlock")
        n = len(c.events)
        c.must("tx.tune", on=True)
        wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "on", 5, "PTT on for the tune", n)
        c.pump(3.0)
        c.must("tx.tune", on=False)
        wait_tx_end(c, 10, "the tune to end", n)
        c.must("audio.close")
        rec, rate = read_float_wav(rec2)
        f = tone_hz(rec[:rate * 2], 1500 / 1.01, rate)
        check(abs(f - 1500 / 1.01) < 1.0, "txPpm 10000: the 1500 Hz tune carrier plays at %.2f Hz (1500 / 1.01 = %.2f)" % (f, 1500 / 1.01))
    finally:
        eng.stop()

    # ---- 4. rigctld: PTT, no polling while keyed, rig.set, the dial
    rig = FakeRigctld()
    eng = Engine("soundcard-rig", env={"SIMPLEDIGI_TEST_SOUNDCARD": ""}, keep_log=True)
    try:
        c = make_client(sd, eng.url)
        for k, v in (("engine.pttMethod", "rigctld"), ("engine.rigControl", "rigctld"),
                     ("engine.rigctldHost", "127.0.0.1"), ("engine.rigctldPort", rig.port), ("engine.pttDelayMs", 100)):
            c.must("settings.set", key=k, value=v)
        n = len(c.events)
        c.must("audio.open", source="soundcard", input="test", output="test")
        ev = wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected") and j.get("frequencyHz") == 14070000, 5, "the rig event with rigctld's VFO", n)
        check(ev.get("protocol") == "rigctld" and ev.get("sideband") == "usb", "the rig event names rigctld and the sideband: %r" % ev)
        c.must("rig.set", frequencyHz=7070000, modulation="digu")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 7070000, 5, "the rig event after rig.set", n)
        check("F 7070000" in rig.since() and "M PKTUSB 0" in rig.since(), "rig.set became F and M for rigctld (digu as PKTUSB): %r" % rig.since()[-6:])
        c.must("mode.set", mode="BPSK31")
        # ---- 4b. SweetSpot setting and rig.qsy (USB, LSB, no-op, undo, txLock)
        ss_list = c.must("settings.list", prefix="modem.SweetSpot")["settings"]
        check(len(ss_list) == 1 and ss_list[0].get("group") == "general" and ss_list[0].get("default") == 1500
              and ss_list[0].get("min") == 200 and ss_list[0].get("max") == 3500 and ss_list[0].get("unit") == "Hz",
              "settings.list exposes modem.SweetSpot on All modes (general): %r" % ss_list)
        # USB forward QSY + no-op + undo
        n_q = len(c.events)
        c.must("rig.set", frequencyHz=14070000, modulation="digu")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 14070000 and j.get("sideband") == "usb", 5, "rig at 14070000 USB", n_q)
        c.must("rx.set", carrierHz=2500)
        n_q = len(c.events)
        t_q = time.monotonic()
        r = c.must("rig.qsy")
        check(r.get("moved") is True and r.get("frequencyHz") == 14071000 and r.get("carrierHz") == 1500 and r.get("canUndo") is True,
              "USB rig.qsy 2500 -> 1500 shifts dial +1000: %r" % r)
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 14071000, 5, "rig event at 14071000", n_q)
        check("F 14071000" in rig.since(t_q), "USB rig.qsy sent F 14071000 to rigctld")
        check(c.must("state.get")["state"]["decoders"][0]["rx"]["carrierHz"] == 1500, "USB rig.qsy moved carrier to 1500")
        r = c.must("rig.qsy")
        check(r.get("moved") is False and r.get("canUndo") is True, "rig.qsy when already at sweet spot is a no-op and preserves undo: %r" % r)
        r = c.must("rig.qsy", undo=True)
        check(r.get("moved") is True and r.get("frequencyHz") == 14070000 and r.get("carrierHz") == 2500 and r.get("canUndo") is False,
              "USB rig.qsy undo restores 14070000 / 2500: %r" % r)
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 14070000, 5, "rig event back at 14070000", n_q)
        check(err_of(c, "rig.qsy", undo=True) == "failed", "second rig.qsy undo fails")
        # LSB forward QSY + undo
        n_q = len(c.events)
        c.must("rig.set", frequencyHz=7070000, modulation="digl")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 7070000 and j.get("sideband") == "lsb", 5, "rig at 7070000 LSB", n_q)
        c.must("rx.set", carrierHz=2500)
        r = c.must("rig.qsy")
        check(r.get("moved") is True and r.get("frequencyHz") == 7069000 and r.get("carrierHz") == 1500 and r.get("canUndo") is True,
              "LSB rig.qsy 2500 -> 1500 shifts dial -1000: %r" % r)
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 7069000, 5, "rig event at 7069000", n_q)
        r = c.must("rig.qsy", undo=True)
        check(r.get("moved") is True and r.get("frequencyHz") == 7070000 and r.get("carrierHz") == 2500,
              "LSB rig.qsy undo restores 7070000 / 2500: %r" % r)
        # HOLD TX (txLock) preservation and out-of-passband refusal
        n_q = len(c.events)
        c.must("rig.set", frequencyHz=14070000, modulation="digu")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 14070000 and j.get("sideband") == "usb", 5, "rig at 14070000 USB for txLock", n_q)
        c.must("rx.set", carrierHz=2200)
        c.must("rx.set", txLock=True)
        c.must("rx.set", carrierHz=2500)
        r = c.must("rig.qsy")
        check(r.get("moved") is True and r.get("frequencyHz") == 14071000 and r.get("carrierHz") == 1500 and r.get("txCarrierHz") == 1200,
              "rig.qsy preserves held TX RF (2200 -> 1200): %r" % r)
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 14071000, 5, "rig event at 14071000 (txLock)", n_q)
        r = c.must("rig.qsy", undo=True)
        check(r.get("moved") is True and r.get("frequencyHz") == 14070000 and r.get("carrierHz") == 2500 and r.get("txCarrierHz") == 2200,
              "rig.qsy undo restores held TX (1200 -> 2200): %r" % r)
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 14070000, 5, "rig event back at 14070000 (txLock)", n_q)
        c.must("rx.set", txLock=False)
        c.must("rx.set", carrierHz=500)
        c.must("rx.set", txLock=True)
        c.must("rx.set", carrierHz=2500)
        check(err_of(c, "rig.qsy") == "out_of_range", "rig.qsy refused when held TX would move outside passband")
        st_rx = c.must("state.get")["state"]["decoders"][0]["rx"]
        check(st_rx["carrierHz"] == 2500 and st_rx["txCarrierHz"] == 500, "refused rig.qsy left RX and held TX unchanged: %r" % st_rx)
        c.must("rx.set", txLock=False)
        c.must("rig.set", frequencyHz=7070000, modulation="digu")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("frequencyHz") == 7070000, 5, "rig back at 7070000", n_q)
        c.must("rx.set", carrierHz=1500)
        c.must("tx.unlock")
        n = len(c.events)
        t0 = time.monotonic()
        c.must("tx.send", text="SD2E rigctld")
        c.must("tx.start")
        ev = wait_tx_end(c, 60, "the rigctld transmission to end", n)
        check(ev.get("reason") == "done", "the rigctld transmission ended by itself: %r" % ev.get("reason"))
        wait_ptt_off_after(c, ev)
        cmds = rig.since(t0)
        check("T 1" in cmds and "T 0" in cmds and cmds.index("T 1") < cmds.index("T 0"), "T 1, then T 0: %r" % cmds)
        between = cmds[cmds.index("T 1") + 1:cmds.index("T 0")]
        check(not between, "nothing but PTT is sent to rigctld while keyed: %r" % between)
        check(not rig.ptt, "the fake radio is unkeyed")

        # ---- 5. tx.lock while keyed: T 0 at once
        long_text = "the quick brown fox jumps over the lazy dog " * 6
        n = len(c.events)
        c.must("tx.send", text=long_text)
        c.must("tx.start")
        wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "on", 10, "PTT on", n)
        check(err_of(c, "rig.qsy") == "busy", "rig.qsy refused while transmitting: busy")
        c.pump(1.0)
        t1 = time.monotonic()
        c.must("tx.lock")
        end = time.monotonic() + 3
        while time.monotonic() < end and rig.ptt:
            c.pump(0.02)
        check(not rig.ptt and time.monotonic() - t1 < at_most(1.0), "tx.lock: rigctld got T 0 within %.2f s" % (time.monotonic() - t1))
        c.must("tx.unlock")

        # ---- 6. rigctld dies while keyed: the transmission ends with reason radio
        n = len(c.events)
        c.must("tx.send", text=long_text)
        c.must("tx.start")
        wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "on", 10, "PTT on", n)
        c.pump(1.0)
        rig.kill()
        ev = wait_tx_end(c, 5, "the transmission to end after rigctld died", n)
        check(ev.get("reason") == "radio", "rigctld closing the link while keyed ends the transmission, reason radio: %r" % ev.get("reason"))
        wait_for(c, lambda j: j.get("event") == "rig" and not j.get("connected") and j.get("rigWarning"), 5, "a rig event saying rigctld is gone", n)
        n = len(c.events)
        c.must("tx.send", text="should not go")
        check(err_of(c, "tx.start") is not None, "no transmission starts while rigctld is gone (PTT cannot be keyed)")
        check(c.must("state.get")["state"]["tx"]["ptt"] == "lost", "PTT is lost after rigctld died: the radio may still be keyed")
    finally:
        eng.stop()
        rig.kill()

    # ---- 7. a card that stops taking audio (stall): the transmission ends, reason radio
    eng = Engine("soundcard-stall", env={"SIMPLEDIGI_TEST_SOUNDCARD": "stall=1000"}, keep_log=True)
    try:
        c = make_client(sd, eng.url)
        c.must("audio.open", source="soundcard", input="test", output="test")
        c.must("mode.set", mode="BPSK31")
        c.must("tx.unlock")
        n = len(c.events)
        c.must("tx.send", text="the quick brown fox jumps over the lazy dog " * 4)
        c.must("tx.start")
        ev = wait_tx_end(c, 15, "the transmission to end when the card stalls", n)
        check(ev.get("reason") == "radio", "a stalled card ends the transmission with reason radio: %r" % ev.get("reason"))
    finally:
        eng.stop()

    # ---- 8. the engine stopped while keyed through rigctld: T 0 on the way out
    rig = FakeRigctld()
    eng = Engine("soundcard-stop", env={"SIMPLEDIGI_TEST_SOUNDCARD": ""})
    try:
        c = make_client(sd, eng.url)
        for k, v in (("engine.pttMethod", "rigctld"), ("engine.rigctldPort", rig.port)):
            c.must("settings.set", key=k, value=v)
        n = len(c.events)
        c.must("audio.open", source="soundcard", input="test", output="test")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 5, "rigctld connected", n)
        c.must("mode.set", mode="BPSK31")
        c.must("tx.unlock")
        n = len(c.events)
        c.must("tx.send", text="the quick brown fox jumps over the lazy dog " * 4)
        c.must("tx.start")
        wait_for(c, lambda j: j.get("event") == "tx" and j.get("ptt") == "on", 10, "PTT on", n)
        check(rig.ptt, "keyed through rigctld")
        eng.stop()
        end = time.monotonic() + 3
        while time.monotonic() < end and rig.ptt:
            time.sleep(0.02)
        check(not rig.ptt, "the engine stopped while keyed: rigctld got T 0")
    finally:
        eng.stop()
        rig.kill()


def test_soundcard_ptt():
    """The code review of 2026-12-07, stage 1, sound cards: rigctld that does
    not answer the unkey (S2#1), and a sound system that never finishes
    playing out the end of a transmission (K2.3). The engine's test device
    and a fake rigctld; no real card is opened, nothing real is keyed."""
    sd = load_client_module()
    long_text = "the quick brown fox jumps over the lazy dog " * 6

    def rig_engine(name, spec, rig):
        eng = Engine(name, env={"SIMPLEDIGI_TEST_SOUNDCARD": spec}, keep_log=True)
        c = make_client(sd, eng.url)
        for k, v in (("engine.pttMethod", "rigctld"), ("engine.rigctldPort", rig.port)):
            c.must("settings.set", key=k, value=v)
        n = len(c.events)
        c.must("audio.open", source="soundcard", input="test", output="test")
        wait_for(c, lambda j: j.get("event") == "rig" and j.get("connected"), 5, "rigctld connected", n)
        c.must("mode.set", mode="BPSK31")
        c.must("tx.unlock")
        return eng, c

    if part(1):
        # ---- 1. S2#1: rigctld takes "T 0" and does not answer it (hamlib stuck
        # on the radio's port). The engine gives up on the link, but the radio
        # may still be keyed: on the next connection the first thing it says is
        # T 0, and it keys nothing until rigctld confirms it.
        rig = FakeRigctld()
        eng = None
        try:
            eng, c = rig_engine("soundcard-ptt", "", rig)
            n = len(c.events)
            c.must("tx.send", text=long_text)
            c.must("tx.start")
            wait_for(c, is_tx(ptt="on"), 10, "PTT on", n)
            check(rig.ptt, "keyed through rigctld")
            rig.mute = {"T 0"}
            first = rig.accepted
            c.must("tx.lock")
            wait_for(c, is_tx(ptt="lost"), 5, "PTT lost: rigctld did not answer T 0", n)
            time.sleep(0.3)
            check(rig.ptt, "the fake radio is still keyed: rigctld neither did nor answered T 0")
            rig.mute = set()                       # rigctld works again
            wait_until(lambda: not rig.ptt, 10, "T 0 on a new connection to rigctld", c)
            later = [cmd for conn, cmd in rig.conn_cmds if conn > first]
            check(later and later[0] == "T 0",
                  "after rigctld lost the unkey, the engine's first command on the next connection is T 0: %r" % later[:3])
            wait_for(c, is_tx(ptt="off"), 5, "PTT off once rigctld confirms it", n)
            c.must("tx.unlock")
            n = len(c.events)
            c.must("tx.send", text="SD2E again")
            c.must("tx.start")
            ev = wait_tx_end(c, 60, "a transmission after the recovery", n)
            wait_ptt_off_after(c, ev)
            check(ev.get("reason") == "done" and not rig.ptt, "once PTT off is confirmed, transmitting works again (reason %s, rigctld PTT %s)" % (ev.get("reason"), rig.ptt))
        finally:
            if eng:
                eng.stop()
            rig.kill()

    if part(2):
        # ---- 2. K2.3: the sound system never finishes playing out the end of a
        # transmission (a stop that never returns). PTT off must not wait for it.
        rig = FakeRigctld()
        eng = None
        try:
            eng, c = rig_engine("soundcard-endhang", "endhang=1", rig)
            n = len(c.events)
            c.must("tx.send", text="SD2E end hang")
            c.must("tx.start")
            ev = wait_tx_end(c, 60, "the transmission to end", n)
            t0 = time.monotonic()
            wait_until(lambda: not rig.ptt, 5, "T 0 though the sound card never finished playing", c)
            dt = time.monotonic() - t0
            wait_ptt_off_after(c, ev, 5)
            check(ev.get("reason") == "done" and dt < at_most(2.0) and "did not play out" in eng.stderr_text(),
                  "a sound card that never plays out the end: PTT released %.2f s after the end, and the log says why" % dt)
            check(c.must("state.get")["state"]["tx"]["state"] == "rx", "the engine still answers")
        finally:
            if eng:
                eng.stop()
            rig.kill()


def sd_fake_mod():
    spec = importlib.util.spec_from_file_location("tci_fake", A.fake)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod



# ---------------------------------------------------------------------------
# NBEMS: flmsg, flamp and flarq (engine/nbems.h). This file plays the three
# programs: an XML-RPC client and ARQ socket clients, as they talk to fldigi.

class ArqClient:
    """A program on the ARQ socket: what it sends is transmitted, what the
    engine receives comes back to it, byte for byte; ACK after each
    transmission, NUL as a keep-alive."""
    def __init__(self, port):
        self.s = socket.create_connection(("127.0.0.1", port), timeout=5)
        self.got = bytearray()
        self.lock = threading.Lock()
        self.alive = True
        self.closed = False     # the engine closed the connection
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        self.s.settimeout(0.2)
        while self.alive:
            try:
                b = self.s.recv(65536)
            except socket.timeout:
                continue
            except OSError:
                self.closed = True
                break
            if not b:
                self.closed = True
                break
            with self.lock:
                self.got += b

    def send(self, data):
        self.s.sendall(data)

    def data(self):
        """What came, without the keep-alive NULs."""
        with self.lock:
            return bytes(self.got).replace(b"\x00", b"")

    def close(self):
        self.alive = False
        self.s.close()


def wait_until(pred, timeout, what, c=None):
    """c: a client to keep reading meanwhile (the one that holds transmit must)."""
    end = time.time() + at_most(timeout)
    while time.time() < end:
        if pred():
            return
        if c:
            c.pump(0.05)
        else:
            time.sleep(0.05)
    fail("timed out after %.0f s waiting for %s" % (timeout, what))


def test_nbems():
    import xmlrpc.client
    sd = load_client_module()
    # Two radios: what the first transmits is what the second receives.
    ta, tb = start_fake(), start_fake()
    tb.rx = array.array("f")
    linked = {"on": True}

    def link():
        while linked["on"]:
            with ta.lock:
                rec = ta.recording
                ta.recording = array.array("f") if rec is not None else None
            if rec:
                with tb.lock:
                    # B's radio plays what it has in real time: when it has run dry,
                    # give it 0.3 s of silence first, or a late hand-over would put
                    # gaps into the middle of the signal
                    if tb.rx_pos >= len(tb.rx):
                        tb.rx.extend(array.array("f", bytes(4 * 14400)))
                    tb.rx.extend(rec)
            time.sleep(0.02)
    ta.start_recording()
    threading.Thread(target=link, daemon=True).start()

    pa, pb = (free_port(), free_port()), (free_port(), free_port())   # (ARQ, XML-RPC)
    home_b = os.path.join(A.work, "e2e-nbems-home")   # where engine B saves flmsg messages (~/.nbems)
    if os.path.isdir(home_b):
        import shutil
        shutil.rmtree(home_b)
    def settings(ports):
        return {"engine": {"nbems": True, "nbemsArqPort": ports[0], "nbemsXmlrpcPort": ports[1], "mode": "BPSK125",
                           "carrierHz": 1500, "squelch": False, "afc": False}}
    ea = Engine("nbems-a", settings=settings(pa))
    eb = Engine("nbems-b", settings=settings(pb), env={"HOME": home_b, "USERPROFILE": home_b})
    arqs = []
    try:
        a, b = make_client(sd, ea.url), make_client(sd, eb.url)
        check("nbems" in a.hello["capabilities"], "hello lists nbems")
        st = a.must("state.get")["state"]["nbems"]
        check(st.get("enabled") is True and st.get("listening") is True and st.get("arqPort") == pa[0] and st.get("xmlrpcPort") == pa[1],
              "engine.nbems on: the state says it listens on the ARQ and XML-RPC ports set")
        open_radio(a, ta)
        open_radio(b, tb)
        xa = xmlrpc.client.ServerProxy("http://127.0.0.1:%d/RPC2" % pa[1])
        xb = xmlrpc.client.ServerProxy("http://127.0.0.1:%d/RPC2" % pb[1])

        # ---- what flmsg and flamp ask, answered as fldigi answers --------------
        check(xa.fldigi.version() == "4.2.13" and xa.io.in_use() == "ARQ" and xa.modem.get_name() == "BPSK125",
              "fldigi.version, io.in_use (ARQ) and modem.get_name answer as fldigi")
        names, io = xa.modem.get_names(), xa.modem.get_io_names()
        check("BPSK31" in names and "OLIVIA-8/500" in names and "MT63-2KL" in names and "RTTY" in names
              and "BPSK31" in io and "RTTY" not in io and "CW" not in io and set(io) <= set(names),
              "modem.get_names lists every mode by fldigi's short name; modem.get_io_names those fldigi lets flamp use (%d of %d)" % (len(io), len(names)))
        n = len(a.events)
        check(xa.modem.set_by_name("MFSK32") == "BPSK125" and xa.modem.get_name() == "MFSK32", "modem.set_by_name answers the mode it was in and changes it")
        wait_for(a, lambda j: j.get("event") == "mode" and j.get("mode") == "MFSK32", 5, "the mode event for MFSK32", n)
        check(xa.modem.set_by_name("NO-SUCH") == "No such modem", "modem.set_by_name of an unknown mode answers fldigi's 'No such modem'")
        xa.modem.set_by_name("BPSK125")
        check(xa.main.get_rsid() is False and xa.main.set_rsid(True) is False and xa.main.get_rsid() is True and xa.main.set_rsid(False) is True,
              "main.get_rsid and set_rsid (set answers the value before) change modem.rsid")
        t = xa.main.get_tx_timing(xmlrpc.client.Binary(b"e"))
        m = re.match(r"(\d+) : 8000 : ([\d.]+)$", t)
        ce = xa.main.get_char_timing(xmlrpc.client.Binary(b"101"))
        check(m is not None and re.match(r"\s*(\d+):\s*8000:\s*(\d+)$", ce) is not None and int(ce.split(":")[0]) == 4 * 64,
              "main.get_tx_timing (%s) and main.get_char_timing: BPSK125's 'e' is varicode 11 and the two zero bits, 4 symbols of 64 samples" % t)
        rates = xa.main.get_char_rates().splitlines()
        check(len(rates) == 32 and all(len(l.split(",")) == 8 for l in rates) and abs(float(rates[12].split(",")[5]) - 4 * 64 / 8000) < 1e-6,
              "main.get_char_rates: 256 seconds a character, 8 to a line, 'e' %s s" % rates[12].split(",")[5].strip())
        try:
            xa.fldigi.no_such()
            fail("an unknown method should be a fault")
        except xmlrpc.client.Fault:
            log("ok: an unknown method is an XML-RPC fault")
        check(xa.main.get_trx_state() == "RX", "main.get_trx_state: RX")

        # ---- locked: nothing these programs send is transmitted -----------------
        qa = ArqClient(pa[0]); arqs.append(qa)
        qb = ArqClient(pb[0]); arqs.append(qb)
        n = len(a.events)
        qa.send(b"locked text\r")
        xa.text.add_tx("more^r")
        xa.main.tx()
        ev = wait_for(a, lambda j: j.get("event") == "nbems" and "locked" in j.get("note", ""), 5, "the nbems note about the lock", n)
        time.sleep(1.0)
        check(not ta.ptt_log and "trx" not in ta.commands and a.tx.get("state") == "rx" and a.tx.get("queued") == 0,
              "transmit locked: ARQ text, text.add_tx and main.tx key nothing and queue nothing (%s)" % ev["note"])

        # ---- an ARQ frame (flarq's control characters) through two engines ------
        a.must("tx.unlock")
        frame = b"\x0100cKC2RGW:24 N0CALL:1024 4 7\x01" + b"\x0101Hello from SimpleDigi 0123456789 ~!@#$%^&*()\x04"
        n = len(a.events)
        qa.send(frame)
        ev = wait_tx_end(a, 60, "the ARQ frame to be sent", n)
        check(ev.get("reason") == "done", "the ARQ text keyed the radio and the transmission ended by itself when it was sent")
        wait_until(lambda: b"\x06" in qa.data(), 5, "ACK to the sending ARQ program", a)
        check("Hello from SimpleDigi 0123456789" in echo_since(a, n), "the sending engine's echo shows the frame")
        wait_until(lambda: frame in qb.data(), 20, "the frame at the receiving ARQ program", a)
        log("ok: the receiving engine's ARQ program got the frame byte for byte, SOH and EOT included")

        # ---- flmsg: a wrapped message, handed to flmsg when it runs ----------------
        msg = "[WRAP:beg][WRAP:lf][WRAP:fn test.m2s]<flmsg>4.0.24\n:hdr_fm:21 KC2RGW 20261204120000\n:mg:5 hello\n[WRAP:chksum 1A2B][WRAP:end]"
        xb.main.flmsg_online()   # flmsg on B is running
        n = len(a.events)
        xa.text.add_tx("\n" + msg + "\n^rthis is dropped")
        check(xa.main.get_trx_state() == "RX", "text.add_tx alone transmits nothing")
        xa.main.tx()
        check(xa.main.get_trx_state() == "TX", "main.tx: main.get_trx_state says TX")
        got = ""
        end = time.time() + 60
        while time.time() < end and not got:
            xb.main.flmsg_online()
            if xb.main.flmsg_available() > 0:
                got = xb.main.flmsg_transfer()
            a.pump(0.3)   # the client that holds transmit must answer, or the engine's PTT watchdog drops it
        check(got == msg, "flmsg on the receiving engine got the message exactly (main.flmsg_available, main.flmsg_transfer)")
        ev = wait_tx_end(a, 30, "the flmsg transmission to end", n)
        check(ev.get("reason") == "done" and "dropped" not in echo_since(a, n), "^r ended the transmission; the text after it was not sent")
        data = xb.rx.get_data().data
        check(msg.encode() in data, "rx.get_data on the receiving engine holds the received text")
        check(msg.encode() in qb.data(), "the receiving ARQ program got it too")

        # ---- flmsg not running: the message is saved where fldigi saves it --------
        a.pump(5.5)   # flmsg on B counts as gone 5 s after its last call
        n = len(a.events)
        xa.text.add_tx_queu(msg)   # flmsg's other way: the transmission ends when the text has gone
        xa.main.tx()
        wait_tx_end(a, 60, "the second message to be sent", n)
        recv = os.path.join(home_b, "NBEMS.files" if os.name == "nt" else ".nbems", "WRAP", "recv")
        wait_until(lambda: os.path.isdir(recv) and os.listdir(recv), 10, "a file in the NBEMS folder's WRAP/recv", a)
        f = os.path.join(recv, os.listdir(recv)[0])
        saved = open(f, "rb").read()
        if saved != msg.encode():
            log("saved %r\nsent  %r" % (saved, msg.encode()))
        check(saved == msg.encode() and re.match(r"extract-\d{8}-\d{6}\.wrap$", os.path.basename(f)),
              "flmsg not running: the message was saved as fldigi saves it (%s)" % os.path.basename(f))

        # ---- more than the transmit queue holds, then main.abort ------------------
        big = ("".join(chr(32 + (i * 7) % 95) for i in range(17000)))
        n = len(a.events)
        xa.text.add_tx(big)
        xa.main.tx()
        began = wait_for(a, is_tx("tx"), 10, "the long transmission to start", n)
        at = next(i for i in range(n, len(a.events)) if a.events[i] is began)   # the previous transmission's last events may come after n
        a.pump(2)
        check(a.tx.get("queued", 0) <= 4000 + 100, "17000 bytes given: the transmit queue is kept at about 4000 (%s)" % a.tx.get("queued"))
        xa.main.abort()
        ev = wait_for(a, is_tx("rx"), 10, "main.abort to end it", at + 1)
        trx = xa.main.get_trx_state()
        check(ev.get("reason") == "aborted" and trx == "RX", "main.abort ended the transmission (reason %s, %s)" % (ev.get("reason"), trx))

        # ---- the holder goes: transmit locks, and NBEMS text is not sent ----------
        n = len(qa.data())
        a.close() if hasattr(a, "close") else a.ws.close()
        time.sleep(1.0)
        before = len(ta.ptt_log)
        qa.send(b"after the holder left\r")
        time.sleep(1.5)
        check(len(ta.ptt_log) == before, "the client that unlocked transmit is gone: ARQ text keys nothing")

        # ---- off: the ports close ------------------------------------------------
        b.must("settings.set", key="engine.nbems", value=False)
        time.sleep(0.5)
        refused = False
        try:
            socket.create_connection(("127.0.0.1", pb[0]), timeout=2).close()
        except OSError:
            refused = True
        check(refused, "engine.nbems off: the ARQ port is closed at once")
    finally:
        linked["on"] = False
        for q in arqs:
            q.close()
        ea.stop()
        eb.stop()
        ta.stop()
        tb.stop()


def test_nbems_guard():
    """The code review of 2026-12-07, stage 1, NBEMS: requests from a web
    page (S2#3), tx.stop with ARQ text waiting (S2#5), text that waits for a
    transmission nobody starts (S2#10), an NBEMS transmission after the
    client that holds transmit was quiet (S1#4), and NBEMS switched off with
    programs connected (S2#4)."""
    import xmlrpc.client, http.client
    sd = load_client_module()
    fake = start_fake()
    ports = (free_port(), free_port())   # (ARQ, XML-RPC)
    eng = Engine("nbems-guard", keep_log=True, settings={"engine": {
        "nbems": True, "nbemsArqPort": ports[0], "nbemsXmlrpcPort": ports[1], "mode": "BPSK125",
        "carrierHz": 1500, "squelch": False, "afc": False}})
    arqs = []
    try:
        c = make_client(sd, eng.url)
        open_radio(c, fake)
        c.must("tx.unlock")
        x = xmlrpc.client.ServerProxy("http://127.0.0.1:%d/RPC2" % ports[1])
        check(x.fldigi.version() == "4.2.13", "flmsg's way in (text/xml, no Origin) is answered")

        if part(1):
            # ---- 1. S2#3: a web page in a browser on this computer may send
            # requests to 127.0.0.1. With transmit unlocked they must not key it.
            def call(method, arg=None):
                p = "" if arg is None else "<params><param><value><string>%s</string></value></param></params>" % arg
                return ('<?xml version="1.0"?><methodCall><methodName>%s</methodName>%s</methodCall>' % (method, p)).encode()

            def post(body, headers):
                h = http.client.HTTPConnection("127.0.0.1", ports[1], timeout=5)
                try:
                    h.request("POST", "/RPC2", body=body, headers=headers)
                    r = h.getresponse()
                    r.read()
                    return r.status
                except OSError:
                    return None
                finally:
                    h.close()
            k = keys(fake)
            page = {"Origin": "https://example.com", "Content-Type": "text/plain"}
            st = [post(call("text.add_tx", "from a web page"), page), post(call("main.tx"), page),
                  post(call("text.add_tx", "from a form"), {"Content-Type": "application/x-www-form-urlencoded"}),
                  post(call("main.tx"), {"Origin": "http://localhost:8080", "Content-Type": "text/xml"})]
            s = socket.create_connection(("127.0.0.1", ports[0]), timeout=5)
            s.sendall(b"POST / HTTP/1.1\r\nHost: 127.0.0.1\r\nOrigin: https://example.com\r\nContent-Type: text/plain\r\n"
                      b"Content-Length: 19\r\n\r\nKEY THE RADIO NOW\r\n")
            s.settimeout(3)
            try:
                arq_closed = s.recv(100) == b""
            except socket.timeout:
                arq_closed = False
            except OSError:
                arq_closed = True
            s.close()
            c.pump(2.0)
            check(keys(fake) == k and c.tx.get("state") == "rx", "requests a web page can make key nothing (the radio was keyed %d times)" % (keys(fake) - k))
            check(st == [403, 403, 403, 403], "XML-RPC requests with an Origin header or a content type that is not XML are refused (403): %r" % st)
            check(arq_closed, "an HTTP request on the ARQ port: the connection is closed")
            check(x.fldigi.version() == "4.2.13", "flmsg's requests are still answered")

        if part(2):
            # ---- 2. S2#5: tx.stop while ARQ text waits for room in the queue:
            # the transmission ends and the radio is not keyed again for the rest.
            q = ArqClient(ports[0])
            arqs.append(q)
            k, n = keys(fake), len(c.events)
            q.send(("arq text " * 2300).encode() + b"\r")   # 20700 bytes: the transmit queue is kept at 4000 to 8000, the rest waits
            wait_for(c, is_tx(ptt="on"), 10, "the ARQ transmission to key", n)
            c.pump(1.0)
            c.must("tx.stop")
            wait_tx_end(c, 30, "tx.stop to end the ARQ transmission", n)
            c.pump(2.5)
            check(keys(fake) == k + 1 and not fake.tx_on and c.tx.get("state") == "rx",
                  "tx.stop ends an ARQ transmission and the ARQ text still waiting does not key the radio again (keyed %d times)" % (keys(fake) - k))

        if part(3):
            # ---- 3. S2#10: text given with text.add_tx and no main.tx after it
            # is not kept for whatever transmission comes next.
            n = len(c.events)
            x.text.add_tx("stale words from flmsg")
            wait_for(c, lambda j: j.get("event") == "nbems" and "dropped" in j.get("note", "") and "did not start" in j.get("note", ""),
                     20, "the note that the waiting text was dropped", n)
            n = len(c.events)
            c.must("tx.send", text="fresh")
            c.must("tx.start")
            wait_tx_end(c, 30, "the operator's own transmission", n)
            check("stale" not in echo_since(c, n) and "fresh" in echo_since(c, n),
                  "text from flmsg that no transmission was started for is dropped, not sent with the operator's next transmission: %r" % echo_since(c, n))

        if part(4):
            # ---- 4. S1#4: the client that holds transmit says nothing for 12 s
            # (no command, not even reading). Then flarq sends: the transmission
            # starts, the engine pings the holder, and the holder answers.
            q = ArqClient(ports[0])
            arqs.append(q)
            time.sleep(12)
            n = len(c.events)
            q.send(b"after a quiet spell\r")
            ev = wait_tx_end(c, 30, "the ARQ transmission after a quiet spell", n)
            check(ev.get("reason") == "done" and c.tx.get("locked") is False,
                  "an NBEMS transmission after the holder was quiet 12 s is not taken for the holder being gone: reason %s" % ev.get("reason"))

        if part(5):
            # ---- 5. S2#4: NBEMS off closes the programs' connections too.
            q, q2 = ArqClient(ports[0]), ArqClient(ports[0])
            arqs += [q, q2]
            check(x.fldigi.version() == "4.2.13", "an XML-RPC connection is open")
            c.must("settings.set", key="engine.nbems", value=False)
            wait_until(lambda: q2.closed and q.closed, 3, "the ARQ programs' connections to be closed", c)
            try:
                x.fldigi.version()
                rpc_open = True
            except Exception:
                rpc_open = False
            check(not rpc_open, "engine.nbems off: connected ARQ and XML-RPC programs are cut off as well as the ports closed")
    finally:
        for q in arqs:
            q.close()
        eng.stop()
        fake.stop()


def parse_pskreporter(d):
    """A PSK Reporter datagram (IPFIX, https://pskreporter.info/pskdev) taken apart:
    header, templates {id: [(element, length, enterprise)]}, and the data sets as lists of fields by name."""
    import struct
    ver, length, t, seq, dom = struct.unpack(">HHIII", d[:16])
    out = {"version": ver, "length": length, "time": t, "sequence": seq, "domain": dom, "templates": {}, "receiver": [], "senders": []}
    names = {1: "senderCallsign", 2: "receiverCallsign", 3: "senderLocator", 4: "receiverLocator", 5: "frequency", 6: "sNR",
             7: "iMD", 8: "decodingSoftware", 9: "antennaInformation", 10: "mode", 11: "informationSource",
             12: "persistentIdentifier", 13: "rigInformation", 150: "flowStartSeconds"}
    at = 16
    while at + 4 <= len(d):
        sid, slen = struct.unpack(">HH", d[at:at + 4])
        assert slen >= 4 and slen % 4 == 0 and at + slen <= len(d), "set %d length %d" % (sid, slen)
        body = d[at + 4:at + slen]
        if sid in (2, 3):
            p = 0
            while p + 4 <= len(body):
                tid, count = struct.unpack(">HH", body[p:p + 4]); p += 4
                if tid == 0:
                    break
                if sid == 3:
                    p += 2   # scope field count
                fields = []
                for _ in range(count):
                    eid, flen = struct.unpack(">HH", body[p:p + 4]); p += 4
                    ent = None
                    if eid & 0x8000:
                        ent = struct.unpack(">I", body[p:p + 4])[0]; p += 4
                        eid &= 0x7FFF
                    fields.append((eid, flen, ent))
                out["templates"][tid] = fields
        else:
            tmpl = out["templates"].get(sid) or TEMPLATES_SEEN.get(sid)
            assert tmpl, "data set %d before its template" % sid
            p = 0
            while p < len(body) and body[p] != 0 or (p < len(body) and sid == 0x5344 and not out["receiver"]):
                rec = {}
                for eid, flen, ent in tmpl:
                    if flen == 0xFFFF:
                        n = body[p]; p += 1
                        rec[names[eid]] = body[p:p + n].decode(); p += n
                    else:
                        v = int.from_bytes(body[p:p + flen], "big", signed=eid in (6, 7)); p += flen
                        rec[names[eid]] = v
                (out["receiver"] if sid == 0x5344 else out["senders"]).append(rec)
                if sid == 0x5344:
                    break
        at += slen
    assert at == len(d) == length, "the sets fill the datagram"
    TEMPLATES_SEEN.update(out["templates"])
    return out


TEMPLATES_SEEN = {}


def test_spots():
    """S5e: calls spotted in the received text as rx.message (protocol spot), and
    PSK Reporter's datagrams, sent to a local collector (never to pskreporter.info)."""
    sd = load_client_module()
    text = "CQ CQ de K1ABC K1ABC pse k\nKC2RGW de W1AW W1AW kn\nde 599 599 de N0CALL N0CALL\n"
    rec = make_psk_recording(sd, text)
    silence = array.array("f", bytes(4 * 48000))
    fake = start_fake()
    fake.rx = silence + rec + silence
    collector = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    collector.bind(("127.0.0.1", 0))
    collector.settimeout(0.2)
    got = []
    def collect():
        while not stop["on"]:
            try:
                d, _ = collector.recvfrom(2000)
                got.append(d)
            except socket.timeout:
                pass
            except OSError:
                return
    stop = {"on": False}
    threading.Thread(target=collect, daemon=True).start()
    settings = {"engine": {"mode": "BPSK31", "carrierHz": 1000, "afc": False, "squelch": False,
                           "pskReporter": True, "pskReporterServer": "127.0.0.1:%d" % collector.getsockname()[1],
                           "locator": "FN42hn", "antenna": "Dipole", "rig": "Test rig"},
                "modem": {"myCall": "N0CALL"}}
    eng = Engine("spots", settings=settings, env={"SIMPLEDIGI_TEST_PSKR_INTERVAL": "3"})
    try:
        c = make_client(sd, eng.url)
        check("spots" in c.hello["capabilities"] and "pskreporter" in c.hello["capabilities"], "hello lists spots and pskreporter")
        st = c.must("state.get")["state"]["pskReporter"]
        check(st.get("enabled") is True and st.get("ready") is True and st.get("problem") == "", "PSK Reporter on and ready: %r" % st)
        n = len(c.events)
        open_radio(c, fake)
        spots = []
        end = time.time() + 60
        while time.time() < end and len([s for s in spots if s["fields"]["confirmed"] == "1"]) < 3:
            c.pump(0.2)
            spots = [j for j in c.events[n:] if j.get("event") == "rx.message" and j.get("protocol") == "spot"]
        log("spots: " + ", ".join("%s(%s)" % (s["fields"]["call"], s["fields"]["confirmed"]) for s in spots))
        calls = [(s["fields"]["call"], s["fields"]["confirmed"]) for s in spots]
        check(calls[:6] == [("K1ABC", "0"), ("K1ABC", "1"), ("W1AW", "0"), ("W1AW", "1"), ("N0CALL", "0"), ("N0CALL", "1")],
              "each call after DE or CQ is spotted, then confirmed when it is sent again; 599 is no call")
        hist = c.must("rx.history", fromOffset=0)
        start = int(hist.get("offset", 0))
        full = hist.get("text", "")
        for s in spots[:6]:
            f = s["fields"]
            a, b = int(f["start"]) - start, int(f["end"]) - start
            check(full[a:b] == f["call"], "the spot's offsets (%s-%s) point at %s in the received text" % (f["start"], f["end"], f["call"]))
            check(s["mode"] == "BPSK31" and abs(s["rfHz"] - 14071000) < 5 and s["kind"] == "callsign" and s["text"] == f["call"],
                  "the spot has the mode, the RF frequency and the call")
        check(any("snr" in s["fields"] for s in spots), "BPSK31's S/N from its status line goes with a spot")
        # a contact from the log, with a locator
        r = c.command("spot.report", call="DL1XYZ", rfHz=14071500, mode="BPSK31", locator="JO62qm", source="log")
        check(r.get("ok") is True, "spot.report takes a logged contact: %r" % r)
        r = c.command("spot.report", call="DL1XYZ", rfHz=14071500, mode="BPSK31", source="log")
        check(r.get("ok") is False and r.get("error") == "not_reported", "the same call again on the band within 30 minutes is not reported")
        r = c.command("spot.report", call="DL1ABC", rfHz=0, mode="BPSK31")
        check(r.get("ok") is False, "no report without the frequency")
        # the datagrams
        end = time.time() + 15
        while time.time() < end:
            senders = []
            for d in got:
                senders += parse_pskreporter(d)["senders"]
            TEMPLATES_SEEN.clear()
            if len(senders) >= 3:
                break
            c.pump(0.5)
        TEMPLATES_SEEN.clear()
        parsed = [parse_pskreporter(d) for d in got]
        check(parsed, "PSK Reporter datagrams arrived: %d" % len(parsed))
        first = parsed[0]
        check(first["version"] == 10 and 0x5344 in first["templates"] and 0x5345 in first["templates"] and 0x5347 in first["templates"],
              "the first datagram has version 10 and the record formats")
        rcv = first["receiver"][0]
        check(rcv["receiverCallsign"] == "N0CALL" and rcv["receiverLocator"] == "FN42hn" and rcv["antennaInformation"] == "Dipole"
              and rcv["rigInformation"] == "Test rig" and rcv["decodingSoftware"].startswith("SimpleDigi ") and len(rcv["persistentIdentifier"]) == 8,
              "the receiver: call, locator, antenna, rig, software, identifier: %r" % rcv)
        senders = [s for p in parsed for s in p["senders"]]
        log("reported: %r" % senders)
        by = {s["senderCallsign"]: s for s in senders}
        check(set(by) == {"K1ABC", "W1AW", "DL1XYZ"}, "reported: the two confirmed calls and the logged one, not our own call")
        k = by["K1ABC"]
        check(k["mode"] == "PSK31" and abs(k["frequency"] - 14071000) < 5 and k["informationSource"] == 1 and abs(k["flowStartSeconds"] - time.time()) < 120,
              "K1ABC: mode PSK31 (ADIF), RF frequency, automatic, when")
        check("sNR" in k, "K1ABC: with the signal-to-noise ratio")
        check(all("iMD" not in s or s["iMD"] > -s["sNR"] for s in senders), "no IMD where PSK31 measured only the noise floor")
        dl = by["DL1XYZ"]
        check(dl["informationSource"] == 2 and dl["senderLocator"] == "JO62qm", "DL1XYZ: from the log, with its locator")
        seqs = [p["sequence"] for p in parsed]
        check(seqs[0] == 0 and all(seqs[i + 1] == seqs[i] + len(parsed[i]["senders"]) for i in range(len(parsed) - 1)),
              "the sequence number counts records: %r" % seqs)
        check(len({p["domain"] for p in parsed}) == 1, "one observation domain for the session")
        # what is waiting goes when the engine stops
        r = c.command("spot.report", call="VK2ABC", rfHz=14072000, mode="RTTY", source="manual")
        check(r.get("ok") is True, "a manual report")
        before = len(got)
        eng.stop()
        end = time.time() + 5
        while len(got) == before and time.time() < end:
            time.sleep(0.1)
        TEMPLATES_SEEN.clear()
        for d in got[:before]:
            parse_pskreporter(d)
        last = [parse_pskreporter(d) for d in got[before:]]
        check(last and last[0]["senders"][0]["senderCallsign"] == "VK2ABC" and last[0]["senders"][0]["mode"] == "RTTY"
              and last[0]["senders"][0]["informationSource"] == 3, "the waiting report is sent as the engine stops")
    finally:
        stop["on"] = True
        eng.stop()
        fake.stop()
        collector.close()


def test_spots_browser():
    """The signal browser's calls go to PSK Reporter with engine.pskReporterBrowser on:
    the decoder is tuned 1000 Hz away from the only signal, so the calls can come
    from the browser's row alone."""
    sd = load_client_module()
    text = "CQ CQ de K1ABC K1ABC pse k\nKC2RGW de W1AW W1AW kn\nde 599 599 de N0CALL N0CALL\n"
    rec = make_psk_recording(sd, text)
    silence = array.array("f", bytes(4 * 48000))
    fake = start_fake()
    fake.rx = silence + rec + silence
    collector = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    collector.bind(("127.0.0.1", 0))
    collector.settimeout(0.2)
    got = []
    stop = {"on": False}
    def collect():
        while not stop["on"]:
            try:
                d, _ = collector.recvfrom(2000)
                got.append(d)
            except socket.timeout:
                pass
            except OSError:
                return
    threading.Thread(target=collect, daemon=True).start()
    settings = {"engine": {"mode": "BPSK31", "carrierHz": 2000, "afc": False, "squelch": True,
                           "pskReporter": True, "pskReporterBrowser": True,
                           "pskReporterServer": "127.0.0.1:%d" % collector.getsockname()[1],
                           "locator": "FN42hn"},
                "modem": {"myCall": "N0CALL"}}
    eng = Engine("spots-browser", settings=settings, env={"SIMPLEDIGI_TEST_PSKR_INTERVAL": "3"})
    try:
        c = make_client(sd, eng.url)
        st = c.must("state.get")["state"]["pskReporter"]
        check(st.get("ready") is True and st.get("browser") is True, "PSK Reporter ready, with the browser's calls: %r" % st)
        n = len(c.events)
        open_radio(c, fake)
        senders = []
        end = time.time() + 90
        while time.time() < end and len(senders) < 2:
            c.pump(0.5)
            senders = []
            for d in got:
                senders += parse_pskreporter(d)["senders"]
            TEMPLATES_SEEN.clear()
        rows = {}
        for j in c.events[n:]:
            if j.get("event") == "rx.channelText":
                rows[j["channel"]] = rows.get(j["channel"], "") + j.get("text", "")
        log("browser rows: %r" % rows)
        log("reported: %r" % senders)
        check(any("K1ABC K1ABC" in t for t in rows.values()), "the signal browser read the signal the decoder is not tuned to")
        spots = [j for j in c.events[n:] if j.get("event") == "rx.message" and j.get("protocol") == "spot"]
        check(not spots, "the decoder, tuned elsewhere, spotted nothing itself: %d" % len(spots))
        by = {s["senderCallsign"]: s for s in senders}
        check(set(by) == {"K1ABC", "W1AW"}, "reported from the browser: the two confirmed calls, not our own: %r" % sorted(by))
        k = by.get("K1ABC", {})
        check(k.get("mode") == "PSK31" and abs(k.get("frequency", 0) - 14071000) < 30 and k.get("informationSource") == 1,
              "K1ABC: mode PSK31, the row's RF frequency, automatic: %r" % k)
        check("sNR" not in k, "a browser row has no signal-to-noise ratio")
        # the switch works at once and is told to every client
        n = len(c.events)
        c.must("settings.set", key="engine.pskReporterBrowser", value=False)
        wait_for(c, lambda j: j.get("event") == "pskreporter" and j.get("browser") is False, 10, "the pskreporter event with browser off", n)
        check(c.must("state.get")["state"]["pskReporter"].get("browser") is False, "the snapshot says the browser's calls are off")
    finally:
        stop["on"] = True
        eng.stop()
        fake.stop()
        collector.close()


def test_extras():
    """S5h (docs/ENGINE-PLAN.md section 5): tx.wav writes a transmission to a
    WAV file instead of the radio (nothing keyed, no radio needed, the lock
    stays shut) and modem_decode reads the text back from it, at the modem's
    rate and at 48 kHz; audio.record records what the decoder hears and the
    recording decodes; the audio monitor (engine.monitor, the engine's test
    device SIMPLEDIGI_TEST_MONITOR) plays the same audio; the refusals: a
    path that is not whole or not .wav, a file that is there, recording
    twice, stopping nothing, an output that is not there; the snapshot's
    record and monitor."""
    sd = load_client_module()
    work = os.path.join(A.work, "e2e-extras")
    os.makedirs(work, exist_ok=True)
    txw, txw48, rec, mon = (os.path.join(work, n) for n in ("tx.wav", "tx48.wav", "rec.wav", "mon.wav"))
    for f in (txw, txw48, rec, mon):
        if os.path.exists(f):
            os.remove(f)
    text = "CQ CQ de SD5H SD5H transmit to a file test pse k"
    eng = Engine("extras", env={"SIMPLEDIGI_TEST_MONITOR": mon})
    try:
        c = make_client(sd, eng.url)
        caps = c.hello.get("capabilities", [])
        check(all(k in caps for k in ("audio.record", "audio.monitor", "tx.wav")), "the capabilities audio.record, audio.monitor and tx.wav are announced")
        c.must("mode.set", mode="BPSK31")
        c.must("rx.set", carrierHz=1000)

        # ---- tx.wav
        check(err_of(c, "tx.wav", text=text, path="tx.wav") == "bad_request", "tx.wav: a path that is not whole is refused")
        check(err_of(c, "tx.wav", text=text, path=os.path.join(work, "tx.txt")) == "bad_request", "tx.wav: a path not ending in .wav is refused")
        check(err_of(c, "tx.wav", text=text, path=txw, sampleRate=1000) == "out_of_range", "tx.wav: a sample rate below 8000 is refused")
        n = len(c.events)
        r = c.must("tx.wav", text=text, path=txw)
        check(r["sampleRate"] == 8000 and 5 < r["seconds"] < 60 and r["samples"] == round(r["seconds"] * 8000), "tx.wav: %.1f s at the modem's 8000 Hz" % r["seconds"])
        c.pump(0.3)
        check(not any(j.get("event") == "tx" and j.get("state") != "rx" for j in c.events[n:]), "tx.wav: no transmission started (no radio, the lock shut)")
        check(c.must("state.get")["state"]["tx"]["locked"], "tx.wav: transmit is still locked")
        got = reference("BPSK31", 1000, txw)
        check(text in got, "modem_decode reads the text from the file: %r" % got)
        check(err_of(c, "tx.wav", text=text, path=txw) == "busy", "tx.wav: a file that is there is not replaced")
        check(c.command("tx.wav", text=text, path=txw, overwrite=True).get("ok"), "tx.wav overwrite: replaced")
        c.must("settings.set", key="modem.myCall", value="SD5H")
        rcw = c.must("tx.wav", text=text, path=os.path.join(work, "txcw.wav"), overwrite=True, cwId=True)
        check(rcw["seconds"] > r["seconds"] + 2, "tx.wav cwId: the call in Morse after it (%.1f s against %.1f)" % (rcw["seconds"], r["seconds"]))
        r48 = c.must("tx.wav", text=text, path=txw48, sampleRate=48000)
        check(r48["sampleRate"] == 48000 and abs(r48["seconds"] - r["seconds"]) < 0.05, "tx.wav at 48000 Hz: as long as at 8000 (%.2f s)" % r48["seconds"])
        a48, rate48 = read_float_wav(txw48)
        check(rate48 == 48000 and abs(tone_hz(a48, 1000, 48000, square=True) - 1000) < 0.5, "the 48 kHz file carries the signal at 1000 Hz")
        peak = max(abs(v) for v in a48)
        check(0.3 < peak < 0.6, "at the transmit level (-6 dB): peak %.2f" % peak)

        # ---- the monitor and the recorder, on the file played as the source
        n = len(c.events)
        c.must("settings.set", key="engine.monitorOutput", value="no such output here")
        c.must("settings.set", key="engine.monitor", value=True)
        ev = wait_for(c, lambda j: j.get("event") == "audio.monitor" and j.get("on") and "error" in j, 5, "the monitor's error", n)
        check(not ev["playing"] and "no sound output" in ev["error"], "an output that is not there: the monitor says so: %r" % ev["error"])
        n = len(c.events)
        c.must("settings.set", key="engine.monitorOutput", value="test")
        ev = wait_for(c, lambda j: j.get("event") == "audio.monitor" and j.get("playing"), 5, "the monitor to play", n)
        check(ev["output"] == "test" and "error" not in ev, "the monitor plays on the test output")
        check(err_of(c, "audio.record", on=False) == "bad_request", "audio.record off with nothing recording is refused")
        check(err_of(c, "audio.record", on=True) == "bad_request", "audio.record on without a path is refused")
        check(err_of(c, "audio.record", on=True, path=txw) == "busy", "audio.record: a file that is there is not replaced")
        n = len(c.events)
        c.must("audio.record", on=True, path=rec)
        ev = wait_for(c, lambda j: j.get("event") == "audio.record" and j.get("recording"), 5, "the recording to start", n)
        check(ev["path"] == rec and ev["sampleRate"] == 8000, "audio.record: recording at 8000 Hz")
        check(err_of(c, "audio.record", on=True, path=os.path.join(work, "second.wav")) == "busy", "audio.record twice is refused")
        st = c.must("state.get")["state"]
        check(st["record"].get("recording") and st["monitor"].get("playing"), "the snapshot has record and monitor")
        n = len(c.events)
        c.must("audio.open", source="wav", path=txw, pace="realtime")
        wait_for(c, lambda j: j.get("event") == "audio" and j.get("state") == "ended", 90, "the file to play out", n)
        heard = rx_since(c, n)
        check(text in norm(heard), "the engine decoded the file: %r" % norm(heard))
        n = len(c.events)
        c.must("audio.record", on=False)
        ev = wait_for(c, lambda j: j.get("event") == "audio.record" and not j.get("recording"), 5, "the recording to stop", n)
        check(ev["reason"] == "stopped" and ev["seconds"] >= r["seconds"], "audio.record off: %.1f s recorded" % ev["seconds"])
        got = reference("BPSK31", 1000, rec)
        check(text in got, "the recording decodes: %r" % got)
        c.must("settings.set", key="engine.monitor", value=False)
        ev = wait_for(c, lambda j: j.get("event") == "audio.monitor" and not j.get("on"), 5, "the monitor to stop", n)
        check(not ev["playing"], "the monitor stops")
        am, ratem = read_float_wav(mon)
        check(ratem == 48000 and len(am) >= 6 * 8000 * r["seconds"] * 0.95, "the monitor played it all at 48 kHz (%.1f s)" % (len(am) / 48000.0))
        check(abs(tone_hz(am, 1000, 48000, square=True) - 1000) < 0.5, "the monitor played the signal at 1000 Hz")
        mp = max(abs(v) for v in am)
        check(0.05 < mp < 0.3, "at the monitor level (-12 dB): peak %.2f" % mp)
        mon8 = os.path.join(work, "mon8k.wav")
        to_8k(mon, mon8)
        got = reference("BPSK31", 1000, mon8)
        check(text in got, "what the monitor played decodes: %r" % got)
        # the setting is kept: a new engine on the same file starts the monitor at once
        c.must("settings.set", key="engine.monitor", value=True)
        c.must("settings.save")
        eng.stop()
        eng.start()
        c = make_client(sd, eng.url)
        st = c.must("state.get")["state"]
        check(st["monitor"].get("playing") and st["monitor"].get("output") == "test", "engine.monitor is kept: playing at the next start")
        check(st["record"].get("recording") is not True, "a recording is not resumed at the next start")
    finally:
        eng.stop()


def test_jtty():
    """JTTY (S6a): WSJT-X's own sample recording, with decoder 0 in JTTY at
    1500 Hz, a second JTTY decoder at 1790 Hz and three decoders of other
    modes beside them. Each message grows a frame at a time as rx.message
    events, each replacing the last of the same message and ending complete
    or expired; the signal browser has every signal; each JTTY decoder's
    receive text is the messages at its own frequency. The five decoders
    get through the 48 s recording in well under 48 s.
    Transmit (S6b): tx.wav writes whole frames at 12 kHz; a keyed over
    through the fake radio (tx.start without stopWhenEmpty, two tx.sends a
    few seconds apart, tx.stop afterQueue) starts with diddle, sends the
    text a frame at a time, echoes what the far end will show, and ends;
    played back into the engine, it decodes to the echo, with the diddle
    hidden. The recording is in the full corpus (~/src/sigid-corpus/jtty);
    skipped without it."""
    top = os.path.expanduser(os.environ.get("SIGID_CORPUS") or "~/src/sigid-corpus")
    wav = os.path.join(top, "jtty", "wav", "wsjtx-sample_261105_101915_567.wav")
    if not os.path.exists(wav):
        log("SKIPPED: no %s" % wav)
        sys.exit(77)
    sd = load_client_module()
    fake = start_fake()
    eng = Engine("jtty")
    try:
        c = make_client(sd, eng.url)
        modes = {m["name"]: m for m in c.must("mode.list")["modes"]}
        j = modes.get("JTTY")
        check(j and j["adifMode"] == "MFSK" and j["adifSubmode"] == "JTTY" and j["bandwidthHz"] == 125 and j["transmits"] is True,
              "mode.list has JTTY: ADIF MFSK / JTTY as WSJT-X logs it, 125 Hz wide, transmits")
        check(all(m["transmits"] for m in modes.values()), "every mode transmits")
        c.must("mode.set", mode="JTTY")
        c.must("rx.set", carrierHz=1500)
        d1 = c.must("decoder.create", mode="JTTY", carrierHz=1790)["decoder"]
        for mode, hz in (("BPSK31", 1000), ("RTTY", 2200), ("OLIVIA-8/500", 700)):
            c.must("decoder.create", mode=mode, carrierHz=hz)

        n = len(c.events)
        t0 = time.time()
        c.must("audio.open", source="wav", path=wav, pace="fast")
        wait_for(c, lambda e: e.get("event") == "audio" and e.get("state") == "ended", 120, "the recording to end", n)
        took = time.time() - t0
        time.sleep(1.0)
        check(took < at_most(24), "five decoders, two of them JTTY, get through the 48 s recording in %.1f s (half of real time at most)" % took)

        msgs = [e for e in c.events[n:] if e.get("event") == "rx.message" and e.get("protocol") == "jtty"]
        check(msgs and all(m["kind"] == "text" and m["mode"] == "JTTY" for m in msgs), "JTTY's messages: protocol jtty, kind text")
        for dec in (0, d1):
            mine = [m for m in msgs if m["decoder"] == dec]
            by_id = {m["messageId"]: m for m in mine}
            replaced, wrong = set(), []
            for m in mine:
                if m["fields"].get("state") not in ("growing", "complete", "expired", "ended"):
                    wrong.append("message %d: state %r" % (m["messageId"], m["fields"].get("state")))
                r = m.get("replaces")
                if r is None:
                    continue
                old = by_id.get(r)
                if old is None or old["messageId"] >= m["messageId"] or old["fields"]["state"] != "growing":
                    wrong.append("message %d replaces %r, not an earlier growing message" % (m["messageId"], r))
                if r in replaced:
                    wrong.append("message %d is replaced twice" % r)
                replaced.add(r)
            wrong += ["message %d is the last of its line and still growing" % m["messageId"]
                      for m in mine if m["messageId"] not in replaced and m["fields"]["state"] == "growing"]
            check(mine and not wrong, "decoder %d: %d messages; each replaces an earlier growing one at most once, "
                  "and every line ends complete or expired %s" % (dec, len(mine), wrong))
        finals = {m["text"] for m in msgs if m["decoder"] == 0 and m["fields"]["state"] == "complete"}
        want = {"OK2PDH PD1ADA +12 OPR GEERT", "GLAD TO BE 1ST JTTY NAME ALAN ES QTH NOTTINGHAM BTU", "599 001", "OK2PDH PD1ADA R+12"}
        check(want <= finals, "decoder 0 hears every message in the recording, as WSJT-X does: %r" % sorted(finals))
        grow = [m["text"] for m in msgs if m["decoder"] == 0 and m["text"].startswith("GLAD")]
        check(len(grow) >= 8 and all(b.startswith(a) for a, b in zip(grow, grow[1:])), "a message grows a frame at a time (%d steps)" % len(grow))
        check(all(abs(m["audioHz"] - 1791) < 5 for m in msgs if m["decoder"] == 0 and m["text"].startswith("GLAD")),
              "a message's audioHz is where its signal is")

        rx0, rx1 = text_of(c, 0, n), text_of(c, d1, n)
        check("OK2PDH PD1ADA +12 OPR GEERT\n" in rx0 and "OK2PDH PD1ADA R+12" in rx0 and "GLAD" not in rx0 and "599" not in rx0,
              "decoder 0's receive text: the messages at 1500 Hz, a line each, nothing from elsewhere: %r" % rx0)
        check("GLAD TO BE 1ST JTTY NAME ALAN ES QTH NOTTINGHAM BTU\n" in rx1 and "OK2PDH" not in rx1,
              "the second JTTY decoder's receive text: the message at 1790 Hz: %r" % rx1)
        rows = {}
        for e in c.events[n:]:
            if e.get("event") == "rx.channelText" and e.get("decoder") == 0:
                rows[e["channel"]] = rows.get(e["channel"], "") + e["text"]
        check(any("GLAD TO BE 1ST JTTY NAME ALAN" in t for t in rows.values()) and any("599 001" in t for t in rows.values())
              and any("OK2PDH PD1ADA +12 OPR GEERT" in t for t in rows.values()),
              "the signal browser has a row for each signal: %r" % rows)
        log("ok: JTTY in the engine: %d messages, %d browser rows, %.1f s for 48 s of audio with five decoders" % (len(msgs), len(rows), took))

        # ---- transmit (S6b)
        for d in [e["decoder"] for e in c.must("decoder.list")["decoders"] if e["decoder"] != 0]:
            c.must("decoder.destroy", decoder=d)
        work = os.path.join(A.work, "e2e-jtty")
        os.makedirs(work, exist_ok=True)
        r = c.must("tx.wav", text="CQ CQ DE SD1TEST SD1TEST K", path=os.path.join(work, "cq.wav"), overwrite=True)
        frames = (r["samples"] - r["sampleRate"] // 20) / (59 * 384)   # less the host's 50 ms tail
        check(r["sampleRate"] == 12000 and frames == int(frames) and 3 <= frames <= 6,
              "tx.wav: %s frames of JTTY at 12 kHz (%.2f s)" % (frames, r["seconds"]))

        open_radio(c, fake)
        c.must("tx.unlock")
        fake.start_recording()
        n = len(c.events)
        c.must("tx.start", stopWhenEmpty=False)
        time.sleep(3.0)                       # keyed with nothing to send: diddle
        c.must("tx.send", text="SD1RX DE SD1TEST ")
        time.sleep(2.5)
        c.must("tx.send", text="NAME IS ALAN QTH NOTTINGHAM")
        time.sleep(1.0)
        c.must("tx.stop", afterQueue=True)
        ev = wait_tx_end(c, 90, "the JTTY over to end", n)
        wait_ptt(fake, False, 5, "PTT off after the JTTY over")
        rec = fake.stop_recording()
        check(ev.get("reason") == "done" or ev.get("reason") == "stopped", "the over ended cleanly (%s)" % ev.get("reason"))
        check([e[1] for e in fake.ptt_log] == [True, False], "PTT on once and off once: %r" % fake.ptt_log)
        echo = "".join(j["text"] for j in c.events[n:] if j.get("event") == "rx.text" and j.get("channel") == "echo")
        check("<" not in echo and norm(echo) == "SD1RX DE SD1TEST NAME IS ALAN QTH NOTTINGHAM",
              "the echo is what the far end shows, diddle hidden: %r" % echo)
        recwav = os.path.join(work, "over.wav")
        secs = float_wav(recwav, rec)
        check(secs > 9, "%.1f s of the over reached the radio" % secs)

        # what the radio sent, played back into the engine
        c.command("audio.close")
        time.sleep(0.5)
        n = len(c.events)
        c.must("audio.open", source="wav", path=recwav, pace="fast")
        wait_for(c, lambda e: e.get("event") == "audio" and e.get("state") == "ended", 120, "the over's recording to end", n)
        time.sleep(1.0)
        got = [m["text"] for m in c.events[n:] if m.get("event") == "rx.message" and m.get("protocol") == "jtty"
               and m["decoder"] == 0 and m["fields"]["state"] != "growing"]
        check(norm(" ".join(got)) == norm(echo) and not any("<" in m["text"] for m in c.events[n:] if m.get("event") == "rx.message"),
              "decoded as echoed, diddle hidden: %r" % got)
        log("ok: a JTTY over: %.1f s, echo %r, decoded %r" % (secs, norm(echo), got))
        c.must("tx.abort")
    finally:
        eng.stop()
        fake.stop()


def main():
    global A
    ap = argparse.ArgumentParser()
    for name in ("engine", "decoder", "cli", "fake", "corpus", "work"):
        ap.add_argument("--" + name, required=True)
    ap.add_argument("--decoder-tests", dest="decoder_tests", default="", help="tests/image_check.py, for the test card")
    ap.add_argument("--wav8k", default="", help="the wav8k test helper (txmodes, Hell)")
    ap.add_argument("--shard", default="1/1", help="txmodes: K/N runs modes K, K+N, K+2N, ... of the list")
    ap.add_argument("test", choices=["protocol", "wav", "tci", "image", "flow", "v2", "tx", "watchdog", "safety", "txmodes", "iq", "iq_decoders", "decoders", "txpicture", "search", "import", "soundcard", "nbems", "spots", "extras", "jtty", "safety_queue", "soundcard_ptt", "nbems_guard", "tx_stage2", "robustness"])
    A = ap.parse_args()
    {"protocol": test_protocol, "wav": test_wav, "tci": test_tci, "image": test_image, "flow": test_flow, "v2": test_v2,
     "tx": test_tx, "watchdog": test_watchdog, "safety": test_safety, "txmodes": test_txmodes, "iq": test_iq, "iq_decoders": test_iq_decoders, "decoders": test_decoders,
     "txpicture": test_txpicture, "search": test_search, "import": test_import, "soundcard": test_soundcard, "nbems": test_nbems, "spots": lambda: (test_spots(), test_spots_browser()), "extras": test_extras, "jtty": test_jtty,
     "safety_queue": test_safety_queue, "soundcard_ptt": test_soundcard_ptt, "nbems_guard": test_nbems_guard, "tx_stage2": test_tx_stage2, "robustness": test_robustness}[A.test]()
    log("PASS")


if __name__ == "__main__":
    main()
