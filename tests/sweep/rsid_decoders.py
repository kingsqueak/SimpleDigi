#!/usr/bin/env python3
"""Decoders started for RSIDs (code review 2026-12-07, stage 9 item 2, the
RSID half): how well the engine's own decoder reads a station from its RSID,
against decoder 0 tuned to it; how soon; how much junk it prints after the
station stops; when and why it stops.

For each mode, S/N and trial: modem_decode sends the sweep's text with an
RSID at 1000 Hz; it goes into white noise (2 s before, 100 s after), scaled
to -20 dBFS. The engine plays it with decoder 0 in BPSK31 at 2500 Hz, RSID
on with wide search; rx.rsid, rx.rsidText and rx.rsidTextEnd are recorded.
The reference is modem_decode receiving the same file in that mode at
1000 Hz with the app's defaults (squelch 5, AFC): what switching gives.

    rsid_decoders.py --engine build/engine/simpledigi-engine \\
        --decoder build/modem_decode --cli clients/sdcli.py --out results.json
"""
import argparse, array, difflib, importlib.util, json, math, os, random, re, subprocess, sys, tempfile, time, wave

TEXT = ("CQ CQ de KC2RGW KC2RGW pse k. The quick brown fox jumps over the lazy dog "
        "0123456789. Name Chris, QTH FN30. 73")
UPPER = ("CONT", "MT63")
RATE = 8000
LEAD_S, TAIL_S = 2.0, 100.0
CARRIER = 1000


def read_wav(path):
    with wave.open(path, "rb") as w:
        assert w.getnchannels() == 1 and w.getsampwidth() == 2
        return w.getframerate(), [v / 32768.0 for v in array.array("h", w.readframes(w.getnframes()))]


def make_file(sig, snr_db, seed, path):
    rng = random.Random(seed)
    p = sum(v * v for v in sig) / len(sig)
    sd = math.sqrt(p / (10 ** (snr_db / 10.0)) / (2500.0 / 4000.0))
    x = [0.0] * int(LEAD_S * RATE) + sig + [0.0] * int(TAIL_S * RATE)
    x = [v + rng.gauss(0, sd) for v in x]
    k = 10 ** (-20 / 20.0) / math.sqrt(sum(v * v for v in x) / len(x))
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(array.array("h", [max(-32768, min(32767, int(round(v * k * 32767)))) for v in x]).tobytes())


def copy_of(mode, text):
    upper = any(mode.upper().startswith(u) for u in UPPER)
    ref = TEXT.upper() if upper else TEXT
    t = text.upper() if upper else text
    good = sum(b.size for b in difflib.SequenceMatcher(None, t, ref, autojunk=False).get_matching_blocks())
    return good / len(ref)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--engine", required=True)
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--cli", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--modes", default="BPSK63,MFSK16,MFSK32,OLIVIA-8/500,Cont-8/250,THOR16,DOMX16,MT63-1KS")
    ap.add_argument("--snrs", default="10,0,-5,-10")
    ap.add_argument("--trials", type=int, default=3)
    a = ap.parse_args()

    spec = importlib.util.spec_from_file_location("sdcli", a.cli)
    sd = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sd)
    work = tempfile.mkdtemp(prefix="rsid-dec-")
    cfg = os.path.join(work, "settings.json")
    eng = subprocess.Popen([a.engine, "--config", cfg, "--port", "0"], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    url = re.search(r"listening on (ws://\S+)", eng.stdout.readline().decode()).group(1)
    tokf = re.match(r"simpledigi-engine token file: (.+)$", eng.stdout.readline().decode().rstrip("\r\n")).group(1)
    c = sd.Client(url, token=open(tokf).read().strip(), err=open(os.devnull, "w"))
    c.pump(0.3)
    c.must("mode.set", mode="BPSK31")
    c.must("rx.set", carrierHz=2500)
    for k, v in (("modem.rsid", True), ("modem.rsidWideSearch", True), ("modem.rsid_decoders", True)):
        c.must("settings.set", key=k, value=v)

    results = []
    for mode in a.modes.split(","):
        tx = os.path.join(work, "tx.wav")
        subprocess.run([a.decoder, "tx", mode, str(CARRIER), tx, TEXT, "-rsid"], capture_output=True, check=True)
        _, sig = read_wav(tx)
        sig_end = LEAD_S + len(sig) / RATE
        for snr in [float(s) for s in a.snrs.split(",")]:
            for trial in range(a.trials):
                path = os.path.join(work, "f.wav")
                make_file(sig, snr, 1000 * trial + 7, path)
                ref = subprocess.run([a.decoder, "rx", mode, str(CARRIER), path], capture_output=True).stdout.decode("latin-1")
                c.must("audio.open", source="wav", path=path, pace="fast")
                running, t0, ev = False, None, []
                t_end = time.time() + 300
                while time.time() < t_end:
                    m = c.ws.recv(0.5)
                    if not m or m[0] != "text":
                        continue
                    j = json.loads(m[1])
                    e = j.get("event")
                    if e == "audio" and j.get("state") == "running":
                        running = True
                    if not running:
                        continue
                    if e == "audio.timeline" and j.get("reason") == "source":
                        t0 = j["timeMs"]
                    if e in ("rx.rsid", "rx.rsidText", "rx.rsidTextEnd"):
                        ev.append(j)
                    if e == "audio" and j.get("state") == "ended":
                        break
                rel = lambda j: round((j["timeMs"] - t0) / 1000.0, 2) if t0 else None
                rsids = [j for j in ev if j["event"] == "rx.rsid" and not j.get("endOfTransmission")]
                texts = [j for j in ev if j["event"] == "rx.rsidText"]
                ends = [j for j in ev if j["event"] == "rx.rsidTextEnd"]
                said = "".join(j["text"] for j in texts if rel(j) <= sig_end + 5)
                junk = sum(len(j["text"]) for j in texts if rel(j) > sig_end + 5)
                first = next((rel(j) for j in texts), None)
                r = {"mode": mode, "snr": snr, "trial": trial,
                     "rsid": [(x["mode"], x["audioHz"]) for x in rsids],
                     "stations": sorted({j["station"] for j in texts}),
                     "copy": round(copy_of(mode, said), 3), "ref_copy": round(copy_of(mode, ref), 3),
                     "first_text_s": round(first - LEAD_S, 2) if first is not None else None,
                     "junk_chars": junk,
                     "junk": "".join(j["text"] for j in texts if rel(j) > sig_end + 5)[:200],
                     "end": [(x["reason"], round(rel(x) - sig_end, 1)) for x in ends],
                     "said": said[:300]}
                results.append(r)
                print(json.dumps(r), flush=True)
                # the engine stops the decoder when the next file starts ("source")
    c.ws.close()
    eng.terminate()
    eng.wait(10)
    with open(a.out, "w") as f:
        json.dump(results, f, indent=1)


if __name__ == "__main__":
    main()
