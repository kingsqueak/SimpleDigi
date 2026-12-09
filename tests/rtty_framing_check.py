#!/usr/bin/env python3
"""The RTTY receiver that finds whole characters (modems/rtty/rtty_framer.h;
code review 2026-12-07, stage 9 item 4, IQ#9).

RTTY stations are made with modem_decode tx, mixed into white noise and
decoded with modem_decode rx RTTY. Checked:

- a weak 45.45 baud station is copied better than with the setting off
  (rtty_framing=0, fldigi's receiver), over three noise seeds, so the test is
  of the new receiver;
- a station 30 Hz off where tuned is pulled in and copied from its first
  words (fldigi's AFC limit drops such a reading; the new path takes it at
  the limit);
- a station sending 1 or 2 stop bits where 1.5 are set, one pausing between
  its overs, and one at 75 baud 850 Hz are copied whole;
- noise alone prints little (squelch at its default).

Levels: "dB" is the station's power against the noise in 2500 Hz. Fixed
seeds: the same every run.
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
TEXT = "CQ CQ DE W1AW W1AW PSE K THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG 0123456789 73"
failures = 0


def check(ok, what):
    global failures
    print(("ok: " if ok else "FAILED: ") + what)
    if not ok:
        failures += 1


def transmit(decoder, work, freq, text, *sets):
    path = os.path.join(work, "tx.wav")
    args = [decoder, "tx", "RTTY", str(freq), path, text]
    for s in sets:
        args += ["-set", s]
    subprocess.run(args, capture_output=True, check=True)
    w = wave.open(path)
    assert (w.getframerate(), w.getsampwidth(), w.getnchannels()) == (RATE, 2, 1), path
    a = array.array("h")
    a.frombytes(w.readframes(w.getnframes()))
    return list(a)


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


def recording(path, sig, snr_db, seed=1, lead=3.0, trail=3.0):
    """sig: samples or None (noise alone, 60 s)."""
    rnd = random.Random(seed)
    n0, n1 = int(lead * RATE), int(trail * RATE)
    n = n0 + (len(sig) if sig else 60 * RATE) + n1
    x = [0.0] * n
    amp = 0.1
    if sig:
        peak = max(abs(v) for v in sig) or 1
        for i, v in enumerate(sig):
            x[n0 + i] = amp * v / peak
    # constant envelope: power amp^2/2 against white noise over 0-4000 Hz,
    # snr_db in 2500 Hz
    sigma = math.sqrt((amp * amp / 2) / 10 ** (snr_db / 10) * (RATE / 2) / 2500)
    for i in range(n):
        x[i] += rnd.gauss(0, sigma)
    write(path, x)


def decode(decoder, path, tune, *sets):
    args = [decoder, "rx", "RTTY", str(tune), path]
    for s in sets:
        args += ["-set", s]
    r = subprocess.run(args, capture_output=True, text=True, errors="replace", timeout=120)
    lines = [l for l in r.stdout.splitlines()
             if l.strip() and not re.match(r"(scan |clip end|final frequency|UI hook)", l)]
    m = re.search(r"final frequency ([0-9.]+) Hz", r.stdout + r.stderr)
    return " ".join(lines), (float(m.group(1)) if m else None)


def copy(text, want=TEXT):
    m = difflib.SequenceMatcher(None, want, " ".join(text.upper().split()), autojunk=False)
    return sum(b.size for b in m.get_matching_blocks()) / len(want)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    a = ap.parse_args()
    os.makedirs(a.workdir, exist_ok=True)
    rec = os.path.join(a.workdir, "rec.wav")
    sig = transmit(a.decoder, a.workdir, 1500, TEXT)

    # weak: three seeds, the new receiver against fldigi's
    new = old = 0.0
    for seed in (1, 2, 3):
        recording(rec, sig, -11.0, seed=seed)
        new += copy(decode(a.decoder, rec, 1500)[0]) / 3
        old += copy(decode(a.decoder, rec, 1500, "rtty_framing=0")[0]) / 3
    check(new >= 0.5, "-11 dB: copied %.0f %%" % (100 * new))
    check(new >= old + 0.15, "and better than with the setting off (%.0f %%)" % (100 * old))

    # 30 Hz off, pulled in from the start (at 0 dB the squelch, which reads
    # the S/N where tuned, stays shut for both receivers)
    recording(rec, transmit(a.decoder, a.workdir, 1530, TEXT), 6.0, seed=4)
    text, f = decode(a.decoder, rec, 1500)
    check(copy(text) >= 0.95, "30 Hz off: copied %.0f %%: %s" % (100 * copy(text), text))
    check(f is not None and abs(f - 1530) <= 3, "the AFC moved onto it and stayed: final frequency %s Hz" % f)
    text, f = decode(a.decoder, rec, 1500, "rtty_framing=0")
    check(copy(text) < 0.95, "with the setting off its first words are lost: %.0f %%" % (100 * copy(text)))

    # other stop bits than set, and pauses between overs
    for stop, name in (("0", "1 stop bit"), ("2", "2 stop bits")):
        recording(rec, transmit(a.decoder, a.workdir, 1500, TEXT, "rtty_stop=" + stop), 0.0, seed=5)
        text, f = decode(a.decoder, rec, 1500)
        check(copy(text) >= 0.97, "a station sending %s (1.5 set): %.0f %%: %s" % (name, 100 * copy(text), text))
    one = transmit(a.decoder, a.workdir, 1500, "CQ CQ DE W1AW W1AW PSE K")
    two = transmit(a.decoder, a.workdir, 1500, "THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG")
    recording(rec, one + [0] * int(1.3 * RATE) + two, 0.0, seed=6)
    text, f = decode(a.decoder, rec, 1500)
    want = "CQ CQ DE W1AW W1AW PSE K THE QUICK BROWN FOX JUMPS OVER THE LAZY DOG"
    check(copy(text, want) >= 0.97, "a pause between overs: %.0f %%: %s" % (100 * copy(text, want), text))

    # 75 baud, 850 Hz
    fast = ("rtty_baud=4", "rtty_shift=9")
    recording(rec, transmit(a.decoder, a.workdir, 1500, TEXT, *fast), 6.0, seed=7)
    text, f = decode(a.decoder, rec, 1500, *fast)
    check(copy(text) >= 0.97, "75 baud 850 Hz: %.0f %%: %s" % (100 * copy(text), text))

    # noise alone, a minute
    recording(rec, None, 0.0, seed=8)
    text, f = decode(a.decoder, rec, 1500)
    n = len(text.replace(" ", ""))
    # (fldigi's receiver prints about 4 here, the new one about 18: it finds
    # frames in noise more readily; the squelch is what keeps noise out)
    check(n <= 30, "noise alone: %d characters in a minute" % n)

    print("%d failed" % failures if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
