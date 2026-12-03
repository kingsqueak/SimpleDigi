#!/usr/bin/env python3
"""The fldigi XML tag and fldigi default of every modem setting.

fldigi (and TCIdigi) save their settings in fldigi_def.xml, one element per
setting, named by a tag that is not the variable's name (rtty_baud is
<RTTYBAUD>). This script reads fldigi's src/include/configuration.h, where
each setting is ELEM_(TYPE, NAME, "TAG", DOC..., DEFAULT), and writes for
every row of host/settings_table.inc

    FLDIGI_TAG(NAME, "TAG", "DEFAULT")
    FLDIGI_ALSO(NAME, "DEFAULT")      where another file's default differs

DEFAULT is fldigi's default as text (true/false, a number, a string), so the
import can tell a value the operator chose from one fldigi set by itself (a
value equal to any of them is taken as not chosen).

Usage: fldigi_tags.py CONFIGURATION.H [MORE.H ...] > host/fldigi_tags.inc
Run by hand: the output is checked in (fldigi's source is not part of the
build). TCIdigi's configuration.h is fldigi's with the SigID settings added;
give it first.
"""
import re
import sys

HERE = __file__.rsplit("/", 2)[0] if "/" in __file__ else ".."


def elems(text):
    """{name: (tag, default text)} from the ELEM_(...) entries."""
    out = {}
    i = 0
    while True:
        i = text.find("ELEM_(", i)
        if i < 0:
            return out
        j = i + len("ELEM_(")
        depth, k, args, cur, instr = 1, j, [], "", False
        while depth:
            c = text[k]
            if instr:
                cur += c
                if c == "\\" and text[k + 1] == '"':
                    cur += text[k + 1]
                    k += 1
                elif c == '"':
                    instr = False
            elif c == '"':
                instr = True
                cur += c
            elif c in "([{":
                depth += 1
                cur += c
            elif c in ")]}":
                depth -= 1
                if depth:
                    cur += c
            elif c == "," and depth == 1:
                args.append(cur)
                cur = ""
            else:
                cur += c
            k += 1
        args.append(cur)
        i = k
        args = [re.sub(r"\\\n", " ", a).strip() for a in args]
        if len(args) < 4 or not args[2].startswith('"'):
            continue
        name, tag = args[1], args[2].strip('"')
        default = re.sub(r"/\*.*?\*/", "", args[-1]).strip()
        out.setdefault(name, (tag, default))


# fldigi's defaults that are names or characters, as the numbers it saves
CONSTANTS = {
    "'*'": "42",                        # CW_noise, saved as the character code
    "rtty::RTTY_PARITY_NONE": "0",      # rtty.h
    "SRC_SINC_FASTEST": "2",            # libsamplerate's samplerate.h
}


def literal(d):
    """fldigi's default as plain text, or None when it is not a literal."""
    d = d.strip()
    if d in CONSTANTS:
        return CONSTANTS[d]
    if d in ("true", "false"):
        return d
    if d.startswith('"') and d.endswith('"'):
        return d[1:-1].replace('\\"', '"').replace("\\\\", "\\")
    m = re.fullmatch(r"[+-]?(\d+\.?\d*|\.\d+)([eE][+-]?\d+)?[fF]?", d)
    if m:
        return d.rstrip("fF").lstrip("+")
    return None


def main():
    found, also = {}, {}
    for path in sys.argv[1:]:
        for k, v in elems(open(path, encoding="utf-8", errors="replace").read()).items():
            if k not in found:
                found[k] = v
            elif literal(v[1]) != literal(found[k][1]):
                also.setdefault(k, []).append(v[1])
    table = open(f"{HERE}/host/settings_table.inc", encoding="utf-8").read()
    names = re.findall(r"^SD_ROW\(\w+, (\w+),", table, re.M)
    print("// fldigi_tags.inc -- written by tools/fldigi_tags.py from fldigi's (TCIdigi's)")
    print("// configuration.h: the tag in fldigi_def.xml and fldigi's default of each")
    print("// setting of settings_table.inc. Used by the import (engine/fldigi_import.cxx).")
    bad = 0
    for n in names:
        if n not in found:
            print(f"fldigi_tags.py: {n} is not in fldigi's configuration.h", file=sys.stderr)
            bad += 1
            continue
        tag, d = found[n]
        lit = literal(d)
        if lit is None:
            print(f"fldigi_tags.py: {n}: default {d!r} is not a literal", file=sys.stderr)
            bad += 1
            continue
        esc = lit.replace("\\", "\\\\").replace('"', '\\"')
        print(f'FLDIGI_TAG({n}, "{tag}", "{esc}")')
        for d2 in also.get(n, []):
            lit2 = literal(d2)
            if lit2 is not None:
                esc2 = lit2.replace("\\", "\\\\").replace('"', '\\"')
                print(f'FLDIGI_ALSO({n}, "{esc2}")')
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
