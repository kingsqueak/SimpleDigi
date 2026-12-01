#!/usr/bin/env python3
"""Copy a mode's recordings and manifest lines into tests/corpus/ (the committed subset).

usage: add_subset.py MODE [MODE...] [--channels clean,awgn3]
"""
import argparse, json, os, shutil
here = os.path.dirname(os.path.abspath(__file__))
ap = argparse.ArgumentParser()
ap.add_argument("modes", nargs="+")
ap.add_argument("--channels", default="clean,awgn3")
ap.add_argument("--corpus", default=os.path.expanduser(os.environ.get("SIGID_CORPUS") or "~/src/sigid-corpus"))
a = ap.parse_args()
for chan in a.channels.split(","):
    src, dst = os.path.join(a.corpus, chan), os.path.join(here, "corpus", chan)
    os.makedirs(dst, exist_ok=True)
    have = {}
    mp = os.path.join(dst, "manifest.jsonl")
    if os.path.exists(mp):
        have = {e["mode"]: e for e in map(json.loads, open(mp))}
    for l in open(os.path.join(src, "manifest.jsonl")):
        e = json.loads(l)
        if e["mode"] in a.modes:
            shutil.copy(os.path.join(src, e["file"]), dst)
            have[e["mode"]] = e
    with open(mp, "w", newline="\n") as f:
        for e in have.values():
            f.write(json.dumps(e) + "\n")
