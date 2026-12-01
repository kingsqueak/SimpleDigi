#!/usr/bin/env python3
"""compare_tcidigi.py -- SimpleDigi's decodes against TCIdigi's recorded baseline.

~/src/sigid-corpus/baseline-tcidigi.json holds what TCIdigi (fldigi 4.2.13)
decoded from each corpus clip (scripts/sigid/baseline_corpus.py in TCIdigi).
This runs modem_decode on the same clips the way that run was made and
scores with the same functions:

  - 1 s of quiet input first (fldigi was already running when playback began;
    3 s of near-silence knocks MFSK4, NAVTEX and SITOR-B off frequency);
  - squelch at the level TCIdigi had (its record, 30 for these modes), AFC on;
  - trailing input after the clip: 45 s for OLIVIA, Cont-, MT63, THOR, MFSK,
    DOM, THR modes, 15 s for the rest (TCIdigi fed at least that much silence);
  - text kept up to 1 s after the clip ("clip end" from modem_decode) plus
    anything later up to the last correct run (trim_tail);
  - run4: characters in a correct run of 4 or more of the sent text, case and
    white space ignored (correct_runs / run_score, copied below).

With --nosql (recommended: squelch only hides idle-band garbage) only the
correct-character counts are compared. Reports run4 (trimmed, with trailing input) and in-clip run4 (text up to
the clip's end only) for both, and flags a mode/level where SimpleDigi is
lower on both: run4_pct more than 2 points lower, or run4_chars more than
10 % lower.

    compare_tcidigi.py --decoder build/modem_decode [--prefix MFSK,OLIVIA] [--json OUT]
"""
import argparse, concurrent.futures, json, os, re, subprocess, sys

TEXT = ("CQ CQ CQ de KC2RGW KC2RGW pse k  The quick brown fox jumps over the "
        "lazy dog 0123456789. Rig is a TS-590SG at 50 W into a dipole, WX is fair "
        "and 15 C here in FN30. Name Chris, QTH Long Island NY. 73 and good DX. ")
LONG = ("OLIVIA", "Cont-", "MT63", "THOR", "MFSK", "DOM", "THR")
CHANNELS = ["clean", "awgn10", "awgn3", "awgn0"]


# ---- copied from TCIdigi scripts/sigid/baseline_corpus.py ---------------------
def fold(s):
    return " ".join(s.split()).casefold()


RUN = 4
SENT = fold(TEXT * 2)  # every run that can cross from one repeat to the next
RUNS = {SENT[i:i + RUN] for i in range(len(SENT) - RUN + 1)}


def correct_runs(text):
    chars, where = [], []
    for i, c in enumerate(text):
        if c.isspace():
            if chars and chars[-1] != " ":
                chars.append(" ")
                where.append(i)
        else:
            for f in c.casefold():
                chars.append(f)
                where.append(i)
    if chars and chars[-1] == " ":
        chars.pop()
        where.pop()
    out = "".join(chars)
    good = [False] * len(out)
    for i in range(len(out) - RUN + 1):
        if out[i:i + RUN] in RUNS:
            good[i:i + RUN] = [True] * RUN
    return out, good, where


def run_score(text):
    out, good, _ = correct_runs(text)
    n = sum(good)
    return n, round(100.0 * n / len(out), 1) if out else 0.0


def trim_tail(text, end):
    _, good, where = correct_runs(text)
    last = max((where[i] + 1 for i, ok in enumerate(good) if ok), default=0)
    return text[:max(end, last)]
# --------------------------------------------------------------------------------


NOSQL = False


