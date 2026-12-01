# SimpleDigi

A standalone modem engine for amateur-radio digital modes, with no GUI
toolkit in it. A separate Avalonia UI will talk to it over a socket. The
modem DSP code comes from [fldigi](https://www.w1hkj.org/) by way of
TCIdigi; fldigi upstream is no longer tracked.

Status: milestone 0. The PSK modem builds and decodes with no FLTK and no
Qt. There is no engine process yet, only the `psk_decode` tool.

Licence: GPL-3.0-or-later (see `COPYING`). `dsp/gfft.h` is LGPL-3.0-or-later
and `compat/fldigi/ringbuffer.h` carries the PortAudio permissive licence;
each file's header says which applies.

## Layout

| Path | Holds |
|---|---|
| `modems/<name>/` | one directory per modem: `psk`, plus `base` (the modem base class), `mfsk` (interleaver and varicode, used by PSK) and `cw` (Morse table) |
| `dsp/` | filters, FFT, Viterbi, small math helpers |
| `compat/include/` | hand-written stand-ins for UI headers (waterfall, `fl_digi.h`, ...) |
| `compat/fldigi/` | headers and support code copied unmodified from fldigi that belong to no single modem |
| `compat/shim.cxx` | global state, spectrum service and UI hooks the modems call |
| `compat/config.h.in` | takes the place of the autotools `config.h` |
| `tools/` | `psk_decode`, and `tci_rx.py` (records receive audio over TCI; receive only) |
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

## psk_decode

```
psk_decode rx MODE CARRIER_HZ in.wav          decode an 8 kHz mono recording to stdout
psk_decode rx MODE CARRIER_HZ -               decode raw 8 kHz s16le from stdin
psk_decode tx MODE CARRIER_HZ out.wav "text"  write a transmission to a file
```

`MODE` is `BPSK31`, `QPSK31`, `BPSK63` or `PSK125R`. `-v` shows status and
log lines, `-nosql` turns squelch off, `-noafc` turns AFC off. `tx` only
writes a file; nothing here can key a radio.

## Test

```bash
ctest --test-dir build --output-on-failure
```

| Test | Recordings |
|---|---|
| `corpus_subset` | `tests/corpus/`: the four modes at `clean`, `awgn10`, `awgn3`, `awgn0` |
| `corpus_full` | the same modes and levels from the full SigID corpus in `$SIGID_CORPUS`, default `~/src/sigid-corpus`; reported as skipped when that directory does not exist |

While only PSK is built, both run the same sixteen recordings. They diverge
as modes are added: the subset stays small.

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
python3 tests/check.py --decoder build/psk_decode --baseline tests/baseline.json --update
```

The baseline was recorded on macOS arm64 (Apple clang) by this engine, and
matches the output of the earlier proof of concept byte for byte. It is not
yet a comparison with what TCIdigi decodes. At present all sixteen scores
are the same with `-O0`, `-O3`, `-ffp-contract=off` and GCC 16 on the same
Mac.

To add a mode: put its sources under `modems/<name>/`, add them to
`CMakeLists.txt`, add the mode to `MODES` in `check.py`, copy its four
recordings and manifest lines into `tests/corpus/`, and run `--update`.

## Where the code came from

TCIdigi (<https://github.com/kingsqueak/TCIdigi>), commit
`14e3c3c70a3d0ec6e066580bb90cf39229e478c9` (2026-11-09), fldigi 4.2.13 base.
Only the files the build includes were copied.

| Here | From `src/` in TCIdigi |
|---|---|
| `modems/base/modem.cxx` | `trx/` |
| `modems/psk/*.cxx` | `psk/` |
| `modems/mfsk/*.cxx` | `mfsk/` |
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

## Windows: not yet built

No Windows cross compiler was available, so nothing here has been compiled
for Windows. The CMake file adds what fldigi's configure script would
(`__WOE32__`, `_WINDOWS`, `-mthreads`, `ws2_32`), refuses MSVC, and
`psk_decode` switches stdin and stdout to binary mode. Places in the copied
code likely to cause trouble with a current MinGW-w64:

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
(MSYS2 UCRT64). It has never run: the repository has no GitHub remote.
Linux and Windows are therefore untested, and the baseline may need a
tolerance or a per-platform file if another CPU or C library decodes the
noisy recordings differently.
