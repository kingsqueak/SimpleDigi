#!/usr/bin/env python3
"""image_check.py -- send a test picture with each mode and decode it again.

    image_check.py --decoder build/modem_decode --workdir DIR MODE [MODE...]

For each mode: write a test card (40x30 unless --size) (colour bars over a grey ramp) as a
PPM, `modem_decode tx MODE 1500 out.wav -image card.ppm`, then
`modem_decode rx MODE 1500 out.wav -image rx.ppm`, and compare. Passes when
every row arrived through the image-row hooks and the mean difference per
byte is under LIMIT (the analog picture modes land a pixel or so to one
side, which is what fldigi's own window shows too).
"""
import argparse, os, re, subprocess, sys

W, H, LIMIT = 40, 30, 40.0   # --size changes W and H
BARS = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0),
        (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0)]


def card():
    d = bytearray()
    for y in range(H):
        for x in range(W):
            if y < H // 2:
                d += bytes(BARS[x * 8 // W])
            else:
                v = x * 255 // (W - 1)
                d += bytes((v, v, v))
    return bytes(d)


def read_ppm(path):
    data = open(path, "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    if not m:
        raise ValueError("%s is not a binary PPM" % path)
    return int(m.group(1)), int(m.group(2)), data[m.end():]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    ap.add_argument("--grey", action="store_true")
    ap.add_argument("--size", default="40x30", help="card size; THOR sends only its own sizes (59x74, 160x120, ...)")
    ap.add_argument("modes", nargs="+")
    a = ap.parse_args()
    global W, H
    W, H = map(int, a.size.lower().split("x"))
    os.makedirs(a.workdir, exist_ok=True)
    src = card()
    cardp = os.path.join(a.workdir, "card.ppm")
    with open(cardp, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (W, H) + src)
    bad = 0
    for mode in a.modes:
        tag = re.sub(r"[^A-Za-z0-9]", "_", mode)
        wav = os.path.join(a.workdir, tag + ".wav")
        rx = os.path.join(a.workdir, tag + "_rx.ppm")
        extra = ["-grey"] if a.grey else []
        r = subprocess.run([a.decoder, "tx", mode, "1500", wav, "test", "-image", cardp] + extra,
                           capture_output=True, text=True, errors="replace")
        if r.returncode:
            print("%-10s FAIL tx: %s" % (mode, r.stderr.strip()[-300:]))
            bad += 1
            continue
        r = subprocess.run([a.decoder, "rx", mode, "1500", wav, "-image", rx],
                           capture_output=True, text=True, errors="replace")
        m = re.search(r"(\d+) rows received", r.stderr)
        rows = int(m.group(1)) if m else 0
        try:
            w, h, got = read_ppm(rx)
        except (OSError, ValueError) as e:
            print("%-10s FAIL rx: %s %s" % (mode, e, r.stderr.strip()[-300:]))
            bad += 1
            continue
        ref = src
        if a.grey:
            ref = bytes(v for i in range(W * H) for v in
                        [(31 * src[3*i] + 61 * src[3*i+1] + 8 * src[3*i+2]) // 100] * 3)
        err = sum(abs(x - y) for x, y in zip(ref, got)) / len(ref) if (w, h) == (W, H) else 999
        ok = (w, h) == (W, H) and rows == H and err < LIMIT
        print("%-10s %s  %dx%d, %d rows, mean difference %.1f per byte (limit %.0f)" % (
            mode, "ok  " if ok else "FAIL", w, h, rows, err, LIMIT))
        bad += not ok
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
