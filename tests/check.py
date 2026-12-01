#!/usr/bin/env python3
"""check.py -- decode the SigID corpus recordings and compare with the baseline.

For every mode in MODES at every noise level in CHANNELS, the decoder's output
is scored against the known transmitted text:

    match  share (%) of the decoded text that matches the transmitted text
           (longest matching blocks, difflib)
    good   number of characters in those matching blocks

The run fails if match drops more than MATCH_SLACK points below the baseline.
It also fails if good drops by more than GOOD_SLACK (at least GOOD_SLACK_MIN
characters): without that, a decoder that printed three correct characters
and then stopped would still score 100 % match.

    check.py --decoder build/modem_decode --baseline tests/baseline.json
             [--corpus DIR] [--update]

The corpus is --corpus, else $SIGID_CORPUS, else ~/src/sigid-corpus.
--update writes the measured scores to the baseline instead of comparing.
Exit status: 0 pass, 1 fail, 77 skipped (no corpus).
"""
import argparse, difflib, json, math, os, subprocess, sys

TEXT = ("CQ CQ CQ de KC2RGW KC2RGW pse k  The quick brown fox jumps over the "
        "lazy dog 0123456789. Rig is a TS-590SG at 50 W into a dipole, WX is fair "
        "and 15 C here in FN30. Name Chris, QTH Long Island NY. 73 and good DX. ") * 8
MODES = ["BPSK31", "QPSK31", "BPSK63", "PSK125R",
         "MT63-500S", "MT63-500L", "MT63-1KS", "MT63-1KL", "MT63-2KS", "MT63-2KL",
         "DOMEXM", "DOMEX4", "DOMEX5", "DOMEX8", "DOMX11", "DOMX16", "DOMX22", "DOMX44", "DOMX88",
         "THROB1", "THROB2", "THROB4", "THRBX1", "THRBX2", "THRBX4",
         "NAVTEX", "SITORB",
         "SCAMPFSK", "SCAMPOOK", "SCFSKFST", "SCFSKSLW", "SCOOKSLW", "SCFSKVSL",
         "RTTY",
         "MFSK4", "MFSK8", "MFSK11", "MFSK16", "MFSK22", "MFSK31", "MFSK32", "MFSK64", "MFSK64L",
         "MFSK128", "MFSK128L"]
MODES += [
        "OLIVIA-4/125", "OLIVIA-4/250", "OLIVIA-4/500", "OLIVIA-4/1K", "OLIVIA-4/2K",
        "OLIVIA-8/125", "OLIVIA-8/250", "OLIVIA-8/500", "OLIVIA-8/1K", "OLIVIA-8/2K",
        "OLIVIA-16/500", "OLIVIA-16/1K", "OLIVIA-16/2K", "OLIVIA-32/1K", "OLIVIA-32/2K",
        "OLIVIA-64/500", "OLIVIA-64/1K", "OLIVIA-64/2K"
]
CONTESTIA = [
        "Cont-4/125", "Cont-4/250", "Cont-4/500", "Cont-4/1K", "Cont-4/2K", "Cont-8/125",
        "Cont-8/250", "Cont-8/500", "Cont-8/1K", "Cont-8/2K", "Cont-16/250", "Cont-16/500",
        "Cont-16/1K", "Cont-16/2K", "Cont-32/1K", "Cont-32/2K", "Cont-64/500", "Cont-64/1K",
        "Cont-64/2K"
]
MODES += CONTESTIA
MODES += ["THORM", "THOR4", "THOR5", "THOR8", "THOR11", "THOR16", "THOR22", "THOR25", "THOR32",
          "THOR44", "THOR56", "THOR25x4", "THOR50x1", "THOR50x2", "THOR100"]
MODES += ["CW"]
# Hell sends pictures of characters: modem_decode -ocr reads the received
# columns back as text with the transmitter's font (tools/hell_ocr.cxx).
HELL = ["FELDHELL", "SLOWHELL", "HELLX5", "HELLX9", "FSKH245", "FSKH105", "HELL80"]
MODES += HELL
# FSQ: the corpus clip holds only FSQ's header (fldigi's generator sent no text
# from FSQ's own transmit pane). tests/proto_check.py tests the protocol.
MODES += ["FSQ", "IFKP"]   # IFKP: the clip is idle tone, no text (as FSQ)
CHANNELS = ["clean", "awgn10", "awgn3", "awgn0"]

# Modes with an upper-case-only alphabet: compare without regard to case.
UPPER_ONLY = {"THROB1", "THROB2", "THROB4", "THRBX1", "THRBX2", "THRBX4",
              "NAVTEX", "SITORB", "RTTY", "SCAMPFSK", "SCAMPOOK", "SCFSKFST",
              "SCFSKSLW", "SCOOKSLW", "SCFSKVSL", "CW"} | set(CONTESTIA) | set(HELL)

MATCH_SLACK = 1.0       # points
GOOD_SLACK = 0.01       # share of the baseline's good characters
GOOD_SLACK_MIN = 2      # characters
SKIP = 77


