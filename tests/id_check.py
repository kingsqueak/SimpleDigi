#!/usr/bin/env python3
"""The host's identifications (host/txout.h): CW ID, video ID, pretone.

    id_check.py --decoder modem_decode --workdir DIR

A transmission is made with each, by a modernised modem (BPSK31) and by one
of fldigi's (MFSK16), and looked at:
  - the CW ID is decoded by the CW modem at the same carrier: " DE <call>";
  - the pretone and the video ID make the recording longer by what they
    should, and put their energy around the carrier.
"""
import argparse
import array
import math
import os
import subprocess
import sys
import wave


def fail(msg):
    print("FAIL: " + msg)
    sys.exit(1)


def run(*args):
    r = subprocess.run(list(args), stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=240)
    if r.returncode != 0:
        fail("%s: %s" % (" ".join(args[1:4]), r.stderr.decode("utf-8", "replace")[-300:]))
    return r.stdout.decode("utf-8", "replace")


def samples(path):
    with wave.open(path, "rb") as w:
        a = array.array("h", w.readframes(w.getnframes()))
    if sys.byteorder != "little":
        a.byteswap()
    return a


def power_at(a, hz, rate=8000):
    """Mean power of the tone hz in a (one bin of a Fourier transform)."""
    re = im = 0.0
    w = 2 * math.pi * hz / rate
    for i, v in enumerate(a):
        re += v * math.cos(w * i)
        im += v * math.sin(w * i)
    return (re * re + im * im) / max(1, len(a)) ** 2


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    a = ap.parse_args()
    os.makedirs(a.workdir, exist_ok=True)
    for mode in ("BPSK31", "MFSK16"):
        p = lambda name: os.path.join(a.workdir, "%s-%s.wav" % (mode, name))
        run(a.decoder, "tx", mode, "1500", p("plain"), "test de SD1TEST")
        plain = samples(p("plain"))

        run(a.decoder, "tx", mode, "1500", p("cwid"), "test de SD1TEST", "-cwid", "SD1TEST")
        text = run(a.decoder, "rx", "CW", "1500", p("cwid"), "-noafc", "-tail", "2")   # silence after it: the last letter ends there
        if "DE SD1TEST" not in " ".join(text.upper().split()):
            fail("%s: the CW modem did not read the CW ID: %r" % (mode, text[-80:]))
        print("ok: %s: CW ID read by the CW modem: ...%s" % (mode, " ".join(text.split())[-14:]))

        run(a.decoder, "tx", mode, "1500", p("pretone"), "test de SD1TEST", "-pretone", "1.0")
        pre = samples(p("pretone"))
        extra = (len(pre) - len(plain)) / 8000.0
        if abs(extra - 1.1) > 0.02:   # the tone, and a tenth of a second of silence after it
            fail("%s: a pretone of 1 s made the transmission %.2f s longer" % (mode, extra))
        head = pre[800:7200]
        if power_at(head, 1500) < 100 * max(power_at(head, 1100), power_at(head, 1900), 1e-9):
            fail("%s: the pretone is not a tone at the carrier" % mode)
        print("ok: %s: pretone: %.2f s longer, a tone at the carrier" % (mode, extra))

        run(a.decoder, "tx", mode, "1500", p("video"), "test de SD1TEST", "-videoid", "CQ", "-set", "vidmodelimit=0", "-set", "videowidth=2")
        vid = samples(p("video"))
        extra = (len(vid) - len(plain)) / 8000.0
        want = (7 + 2) * 3072 / 8000.0   # seven rows and two blank ones of the small font
        if abs(extra - want) > 0.02:
            fail("%s: a video ID of one row of text made the transmission %.2f s longer, not %.2f" % (mode, extra, want))
        row = vid[3 * 3072:4 * 3072]     # the middle row of "CQ": lit dots on both sides of the carrier
        inside = sum(power_at(row, 1500 + d) for d in range(-42, 43, 6))
        outside = sum(power_at(row, 1500 + d) for d in list(range(-400, -150, 6)) + list(range(150, 400, 6)))
        if inside < 20 * max(outside, 1e-9):
            fail("%s: the video ID's energy is not around the carrier" % mode)
        print("ok: %s: video ID: %.2f s longer, drawn around the carrier" % (mode, extra))
    print("PASS")


if __name__ == "__main__":
    main()
