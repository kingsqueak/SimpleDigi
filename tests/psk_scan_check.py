#!/usr/bin/env python3
"""The PSK signal browser (modems/psk/viewpsk), with its squelch as it comes.

Stations are made with modem_decode tx and mixed into white noise; the mix
goes through modem_decode rx, which prints a line "scan <Hz>: <text>" for
every row the browser showed. Checked, in BPSK31, BPSK63, QPSK31, PSK125R,
QPSK63 and BPSK125:

- a station near the noise is listed with most of its text, nearly as weak
  as the decoder itself reads it (before December 2026 the browser listed
  BPSK31 only down to -10 dB, and the other modes hardly at all there);
- other modes (RTTY, MFSK16, Olivia, DominoEX, CW, THOR and a carrier) are
  read as PSK only in a few short rows (LIMIT; without the envelope test,
  about a thousand characters of nonsense from them at +10 dB in BPSK31);
- noise alone lists nothing.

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
TEXT = ("CQ CQ CQ DE W1AW W1AW W1AW PSE K  the quick brown fox jumps over the lazy dog 0123456789 "
        "NOW IS THE TIME FOR ALL GOOD MEN TO COME TO THE AID OF THEIR COUNTRY  73 DE W1AW SK ")
OTHERS = [("RTTY", 600), ("MFSK16", 1000), ("OLIVIA-8/500", 1500), ("DOMX16", 2100), ("CW", 2500), ("THOR22", 2800)]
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


def mix(signals, secs, snr_db, carrier_hz=0, seed=1):
    """Each signal at snr_db against the noise in 2500 Hz, from 1 s in."""
    n = int(secs * RATE)
    out = [0.0] * n
    for a in signals:
        g = 0.1 / math.sqrt(sum(x * x for x in a) / len(a))
        for k in range(min(len(a), n - RATE)):
            out[RATE + k] += g * a[k]
    if carrier_hz:
        w = 2 * math.pi * carrier_hz / RATE
        for k in range(n):
            out[k] += 0.1 * math.sin(w * k)
    sigma = math.sqrt(0.1 ** 2 / 10 ** (snr_db / 10.0) * (RATE / 2) / 2500.0)
    gauss = random.Random(seed).gauss
    return [x + gauss(0, sigma) for x in out]


def scan(decoder, work, name, samples, mode="BPSK31"):
    path = os.path.join(work, name)
    s = 0.5 / max(abs(x) for x in samples)
    w = wave.open(path, "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes(array.array("h", [int(x * s * 32767) for x in samples]).tobytes())
    w.close()
    r = subprocess.run([decoder, "rx", mode, "2950", path, "-maxtext", "1e6"], capture_output=True, text=True, errors="replace")
    return [(int(m.group(1)), m.group(2).strip()) for m in re.finditer(r"^scan +(\d+) Hz: (.*)$", r.stderr, re.M)]


def match(t, text=TEXT):
    """How much of the text the row has: their longest common subsequence.
    (difflib's matching blocks lined a repeat of the text up with the wrong
    copy and counted a near-perfect row as a third.)"""
    prev = [0] * (len(t) + 1)
    for ca in text:
        cur = [0]
        for j, cb in enumerate(t):
            cur.append(prev[j] + 1 if ca == cb else max(prev[j + 1], cur[j]))
        prev = cur
    return 100.0 * prev[-1] / len(text)


# mode, frequency, S/N, the least share of the text its best row must have,
# and the text's repeats (a fast mode's text is over before the browser has
# found it, settled its DCD and, for PSK-R, filled its deinterleaver).
# Measured on Linux: BPSK31 98/90, BPSK63 84 and 60, QPSK31 92, PSK125R
# 100 and 94, QPSK63 91 and 50, BPSK125 87 and 70.
WEAK = [
    ("BPSK31", 1000, -8, 85, 1), ("BPSK31", 1000, -12, 50, 1),
    ("BPSK31", 1550, -8, 85, 1), ("BPSK31", 1550, -12, 50, 1),
    ("BPSK63", 1000, -10, 60, 1), ("BPSK63", 1000, -12, 40, 1),
    ("QPSK31", 1000, -10, 60, 1), ("QPSK31", 1000, -12, 60, 1), ("QPSK31", 1000, -14, 15, 1),
    ("QPSK125", 1000, -8, 30, 3),
    ("PSK125R", 1000, -8, 80, 3), ("PSK125R", 1000, -10, 75, 3),
    ("QPSK63", 1000, -8, 75, 3), ("QPSK63", 1000, -10, 35, 3), ("QPSK63", 1000, -12, 10, 3),
    ("BPSK125", 1000, -6, 70, 3), ("BPSK125", 1000, -8, 50, 3),
]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    A = ap.parse_args()
    os.makedirs(A.workdir, exist_ok=True)

    for mode, f, snr, least, reps in WEAK:
        text = TEXT * reps
        st = transmit(A.decoder, A.workdir, mode, f, text)
        secs = len(st) / RATE + 2
        rows = scan(A.decoder, A.workdir, "weak.wav", mix([st], secs, snr), mode)
        near = [match(t, text) for hz, t in rows if abs(hz - f) <= 40]
        stray = [(hz, t[:20]) for hz, t in rows if abs(hz - f) > 40]
        check(near and max(near) >= least,
              "%s at %d Hz, %d dB under the noise: listed with at least %d%% of its text (rows: %s)" % (mode, f, -snr, least, ["%.0f%%" % m for m in near]))
        check(not stray, "%s at %d Hz, %d dB under the noise: nothing else is listed (%r)" % (mode, f, -snr, stray))

    others = [transmit(A.decoder, A.workdir, m, f, TEXT * 2) for m, f in OTHERS]
    weak_mix = mix(others, 100, -5, carrier_hz=400)
    strong_mix = mix(others, 100, 10, carrier_hz=400)
    noise = mix([], 120, 10)
    # The most characters other modes may make in 100 s, 5 dB under the
    # noise and 10 dB over it, about half as many again as measured on Linux:
    # BPSK31 19 and 371, BPSK63 118 and 207, QPSK31 7 and 22, PSK125R 69 and
    # 17, QPSK63 0 and 45, BPSK125 622 and 221 (as wide as two of their tones,
    # and two tones 125 Hz apart are what its idle looks like). Short rows of
    # nonsense: a channel searches again 15 s after its signal goes
    # (browser_keeps_text), so it may take them more than once. With each
    # channel reading against the carrier (PSKcoherent, 2026-12-09) the one row
    # on the 400 Hz carrier and RTTY's lower tone (BPSK125 and PSK125R) prints
    # more of its nonsense: PSK125R 135 and BPSK125 421 there; no more rows.
    # Reading the last 4 s again when a channel takes a station
    # (VPSK_REPLAY_S, 2026-12-09), QPSK31 at +10 dB read 162 on Linux and 29 on
    # the Mac, whose other modes come out a little different: one mix's luck.
    # Over six noise seeds it read 580 characters in all, against 508 before.
    LIMIT = {"BPSK31": (40, 500), "BPSK63": (180, 320), "QPSK31": (20, 250), "PSK125R": (200, 60),
             "QPSK63": (15, 80), "BPSK125": (900, 640), "QPSK125": (400, 150)}
    for mode, (lw, ls) in LIMIT.items():
        rows = scan(A.decoder, A.workdir, "others_weak.wav", weak_mix, mode)
        chars = sum(len(t) for _, t in rows)
        check(chars <= lw,
              "%s: six other modes and a carrier, 5 dB under the noise: at most %d characters read as PSK (%d: %r)" % (mode, lw, chars, [(hz, t[:20]) for hz, t in rows]))
        rows = scan(A.decoder, A.workdir, "others_strong.wav", strong_mix, mode)
        chars = sum(len(t) for _, t in rows)
        check(chars <= ls, "%s: six other modes and a carrier, 10 dB over the noise: at most a few short rows (%d characters: %r)" % (mode, chars, [(hz, t[:16]) for hz, t in rows]))
        rows = scan(A.decoder, A.workdir, "noise.wav", noise, mode)
        check(not rows, "%s: two minutes of noise alone: nothing is listed (%r)" % (mode, rows))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