def read_manifest(path):
    with open(path, encoding="utf-8") as f:
        return {e["mode"]: e for e in map(json.loads, f)}


def decode(decoder, mode, carrier, wav, extra=()):
    if mode in HELL:
        extra = list(extra) + ["-ocr"]
    r = subprocess.run([decoder, "rx", mode, str(carrier), wav] + list(extra),
                       capture_output=True, timeout=300)
    if r.returncode != 0:
        raise RuntimeError("decoder exit status %d: %s" % (
            r.returncode, r.stderr.decode("latin-1").strip()[-400:]))
    out = r.stdout.decode("latin-1").strip("\n")
    if mode == "RTTY":      # RTTY wraps lines: a space comes out as a line end
        out = out.replace("\r", "").replace("\n", " ").strip()
    ref, cmp = TEXT, out
    if mode in UPPER_ONLY:
        ref, cmp = TEXT.upper(), out.upper()
    blocks = difflib.SequenceMatcher(None, cmp, ref, autojunk=False).get_matching_blocks()
    good = sum(b.size for b in blocks)
    match = round(100.0 * good / len(out), 2) if out else 0.0
    return {"match": match, "good": good, "chars": len(out)}, out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--decoder", required=True)
    ap.add_argument("--baseline", required=True)
    ap.add_argument("--corpus", default=os.environ.get("SIGID_CORPUS") or "~/src/sigid-corpus")
    ap.add_argument("--update", action="store_true")
    ap.add_argument("--modes", help="comma-separated: only these modes (no baseline write)")
    ap.add_argument("--args", default="", help="extra decoder options, e.g. '-tail 4' (no baseline write)")
    ap.add_argument("--subset", action="store_true",
                    help="the corpus is the committed subset: skip modes and levels it lacks")
    args = ap.parse_args()

    corpus = os.path.expanduser(args.corpus)
    if not os.path.isdir(corpus):
        print("SKIPPED: no corpus at %s (set SIGID_CORPUS to its directory)" % corpus)
        return SKIP

    baseline, known_poor = {}, {}
    if os.path.exists(args.baseline):
        with open(args.baseline, encoding="utf-8") as f:
            doc = json.load(f)
        known_poor = doc.get("known_poor", {})
        if not args.update:
            baseline = doc["scores"]

    print("corpus: %s" % corpus)
    print("%-8s %-7s %6s %6s %7s %9s  %s" % (
        "mode", "channel", "chars", "good", "match", "baseline", "result"))
    scores, failures = {}, []
    modes = MODES
    if args.modes:
        modes = args.modes.split(",")
    if (args.modes or args.args) and args.update:
        ap.error("--update writes the whole baseline: not with --modes or --args")
    for mode in modes:
        for chan in CHANNELS:
            where = "%s %s" % (mode, chan)
            try:
                man = read_manifest(os.path.join(corpus, chan, "manifest.jsonl"))
                if args.subset and mode not in man:
                    continue
                e = man[mode]
                got, out = decode(args.decoder, mode, e["carrier_hz"],
                                  os.path.join(corpus, chan, e["file"]), args.args.split())
            except (OSError, KeyError, ValueError, RuntimeError, subprocess.TimeoutExpired) as ex:
                failures.append("%s: %s: %s" % (where, type(ex).__name__, ex))
                continue
            scores.setdefault(mode, {})[chan] = got
            base = baseline.get(mode, {}).get(chan)
            why = []
            if args.update:
                result = "recorded"
            elif base is None:
                why.append("no baseline entry")
            else:
                if got["match"] < base["match"] - MATCH_SLACK:
                    why.append("match %.2f%% < baseline %.2f%%" % (got["match"], base["match"]))
                slack = max(GOOD_SLACK_MIN, math.floor(base["good"] * GOOD_SLACK))
                if got["good"] < base["good"] - slack:
                    why.append("good characters %d < baseline %d" % (got["good"], base["good"]))
                if not why:
                    better = got["match"] > base["match"] + MATCH_SLACK or got["good"] > base["good"] + slack
                    result = "ok (better)" if better else "ok"
                    if mode in known_poor:
                        result += " [known poor]"
            if why:
                result = "FAIL"
                failures.append("%s: %s\n    decoded: %r" % (where, "; ".join(why), out[:100]))
            print("%-8s %-7s %6d %6d %6.1f%% %9s  %s" % (
                mode, chan, got["chars"], got["good"], got["match"],
                "-" if base is None else "%.1f%%" % base["match"], result))

    if failures:
        print("\n%d failure(s):" % len(failures))
        for f in failures:
            print("  " + f)
        return 1
    if args.update:
        doc = {"about": "Decode scores check.py compares against. Rewrite with check.py --update.",
               "known_poor": known_poor,
               "scores": scores}
        with open(args.baseline, "w", encoding="utf-8", newline="\n") as f:
            json.dump(doc, f, indent=1)
            f.write("\n")
        print("wrote %s" % args.baseline)
    return 0


if __name__ == "__main__":
    sys.exit(main())
