#!/usr/bin/env python3
"""check_sigid.py -- SigID identification rate on the corpus, against a baseline.

Runs score_class.py (TCIdigi's scorer) over each noise set and compares the
exact / group / family counts with tests/sigid/baseline.json. Fails when any
count drops. Exit 77 (skipped) when the corpus is absent.

    check_sigid.py --scan build/sigid_scan --corpus DIR [--sets clean,awgn3] [--update]
"""
import argparse, json, os, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SKIP = 77


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--scan", required=True)
    ap.add_argument("--corpus", default=os.environ.get("SIGID_CORPUS") or "~/src/sigid-corpus")
    ap.add_argument("--sets", default="clean,awgn10,awgn3,awgn3tilt,awgn0")
    ap.add_argument("--baseline", default=os.path.join(HERE, "baseline.json"))
    ap.add_argument("--key", default="full", help="baseline entry: full corpus or subset")
    ap.add_argument("--update", action="store_true")
    a = ap.parse_args()
    corpus = os.path.expanduser(a.corpus)
    sets = [s for s in a.sets.split(",") if os.path.isdir(os.path.join(corpus, s))]
    if not sets:
        print("SKIPPED: no corpus at %s" % corpus)
        return SKIP
    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, "rows.json")
        r = subprocess.run([sys.executable, os.path.join(HERE, "score_class.py"), a.scan]
                           + [os.path.join(corpus, s) for s in sets] + ["--show", "8", "--json", out],
                           capture_output=True, text=True)
        print(r.stdout, end="")
        if r.returncode:
            print(r.stderr)
            return 1
        rows = [json.loads(l) for l in open(out) if l.strip()]   # JSON lines
    got = {}
    for row in rows:
        g = got.setdefault(row["set"], {"clips": 0, "exact": 0, "group": 0, "family": 0})
        g["clips"] += 1
        for k in ("exact", "group", "family"):
            g[k] += bool(row[k])
    doc = json.load(open(a.baseline)) if os.path.exists(a.baseline) else {}
    if a.update:
        doc[a.key] = got
        with open(a.baseline, "w", newline="\n") as f:
            json.dump(doc, f, indent=1, sort_keys=True)
            f.write("\n")
        print("wrote %s [%s]" % (a.baseline, a.key))
        return 0
    base = doc.get(a.key, {})
    bad = []
    for s, g in got.items():
        b = base.get(s)
        if not b:
            bad.append("%s: no baseline" % s)
            continue
        for k in ("exact", "group", "family"):
            if g[k] < b[k]:
                bad.append("%s %s: %d of %d clips, baseline %d" % (s, k, g[k], g["clips"], b[k]))
    for line in bad:
        print("FAIL " + line)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
