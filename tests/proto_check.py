#!/usr/bin/env python3
"""proto_check.py -- FSQ, IFKP and WEFAX: protocols and pictures, through modem_decode.

    proto_check.py --decoder build/modem_decode --workdir DIR [CHECK...]

Each check writes a transmission with `modem_decode tx`, decodes it with
`modem_decode rx` and looks at the text and at the protocol messages the
modem reported (modem_decode prints them as "message KIND: text [key=value]").
The corpus has no directed FSQ traffic and no IFKP pictures, so these are the
only tests of that logic. Checks (default: all):

  fsq_text       plain FSQ text arrives
  fsq_directed   a directed '?' query: the station is heard, the modem asks the
                 host to answer with the S/N (fsq.reply), and shows the query
  fsq_message    a directed text message reaches the FSQ pane (fsq.rx directed)
  fsq_picture    a 160x120 colour picture: every row arrives, and the picture
                 matches the one sent once its start is lined up (FSQ's picture
                 start is late by a fixed amount; fldigi has a manual phase
                 control for it, which is not brought in)
  ifkp_text      plain IFKP text arrives, and "de CALL" puts CALL on the heard list
  ifkp_picture   a 160x120 colour picture arrives in place
  ifkp_avatar    a 59x74 picture goes out as the station's avatar and arrives
  wefax_picture  a grey fax (IOC 576, 120 lines a minute) arrives line by line
                 and ends with the APT stop (the corpus has no WEFAX)

Exit status 0 when every check passes.
"""
import argparse, os, re, subprocess, sys

TIMEOUT = 240   # seconds per modem_decode run
TX_CAP = ["-maxtx", "300"]
FSQ_TX = ["-set", "myCall=K1ABC", "-set", "fsq_directed=1"]
FSQ_RX = ["-set", "myCall=KC2RGW", "-set", "fsq_directed=1", "-set", "fsq_lowercase=1"]
IFKP_TX = ["-set", "myCall=K1ABC"]
IFKP_RX = ["-set", "myCall=KC2RGW"]


def run(dec, args):
    r = subprocess.run([dec] + args, capture_output=True, timeout=TIMEOUT)
    out, err = r.stdout.decode("latin-1"), r.stderr.decode("latin-1")
    if r.returncode != 0:
        raise RuntimeError("exit %d: %s" % (r.returncode, err.strip()[-300:]))
    msgs = re.findall(r"^message (\S+): (.*)$", err, re.M)
    return out, err, msgs


def loop(a, mode, name, text, tx_extra, rx_extra, image=None):
    wav = os.path.join(a.workdir, name + ".wav")
    targs = ["tx", mode, "1500", wav, text] + TX_CAP + tx_extra
    rargs = ["rx", mode, "1500", wav] + rx_extra
    if image:
        targs += ["-image", image]
        rargs += ["-image", os.path.join(a.workdir, name + "_rx.ppm")]
    run(a.decoder, targs)
    return run(a.decoder, rargs)


def has(msgs, kind, *parts):
    return any(k == kind and all(p in t for p in parts) for k, t in msgs)


# ---- pictures ----------------------------------------------------------------------
BARS = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (0, 255, 0),
        (255, 0, 255), (255, 0, 0), (0, 0, 255), (0, 0, 0)]


