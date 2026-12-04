#!/usr/bin/env python3
"""jtty_check.py -- SimpleDigi's JTTY decoder against WSJT-X's on the corpus.

    jtty_check.py --decoder build/jtty_decode [--corpus DIR]

The corpus is --corpus, else $SIGID_CORPUS, else ~/src/sigid-corpus; its
jtty/ directory holds 12 kHz recordings (wav/) and what WSJT-X's rjtty
printed for each (ref/NAME.rjtty0.txt and ref/NAME.rjtty1.txt, made with
"rjtty 4.6 0|1 384 1500 50 NAME.wav"; jtty/README.md). jtty_decode is
given the same arguments and must print the same lines: every frame
WSJT-X decodes, with the same text, frequency, time, S/N and the detail of
how it was found. The first line of the ndebug 1 output, the file name, is
not compared (rjtty pads a short name with NUL bytes).

Exit status: 0 pass, 1 fail, 77 skipped (no corpus).
"""
import argparse
import os
import subprocess
import sys

ARGS = ["4.6", None, "384", "1500", "50"]


def run(decoder, ndebug, wav):
    a = list(ARGS)
    a[1] = str(ndebug)
    r = subprocess.run([decoder] + a + [wav], capture_output=True)
    if r.returncode:
        raise RuntimeError("%s failed on %s: %s" % (decoder, wav, r.stderr.decode(errors="replace")))
    return r.stdout.decode("latin-1").splitlines()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--corpus", default=os.environ.get("SIGID_CORPUS") or "~/src/sigid-corpus")
    args = ap.parse_args()
    top = os.path.join(os.path.expanduser(args.corpus), "jtty")
    if not os.path.isdir(os.path.join(top, "wav")):
        print("SKIPPED: no JTTY corpus at %s" % top)
        return 77
    names = sorted(f[:-4] for f in os.listdir(os.path.join(top, "wav")) if f.endswith(".wav"))
    bad = 0
    frames = 0
    for name in names:
        wav = os.path.join(top, "wav", name + ".wav")
        for ndebug in (0, 1):
            ref = os.path.join(top, "ref", "%s.rjtty%d.txt" % (name, ndebug))
            with open(ref, "rb") as f:
                want = f.read().decode("latin-1").splitlines()
            got = run(args.decoder, ndebug, wav)
            if ndebug == 1:
                want, got = want[1:], got[1:]
                frames += len(want)
            if want != got:
                bad += 1
                print("DIFFERS: %s (ndebug %d)" % (name, ndebug))
                for i in range(max(len(want), len(got))):
                    w = want[i] if i < len(want) else "(none)"
                    g = got[i] if i < len(got) else "(none)"
                    if w != g:
                        print("  WSJT-X:     %s\n  SimpleDigi: %s" % (w, g))
                        break
    print("%d recordings, %d frames WSJT-X decoded; %d outputs differ" % (len(names), frames, bad))
    return 1 if bad or not names else 0


if __name__ == "__main__":
    sys.exit(main())
