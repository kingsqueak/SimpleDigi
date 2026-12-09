#!/usr/bin/env python3
"""The MFSK decoder's search for the station's tones (modems/mfsk/mfsk_search.h;
code review 2026-12-07, stage 9 item 4, IQ#13).

A station is made with modem_decode tx and mixed into white noise, then
decoded with modem_decode rx tuned some way off it. Checked:

- MFSK16 tuned 25 Hz off (more than a tone and a half), MFSK4 12 Hz off
  (three tones) and MFSK32 60 Hz off: the decoder moves onto the station
  (the "final frequency" modem_decode prints is the station's) and copies
  it; with AFC off (no search) the same recording copies nothing;
- MFSK16 tuned on: it stays there and copies;
- a steady carrier as strong as the station, inside its width, does not
  move a decoder tuned on, nor cost it copy;
- noise alone does not move the decoder.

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
TEXT = "CQ CQ de W1AW W1AW pse k. The quick brown fox jumps over the lazy dog 0123456789. 73"
failures = 0


def check(ok, what):
    global failures
    print(("ok: " if ok else "FAILED: ") + what)
    if not ok:
        failures += 1


def transmit(decoder, work, mode, freq):
    path = os.path.join(work, "tx-%s-%d.wav" % (mode, freq))
    subprocess.run([decoder, "tx", mode, str(freq), path, TEXT], capture_output=True, check=True)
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
    """sig: samples or None (30 s of noise alone); carrier: (Hz, dB over the station)."""
    rnd = random.Random(seed)
    n0, n1 = int(lead * RATE), int(trail * RATE)
    n = n0 + (len(sig) if sig else 30 * RATE) + n1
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
    # MFSK's power amp^2/2 against white noise over 0-4000 Hz: snr_db in 2500 Hz
    sigma = math.sqrt((amp * amp / 2) / 10 ** (snr_db / 10) * (RATE / 2) / 2500)
    for i in range(n):
        x[i] += rnd.gauss(0, sigma)
    write(path, x)


def decode(decoder, mode, path, tune, *extra):
    r = subprocess.run([decoder, "rx", mode, str(tune), path] + list(extra), capture_output=True, text=True,
                       errors="replace", timeout=300)
    # (the text sent is framed by STX and EOT, each on a line of its own)
    text = " ".join(l.strip("\x02\x04 ") for l in r.stdout.splitlines() if l.strip("\x02\x04 "))
    m = re.search(r"final frequency ([0-9.]+) Hz", r.stdout + r.stderr)
    return text, (float(m.group(1)) if m else None)


def copy(text):
    m = difflib.SequenceMatcher(None, TEXT, text, autojunk=False)
    return sum(b.size for b in m.get_matching_blocks()) / len(TEXT)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    a = ap.parse_args()
    os.makedirs(a.workdir, exist_ok=True)
    rec = os.path.join(a.workdir, "rec.wav")

    # off where tuned: (mode, station, tuned, S/N, copy needed, a quarter
    # tone). The first words go while it searches: MFSK32 is over in 5 s.
    # The final frequency is a quarter of a tone from the station at most:
    # AFC (fldigi's) can step that far as a transmission ends.
    for mode, station, tuned, snr, need, quarter in (("MFSK16", 1525, 1500, -8.0, 0.75, 3.9),
                                                     ("MFSK4", 1512, 1500, -12.0, 0.6, 1.0),
                                                     ("MFSK32", 1560, 1500, -6.0, 0.6, 7.8)):
        recording(rec, transmit(a.decoder, a.workdir, mode, station), snr, seed=1)
        text, f = decode(a.decoder, mode, rec, tuned)
        what = "%s tuned %d Hz off at %g dB" % (mode, station - tuned, snr)
        check(copy(text) >= need, "%s: copied %.0f %%: %s" % (what, 100 * copy(text), text))
        check(f is not None and abs(f - station) <= quarter, "%s: it moved onto the station: final frequency %s Hz" % (what, f))
        text, f = decode(a.decoder, mode, rec, tuned, "-noafc")
        check(copy(text) < 0.3, "%s: with AFC off the same copies nothing: %.0f %%" % (what, 100 * copy(text)))

    # tuned on
    recording(rec, transmit(a.decoder, a.workdir, "MFSK16", 1500), -10.0, seed=2)
    text, f = decode(a.decoder, "MFSK16", rec, 1500)
    check(copy(text) >= 0.9, "MFSK16 tuned on: copied %.0f %%: %s" % (100 * copy(text), text))
    check(f is not None and abs(f - 1500) <= 2, "MFSK16 tuned on: it stays: final frequency %s Hz" % f)

    # a steady carrier as strong as the station, a third of the way up its
    # tones (it costs MFSK16 copy with or without the search)
    recording(rec, transmit(a.decoder, a.workdir, "MFSK16", 1500), -6.0, carrier=(1540, 0.0), seed=3)
    text, f = decode(a.decoder, "MFSK16", rec, 1500)
    check(f is not None and abs(f - 1500) <= 2, "a steady carrier does not move it: final frequency %s Hz" % f)
    off, _ = decode(a.decoder, "MFSK16", rec, 1500, "-noafc")
    check(copy(text) >= copy(off) - 0.05, "and it copies as with AFC off: %.0f %% (off %.0f %%)" % (100 * copy(text), 100 * copy(off)))

    # noise alone
    recording(rec, None, 0.0, seed=4)
    for mode in ("MFSK16", "MFSK4", "MFSK128"):
        text, f = decode(a.decoder, mode, rec, 1500)
        check(f is not None and abs(f - 1500) < 1, "%s, noise alone does not move it: final frequency %s Hz" % (mode, f))

    print("%d failed" % failures if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