def one(decoder, corpus, mode, chan, ref):
    man = {}
    for line in open(os.path.join(corpus, chan, "manifest.jsonl")):
        e = json.loads(line)
        man[e["mode"]] = e
    e = man[mode]
    tail = 45 if mode.startswith(LONG) else 15
    sql = ref.get("squelch_level", 30.0)
    r = subprocess.run([decoder, "rx", mode, str(e["carrier_hz"]), os.path.join(corpus, chan, e["file"]),
                        "-tail", str(tail), "-lead", "1"] + (["-nosql"] if NOSQL else ["-sql", str(sql)]),
                       capture_output=True, timeout=600)
    out = r.stdout.decode("latin-1")
    if out.endswith("\n"):
        out = out[:-1]
    m = re.search(r"clip end: \d+ of \d+ characters \((\d+) 1 s later\)", r.stderr.decode("latin-1"))
    end = int(m.group(1)) if m else len(out)   # text up to 1 s after the clip, as TCIdigi counted
    text = trim_tail(out, end)
    chars, pct = run_score(text)
    ic_chars, ic_pct = run_score(out[:end])
    return {"mode": mode, "chan": chan, "sd_run4_chars": chars, "sd_run4_pct": pct,
            "tci_run4_chars": ref.get("run4_chars", 0), "tci_run4_pct": ref.get("run4_pct", 0.0),
            "sd_in_clip_chars": ic_chars, "sd_in_clip_pct": ic_pct,
            "tci_in_clip_chars": ref.get("in_clip_run4_chars", 0),
            "tci_in_clip_pct": ref.get("in_clip_run4_pct", 0.0),
            "sd_head": text[:60]}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--corpus", default=os.path.expanduser(os.environ.get("SIGID_CORPUS") or "~/src/sigid-corpus"))
    ap.add_argument("--prefix", default="MFSK,OLIVIA,Cont-,THOR,CW")
    ap.add_argument("--json")
    ap.add_argument("--nosql", action="store_true",
                    help="SimpleDigi with squelch off (squelch only hides idle-band garbage; "
                         "TCIdigi's figures, made at its squelch level, are then a floor)")
    a = ap.parse_args()
    global NOSQL
    NOSQL = a.nosql
    base = json.load(open(os.path.join(a.corpus, "baseline-tcidigi.json")))["results"]
    pre = tuple(a.prefix.split(","))
    known = set(subprocess.run([a.decoder, "modes"], capture_output=True, text=True).stdout.split())
    known = {k.upper().replace("_", "/") for k in known}
    jobs = [(m, c) for m in sorted(base) if m.startswith(pre) and m.upper() in known
            for c in CHANNELS if c in base[m]]
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        rows = list(ex.map(lambda j: one(a.decoder, a.corpus, j[0], j[1], base[j[0]][j[1]]), jobs))
    def lower(sd_c, sd_p, tc_c, tc_p):
        if NOSQL:   # squelch off prints noise characters: judge correct characters only
            return sd_c < 0.9 * tc_c - 1
        return sd_p < tc_p - 2.0 or sd_c < 0.9 * tc_c - 1
    flagged = 0
    print("%-14s %-7s %18s %18s %18s %18s" % ("mode", "level", "SimpleDigi run4", "TCIdigi run4",
                                             "SD in clip", "TCI in clip"))
    for r in rows:
        # worse only when both measures say so: after the clip SimpleDigi gets
        # quiet noise and fldigi got silence, and garbage there can hold a
        # chance 4-character match that trim_tail keeps
        worse = (lower(r["sd_run4_chars"], r["sd_run4_pct"], r["tci_run4_chars"], r["tci_run4_pct"])
                 and lower(r["sd_in_clip_chars"], r["sd_in_clip_pct"], r["tci_in_clip_chars"], r["tci_in_clip_pct"]))
        r["worse"] = worse
        flagged += worse
        print("%-14s %-7s %5d chars %5.1f%% %5d chars %5.1f%% %5d chars %5.1f%% %5d chars %5.1f%%  %s" % (
            r["mode"], r["chan"], r["sd_run4_chars"], r["sd_run4_pct"],
            r["tci_run4_chars"], r["tci_run4_pct"], r["sd_in_clip_chars"], r["sd_in_clip_pct"],
            r["tci_in_clip_chars"], r["tci_in_clip_pct"], "WORSE" if worse else ""))
    sd = sum(r["sd_run4_chars"] for r in rows)
    tc = sum(r["tci_run4_chars"] for r in rows)
    print("\n%d mode/levels, %d worse; correct characters in all: SimpleDigi %d, TCIdigi %d" % (
        len(rows), flagged, sd, tc))
    if a.json:
        json.dump(rows, open(a.json, "w"), indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