def card(w, h):
    d = bytearray()
    for y in range(h):
        for x in range(w):
            if y < h // 2:
                d += bytes(BARS[x * 8 // w])
            else:
                v = x * 255 // (w - 1)
                d += bytes((v, v, v))
    return bytes(d)


def read_ppm(path):
    data = open(path, "rb").read()
    m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    if not m:
        raise ValueError("%s is not a binary PPM" % path)
    return int(m.group(1)), int(m.group(2)), data[m.end():]


def line_stream(rgb, w, h, order):
    """the picture in the order the modem sends it: per row, one line per colour"""
    s = bytearray()
    for y in range(h):
        for c in order:
            s += bytes(rgb[3 * (y * w + x) + c] for x in range(w))
    return s


def best_shift_diff(sent, got, max_shift):
    best = None
    n = len(sent)
    for k in range(-max_shift, max_shift + 1, 1):
        tot = cnt = 0
        for i in range(0, n, 7):   # sampled: fast enough in pure Python
            j = i + k
            if 0 <= j < n:
                tot += abs(sent[i] - got[j]); cnt += 1
        if cnt > n // 20:
            d = tot / cnt
            if best is None or d < best[0]:
                best = (d, k)
    return best


def picture(a, mode, name, header, w, h, order, tx_extra, rx_extra, limit=20.0, max_shift=1200):
    cardp = os.path.join(a.workdir, name + "_card.ppm")
    with open(cardp, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (w, h) + card(w, h))
    out, err, msgs = loop(a, mode, name, header, tx_extra, rx_extra, image=cardp)
    m = re.search(r"picture (\d+)x(\d+), (\d+) rows received", err)
    if not m:
        return False, "no picture received"
    gw, gh, rows = map(int, m.groups())
    if (gw, gh) != (w, h) or rows != h:
        return False, "picture %dx%d, %d rows" % (gw, gh, rows)
    _, _, got = read_ppm(os.path.join(a.workdir, name + "_rx.ppm"))
    sent = card(w, h)
    d, k = best_shift_diff(line_stream(sent, w, h, order), line_stream(got, w, h, order), max_shift)
    return d < limit, "%dx%d, all rows; mean difference %.1f per byte at a start shift of %d samples" % (w, h, d, k)


# ---- the checks ----------------------------------------------------------------------
def fsq_text(a):
    text = "CQ CQ de K1ABC the quick brown fox 0123456789"
    out, err, msgs = loop(a, "FSQ", "fsq_text", text, ["-set", "myCall=K1ABC"], [])
    return text in out, repr(out.strip()[-80:])


def fsq_directed(a):
    out, err, msgs = loop(a, "FSQ", "fsq_directed", "kc2rgw?", FSQ_TX, FSQ_RX)
    # the sender's call goes out in lower case (fsq_lowercase, on since S4h)
    ok = (has(msgs, "heard", "call=k1abc") and has(msgs, "fsq.reply", "k1abc snr=", "to=k1abc")
          and has(msgs, "fsq.rx", "k1abc:?", "style=directed"))
    return ok, "; ".join("%s: %s" % m for m in msgs)[:300]


def fsq_message(a):
    out, err, msgs = loop(a, "FSQ", "fsq_message", "kc2rgw hello there, a directed message", FSQ_TX, FSQ_RX)
    ok = has(msgs, "fsq.rx", "k1abc: hello there, a directed message", "style=directed")
    return ok, "; ".join("%s: %s" % m for m in msgs)[:300]


def fsq_picture(a):
    # FSQ sends each row as its blue, green, red lines
    return picture(a, "FSQ", "fsq_picture", "allcall% S", 160, 120, (2, 1, 0), FSQ_TX, FSQ_RX)


def ifkp_text(a):
    text = "CQ CQ de K1ABC K1ABC the quick brown fox 0123456789 "
    out, err, msgs = loop(a, "IFKP", "ifkp_text", text, IFKP_TX, IFKP_RX)
    ok = text.strip() in out and has(msgs, "heard", "mode=IFKP", "call=k1abc")
    return ok, repr(out.strip()[-70:]) + "; " + "; ".join("%s: %s" % m for m in msgs)[:150]


def ifkp_picture(a):
    # IFKP sends each row as its red, green, blue lines; the picture lands in place
    return picture(a, "IFKP", "ifkp_picture", "  de K1ABC  ", 160, 120, (0, 1, 2), IFKP_TX, IFKP_RX,
                   limit=10.0, max_shift=200)


def ifkp_avatar(a):
    # a 59x74 picture goes out as the station's avatar ("pic%A")
    return picture(a, "IFKP", "ifkp_avatar", "  de K1ABC  ", 59, 74, (0, 1, 2), IFKP_TX, IFKP_RX,
                   limit=10.0, max_shift=200)


def read_png_or_ppm_grey(path):
    w, h, rgb = read_ppm(path)
    return w, h, rgb[0::3]


def wefax_picture(a):
    """a 400x120 card sent as a grey fax (the red channel, as fldigi sends grey)
    at IOC 576 / 120 lpm; the received fax is 1809 pixels wide. Each received
    line is compared with the sent line stretched to that width, at the best
    vertical offset (phasing and APT lines come before the picture)."""
    w, h = 400, 120
    cardp = os.path.join(a.workdir, "wefax_card.ppm")
    with open(cardp, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (w, h) + card(w, h))
    wav = os.path.join(a.workdir, "wefax.wav")
    rx = os.path.join(a.workdir, "wefax_rx.ppm")
    run(a.decoder, ["tx", "WEFAX576", "1900", wav, "-image", cardp] + TX_CAP)
    out, err, msgs = run(a.decoder, ["rx", "WEFAX576", "1900", wav, "-image", rx])
    if not has(msgs, "wefax.image", "rows="):
        return False, "no end of fax (wefax.image): " + err.strip()[-200:]
    gw, gh, got = read_png_or_ppm_grey(rx)
    if gw != 1809 or gh < h:
        return False, "fax %dx%d" % (gw, gh)
    sent = card(w, h)[0::3]
    best = None
    for off in range(0, gh - h + 1):
        tot = cnt = 0
        for y in range(0, h, 3):
            for x in range(0, gw, 9):
                sx = min(w - 1, x * w // gw)
                tot += abs(sent[y * w + sx] - got[(y + off) * gw + x]); cnt += 1
        d = tot / cnt
        if best is None or d < best[0]:
            best = (d, off)
    return best[0] < 20.0, "fax %dx%d; mean difference %.1f per pixel, picture from line %d" % (gw, gh, best[0], best[1])


CHECKS = {"wefax_picture": wefax_picture, "fsq_text": fsq_text, "fsq_directed": fsq_directed,
          "fsq_message": fsq_message, "fsq_picture": fsq_picture,
          "ifkp_text": ifkp_text, "ifkp_picture": ifkp_picture, "ifkp_avatar": ifkp_avatar}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--workdir", required=True)
    ap.add_argument("checks", nargs="*")
    a = ap.parse_args()
    os.makedirs(a.workdir, exist_ok=True)
    names = a.checks or list(CHECKS)
    bad = 0
    for n in names:
        try:
            ok, why = CHECKS[n](a)
        except (RuntimeError, ValueError, subprocess.TimeoutExpired, OSError) as ex:
            ok, why = False, "%s: %s" % (type(ex).__name__, ex)
        print("%-14s %s  %s" % (n, "ok  " if ok else "FAIL", why))
        bad += not ok
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
