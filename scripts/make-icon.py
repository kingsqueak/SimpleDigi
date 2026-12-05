#!/usr/bin/env python3
"""Draws the SimpleDigi icon (ui/src/SimpleDigi/Assets/icon.svg) and makes the
PNG, ICNS and ICO from it. The Simple series look: the dark tile, one bold
light blue line, blue bars and one yellow mark. The line is a keyed digital
signal (two tones, as RTTY); under it the text it becomes, as three lines of
words, with a yellow cursor where the next letter will print.

Needs rsvg-convert, ImageMagick (magick) and, for the ICNS, macOS (iconutil).
Run by hand when the icon changes; the results are committed.
Usage: scripts/make-icon.py
"""
import os
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ASSETS = os.path.join(HERE, "..", "ui", "src", "SimpleDigi", "Assets")

SIGNAL = "M190,400 H262 V250 H406 V400 H478 V250 H550 V400 H694 V250 H766 V400 H834"
# Each line of text: (x, width) of its words. The last line ends at the cursor.
LINES = [(535, [(200, 150), (386, 96), (518, 230)]),
         (635, [(200, 110), (346, 250), (632, 150)]),
         (735, [(200, 190), (426, 110)])]
CURSOR_X = 574


def draw():
    out = ['<path d="%s V470 H190 Z" fill="url(#fill)"/>' % SIGNAL,
           '<path d="%s" fill="none" stroke="#7FB2FF" stroke-width="28" stroke-linecap="round" stroke-linejoin="round"/>' % SIGNAL]
    for y, words in LINES:
        for x, w in words:
            out.append('<rect x="%d" y="%d" width="%d" height="52" rx="26" fill="url(#bar)"/>' % (x, y, w))
    out.append('<rect x="%d" y="%d" width="32" height="84" rx="16" fill="url(#hit)"/>' % (CURSOR_X, LINES[-1][0] - 16))
    return "\n".join(out)


SVG = """<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024" viewBox="0 0 1024 1024">
<!-- SimpleDigi: a keyed digital signal and the text it becomes. Made by scripts/make-icon.py. -->
<defs>
<linearGradient id="tile" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1F2633"/><stop offset="1" stop-color="#0B0D11"/></linearGradient>
<linearGradient id="fill" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#3B82F6" stop-opacity="0.45"/><stop offset="1" stop-color="#3B82F6" stop-opacity="0"/></linearGradient>
<linearGradient id="bar" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#7FB2FF"/><stop offset="1" stop-color="#3B82F6"/></linearGradient>
<linearGradient id="hit" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#F9DF83"/><stop offset="1" stop-color="#F5D03B"/></linearGradient>
</defs>
<rect x="100" y="100" width="824" height="824" rx="185" fill="url(#tile)"/>
%s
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
