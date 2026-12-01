# SimpleDigi

A standalone modem engine for amateur-radio digital modes, with no GUI
toolkit in it. A separate Avalonia UI will talk to it over a socket. The
modem DSP code comes from [fldigi](https://www.w1hkj.org/) by way of
TCIdigi; fldigi upstream is no longer tracked.

Status: milestone 1, group A. PSK, MT63, DominoEX, Throb, NAVTEX/SITOR-B,
SCAMP and RTTY build and decode with no FLTK and no Qt. There is no engine
process yet, only the `modem_decode` tool. `compat/HOOKS.md` lists what each
modem needs from the program around it. Packet was not brought in (same file).

Licence: GPL-3.0-or-later (see `COPYING`). `dsp/gfft.h` is LGPL-3.0-or-later
and `compat/fldigi/ringbuffer.h` carries the PortAudio permissive licence;
each file's header says which applies.

## Layout

| Path | Holds |
|---|---|
| `modems/<name>/` | one directory per modem: `psk`, `mt63`, `dominoex`, `throb`, `navtex`, `scamp`, `rtty`, plus `base` (the modem base class), `mfsk` (interleaver and varicode, used by PSK) and `cw` (Morse table) |
| `dsp/` | filters, FFT, Viterbi, small math helpers |
| `compat/include/` | hand-written stand-ins for UI headers (waterfall, `fl_digi.h`, ...) |
| `compat/fldigi/` | headers and support code copied unmodified from fldigi that belong to no single modem |
| `compat/shim.cxx` | global state, spectrum service and UI hooks the modems call |
| `compat/config.h.in` | takes the place of the autotools `config.h` |
| `tools/` | `modem_decode`, and `tci_rx.py` (records receive audio over TCI; receive only) |
| `tests/` | `check.py`, its baseline, and a corpus subset |

`compat/include` comes first on the include path. Never copy a real fldigi
header into the tree if a stand-in of the same name is in `compat/include`:
a copy next to the file that includes it would take precedence.

## Build

Needs a C++17 compiler, CMake 3.20 or later, Ninja (or Make), pkg-config,
Python 3, libsndfile and libsamplerate.

| System | Packages |
|---|---|
| macOS (Homebrew) | `cmake ninja pkgconf libsndfile libsamplerate` |
| Debian, Ubuntu | `cmake ninja-build g++ pkg-config python3 libsndfile1-dev libsamplerate0-dev` |
| Windows (MSYS2 UCRT64) | `mingw-w64-ucrt-x86_64-` + `gcc cmake ninja pkgconf python libsndfile libsamplerate` |

```bash
cmake -S . -B build -G Ninja
cmake --build build
```

The default build type is `RelWithDebInfo` (`-O2`).

## modem_decode

```
modem_decode rx MODE CARRIER_HZ in.wav          decode an 8 kHz mono recording to stdout
modem_decode rx MODE CARRIER_HZ -               decode raw 8 kHz s16le from stdin
modem_decode tx MODE CARRIER_HZ out.wav "text"  write a transmission to a file
modem_decode --list                             list the modes, with ADIF mode, submode and bandwidth
modem_decode modes                              list the mode names only
```

`MODE` is a registered mode name (`modem_decode --list`); case does not
matter, and `_` stands for `/`, so the SigID corpus names (`OLIVIA-8_500`) work. Options: `-v`
shows status and log lines, `-nosql` turns squelch off, `-noafc` turns AFC
off, `-tail S` feeds S seconds of silence after a recording (default: the mode's
`flush_s` in the registry, 8 for MT63, whose long interleaver prints late). A modem that runs
at another sample rate than 8 kHz (DominoEX 5/11/22/44/88) gets the audio
converted. `-image FILE` writes the last picture received (MFSK, THOR) to a `.png`,
`.pgm` (grey) or `.ppm` file with `rx`, and with `tx` sends the picture in a
binary PPM or PGM file before the text (`-grey` sends it grey). `tx` writes
8 kHz audio whatever rate the modem runs at. `tx` only writes a file; nothing
here can key a radio.

## Test

```bash
ctest --test-dir build --output-on-failure
```

| Test | Recordings |
|---|---|
| `corpus_subset` | `tests/corpus/`: PSK (four modes, four levels) and one or two modes of each other modem at `clean` and `awgn3` |
| `corpus_full` | every mode in `check.py` at `clean`, `awgn10`, `awgn3`, `awgn0` from the full SigID corpus in `$SIGID_CORPUS`, default `~/src/sigid-corpus`; reported as skipped when that directory does not exist |

`tests/check.py` decodes each recording and scores the output against the
text that was transmitted. It fails when, compared with
`tests/baseline.json`:

- **match** (share of the decoded text that is correct) drops by more than
  one point, or
- **good** (number of correct characters) drops by more than 1 % (at least
  2 characters). This catches a decoder that stops early but is right about
  the little it prints.

To see the table:

```bash
ctest --test-dir build -V
```

After a change that is meant to alter the scores, rewrite the baseline from
the full corpus and review the diff:

```bash
python3 tests/check.py --decoder build/modem_decode --baseline tests/baseline.json --update
```

The baseline was recorded on macOS arm64 (Apple clang) by this engine, and
matches the output of the earlier proof of concept byte for byte. It is not
yet a comparison with what TCIdigi decodes. At present all sixteen scores
are the same with `-O0`, `-O3`, `-ffp-contract=off` and GCC 16 on the same
Mac.

## Mode registry

Each modem directory has a `register.cxx` listing the modes its class runs:
name, fldigi's long and log names, ADIF mode and submode, video-ID text,
bandwidth, a factory function and the trailing silence a recording needs
(`modems/base/registry.h`). `SIMPLEDIGI_REGISTER_MODES` adds them to the
registry from a static initialiser, so there is no central mode table to
edit. fldigi's `mode_info[]` table, which the copied modem code still reads,
is filled from the registry (`modems/base/registry.cxx`). The modem library
is a CMake OBJECT library, not a static archive: a linker would drop the
`register.cxx` objects from an archive, since nothing calls them by name.

To add a mode: put its sources under `modems/<name>/` with a `register.cxx`,
add them to `CMakeLists.txt`, add the mode
to `MODES` in `check.py`, copy a few recordings into the subset with
`tests/add_subset.py MODE`, and run `--update`. Modes that decode poorly
for a known reason go in the baseline's `known_poor` table. Scoring compares
upper-case-only modes (Throb, NAVTEX, SCAMP, RTTY, Contestia) without regard to case.

## Where the code came from

TCIdigi (<https://github.com/kingsqueak/TCIdigi>), commit
`14e3c3c70a3d0ec6e066580bb90cf39229e478c9` (2026-11-09), fldigi 4.2.13 base.
Only the files the build includes were copied.

| Here | From `src/` in TCIdigi |
|---|---|
| `modems/base/modem.cxx` | `trx/` |
| `modems/psk/*.cxx` | `psk/` |
| `modems/mfsk/*.cxx` | `mfsk/` |
| `modems/{mt63,dominoex,throb,navtex,scamp,rtty}/` | the same directory names in `src/` (`rtty` also holds `fsk.cxx`) |
| `compat/fldigi/{coordinate,locator,strutil,re,synop}.cxx`, `compat/fldigi/compat/regex.c` | `misc/`, `synop-src/`, `compat/`: helpers NAVTEX and RTTY use |
| `modems/cw/morse.cxx` | `cw/` |
| `dsp/{filters,fftfilt,viterbi}.cxx` | `filters/` |
| `dsp/misc.cxx` | `misc/` |
| `compat/fldigi/{threads,timeops}.cxx` | `misc/` |
| every `.h` in `modems/`, `dsp/`, `compat/fldigi/` | `include/` |
| `compat/fldigi/qrunner/fqueue.h` | `qrunner/` |
| `compat/fldigi/compat/mingw.h` | `compat/` |

Those files are unmodified. `compat/shim.cxx`, `compat/poc.h`,
`compat/include/`, `tools/` and `tests/check.py` come from the proof of
concept (`engine-poc/`, not committed in TCIdigi). `compat.h` and
`compat/mingw.h` are not used on macOS; Windows includes them.

## Windows

The MSYS2 UCRT64 build passes in CI (2026-12-01). The CMake file adds what fldigi's configure script would
(`__WOE32__`, `_WINDOWS`, `-mthreads`, `ws2_32`), refuses MSVC, and
`modem_decode` switches stdin and stdout to binary mode. These places in the
copied code did not break the current MinGW-w64 build, but they are the
first to look at if it changes:

- `compat/fldigi/timeops.cxx` includes `compat.h` and so `compat/mingw.h`,
  an old shim that redefines `mkdir`, `unlink`, `getcwd`, `getenv` and
  `rename`, and declares its own `sleep`, `socketpair` and `utsname`. Those
  may clash with today's headers; the file seems to need none of it.
- `timeops.cxx` and `timeops.h` define or declare `gmtime_r` and
  `localtime_r`. MinGW-w64's winpthreads can provide them as inline
  functions, which would conflict.
- `serial.h` (reached through `main.h` and `ptt.h`) and `test_signal.h`
  include `windows.h`, while `qrunner.h` includes `winsock2.h` later.
  winsock2 wants to come first.
- `windows.h` defines many macros (`ERROR`, `interface`, `small`, ...) that
  can collide with fldigi identifiers.
- `fftfilt.cxx`, `threads.cxx` and `qrunner.h` include `unistd.h`, and the
  threading code needs pthreads and POSIX semaphores. MinGW-w64 supplies
  them; MSVC does not.

## CI

`.github/workflows/ci.yml` builds and tests on Linux, macOS and Windows
(MSYS2 UCRT64) on every push. All three passed on 2026-12-01 with the same
baseline, so the noisy recordings decode alike on x86-64 and arm64. The
repository is private: `kingsqueak/SimpleDigi`.
