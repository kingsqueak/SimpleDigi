#!/usr/bin/env python3
"""The CW scanner (modems/cw/view_cw), which feeds the signal browser.

Morse stations are made with modem_decode tx, each at its own frequency,
speed, level and start time, and mixed into white noise. The mix goes through
modem_decode rx CW, which prints a line "scan <Hz>: <text>" for every row the
scanner showed. Checked:

- with little noise every station is listed once, with its whole text from
  the first character, whatever its speed (12 to 40 words a minute);
- with more noise the stronger stations still are, and nothing is listed
  where there is no station;
- noise alone lists nothing, and neither does a steady carrier;
- a weak station, 5 dB under the noise while its key is down (about 8.5 dB
  under on average), is listed with most of its text: the channels' narrow
  filters (the scanner before them listed nothing this weak).

Levels: a station's "dB" is its key-down power against the noise in 2500 Hz.
"""
import argparse
import array
import difflib
import math
import os
import random
import re
import subprocess
import sys
import wave

RATE = 8000
# frequency Hz, words a minute, text, start s, level dB under the strongest
STATIONS = [
    (450, 12, "CQ CQ DE W1AW W1AW K", 2.0, 0),
    (700, 20, "CQ TEST K1ABC K1ABC TEST", 3.0, -6),
    (900, 28, "DL1XYZ DE G4ABC 5NN 5NN TU 73", 1.5, 0),
    (1150, 35, "CQ CQ CQ DE JA1ZZZ JA1ZZZ JA1ZZZ PSE K", 4.0, -10),
    (1400, 18, "VE3ABC DE N0CALL UR 599 599 BK", 2.5, -3),
    (2300, 40, "TEST PY2AA PY2AA TEST PY2AA", 5.0, 0),
    (2600, 25, "R R TU 73 DE OH8X OH8X SK", 6.0, -15),
]
WEAK_TEXT = "CQ CQ CQ DE W1AW W1AW W1AW PSE K"
failures = 0


def check(ok, what):
    global failures
    print(("ok: " if ok else "FAILED: ") + what)
    if not ok:
        failures += 1


def transmit(decoder, work, i, freq, wpm, text):
    path = os.path.join(work, "station%d.wav" % i)
    subprocess.run([decoder, "tx", "CW", str(freq), path, text, "-set", "CWspeed=%g" % wpm], capture_output=True, check=True)
    w = wave.open(path)
    assert (w.getframerate(), w.getsampwidth(), w.getnchannels()) == (RATE, 2, 1), path
    a = array.array("h")
    a.frombytes(w.readframes(w.getnframes()))
    return a


def mix(signals, secs, snr_db, carrier_hz=0, seed=1):
    """signals: (samples, start s, dB). The 0 dB level is 0.1 of full scale."""
    n = int(secs * RATE)
    out = [0.0] * n
    for a, start, rel in signals:
        g = 0.1 * 10 ** (rel / 20.0) / (max(abs(x) for x in a) or 1)
        o = int(start * RATE)
        for k in range(min(len(a), n - o)):
            out[o + k] += g * a[k]
    if carrier_hz:
        w = 2 * math.pi * carrier_hz / RATE
        for k in range(n):
            out[k] += 0.1 * math.sin(w * k)
    sigma = math.sqrt(0.1 ** 2 / 2 / 10 ** (snr_db / 10.0) * (RATE / 2) / 2500.0)
    gauss = random.Random(seed).gauss
    for k in range(n):
        out[k] += gauss(0, sigma)
    return out


def scan(decoder, work, name, samples):
    path = os.path.join(work, name)
    w = wave.open(path, "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes(array.array("h", [max(-32767, min(32767, int(x * 32767))) for x in samples]).tobytes())
    w.close()
    r = subprocess.run([decoder, "rx", "CW", "1500", path, "-maxtext", "1e6"], capture_output=True, text=True)
    return [(int(m.group(1)), m.group(2).strip()) for m in re.finditer(r"^scan +(\d+) Hz: (.*)$", r.stderr, re.M)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    A = ap.parse_args()
    os.makedirs(A.workdir, exist_ok=True)
    made = [(transmit(A.decoder, A.workdir, i, f, wpm, text), start, rel) for i, (f, wpm, text, start, rel) in enumerate(STATIONS)]

    for snr, floor_db in ((30, -99), (10, -3)):
        rows = scan(A.decoder, A.workdir, "mix%d.wav" % snr, mix(made, 40, snr))
        for f, wpm, text, start, rel in STATIONS:
            mine = [t for hz, t in rows if abs(hz - f) <= 15]
            if rel >= floor_db:
                check(mine == [text], "noise %d dB down: the station at %d Hz, %d WPM, %+d dB is listed once with its whole text (%r)" % (snr, f, wpm, rel, mine))
            else:
                check(len(mine) <= 1, "noise %d dB down: the weak station at %d Hz has at most one row (%r)" % (snr, f, mine))
        stray = [r for r in rows if not any(abs(r[0] - f) <= 15 for f, *_ in STATIONS)]
        check(not stray, "noise %d dB down: nothing is listed where no station is (%r)" % (snr, stray))

    weak = transmit(A.decoder, A.workdir, 9, 1000, 18, WEAK_TEXT)
    for seed in (1, 2, 3):
        rows = scan(A.decoder, A.workdir, "weak%d.wav" % seed, mix([(weak, 2.0, 0)], 40, -5, seed=seed))
        mine = [t for hz, t in rows if abs(hz - 1000) <= 15]
        got = max((sum(b.size for b in difflib.SequenceMatcher(None, t, WEAK_TEXT, autojunk=False).get_matching_blocks())
                   for t in mine), default=0) / len(WEAK_TEXT)
        check(len(mine) == 1 and got >= 0.8, "a station 5 dB under the noise (noise seed %d): one row, %.0f %% of its text (%r)" % (seed, 100 * got, mine))
        stray = [r for r in rows if abs(r[0] - 1000) > 15]
        check(not stray, "beside the weak station (noise seed %d): nothing else is listed (%r)" % (seed, stray))

    rows = scan(A.decoder, A.workdir, "noise.wav", mix([], 120, 10))
    check(not rows, "two minutes of noise alone: nothing is listed (%r)" % rows)
    rows = scan(A.decoder, A.workdir, "carrier.wav", mix([], 60, 10, carrier_hz=1000))
    check(not rows, "a steady carrier in noise: not listed (%r)" % rows)
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
