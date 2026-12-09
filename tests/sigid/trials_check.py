#!/usr/bin/env python3
"""trials_check.py -- SigID's trial decoders (sigid/trials.h) on look-alikes.

Sends each mode below with `modem_decode tx` at 1500 Hz, puts it in white
noise at the S/N given (in 2500 Hz, as tests/sweep.py), and runs
`sigid_scan --trials` over it. These are signals SigID alone leaves as
"X or Y"; the test passes when the trials name each one rightly and the
winner goes on decoding after its verdict (a "kept" line with more text).
It fails on any wrong verdict. Then it tries look-alike groups at 1500 Hz on
plain noise (`--trial-at`) and fails if any of them names a winner. First,
`sigid_scan --judge` on texts whose verdict is known: real text in English
and German, a weak station's garbled text, and decoders' junk.

    trials_check.py --scan build/sigid_scan --decoder build/modem_decode --workdir DIR
"""
import argparse, json, math, os, random, struct, subprocess, sys, wave

RATE = 8000
TEXT = ("CQ CQ de KC2RGW KC2RGW pse k. The quick brown fox jumps over the lazy dog "
        "0123456789. Name Chris, QTH FN30. 73 ")
# mode, S/N (dB in 2500 Hz, None: no noise), seconds of signal
CASES = [("MFSK16", 0, 60), ("OLIVIA-8/125", 0, 75), ("THORM", None, 80)]
NOISE_GROUPS = ["MFSK16,Cont-16/250", "OLIVIA-8/125,Cont-8/125", "THOR4,DOMEX4"]
# Texts and whether a decoder printing them may win (sigid/trials.cxx, judged).
JUDGE = [
    ("CQ CQ de KC2RGW KC2RGW pse k", True),
    ("+(NACKC2RGW PSE K. THE QUICK BROWN FOX KC2RGW", True),            # weak, garbled
    ("Guten Abend lieber Freund, hier ist Peter aus Wien, das Wetter ist kalt", True),
    ("QRZ? DE JA1XYZ JA1XYZ. TNX FER CALL OM. UR RST 559 559", True),
    ("ZA\x0c5E\rWaY]^S\x1152G\x10 ZA EE", False),                     # Olivia on noise
    ("S iu wor iathiozu\xba\nfbdnos  3 / yg aidn", False),               # MFSK128 on noise
    ("et h t idfiqare oict see agn de", False),
    ("x G\xa4'thn s, oGm1o\xbcez hweohozvOaPAk\xf4vta tSt\xdb 2esZH\xfao", False),
    ("K9TO ae V8UV de itn", False),                                      # calls seen once
]


def read_wav(path):
    with wave.open(path, "rb") as w:
        n = w.getnframes()
        data = struct.unpack("<%dh" % n, w.readframes(n))
    return [v / 32768.0 for v in data]


def write_wav(path, x):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(struct.pack("<%dh" % len(x), *[max(-32768, min(32767, int(round(v * 32767)))) for v in x]))


def mix(sig, snr, seed):
    """4 s of noise, the signal, 4 s of noise; RMS 0.1."""
    rng = random.Random(seed)
    px = sum(v * v for v in sig) / len(sig) if sig else 1.0
    var = 0.0 if snr is None else px * (RATE / 2) / (2500.0 * 10 ** (snr / 10.0))
    sd = math.sqrt(var) if var > 0 else 1e-4
    x = [0.0] * (4 * RATE) + list(sig) + [0.0] * (4 * RATE)
    x = [v + rng.gauss(0, sd) for v in x]
    rms = math.sqrt(sum(v * v for v in x) / len(x))
    return [v * 0.1 / rms for v in x]


def scan(a, path, extra):
    out = subprocess.run([a.scan] + extra + [path], capture_output=True, text=True, timeout=600)
    if out.returncode != 0:
        print(out.stderr)
        raise SystemExit("sigid_scan failed on %s" % path)
    return [json.loads(l) for l in out.stdout.splitlines() if l.startswith("{")]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scan", required=True)
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    a = ap.parse_args()
    os.makedirs(a.workdir, exist_ok=True)
    bad = 0
    for text, want in JUDGE:
        out = subprocess.run([a.scan, "--judge", text], capture_output=True, text=True, timeout=60)
        j = json.loads(out.stdout)
        ok = j["readsAsText"] == want
        print("judge %-5s %s: share %.2f evidence %.1f %r" % (want, "ok" if ok else "FAIL",
              j["share"], j["evidence"], text[:50]))
        bad += not ok
    for i, (mode, snr, secs) in enumerate(CASES):
        tx = os.path.join(a.workdir, "tx-%s.wav" % mode.replace("/", "_"))
        subprocess.run([a.decoder, "tx", mode, "1500", tx, TEXT * 3, "-maxtx", "900"],
                       check=True, capture_output=True, timeout=600)
        sig = read_wav(tx)[: secs * RATE]
        path = os.path.join(a.workdir, "%s.wav" % mode.replace("/", "_"))
        write_wav(path, mix(sig, snr, 11 + i))
        lines = scan(a, path, ["--trials"])
        judged = [t for t in lines if "trial" in t and not t["stopped"]]
        winners = [t["winner"] for t in judged if t["winner"]]
        wrong = [w for w in winners if w.upper() != mode.upper()]
        # The winner keeps decoding: at the end of the file it is still
        # running, with more text than it had at its verdict.
        kept = [k for k in lines if "kept" in k and k["mode"].upper() == mode.upper()]
        won_text = max((len(t["text"]) for t in judged if t["winner"]), default=0)
        goes_on = any(len(k["text"]) > won_text for k in kept)
        ok = winners and not wrong and goes_on
        print("%-14s S/N %-4s %s%s: %s" % (mode, "-" if snr is None else snr,
              "ok" if ok else "FAIL", "" if goes_on else " (winner not kept decoding)",
              "; ".join("%s after %.0f s (%s)" % (t["winner"] or "no winner", t["seconds"], t["detail"]) for t in judged)
              or "no trial judged"))
        bad += not ok
    noise = os.path.join(a.workdir, "noise.wav")
    write_wav(noise, mix([0.0] * (60 * RATE), 0, 99))
    for g in NOISE_GROUPS:
        trials = [t for t in scan(a, noise, ["--trial-at", "1500:" + g]) if "trial" in t]
        winners = [t["winner"] for t in trials if t["winner"]]
        print("noise %-26s %s: %s" % (g, "FAIL" if winners else "ok",
              "; ".join("%s (%s)" % (t["winner"] or "no winner", t["detail"]) for t in trials)))
        bad += bool(winners)
    print("FAIL" if bad else "PASS")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
