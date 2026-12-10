#!/usr/bin/env python3
"""Coherent BPSK (modems/psk/psk.cxx coherent_phase(); code review 2026-12-07,
stage 9 item 4, IQ#8; tests/sweep/coherent-bpsk.md).

BPSK stations are made with modem_decode tx, mixed into white noise and
decoded with modem_decode rx. Checked:

- a weak BPSK31 station is copied better than with the setting off
  (PSKcoherent=0, fldigi's symbol-to-symbol reading), over three noise seeds,
  so the test is of the new receiver; the same for BPSK250;
- a strong BPSK1000 station starting after seconds of noise is copied from its
  first word (the reference built from the noise must give way at once);
- a BPSK125 station 10 Hz off where tuned is pulled in and copied (the
  reference must follow the AFC's steps and the station's own turn);
- two overs with a pause between them, both copied;
- PSK125R copies no worse than with the setting off;
- modes it leaves alone decode exactly as with the setting off: QPSK31 and
  PSK125C12 (12 carriers) and PSK250RC2 (PSK-R on two);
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
TEXT = "CQ CQ de W1AW W1AW pse k. The quick brown fox jumps over the lazy dog 0123456789 73"
failures = 0


def check(ok, what):
    global failures
    print(("ok: " if ok else "FAILED: ") + what)
    if not ok:
        failures += 1


def transmit(decoder, work, mode, freq, text):
    path = os.path.join(work, "tx.wav")
    subprocess.run([decoder, "tx", mode, str(freq), path, text], capture_output=True, check=True)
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
    ps = 0.01
    if sig:
        p = sum(v * v for v in sig) / len(sig) or 1
        k = math.sqrt(ps / p)
        for i, v in enumerate(sig):
            x[n0 + i] = k * v
    # noise over 0-4000 Hz, snr_db in 2500 Hz
    sigma = math.sqrt(ps / 10 ** (snr_db / 10) * (RATE / 2) / 2500)
    for i in range(n):
        x[i] += rnd.gauss(0, sigma)
    write(path, x)


def decode(decoder, path, mode, tune, *sets):
    args = [decoder, "rx", mode, str(tune), path]
    for s in sets:
        args += ["-set", s]
    r = subprocess.run(args, capture_output=True, text=True, errors="replace", timeout=120)
    lines = [l for l in r.stdout.splitlines()
             if l.strip() and not re.match(r"(scan |clip end|final frequency|UI hook)", l)]
    return " ".join(lines)


def copy(text, want=TEXT):
    m = difflib.SequenceMatcher(None, want, " ".join(text.split()), autojunk=False)
    return sum(b.size for b in m.get_matching_blocks()) / len(want)


def weak(a, rec, mode, db):
    sig = transmit(a.decoder, a.workdir, mode, 1500, TEXT)
    new = old = 0.0
    for seed in (1, 2, 3):
        recording(rec, sig, db, seed=seed)
        new += copy(decode(a.decoder, rec, mode, 1500)) / 3
        old += copy(decode(a.decoder, rec, mode, 1500, "PSKcoherent=0")) / 3
    return new, old


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    a = ap.parse_args()
    os.makedirs(a.workdir, exist_ok=True)
    rec = os.path.join(a.workdir, "rec.wav")

    # weak, against the setting off
    for mode, db in (("BPSK31", -15.0), ("BPSK250", -6.5)):
        new, old = weak(a, rec, mode, db)
        check(new >= old + 0.1, "%s at %g dB: copied %.0f %%, setting off %.0f %%"
              % (mode, db, 100 * new, 100 * old))
    new, old = weak(a, rec, "PSK125R", -10.5)
    check(new >= old - 0.05, "PSK125R at -10.5 dB: copied %.0f %%, setting off %.0f %%"
          % (100 * new, 100 * old))

    # a strong station starting after noise
    recording(rec, transmit(a.decoder, a.workdir, "BPSK1000", 1500, TEXT), 10.0, seed=4)
    text = decode(a.decoder, rec, "BPSK1000", 1500)
    check(copy(text) >= 0.97, "BPSK1000 after 3 s of noise: %.0f %%: %s" % (100 * copy(text), text))

    # 10 Hz off
    recording(rec, transmit(a.decoder, a.workdir, "BPSK125", 1510, TEXT), 3.0, seed=5)
    text = decode(a.decoder, rec, "BPSK125", 1500)
    check(copy(text) >= 0.95, "BPSK125 10 Hz off: %.0f %%: %s" % (100 * copy(text), text))

    # a pause between overs
    one = transmit(a.decoder, a.workdir, "BPSK63", 1500, "CQ CQ de W1AW W1AW pse k")
    two = transmit(a.decoder, a.workdir, "BPSK63", 1500, "The quick brown fox jumps over the lazy dog")
    recording(rec, one + [0] * int(2.0 * RATE) + two, 0.0, seed=6)
    text = decode(a.decoder, rec, "BPSK63", 1500)
    want = "CQ CQ de W1AW W1AW pse k The quick brown fox jumps over the lazy dog"
    check(copy(text, want) >= 0.95, "BPSK63, a pause between overs: %.0f %%: %s"
          % (100 * copy(text, want), text))

    # the modes it leaves alone
    for mode, db in (("QPSK31", -12.0), ("PSK125C12", 4.0), ("PSK250RC2", -4.0)):
        recording(rec, transmit(a.decoder, a.workdir, mode, 1500, TEXT), db, seed=7)
        on = decode(a.decoder, rec, mode, 1500)
        off = decode(a.decoder, rec, mode, 1500, "PSKcoherent=0")
        check(on == off, "%s decodes the same with the setting on and off" % mode)

    # noise alone, a minute
    recording(rec, None, 0.0, seed=8)
    text = decode(a.decoder, rec, "BPSK31", 1500)
    n = len(text.replace(" ", ""))
    check(n <= 10, "noise alone: %d characters in a minute" % n)

    print("%d failed" % failures if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
