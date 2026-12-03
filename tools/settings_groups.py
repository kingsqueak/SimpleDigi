#!/usr/bin/env python3
"""Which settings page each modem setting belongs on, found from the source.

The settings are the rows of host/settings_table.inc (once fldigi's
CONFIG_LIST, cut to the settings the engine reads). This script reads the
engine's source and writes, for every setting some engine code reads, the
page it goes on:

  the modem's directory name   read by that modem only (modems/rtty -> "rtty"),
                               or named after it (rtty_shift, which RSID and
                               SCAMP read as well)
  "general"                    read by several modems, or by the code they share;
                               also one modem's setting the engine host reads
                               too and that is not named after the modem
                               (myCall: FSQ's protocol and the host's CW ID)

A setting nothing reads is left out; the engine reports it as "unused" and a
client does not show it (the script says so on stderr: such a row can go from
the table). So a new modem's settings get a page of their own by being read
in modems/<name>/, with nothing listed by hand.

Usage: settings_groups.py REPOSITORY OUTPUT.inc
Run by CMake; the output is included by engine/settings.cxx.
"""
import os
import re
import sys

# Directory -> the page's title. A directory that is not here gets its name in
# capitals, so a new modem needs no entry.
TITLES = {
    "general": "All modes",
    "contestia": "Contestia",
    "dominoex": "DominoEX",
    "feld": "Feld Hell",
    "navtex": "NAVTEX and SITOR-B",
    "olivia": "Olivia",
    "scamp": "SCAMP",
    "sigid": "Signal identification (SigID)",
    "rsid": "RSID",
    "thor": "Thor",
    "throb": "Throb",
    "wefax": "Weather fax",
}
# Other beginnings of a setting's name that mean a modem.
ALIASES = {"feld": ["hell"], "navtex": ["nvtx"], "dominoex": ["dom"]}
SOURCE = (".cxx", ".cpp", ".c", ".h")
SKIP = ("settings_table.inc", os.path.join("engine", "settings.cxx"))


def settings(repo):
    """The names of the rows of host/settings_table.inc."""
    text = open(os.path.join(repo, "host", "settings_table.inc"), encoding="utf-8", errors="replace").read()
    return set(re.findall(r'^SD_ROW\(\s*\w+\s*,\s*(\w+)\s*,', text, re.M))


def readers(repo, names):
    """{setting: set of the modem directories whose code reads it ('' for shared code)}"""
    use = {}
    for top in ("modems", "sigid", "dsp", "compat", "engine", "host"):
        for d, _, files in os.walk(os.path.join(repo, top)):
            for f in sorted(files):
                path = os.path.join(d, f)
                rel = os.path.relpath(path, repo)
                if not f.endswith(SOURCE) or rel.endswith(SKIP):
                    continue
                parts = rel.split(os.sep)
                who = parts[1] if parts[0] == "modems" and len(parts) > 2 and parts[1] != "base" else \
                    "sigid" if parts[0] == "sigid" else "@host" if parts[0] in ("engine", "host") else ""
                text = open(path, encoding="utf-8", errors="replace").read()
                # Comments name settings without reading them (context.h's
                # example SD_SETTING line).
                text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
                text = re.sub(r"//[^\n]*", " ", text)
                # A modernised modem (docs/MODERNISING.md) declares its
                # settings with SD_SETTING(Struct, NAME, ...) and reads the ones
                # every modem has as base.NAME; the host, RSID and SigID read
                # the store by name: get_int("NAME"), set("NAME", ...).
                found = set(re.findall(r"\bget_(?:bool|int|double|string)\s*\(\s*\"(\w+)\"", text))
                found |= set(re.findall(r"\bset\s*\(\s*\"(\w+)\"", text))
                found |= set(re.findall(r"\bSD_SETTING\s*\(\s*\w+\s*,\s*(\w+)", text))
                found |= set(re.findall(r"\bbase\s*\.\s*(\w+)", text))
                for v in found:
                    if v in names:
                        use.setdefault(v, set()).add(who)
    return use


def named_after(name, modems, strict):
    """The modem whose name the setting's begins with. strict: a short name
    (cw) only counts when an underscore follows, so CWid stays general."""
    low = name.lower()
    best = ""
    for m in modems:
        for p in [m] + ALIASES.get(m, []):
            if low.startswith(p) and (not strict or len(p) >= 4 or low[len(p):len(p) + 1] == "_") and len(p) > len(best):
                best, hit = p, m
    return hit if best else ""


def group(name, who, modems):
    host = "@host" in who
    if "" in who and not named_after(name, modems, strict=True):
        return "general"       # the modems' shared code reads it (HighFreqCutoff: every mode)
    users = who - {"", "@host"}
    if len(users) > 1:
        users = users - {"rsid"} or users      # RSID sets other modems' settings when it changes mode
    if len(users) == 1:
        if host and not named_after(name, users, strict=False):
            return "general"   # the host reads it for every mode (myCall: the CW ID)
        return next(iter(users))
    if users:
        return named_after(name, sorted(users), strict=False) or "general"
    return named_after(name, modems, strict=True) or "general"


def main():
    repo, out = sys.argv[1], sys.argv[2]
    names = settings(repo)
    modems = sorted(d for d in os.listdir(os.path.join(repo, "modems"))
                    if d != "base" and os.path.isdir(os.path.join(repo, "modems", d))) + ["sigid"]
    use = readers(repo, names)
    rows = sorted((n, group(n, who, modems)) for n, who in use.items())
    for n in sorted(names - set(use)):
        print("settings_groups.py: %s: nothing reads it (unused)" % n, file=sys.stderr)
    groups = sorted({g for _, g in rows} - {"general"})
    lines = ["// Written by tools/settings_groups.py from the source. Do not edit.",
             "// SETTING_GROUP(setting, page): sorted by setting.  SETTING_PAGE(page, title)."]
    lines += ['SETTING_GROUP("%s", "%s")' % r for r in rows]
    lines += ['SETTING_PAGE("%s", "%s")' % (g, TITLES.get(g, g.upper())) for g in ["general"] + groups]
    text = "\n".join(lines) + "\n"
    os.makedirs(os.path.dirname(out) or ".", exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        f.write(text)


if __name__ == "__main__":
    main()
