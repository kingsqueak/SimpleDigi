#!/usr/bin/env python3
"""A modernised modem (docs/MODERNISING.md) includes none of fldigi's
headers that lead to a global: the settings, the status, the waterfall, the
UI, the transmit state, the fldigi modem base class.

    modern_guard.py DIR [DIR ...]

Every .cxx and .h file in each directory is read, except register.cxx (the
registry row, which is the host's side of the modem). Exit 1 names each
include that is not allowed. The link of tests/modern_alone.cxx is the other
half of the proof: this one says where the offending line is.
"""
import os
import re
import sys

FORBIDDEN = {"modem.h", "main.h", "fl_digi.h", "trx.h", "waterfall.h", "configuration.h", "status.h", "Viewer.h",
             "macros.h", "confdialog.h", "test_signal.h", "debug.h", "qrunner.h", "digiscope.h", "threads.h",
             "rsid.h", "sound.h", "hooksink.h", "bridge.h", "poc.h", "poc_c.h", "picture.h", "notify.h"}
GLOBALS = re.compile(r"\b(progdefaults|progStatus|active_modem|trx_state|hook_sink|main_modem|main_tx|ReedSolomon|SigID)\b|\bwf\s*->")

bad = 0
for d in sys.argv[1:]:
    for name in sorted(os.listdir(d)):
        if not name.endswith((".cxx", ".h")) or name == "register.cxx":
            continue
        path = os.path.join(d, name)
        with open(path, encoding="utf-8", errors="replace") as f:
            for n, line in enumerate(f, 1):
                m = re.match(r'\s*#\s*include\s*[<"]([^>"]+)[>"]', line)
                # a header of the file's own directory is its own (rsid.h in modems/rsid)
                if m and os.path.basename(m.group(1)) in FORBIDDEN and not os.path.exists(os.path.join(d, os.path.basename(m.group(1)))):
                    print("%s:%d: includes %s" % (path, n, m.group(1)))
                    bad += 1
                code = re.sub(r'"(?:[^"\\]|\\.)*"', '""', line).split("//")[0]   # not in comments or strings
                if GLOBALS.search(code):
                    print("%s:%d: names a global: %s" % (path, n, line.strip()[:100]))
                    bad += 1
if bad:
    print("FAIL: %d places where a modernised modem reaches outside its context" % bad)
    sys.exit(1)
print("PASS: %s" % ", ".join(sys.argv[1:]))
