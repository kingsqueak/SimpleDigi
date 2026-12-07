# This is very alpha

This is a very early release, only tested on Mac here so far due to limited hardware.

![SimpleDigi 0.2.0's main window, receiving BPSK63](docs/main.png)

The main window of version 0.2.0, reading a test signal.

# A Special Thanks

For years I've used fldigi the immense body of work by Dave Freese Jr W1HKJ

Without Dave's work, a massive body of work, this would not be possible and 
I likely would not have developed my fondness for keyboard mode digital 
operating on the bands. The contribution Dave has made to the hobby is amazing.

This project is my noodling around with Dave's work to experiment with the
impact and benefits of modern SDR transceivers. This project is specifically
designed for SDRs and operating on their I/Q streams via TCI connections.

My test equipment consists of an Anan 7000dle MkII and a SunSDR2dx using
SimpleHPSDR and ExpertSDR3 software with SimpleDigi as the client/modem

## The Purpose

This is designed to be optimized for SDR rigs over TCI using I/Q streams
at 9kHz width (the full width of the keyboard modes window on all bands).

SDRs allow for decoding and transmitting anywhere in the span range as there
are no limitations of roofing filters or sound card pass bands to worry about
frequency rolloff that would negatively affect encoding or decoding

The dial frequency is indicated on the waterfall and you should open your RX
and TX filters from 0-9000 on the SDR. If you click tune a signal below the 
dial frequency, the software will slide the tuning so that you will TX within
the set filters.

I separated out the modems and ported them to C++ for modularity and designed
the engine process to allow for more efficient multi-mode decoding of streams.

Made essentially for my preferences for operating with a nod towards compatibility 
with the NBEMS suite fldigi pioneered. SimpleDigi will work with flmsg, flarq, flamp  
if you have them installed. I may make parallel versions to match the overall UI
in the future.

# SimpleDigi

A standalone modem engine for amateur-radio digital modes, with no GUI
toolkit in it. A separate Avalonia UI will talk to it over a WebSocket. The
modem DSP code comes from [fldigi](https://www.w1hkj.org/) by way of
TCIdigi; fldigi upstream is no longer tracked.

Status: milestone 1, groups A, B and C. PSK, MT63, DominoEX, Throb,
NAVTEX/SITOR-B, SCAMP, RTTY, MFSK, Olivia, Contestia, THOR, CW, Hell, FSQ,
IFKP and WEFAX build and decode with no FLTK and no Qt, and so do RSID and
the SigID signal identifier. MFSK, THOR, FSQ, IFKP and WEFAX pictures and
Hell's raster come out row by row (`image-row`); FSQ's and IFKP's own
protocols (directed messages, heard list, reply requests) come out as
`message` events. Modes are listed in a registry each modem adds itself to.

Milestone 4: every modem is modernised (`docs/MODERNISING.md`, finished
2026-12-03): none uses fldigi's global state, so the engine can run several
decoders of any mode at once at different carriers (`decoder.create` in
`docs/PROTOCOL.md`).

Milestone 2: `simpledigi-engine` is the engine process. It takes audio and
rig state from a TCI server (or a recording), runs a modem with RSID and
SigID beside it, and serves clients over one WebSocket: decoded text,
status, spectrum rows, pictures. `clients/sdcli.py` is a command-line
client. It also transmits over TCI (text in every mode but WEFAX, a tuning
carrier) and sets the radio's frequency and mode. Transmit is locked every
time the engine starts, until a client unlocks it, and a watchdog unkeys
when that client goes away or a transmission runs too long. Start with
`engine/README.md`; `docs/PROTOCOL.md` is what a client
sends and receives, `docs/INTERFACE.md` what a modem is handed and emits.
The `modem_decode` and `sigid_scan` tools work on recordings without the
engine.

`compat/HOOKS.md` lists what each modem needs from the program around it,
and every change made to copied fldigi code. Packet was not brought in (same file).

Licence: GPL-3.0-or-later (see `COPYING`). `dsp/gfft.h` is LGPL-3.0-or-later
and `compat/fldigi/ringbuffer.h` carries the PortAudio permissive licence;
each file's header says which applies.

## Layout

| Path | Holds |
|---|---|
| `modems/<name>/` | one directory per modem: `psk`, `mt63`, `dominoex`, `throb`, `navtex`, `scamp`, `rtty`, `mfsk`, `olivia` (with Jalocha's MFSK core in `jalocha/`, also used by Contestia and SigID), `contestia`, `thor`, `cw`, `rsid`, `feld` (Hell), `fsq`, `ifkp`, `wefax`; each has a `register.cxx`; `base` holds the mode registry, the interface of a modernised modem (`modem_api.h`, `context.h`, `modem_base.h`) and fldigi's `modem` base class, which no modem derives from any more |
| `host/` | what fldigi's globals were, as things a host owns: the settings (`settings_store.h`), the spectrum (`audio_spectrum.h`), the transmit audio (`txout.h`: level, limiter, soft start, CW ID, video ID, pretone), and what RSID and SigID are handed (`listener.h`) |
| `sigid/` | SigID, the signal identifier, and its receiver (`SigIdReceiver`, in `sigid_trx.cxx`) |
| `dsp/` | filters, FFT, Viterbi, small math helpers |
| `engine/` | `simpledigi-engine`: modem thread and receive loop, event queue, WebSocket server, settings file, TCI client, the transmit path with its lock and watchdog, and its end-to-end tests; see `engine/README.md` |
| `clients/` | `sdcli.py`, a command-line client for the engine (Python standard library only) |
| `docs/` | `INTERFACE.md` (the modem interface and its typed events), `PROTOCOL.md` (the client protocol, version 2) and `MODERNISING.md` (how a modem is freed of fldigi's globals, so that several can run at once) |
| `compat/include/` | `tcidigi_version.h`, the one stand-in header left (the version string some modems send) |
| `compat/fldigi/` | headers copied from fldigi that belong to no single modem: the mode table (`globals.h`), `ascii.h`, `gettext.h`, `util.h` |
| `compat/config.h.in` | takes the place of the autotools `config.h` |
| `compat/HOOKS.md` | the record of what each modem needed from fldigi before it was modernised; the shim that stood in for it went in S4f |
| `tools/` | `modem_decode` (with `decode_sink.cxx`, where its modem, RSID and SigID report, and `hell_ocr.cxx`, which reads Hell's raster back as text for scoring; `-iq` decodes wideband IQ through the engine's own IQ decimator and channel), `sigid_scan`, and `tci_rx.py` (records receive audio over TCI; receive only) |
| `tests/` | `check.py` and its baseline, `sweep.py` (the sensitivity sweep) and its baseline in `sweep/`, `image_check.py`, `proto_check.py` (FSQ, IFKP, WEFAX by loopback), `rsid_check.py`, `sigid/` (SigID scoring), and a corpus subset |

`compat/include` comes first on the include path. Never copy a real fldigi
header into the tree if a stand-in of the same name is in `compat/include`:
a copy next to the file that includes it would take precedence. The other
way round, a header fldigi has and the tree lacks can be found on the system
instead: `<FL/filename.H>` came from an FLTK in `/usr/local/include` and
`"notify.h"` from macOS's SDK, and both built on the Mac only. After adding
a modem, `ninja -C build -t deps | grep -v SimpleDigi` should show only
system and library headers.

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
8 kHz audio whatever rate the modem runs at. `-maxtx S` (default 300) and
`-maxtext N` (default 4 MB) cap transmitted audio and received text; hitting a
cap exits with status 3. `-rsid` listens for RSIDs (rx)
or sends the mode's RSID first (tx); `-sigid` runs SigID on the received
audio and prints each signal it identifies. `tx` only writes a file; nothing
here can key a radio.

## Test

```bash
ctest --test-dir build --output-on-failure
```

| Test | Recordings |
|---|---|
| `corpus_subset` | `tests/corpus/`: PSK (four modes, four levels) and one or two modes of each other modem at `clean` and `awgn3` |
| `corpus_full` | every mode in `check.py` at `clean`, `awgn10`, `awgn3`, `awgn0` from the full SigID corpus in `$SIGID_CORPUS`, default `~/src/sigid-corpus`; reported as skipped when that directory does not exist |
| `sweep_tool` | the sensitivity sweep (`tests/sweep.py`) on two quick modes through the IQ path, within the spread of `tests/sweep/awgn.json`; skipped without numpy |
| `registry` | every registered mode builds and reports its registered bandwidth, and every setting a modernised modem declares exists in the settings store with the same type and default (`modem_decode --check-registry`) |
| `modern_alone` | the modernised modems link with their base class and the DSP library and nothing else (no shim, no global), and two of them run at once without disturbing each other |
| `modern_guard` | no file of a modernised modem includes a forbidden header or names a global (`tests/modern_guard.py`) |
| `host_ids` | the host's CW ID, pretone and video ID on a transmission (`tests/id_check.py`) |
| `engine_decoders` | two decoders in one engine on a recording of two signals: each prints what `modem_decode` prints alone; the commands, events, snapshot and limits of `decoder.create` |
| `image_mfsk`, `image_thor` (and `_grey`) | send a test card and receive it through the image-row hooks (`image_check.py`) |
| `rsid_loop`, `rsid_loop_0db` | send twelve modes' RSIDs and check the detector names each (`rsid_check.py`) |
| `engine_protocol` | the engine's greeting, the token, roles and origins, commands, the validation of every field, errors, settings file, spectrum frames, `rx.history`, two clients |
| `engine_protocol_v2` | the version handshake, session id, event numbers, event times against the audio clock, the time line, RF frequencies, messages, the radio's PTT state |
| `engine_flow` | the engine's event queue overflowing (clients are told to resynchronise), a client that does not read (it loses spectrum only), a client too slow for the events (closed with 4001) |
| `engine_tx_safety` | a start that waits cannot key after the source or the radio connection changed; rig commands never reach a keyed radio; the unkey when the radio does not read |
| `engine_wav` | twelve recordings of eleven modes through the engine one after another; the text the command-line client prints must equal `modem_decode`'s |
| `engine_tci` | a recording played in real time by a fake TCI server (`engine/tests/tci_fake.py`) into the engine; text, rig state, level reports, restart from the settings file; about 30 s |
| `engine_image` | a picture, a Hell raster and a fax received through the engine equal what `modem_decode` receives; an RSID is reported |
| `engine_tx` | transmit against the fake TCI server: the lock and the holder rule, every `tx.*` command, `rig.set`, tune, the time limits, one transmission received back over TCI, `sdcli --tx`; about 30 s |
| `engine_tx_watchdog` | PTT drops when the client that holds transmit is killed mid-send or falls silent, when the radio stops taking audio, when the TCI link breaks, on SIGTERM, on a crash, and when the modem thread hangs; about a minute |
| `engine_tx_modes_1` to `_4` | every mode transmits a text through the fake TCI server; the audio the server received is decoded by a second engine (Hell: by `modem_decode -ocr`) and must hold the text |
| `sigid_subset`, `sigid_full` | SigID identification rate against `tests/sigid/baseline.json`; `sigid_full` takes about 5 minutes and is skipped without the corpus |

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

## Sensitivity sweep

`tests/sweep.py` measures the S/N (dB in 2500 Hz) at which each mode copies
50 % and 90 % of a text, false text from noise alone and the time to the first
characters, in 1 dB steps with many trials, optionally with fading, frequency
offset, interference, clicks, low levels or through the IQ path. Its baseline
for every mode is `tests/sweep/awgn.md`; any change to a decoder is measured
against it. See `tests/sweep/README.md`.

## Comparison with TCIdigi

`~/src/sigid-corpus/baseline-tcidigi.json` (session S0b) records what TCIdigi
decoded from every corpus clip. `tests/compare_tcidigi.py --decoder
build/modem_decode --nosql [--prefix MFSK,OLIVIA,...]` decodes the same clips
the way that run was made (trailing input 45 s for the long-interleave
families, 1 s of quiet input first, text counted to 1 s after the clip plus
anything up to the last correct run) and scores both with TCIdigi's `run4`
measure (characters in correct runs of 4 or more, case and spacing ignored).

Use `--nosql`: TCIdigi ran at a fresh fldigi's squelch level 30, which sits on
the sync threshold of Olivia and Contestia (30/5 + 3 = 9): at 30 small
differences tip whole clips to nothing (Cont-8/2K at 3 dB: 0 correct
characters at 30, 403 at 25; TCIdigi 19). Squelch only hides idle-band
garbage, so the comparison runs with it off and counts correct characters.

Result (2026-12-01): Group B (MFSK, Olivia, Contestia, THOR, CW), 256 clip and
noise-level pairs: SimpleDigi 38,529 correct characters, TCIdigi 25,178; one
pair lower, MFSK8 clean (39 vs 46), which ranges from 35 to 52 with the length
of the quiet lead-in alone (start-up timing). Modes that TCIdigi itself
decodes poorly are marked in `known_poor` only where SimpleDigi is poor as
well (MFSK64L/128L, OLIVIA-4/125, 8/125, 64/500, 64/1K, Cont-64/500, THOR4:
slow or long-interleave modes in a 20 s clip). Many other TCIdigi entries
are zero only because of its squelch 30 (every Contestia mode but 4/125,
4/500 and 4/1K; OLIVIA-16/500, 32/1K, 8/250 at some levels; MFSK11 and MFSK22
clean) and are no reference for those modes: SimpleDigi decodes them. Group A, 332 pairs: 360,282
against 247,849; lower: DOMEX4 clean/3 dB and DOMEXM 3/0 dB (DominoEX
acquisition, see `known_poor`). SCAMPOOK and SCFSKFST decoded nothing and were
removed on 2026-12-04.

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
| `modems/psk/*.cxx` | `psk/` |
| `modems/mfsk/*.cxx` | `mfsk/` |
| `modems/{mt63,dominoex,throb,navtex,scamp,rtty}/` | the same directory names in `src/` (fldigi's `rtty/fsk.cxx`, FSK keying through a serial port, is not taken: S4b; nor `scamp/view_scamp.cxx`, a signal browser SCAMP never made) |
| `compat/fldigi/{coordinate,locator,strutil,re}.cxx`, `compat/fldigi/compat/regex.c` | `misc/`, `compat/`: helpers NAVTEX uses (`synop-src/`, the SYNOP decoder RTTY fed, was dropped in S4b) |
| `modems/cw/morse.cxx` | `cw/` |
| `modems/feld/*.cxx` (the modem and its 15 fonts), `modems/fsq/{fsq,fsq_varicode}.cxx`, `modems/ifkp/{ifkp,ifkp_varicode,tux}.cxx`, `modems/wefax/wefax.cxx` | `feld/`, `fsq/`, `ifkp/`, `wefax/` |
| `dsp/{filters,fftfilt,viterbi}.cxx` | `filters/` |
| `dsp/misc.cxx` | `misc/` |
| `compat/fldigi/{threads,timeops}.cxx` | `misc/` |
| every `.h` in `modems/`, `dsp/`, `compat/fldigi/` | `include/` |
| `compat/fldigi/qrunner/fqueue.h` | `qrunner/` |
| `compat/fldigi/compat/mingw.h` | `compat/` |

Those files are unmodified, except where `compat/HOOKS.md` ("Changes to
copied fldigi source") says otherwise: three bug fixes in
`modems/mt63/dsp.h` and Olivia's `pj_mfsk.h`, and the Group C modems, which
own dialogs or draw pictures and were split into DSP and display
(`feld.cxx`, `fsq.cxx`, `ifkp.cxx`, `wefax.cxx`). The files
named `*-pic.cxx` in `modems/` and `modems/base/heard_list.h` (FSQ's and
IFKP's heard list) are new headless code in place of fldigi's FLTK windows. `engine/`, `clients/` and
`docs/` are new code, not from fldigi; `engine/tci.cxx` follows TCIdigi's
`src/rigcontrol/tci.cxx` and `engine/tests/tci_fake.py` is TCIdigi's
`scripts/sigid/tci_fake.py`, unmodified. `tools/` (`tools/decode_sink.cxx`
is what the proof of concept's shim collected for `modem_decode`) and
`tests/check.py` come from the proof of concept (`engine-poc/`, not
committed in TCIdigi).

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
(MSYS2 UCRT64). It does not run on a push: start it by hand
(`gh workflow run CI --ref BRANCH`) or open a pull request. All three passed on 2026-12-01 with the same
baseline, so the noisy recordings decode alike on x86-64 and arm64. The
repository is `kingsqueak/SimpleDigi` on GitHub.
