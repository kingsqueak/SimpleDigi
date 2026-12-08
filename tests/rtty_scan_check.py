#!/usr/bin/env python3
"""The RTTY signal browser (modems/rtty/view_rtty), with its squelch as it
comes: it lists stations nearly as weak as the decoder reads them, and a
channel searches again 15 s after its signal goes (browser_keeps_text, as
fldigi-qt), keeping its text until VIEWERtimeout (300 s).

Stations are made with modem_decode tx and mixed into white noise; the mix
goes through modem_decode rx RTTY -scanclear, which prints a line
"scan <Hz>: <text>" for every row the browser showed (a row a different
station took over is printed as it was before that). Checked:

- a lone station near the noise is listed with most of what the decoder
  reads of it (before December 2026 the browser listed one only from about
  9 to 12 dB over the noise, while the decoder reads it 6 dB under), and
  four side by side 250 Hz apart each in its own row;
- FSK at another speed (75 baud RTTY, NAVTEX) is not read as RTTY;
- a station arriving in a slot 25 s after a 0.3 s blip opened a channel
  there is listed (before December 2026 the channel kept the slot for the
  whole 300 s without searching, and the station went unlisted however
  strong it was);
- the same after another station 60 Hz away in that slot has finished: the
  newcomer gets a row of its own, and the finished station's row keeps its
  text;
- a station that comes back where it was carries on in its own row;
- noise alone lists nothing, and six other modes and a carrier, 5 dB under
  the noise or 10 dB over it, only a few short rows.

Levels: a station's dB is its power against the noise in 2500 Hz.
"""
import argparse
import array
import math
import os
import random
import re
import subprocess
import sys
import wave

RATE = 8000
TEXT = ("CQ CQ CQ DE W1AW W1AW W1AW PSE K  THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG 0123456789 "
        "NOW IS THE TIME FOR ALL GOOD MEN TO COME TO THE AID OF THEIR COUNTRY  73 DE W1AW SK ")
OTHERS = [("BPSK31", 600), ("MFSK16", 1000), ("OLIVIA-8/500", 1500), ("DOMX16", 2100), ("CW", 2500), ("THOR22", 2800)]
failures = 0


def check(ok, what):
    global failures
    print(("ok: " if ok else "FAILED: ") + what)
    if not ok:
        failures += 1


def transmit(decoder, work, mode, freq, text):
    path = os.path.join(work, "%s_%d.wav" % (mode.replace("/", "_"), freq))
    subprocess.run([decoder, "tx", mode, str(freq), path, text], capture_output=True, check=True)
    w = wave.open(path)
    assert (w.getframerate(), w.getsampwidth(), w.getnchannels()) == (RATE, 2, 1), path
    a = array.array("h")
    a.frombytes(w.readframes(w.getnframes()))
    return [x / 32768.0 for x in a]


def mix(parts, secs, seed=1, carrier_db=None):
    """parts: (samples, start s, dB against the noise in 2500 Hz)."""
    n = int(secs * RATE)
    out = [0.0] * n
    for a, at, db in parts:
        g = 0.1 * 10 ** (db / 20.0) / math.sqrt(sum(x * x for x in a) / len(a))
        k0 = int(at * RATE)
        for k in range(min(len(a), n - k0)):
            out[k0 + k] += g * a[k]
    if carrier_db is not None:
        w = 2 * math.pi * 400 / RATE
        g = 0.1 * 10 ** (carrier_db / 20.0) * math.sqrt(2)
        for k in range(n):
            out[k] += g * math.sin(w * k)
    sigma = math.sqrt(0.1 ** 2 * (RATE / 2) / 2500.0)
    gauss = random.Random(seed).gauss
    return [x + gauss(0, sigma) for x in out]


