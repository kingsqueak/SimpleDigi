#!/usr/bin/env python3
"""The CW decoder's narrow filter that finds and follows the station
(modems/cw/cw_rx.h; code review 2026-12-07, stage 9 item 4).

One Morse station is made with modem_decode tx and mixed into white noise at
a level the 150 Hz filter alone cannot read, then decoded with modem_decode rx
CW tuned near it. Checked:

- tuned 40 Hz off an 18 WPM station, the decoder moves onto it (the "final
  frequency" modem_decode prints is the station's) and copies it; with the
  narrow filter off (CWnarrow=0) the same recording copies poorly, so the
  test is of the narrow filter;
- a 30 WPM and a 12 WPM station tuned on are copied (the filter follows the
  speed both ways);
- a steady carrier stronger than the station, 60 Hz from it, is not taken
  for it;
- noise alone does not move the decoder.

Levels: "dB" is the station's key-down power against the noise in 2500 Hz.
Fixed seeds: the same every run.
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
TEXT = "CQ CQ DE W1AW W1AW PSE K THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG 73"
failures = 0


def check(ok, what):
    global failures
    print(("ok: " if ok else "FAILED: ") + what)
    if not ok:
        failures += 1


def transmit(decoder, work, freq, wpm):
    path = os.path.join(work, "tx-%d-%d.wav" % (freq, wpm))
    subprocess.run([decoder, "tx", "CW", str(freq), path, TEXT, "-set", "CWspeed=%g" % wpm],
                   capture_output=True, check=True)
    w = wave.open(path)
    assert (w.getframerate(), w.getsampwidth(), w.getnchannels()) == (RATE, 2, 1), path
    a = array.array("h")
    a.frombytes(w.readframes(w.getnframes()))
    return a


def write(path, x):
    peak = max(1e-9, max(abs(v) for v in x))
    g = 0.5 * 32767 / peak
    a = array.array("h", (int(round(v * g)) for v in x))
    w = wave.open(path, "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(RATE)
    w.writeframes(a.tobytes())
    w.close()


def recording(path, sig, snr_db, carrier=None, seed=1, lead=2.0, trail=3.0):
    """sig: samples or None (noise alone); carrier: (Hz, dB over the station)."""
    rnd = random.Random(seed)
    n0, n1 = int(lead * RATE), int(trail * RATE)
    n = n0 + (len(sig) if sig else 10 * RATE) + n1
    x = [0.0] * n
    amp = 0.1
    if sig:
        peak = max(abs(v) for v in sig) or 1
        for i, v in enumerate(sig):
            x[n0 + i] = amp * v / peak
    if carrier:
        hz, db = carrier
        a = amp * 10 ** (db / 20)
        for i in range(n):
            x[i] += a * math.sin(2 * math.pi * hz * i / RATE)
    # key-down power amp^2/2 against white noise over 0-4000 Hz: snr_db in 2500 Hz
    sigma = math.sqrt((amp * amp / 2) / 10 ** (snr_db / 10) * (RATE / 2) / 2500)
    for i in range(n):
        x[i] += rnd.gauss(0, sigma)
    write(path, x)


def decode(decoder, path, tune, *extra):
    r = subprocess.run([decoder, "rx", "CW", str(tune), path] + list(extra), capture_output=True, text=True,
                       errors="replace", timeout=120)
    lines = [l for l in r.stdout.splitlines() if l.strip()]
    m = re.search(r"final frequency ([0-9.]+) Hz", r.stdout + r.stderr)
    return (lines[-1] if lines else ""), (float(m.group(1)) if m else None)


def copy(text):
    m = difflib.SequenceMatcher(None, TEXT, text.upper(), autojunk=False)
    return sum(b.size for b in m.get_matching_blocks()) / len(TEXT)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    a = ap.parse_args()
    os.makedirs(a.workdir, exist_ok=True)
    rec = os.path.join(a.workdir, "rec.wav")

    # 18 WPM, 40 Hz off where tuned, too weak for 150 Hz
    recording(rec, transmit(a.decoder, a.workdir, 1540, 18), -4.0, seed=1)
    text, f = decode(a.decoder, rec, 1500)
    check(copy(text) >= 0.85, "18 WPM tuned 40 Hz off: copied %.0f %%: %s" % (100 * copy(text), text))
    check(f is not None and abs(f - 1540) <= 3, "it moved onto the station: final frequency %s Hz" % f)
    text, f = decode(a.decoder, rec, 1500, "-set", "CWnarrow=0")
    check(copy(text) < 0.6, "with the narrow filter off the same copies poorly: %.0f %%" % (100 * copy(text)))

    # the speed followed, faster and slower than where it starts (at 30 WPM
    # the first words go while the tracking climbs from 18, as they always
    # did: the text is short, so that is some 15 %)
    for wpm, need in ((30, 0.7), (12, 0.85)):
        recording(rec, transmit(a.decoder, a.workdir, 1500, wpm), -4.0, seed=2)
        text, f = decode(a.decoder, rec, 1500)
        check(copy(text) >= need, "%d WPM: copied %.0f %%: %s" % (wpm, 100 * copy(text), text))

    # a steady carrier 6 dB over the station, 60 Hz from it
    recording(rec, transmit(a.decoder, a.workdir, 1500, 18), -5.0, carrier=(1560, 6.0), seed=3)
    text, f = decode(a.decoder, rec, 1500)
    check(f is not None and abs(f - 1500) <= 3, "a steady carrier is not taken for the station: final frequency %s Hz" % f)
    check(copy(text) >= 0.85, "and the station is copied: %.0f %%: %s" % (100 * copy(text), text))

    # noise alone
    recording(rec, None, 0.0, seed=4)
    text, f = decode(a.decoder, rec, 1500)
    check(f is not None and abs(f - 1500) < 1, "noise alone does not move the decoder: final frequency %s Hz" % f)

    print("%d failed" % failures if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
