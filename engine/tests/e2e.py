#!/usr/bin/env python3
"""e2e.py -- end-to-end tests of simpledigi-engine.

    e2e.py --engine BIN --decoder modem_decode --cli sdcli.py --fake tci_fake.py
           --corpus DIR --work DIR  protocol | wav | tci

protocol  greeting, commands, errors, settings file, spectrum frames, history
wav       corpus recordings through the engine's WAV source; the text the
          command-line client prints must equal what modem_decode prints
tci       a corpus recording played by the fake TCI server in real time; the
          text the command-line client prints must match modem_decode's

Every test starts its own engine on a free loopback port with a settings
file of its own under --work. Nothing here can reach a radio: the engine is
receive only, and the only TCI server is the fake one on 127.0.0.1.
"""
import argparse, difflib, importlib.util, json, os, re, socket, subprocess, sys, tempfile, threading, time

A = None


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


def reference(mode, carrier, wav):
    r = subprocess.run([A.decoder, "rx", mode, str(carrier), wav], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=120)
    if r.returncode != 0:
        fail("modem_decode failed for " + mode)
    return norm(r.stdout.decode("utf-8", "replace"))


class Engine:
    def __init__(self, name):
        self.config = os.path.join(A.work, "e2e-%s-settings.json" % name)
        if os.path.exists(self.config):
            os.remove(self.config)
        self.start()

    def start(self):
        self.proc = subprocess.Popen([A.engine, "--config", self.config, "--port", "0"],
                                     stdout=subprocess.PIPE, stderr=sys.stderr)
        line = self.proc.stdout.readline().decode()
        m = re.search(r"listening on (ws://\S+)", line)
        if not m:
            fail("the engine did not start: %r" % line)
        self.url = m.group(1)
        log("engine at " + self.url)

    def stop(self):
        if self.proc.poll() is None:
            self.proc.terminate()
        try:
            self.proc.wait(10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            fail("the engine did not stop")

    def wait_exit(self):
        try:
            return self.proc.wait(10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            fail("the engine did not exit after engine.quit")


def cli(url, *args, timeout=120):
    """Run the command-line client; return what it printed on stdout."""
    r = subprocess.run([sys.executable, A.cli, "--url", url] + list(args),
                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
    out, err = r.stdout.decode("utf-8", "replace"), r.stderr.decode("utf-8", "replace")
    if r.returncode != 0:
        fail("sdcli %s exited %d: %s" % (" ".join(args), r.returncode, err[-2000:]))
    return out, err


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
        levels = [json.loads(l.split("] ", 1)[1]) for l in err.splitlines() if l.startswith("[audio.level]")]
        check(len(levels) >= 10 and all(not l["clipping"] for l in levels[:15]) and -20 < levels[3]["rmsDbfs"] < 0,
              "audio.level once a second, not clipping (%d reports, rms %.1f dBFS)" % (len(levels), levels[3]["rmsDbfs"] if len(levels) > 3 else 0))

        # the saved source comes back when the engine restarts
        state, _ = cli(eng.url, "--state")
        check(json.loads(state)["audio"]["source"] == "tci", "state shows the tci source")
        cli(eng.url, "--no-watch", "--quit-engine")
        check(eng.wait_exit() == 0, "engine.quit stops the engine with status 0")
        saved = json.load(open(eng.config))
        check(saved["engine"]["audioSource"] == "tci" and saved["engine"]["tciPort"] == port and saved["engine"]["mode"] == mode
              and saved["engine"]["carrierHz"] == carrier, "settings file holds the source, mode and carrier")
        eng.start()
        time.sleep(2.0)
        st = json.loads(cli(eng.url, "--state")[0])
        check(st["audio"]["source"] == "tci" and st["audio"]["state"] == "running" and st["mode"]["mode"] == mode
              and st["rx"]["carrierHz"] == carrier, "after a restart the engine is back on TCI in the saved mode")
    finally:
        eng.stop()
        fake.terminate()
        fake.wait(10)
    time.sleep(0.2)
    # receive only: the fake logs "trx on" if it is ever asked to transmit
    check(not any("trx" in l for l in fake_log), "the engine sent no trx command to the TCI server")
    check(any("client connected" in l for l in fake_log), "the fake TCI server saw the engine connect")


def test_protocol():
    sd = load_client_module()
    rows = manifest()
    eng = Engine("protocol")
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

        c = sd.Client(eng.url, err=open(os.devnull, "w"))
        c.pump(0.3)
        h = c.hello
        check(h and h["protocol"] == "simpledigi" and h["version"] == 1 and "rx" in h["capabilities"]
              and "tx" not in h["capabilities"], "hello: protocol simpledigi, version 1, capabilities without tx")
        st = c.must("state.get")["state"]
        check(all(k in st for k in ("mode", "rx", "audio", "rig", "tx")) and st["tx"] == {"locked": True, "state": "rx"},
              "state has mode, rx, audio, rig, tx; transmit is locked")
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
        check(err_of("mode.set", mode="RTTY", decoder=1) == "out_of_range", "decoder 1 -> out_of_range (one decoder)")
        check(err_of("ping", decoder=0) is None, "decoder 0 is accepted")
        check(isinstance(h.get("clientId"), int), "hello gives this client its id")
        check(err_of("stream.set", events=["rx.text"]) == "not_implemented", "choosing events per client -> not_implemented")
        check(err_of("settings.set", key="modem.rtty_shift", value=2.5) == "bad_request", "a fractional value for an int setting -> bad_request")
        for cmd in ("tx.unlock", "tx.lock", "tx.send", "tx.start", "tx.stop", "tx.abort", "tx.tune", "rig.set",
                    "decoder.create", "decoder.destroy", "decoder.list", "audio.buffer", "audio.export", "auth"):
            if err_of(cmd) != "not_implemented":
                fail(cmd + " should answer not_implemented")
        log("ok: every tx.* command, rig.set and the reserved decoder.*, audio.buffer, audio.export, auth answer not_implemented")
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
        check(len(lst) > 10 and all(set(e) >= {"key", "type", "value", "default", "doc"} for e in lst),
              "settings.list modem.rtty_: %d settings with type, default and description" % len(lst))
        c.must("settings.save")
        saved = json.load(open(eng.config))
        check(saved["modem"] == {"rtty_shift": 5}, "the settings file holds only the value that differs from its default")
        c.must("settings.set", key="modem.rtty_shift", value=3)

        # two clients: a change made by one is an event for both
        c2 = sd.Client(eng.url, err=open(os.devnull, "w"))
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
                ended = j.get("event") == "audio" and j.get("state") == "ended"
        check(ended, "audio event 'ended' after the recording")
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
        hist = c.must("rx.history", maxChars=10)
        check(hist["offset"] + len(hist["text"]) == pos and text.endswith(hist["text"]), "rx.history gives the stream offset of what it returns")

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
        c = sd.Client(eng.url, err=open(os.devnull, "w"))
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
                if j.get("event") == "rx.rsid":
                    heard.append(j)
                ended = j.get("event") == "audio" and j.get("state") == "ended"
        check(len(heard) == 1 and heard[0]["mode"] == "MFSK16" and abs(heard[0]["audioHz"] - 1500) <= 3 and heard[0]["switchRequested"],
              "rx.rsid: MFSK16 heard at 1500 Hz while decoding BPSK31; the engine reports, it does not switch")
        check(c.must("state.get")["state"]["mode"]["mode"] == "BPSK31", "the mode is still BPSK31")
    finally:
        eng.stop()


def main():
    global A
    ap = argparse.ArgumentParser()
    for name in ("engine", "decoder", "cli", "fake", "corpus", "work"):
        ap.add_argument("--" + name, required=True)
    ap.add_argument("--decoder-tests", dest="decoder_tests", default="", help="tests/image_check.py, for the test card")
    ap.add_argument("test", choices=["protocol", "wav", "tci", "image"])
    A = ap.parse_args()
    {"protocol": test_protocol, "wav": test_wav, "tci": test_tci, "image": test_image}[A.test]()
    log("PASS")


if __name__ == "__main__":
    main()
