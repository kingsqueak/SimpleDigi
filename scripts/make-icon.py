#!/usr/bin/env python3
"""Draws the SimpleDigi icon (ui/src/SimpleDigi/Assets/icon.svg) and makes the
PNG, ICNS and ICO from it. The same tile as SimpleHPSDR's icon; on it a
waterfall with three digital signals: the two tones of RTTY, a narrow PSK
carrier and the stepping tones of MFSK.

Needs rsvg-convert, ImageMagick (magick) and, for the ICNS, macOS (iconutil).
Run by hand when the icon changes; the results are committed.
Usage: scripts/make-icon.py
"""
import os
import random
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, "..", "ui", "src", "SimpleDigi", "Assets")
COLD, MID, HOT, PEAK = "#123a8c", "#106BD8", "#2ED3C8", "#F5D03B"


def cell(x, y, w, colour, opacity):
    return '<rect x="%d" y="%d" width="%d" height="22" rx="6" fill="%s" opacity="%.2f"/>' % (x, y, w, colour, opacity)


def draw():
    rnd = random.Random(7)          # the same picture every time
    rows = range(190, 850, 30)
    out = []
    for n, y in enumerate(rows):
        fade = 1.0 - 0.45 * n / len(rows)
        # RTTY: mark or space, one of two tones
        x = 250 if rnd.random() < 0.5 else 330
        out.append(cell(x - 26, y, 52, MID, fade))
        out.append(cell(x - 14, y, 28, PEAK, fade))
        # PSK: one narrow carrier, steady
        w = 44 + rnd.randrange(0, 16)
        out.append(cell(512 - w // 2, y, w, HOT, fade))
        out.append(cell(512 - 9, y, 18, PEAK, fade))
        # MFSK: one of eight tones each symbol
        x = 650 + 18 * rnd.randrange(0, 8)
        out.append(cell(x - 20, y, 40, COLD, fade))
        out.append(cell(x - 10, y, 20, HOT, fade))
    return "\n".join(out)


SVG = """<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 1024 1024">
<defs>
<linearGradient id="tile" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1F2633"/><stop offset="1" stop-color="#0B0D11"/></linearGradient>
<clipPath id="c"><rect x="100" y="100" width="824" height="824" rx="185"/></clipPath>
</defs>
<rect x="100" y="100" width="824" height="824" rx="185" fill="url(#tile)"/>
<g clip-path="url(#c)">
<g stroke="#FFFFFF" stroke-opacity="0.06" stroke-width="3"><line x1="375" y1="100" x2="375" y2="924"/><line x1="650" y1="100" x2="650" y2="924"/></g>
%s
</g>
<rect x="100.5" y="100.5" width="823" height="823" rx="185" fill="none" stroke="#FFFFFF" stroke-opacity="0.09" stroke-width="2"/>
</svg>
"""


def run(*cmd):
    subprocess.run(cmd, check=True)


def main():
    svg = os.path.join(ASSETS, "icon.svg")
    with open(svg, "w") as f:
        f.write(SVG % draw())
    png = os.path.join(ASSETS, "icon.png")
    with tempfile.TemporaryDirectory() as tmp:
        def size(n, name):
            raw = os.path.join(tmp, "raw-" + name)
            path = os.path.join(tmp, name)
            run("rsvg-convert", "-w", str(n), "-h", str(n), svg, "-o", raw)
            run("magick", raw, "-strip", path)        # no metadata in what is shipped
            return path
        run("cp", size(512, "512.png"), png)
        run("magick", size(256, "256.png"), "-define", "icon:auto-resize=256,128,64,48,32,16", "-strip", os.path.join(ASSETS, "icon.ico"))
        if os.path.exists("/usr/bin/iconutil"):
            iconset = os.path.join(tmp, "AppIcon.iconset")
            os.mkdir(iconset)
            for n in (16, 32, 128, 256, 512):
                run("cp", size(n, "i%d.png" % n), os.path.join(iconset, "icon_%dx%d.png" % (n, n)))
                run("cp", size(2 * n, "i%d@2x.png" % n), os.path.join(iconset, "icon_%dx%d@2x.png" % (n, n)))
            run("iconutil", "-c", "icns", iconset, "-o", os.path.join(ASSETS, "AppIcon.icns"))


if __name__ == "__main__":
    main()