def scan(decoder, work, name, samples, mode="RTTY"):
    path = os.path.join(work, name)
    s = 0.5 / max(abs(x) for x in samples)
    w = wave.open(path, "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes(array.array("h", [int(x * s * 32767) for x in samples]).tobytes())
    w.close()
    r = subprocess.run([decoder, "rx", mode, "1500", path, "-maxtext", "1e6", "-scanclear"],
                       capture_output=True, text=True, errors="replace")
    return [(int(m.group(1)), m.group(2).strip()) for m in re.finditer(r"^scan +(\d+) Hz: (.*)$", r.stderr, re.M)]


def match(t, text=TEXT):
    """How much of the text the row has: their longest common subsequence."""
    prev = [0] * (len(t) + 1)
    for ca in text:
        cur = [0]
        for j, cb in enumerate(t):
            cur.append(prev[j] + 1 if ca == cb else max(prev[j + 1], cur[j]))
        prev = cur
    return 100.0 * prev[-1] / len(text)


def show(rows):
    return [(hz, t[:16]) for hz, t in rows]


# A lone station: its S/N, the least share of the text its row must have.
# Measured on macOS (four noise seeds; the decoder tuned to it in brackets):
# -6 dB 91-95 % (97-99 %), -9 dB 68-79 % (76-82 %), -12 dB 25-42 % (34-43 %).
WEAK = [(-6, 80), (-9, 50), (-12, 15)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    A = ap.parse_args()
    os.makedirs(A.workdir, exist_ok=True)

    st = transmit(A.decoder, A.workdir, "RTTY", 1050, TEXT)
    for snr, least in WEAK:
        for seed in (1, 2):
            rows = scan(A.decoder, A.workdir, "weak.wav", mix([(st, 1, snr)], len(st) / RATE + 3, seed))
            near = [match(tx) for hz, tx in rows if abs(hz - 1050) <= 40]
            stray = [(hz, tx[:16]) for hz, tx in rows if abs(hz - 1050) > 40]
            check(len(near) == 1 and near[0] >= least,
                  "seed %d: a station %d dB under the noise is listed, in one row with at least %d%% of its text (%s)"
                  % (seed, -snr, least, ["%.0f%%" % m for m in near]))
            check(not stray, "seed %d: ... and nothing else (%r)" % (seed, stray))

    # Four stations 250 Hz apart, 6 dB under the noise (measured 87-94 %).
    calls = ["K1AA", "W2BB", "N3CC", "K4DD"]
    texts = [("CQ TEST %s %s " % (k, k)) * 8 for k in calls]
    four = [transmit(A.decoder, A.workdir, "RTTY", 800 + 250 * n, t) for n, t in enumerate(texts)]
    rows = scan(A.decoder, A.workdir, "four.wav", mix([(a, 1, -6) for a in four], max(len(a) for a in four) / RATE + 3))
    for n, t in enumerate(texts):
        f = 800 + 250 * n
        near = [match(tx, t) for hz, tx in rows if abs(hz - f) <= 40]
        check(len(near) == 1 and near[0] >= 75,
              "four stations side by side, 6 dB under the noise: the one at %d Hz has a row of its own with at least 75%% of its text (%s)"
              % (f, ["%.0f%%" % m for m in near]))

    # FSK of another speed on 170 Hz: the bits are not steady where a
    # 45 baud bit's middle is (measured: no row; before the test of how
    # steady they are, 100 to 150 characters in a minute).
    for name, mode, sets in [("75 baud RTTY", "RTTY", ["-set", "rtty_baud=4"]), ("NAVTEX", "NAVTEX", [])]:
        path = os.path.join(A.workdir, "fsk.wav")
        subprocess.run([A.decoder, "tx", mode, "1500", path, TEXT * 2, *sets], capture_output=True, check=True)
        w = wave.open(path)
        a = array.array("h")
        a.frombytes(w.readframes(w.getnframes()))
        a = [x / 32768.0 for x in a]
        for snr in (-5, 10):
            rows = scan(A.decoder, A.workdir, "fsk_mix.wav", mix([(a, 1, snr)], len(a) / RATE + 2))
            chars = sum(len(tx) for _, tx in rows)
            check(chars <= 30, "%s %+d dB against the noise: not read as 45 baud RTTY (%d characters: %r)" % (name, snr, chars, show(rows)))

    X = transmit(A.decoder, A.workdir, "RTTY", 1010, "DE K1ABC K")
    Y = transmit(A.decoder, A.workdir, "RTTY", 1070, TEXT)
    secs = len(Y) / RATE + 33
    t = range(int(0.3 * RATE))
    blip = [math.sin(2 * math.pi * 925 * k / RATE) + math.sin(2 * math.pi * 1095 * k / RATE) for k in t]

    for seed in (1, 2):
        # A 0.3 s blip shaped as RTTY's two tones opens the channel of the
        # 1000 Hz slot at 1010 Hz; a station arrives at 1070 Hz 28 s later.
        rows = scan(A.decoder, A.workdir, "blip.wav", mix([(blip, 2, 6), (Y, 30, 15)], secs, seed))
        near = [match(tx) for hz, tx in rows if abs(hz - 1070) <= 25]
        check(near and max(near) >= 50,
              "seed %d: a station arriving where a blip opened a channel 28 s before is listed with at least 50%% of its text (%s; rows %r)"
              % (seed, ["%.0f%%" % m for m in near], show(rows)))

        # Another station sends a few characters at 1010 Hz; 35 s after it
        # finished, one arrives at 1070 Hz in the same slot.
        rows = scan(A.decoder, A.workdir, "after.wav", mix([(X, 1, 10), (Y, 40, 15)], secs + 10, seed))
        near = [(match(tx), tx) for hz, tx in rows if abs(hz - 1070) <= 25]
        check(near and max(m for m, _ in near) >= 50,
              "seed %d: a station arriving 60 Hz from one that finished 35 s before is listed with at least 50%% of its text (%s; rows %r)"
              % (seed, ["%.0f%%" % m for m, _ in near], show(rows)))
        check(not any("ABC" in tx for _, tx in near),
              "seed %d: ... in a row of its own, not run on after the other's text (%r)" % (seed, show(rows)))
        old = [tx for hz, tx in rows if abs(hz - 1010) <= 25]
        check(len(old) <= 1 and all("ABC" in tx and "W1AW" not in tx for tx in old),
              "seed %d: ... and the finished station's row, if it was listed, keeps its own text (%r)" % (seed, show(rows)))

    # The same station back where it was 25 s after it stopped: one row.
    Y0 = transmit(A.decoder, A.workdir, "RTTY", 1010, TEXT)
    rows = scan(A.decoder, A.workdir, "back.wav", mix([(X, 1, 15), (Y0, 30, 15)], 30 + len(Y0) / RATE + 3))
    near = [tx for hz, tx in rows if abs(hz - 1010) <= 40]
    check(len(near) == 1 and "ABC" in near[0] and match(near[0]) >= 50,
          "a station back where it was 25 s later carries on in its own row (%r)" % show(rows))

    rows = scan(A.decoder, A.workdir, "noise.wav", mix([], 120))
    check(not rows, "two minutes of noise alone: nothing is listed (%r)" % show(rows))
    # Measured (macOS, numpy noise, 100 s, two seeds): no row 5 dB under
    # the noise or 10 dB over it (8 characters once, at -10 and -5 dB). The
    # browser of before December 2026: none 5 dB under (it listed nothing
    # so weak), 52 to 72 characters 10 dB over.
    sigs = [transmit(A.decoder, A.workdir, m, f, TEXT * 2) for m, f in OTHERS]
    for snr in (-5, 10):
        rows = scan(A.decoder, A.workdir, "others.wav", mix([(a, 1, snr) for a in sigs], 100, carrier_db=snr))
        chars = sum(len(tx) for _, tx in rows)
        check(chars <= 60, "six other modes and a carrier, %+d dB against the noise: at most a few short rows (%d characters: %r)" % (snr, chars, show(rows)))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
