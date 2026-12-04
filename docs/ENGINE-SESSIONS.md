# SimpleDigi: one session per milestone

Companion to `ENGINE-PLAN.md`. Each block below is a brief for a new
Claude Code session: start a session on the model named, paste the brief.
Run them in order; each one lists what it needs to be finished first.

Models are picked by what the work needs:

- **Fable 5.2**: design that everything later depends on, and anything
  that can key a transmitter.
- **Opus 5.5**: refactoring that needs judgement, checked by the corpus.
- **Sonnet 5.5**: repetitive work that follows a pattern already set.

| Session | Milestone | Model | Needs |
|---|---|---|---|
| S0 | 0. Repository, build, harness | Sonnet 5.5 | nothing |
| S0b | 0. Baseline from today's TCIdigi | Sonnet 5.5 | nothing (can run beside S0) |
| S1a | 1. Group A modems | Sonnet 5.5 | S0 |
| S1b | 1. Group B modems, registry, RSID, SigID | Opus 5.5 | S1a |
| S1c | 1. Group C modems | Opus 5.5 | S1b |
| S2a | 2. Protocol and engine host design, receive side | Fable 5.2 | S1a |
| S2b | 2. Transmit path and safety | Fable 5.2 | S2a |
| S2c | 2. Fix all 20 design review findings (see "Resume here" in the plan) | Fable 5.2 | S2b |
| S3a | 3. UI shell, waterfall, text panes | Opus 5.5 | S2c |
| S3b | 3. Settings pages and packaging | Sonnet 5.5 | S3a |
| S3c | 3b. Wideband IQ input, tuning and transmitting by RF frequency | Fable 5.2 | S3b |
| S4a | 4. Modernise PSK (sets the pattern) | Fable 5.2 | S1b, S2a |
| S4b | 4. Modernise each further modem | Opus 5.5 | S4a, one session per modem |
| S5a | 5. Contact fields, local ADIF log, worked-before, cty.dat | Opus 5.5 | S3c |
| S5b | 5. Macros and `.mdf` import | Opus 5.5 | S5a |
| S5c | 5. QRZ logbook, eQSL, lookups, UDP to loggers, keychain | Opus 5.5 | S5a |
| S5d | 5. NBEMS: ARQ socket and XML-RPC subset | Fable 5.2 | S5a |
| S5e | 5. PSK Reporter, callsign spotting, notifications | Sonnet 5.5 | S5a |
| S5f | 5. Contests | Sonnet 5.5 | S5b |
| S5g | 5. DX cluster panel | Sonnet 5.5 | S5a |
| S5h | 5. Text capture, WAV record, TX to WAV, audio monitor, event log | Opus 5.5 | S3c |
| S6a | 6a. JTTY receive | Fable 5.2 | S4 |
| S6b | 6a. JTTY transmit, on the air against WSJT-X | Fable 5.2 | S6a, S5b |

Reviews: at the end of each session, a Grok or Kimi review of the diff is
worth the wait for S2a, S2b and S4a, where a design mistake is expensive.

Rules every session follows:

- Read `~/src/SimpleDigi/docs/ENGINE-PLAN.md` first.
- The engine lives in `~/src/SimpleDigi` . The old
  program in `~/src/TCIdigi-sfclone` is reference only: do not edit it.
- Never transmit or tune. Never use `~/.tcidigi`. Radio tests use the fake
  TCI server (`scripts/sigid/tci_fake.py` in the old repository) unless
  the brief says otherwise and the user has confirmed the radio is on a
  dummy load in that session.
- The corpus in `~/src/sigid-corpus` is the test. A change that lowers a
  decode score is not finished.
- Tick the checkboxes in `ENGINE-PLAN.md` and set the milestone status.
- Do not create a remote or push unless the user says so.

---

## S0. Repository, build and regression harness (Sonnet 5.5)

Create `~/src/SimpleDigi` as a new git repository (GPL-3.0-or-later,
CMake, C++17) and bring the proof of concept in as its first content.

- Start from `~/src/TCIdigi-sfclone/engine-poc/`: `shim.cxx`,
  `psk_decode.cxx`, `check.py`, `tci_rx.py`, the stub headers in
  `include/`, and `build.sh` for the list of sources and flags.
- Copy the real sources and headers it compiles from
  `~/src/TCIdigi-sfclone/src` as files. No symlinks. Only copy the headers
  that are actually included (use `c++ -M`), not all of `src/include`.
  Record the source commit in the README.
- Layout: `modems/` (per-modem directories), `dsp/` (filters, FFT,
  Viterbi), `compat/` (stub headers and the shim), `tools/`
  (`psk_decode`), `tests/`.
- CMake build that produces `psk_decode`. No FLTK, no Qt.
- Turn `check.py` into the regression test, run by `ctest`: every corpus
  recording for the modes built so far, at all four noise levels, compared
  with a committed baseline file; fail if a score drops by more than one
  point. Corpus path from an environment variable, test skipped with a
  clear message when the corpus is absent.
- Commit a small corpus subset (the four PSK clips at each noise level, a
  few megabytes) under `tests/corpus/` so CI has something to run.
- GitHub Actions workflow for Linux, macOS and Windows (MSYS2 MinGW on
  Windows). Write it; it cannot run until the user creates the remote.
- Try the Windows build locally if a cross compiler is available; if not,
  list in the README what looks unportable.

Done when: a fresh clone builds with CMake on this Mac, `ctest` passes,
and the README says how to build and test. Report what is left for CI.

## S0b. Baseline from today's TCIdigi (Sonnet 5.5)

Record what the current Qt TCIdigi decodes from every corpus recording, so
the engine is measured against the shipping program.

- `~/src/TCIdigi-sfclone/scripts/sigid/live_check.py` already plays a WAV
  into fldigi through the fake TCI server with a throwaway config. Use the
  same approach, and read the received text back over XML-RPC
  (`text.get_rx`), after setting mode and carrier from the corpus
  `manifest.jsonl`.
- Score with the same method as `engine-poc/check.py`.
- Output: one JSON file, mode by noise level, with decoded length and
  match score. Save it in `~/src/sigid-corpus/` and tell the user where.

Done when: all 156 modes at four noise levels have a baseline entry, and
modes that decode badly even in TCIdigi are listed.

## S1a. Group A modems headless (Sonnet 5.5)

Needs S0. Add MT63, DominoEX, Throb, Navtex, SCAMP, RTTY and packet to
the engine repository by the same method as PSK: modem source unmodified,
stubs and shim extended only as far as the linker demands.

- One modem at a time. For each: copy sources, build, add its corpus modes
  to the test, commit.
- Replace `psk_decode` with a general `modem_decode MODE CARRIER file`.
- Keep a list in `compat/HOOKS.md` of every UI function and global each
  modem needed. That list is the input to the engine interface design.
- If a modem cannot be made to work without changing its source, stop on
  that modem, write down why, and go on to the next.

Done when: every Group A corpus mode decodes at or above the S0b baseline
(or the PoC score where no baseline exists yet).

## S1b. Group B modems, mode registry, RSID and SigID (Opus 5.5)

Needs S1a. Add MFSK, Olivia, Contestia, THOR, CW and RSID, then SigID.

- Same method. MFSK and THOR send and receive pictures: route picture
  data through a new hook (`image-row`), do not bring any picture widget
  code across.
- CW reads 93 settings and has keying outputs (serial, nanoIO, WinKeyer).
  Bring the decoder and the audio keyer; leave hardware keying out and
  list what was left.
- Replace the `mode_info` table with a registry that each modem adds
  itself to (name, ADIF name, bandwidth, factory function).
- RSID decode and encode, and the SigID code from `src/sigid`, running
  against the corpus.

Done when: Group B corpus modes pass, `modem_decode --list` prints modes
from the registry, and RSID identifies the modes in the corpus that carry
it.

## S1c. Group C modems (Opus 5.5)

Needs S1b. Hell (17 files), FSQ, IFKP, WEFAX.

- These own dialogs or draw pictures. Split each into DSP and display;
  bring the DSP, send display data as events. Changing modem source is
  allowed here.
- FSQ and IFKP have their own text protocols (directed messages, heard
  lists). Keep that logic in the modem; expose it as events.
- WEFAX: 17 FLTK includes. If the split is more than a few days of work,
  stop and report; it may be dropped.

Done when: Hell, FSQ and IFKP corpus modes pass, and WEFAX is either in
or has a written reason for being left out.

## S2a. Protocol and engine host, receive side (Fable 5.2)

Needs S1a (more modems make a better design, but Group A is enough).

- Design the modem interface from `compat/HOOKS.md` and the table in
  `ENGINE-PLAN.md`: settings object, spectrum service, event sink,
  transmit text source, audio sink. Events are typed and include
  `message` for slot-based protocols. Write it up as `docs/INTERFACE.md`
  before coding.
- Design the client protocol: one WebSocket, JSON commands and events,
  binary spectrum frames, version in the greeting. `docs/PROTOCOL.md`.
- Build `simpledigi-engine`: receive loop, spectrum service, event queue in
  place of `REQ()`, WebSocket server, settings file.
- TCI client for audio and rig state, from
  `~/src/TCIdigi-sfclone/src/rigcontrol/tci.cxx`. Receive only in this
  session. Note that Zeus leaves the channel count at zero, and that live
  audio from SimpleHPSDR arrived clipped at full scale on 2026-12-01.
- A command-line client: connect, show decodes, set mode and carrier.
- Test against the fake TCI server playing corpus files. A live receive
  test from the radio is allowed: it does not transmit.

Done when: the engine decodes a corpus file played through fake TCI, and
the same text reaches the command-line client over the WebSocket.

## S2b. Transmit path and safety (Fable 5.2)

Needs S2a.

- Transmit text queue, PTT over TCI, transmit audio, tune, abort.
- The engine starts with transmit locked. A client must unlock it; the
  lock state is an event. A watchdog drops PTT if the client goes away or
  the transmit runs past a set time.
- All tests against the fake TCI server: check the audio that comes back
  decodes to the text sent, for every mode that transmits.
- A test into the real radio only after asking the user in that session
  whether it is on a dummy load.

Done when: a round trip through fake TCI passes for every transmitting
mode, and the watchdog is shown to work by killing the client mid-send.

## S3a. Avalonia UI: shell, waterfall, text (Opus 5.5)

Needs S2c. The UI goes in a `ui/` directory of the engine repository,
`~/src/SimpleDigi` (decided 2026-12-01): one repository, one CI workflow
that builds both. Follow the structure of `~/src/SimpleHPSDR`, which is
the user's existing Avalonia application.

- Connects to the engine over the protocol in `docs/PROTOCOL.md`; starts
  the engine as a child process when none is running.
- Waterfall from spectrum frames with click to tune, receive and transmit
  panes, mode and frequency controls, AFC, squelch, the multi-signal
  browser, macros (buttons that send text; no macro language yet).
- Transmit controls stay disabled until S2b is finished.

Done when: the UI shows live decodes from the engine and tuning by click
works.

## S3b. Settings pages and packaging (Sonnet 5.5)

Needs S3a.

- Settings pages built from the engine's settings list, so a modem's
  settings appear without UI code for each one.
- Packaging by the SimpleHPSDR pipeline: DMG, deb, RPM, Arch, Windows,
  with the engine binary inside. Bundle checks at build time (a Homebrew
  library once leaked into a SimpleHPSDR DMG).

Done when: an installed package starts on a clean machine of each kind.

## S3c. Wideband IQ input and RF tuning (Fable 5.2)

Needs S3b. Read section 3b of `ENGINE-PLAN.md` and point 3 of "Room for
what comes later" in `docs/PROTOCOL.md` first. Fable, because it changes
the transmit path.

- TCI IQ in the engine's TCI client, decimated to a 9 kHz window whose
  centre the user moves, a channelizer that feeds decoder 0 from it by
  `rfHz`, the window's spectrum as `stream` 1, and
  the protocol additions of section 3b, under the compatibility rules
  (protocol stays version 2; new fields and `capabilities` entries).
- Transmit on the frequency we receive on: the signal goes out on the
  decoder's `rfHz` within 1 Hz, placed by moving the VFO so the tone sits at
  `engine.txAudioHz`. Key only after the radio has reported the new VFO;
  never send a rig command to a keyed radio; an unconfirmed move cancels
  the start. Extend `engine_tx_safety` and the e2e tests to cover it.
- I/Q orientation: `iq.swap`, off by default, remembered per TCI server
  and applied when that server is opened again; no auto-detection.
- The fake TCI server gains IQ (normal and swapped) and records the VFO at
  key time; tests measure transmit RF against receive RF, and that a swapped
  stream with `iq.swap` on decodes and transmits on the right side.
- The UI's waterfall shows the 9 kHz window with an MHz scale, tunes by
  `rfHz`, and moves the window's centre.
- Fake TCI server only. No real radio unless the user confirms a dummy
  load in that session.

Done when: as in section 3b of the plan.

## S4a. Modernise PSK (Fable 5.2)

Needs S1b and S2a. This sets the pattern every other modem will follow.

- PSK takes its settings, spectrum service and event sink as objects; no
  `progdefaults`, `progStatus`, `active_modem`, `wf` or `trx_state`.
- Split the `modem` base class: DSP interface stays; CW ID, video ID and
  audio output move to the host.
- Two PSK decoders in one engine at different carriers, as the proof.
- Write `docs/MODERNISING.md`: the steps, so S4b sessions can repeat them.

Done when: PSK corpus scores are unchanged and two decoders run at once.

## S4b. Modernise one further modem (Opus 5.5)

Needs S4a. One session per modem, following `docs/MODERNISING.md`. RTTY
first. Done when that modem's corpus scores are unchanged and it no
longer touches a global.

## S5a. Contact fields and the local log (Opus 5.5)

Needs S3c. Read section 5 of `ENGINE-PLAN.md`. All UI; no engine change
unless a field needs the engine (the RF frequency and the ADIF mode and
submode come from it already: `rig` events, `mode.list`).

- Contact fields (call, name, QTH, locator, RST sent and received, state,
  county, power, notes), filled by hand or from a click on a call.
- A local ADIF log: new, open, merge, export (ADIF; text and CSV), a
  "Log contact" button that writes the time on and off, the RF frequency,
  band, mode and submode.
- Worked before: a call already in the log is flagged (band and mode).
- Country, CQ and ITU zone from `cty.dat`, offline. Settle where the file
  comes from (bundled, or fetched from country-files.com by the user's
  action) and its licence before shipping it.

Done when: a contact logged from the UI reads back in another logger's
ADIF import unchanged.

## S5b. Macros (Opus 5.5)

Needs S5a. A macro engine in the UI; its actions become engine commands.
Reads fldigi's `.mdf` files and marks the tags it cannot run. The tags to
carry over and drop are in the vault note `Projects/SimpleDigi/Section 5
review 2026-12-03.md`, group 2. Contest tags (`<CNTR>`, `<SERNO>`,
`<XOUT>`…) are parsed here and filled by S5f. Timed tags (`<WAIT:>`,
`<REPEAT>`, `<SKED:>`) key the transmitter: tests on the fake TCI server
only.

Done when: the user's own macro file from TCIdigi imports, and each
macro the engine can run produces the same transmitted text as TCIdigi.

## S5c. Online logs and lookups (Opus 5.5)

Needs S5a. QRZ logbook first (the user's log), then eQSL: each logged
contact uploaded, with the result shown. QRZ XML and HamQTH lookups fill
the contact fields. Each logged contact sent as WSJT-X's "logged ADIF"
UDP message to a host and port the user sets. Logins in the system
keychain (macOS Keychain, Linux Secret Service, Windows Credential
Manager), never in a settings file; TCIdigi's `tcidigi.ini` logins move
only on the user's OK. No LoTW. Test uploads go to the user's account
only with their OK in that session.

Done when: a contact logged in SimpleDigi appears in the QRZ logbook and
eQSL, and in a logger listening for the UDP message.

## S5d. NBEMS (Fable 5.2)

Needs S5a. Fable, because flarq and flamp key the transmitter through it.
An engine listener for flmsg, flamp and flarq: the ARQ socket (port 7322)
and the XML-RPC methods those programs call (find the list from their
source, not all 168 of fldigi's). Off by default, loopback only. Their
transmit requests go through the engine's transmit safety rules.

Done when: flmsg, flamp and flarq each pass a message through two
SimpleDigi engines (two machines, or WAV/loopback), and on the air
into the dummy load with the user's OK.

## S5e. Reporting and notifications (Sonnet 5.5)

Needs S5a. PSK Reporter in the engine (all decoders, RF frequency, keeps
running with no window), callsign spotting in received text as `message`
events, clickable calls in the UI, notifications (sound or highlight on a
call, your own call, or a pattern). No "run a program".

## S5f. Contests (Sonnet 5.5)

Needs S5b. Serial numbers, exchanges, dupe check, Cabrillo export, Field
Day class and section; the contest macro tags filled. Not the networked
Field Day logger or WAE QTC (held).

## S5g. DX cluster (Sonnet 5.5)

Needs S5a. A panel over telnet, filtered to digital-mode spots; a click
tunes the radio and sets the mode.

## S5h. Receive and transmit extras (Opus 5.5)

Needs S3c. Save received text to a file (UI); record received audio to
WAV and write a transmission to WAV instead of the radio (engine); an
audio monitor to a sound card output (engine); an event log viewer (UI).

## S6a. JTTY receive (Fable 5.2)

Needs S4. Read section 6a of `ENGINE-PLAN.md`. Pick the WSJT-X tag to
follow (the newest 3.3.0 beta or the release) and fetch it into
`~/src/wsjtx` without changing that repository's branches. Port the
source codec, frame sync, the tail-biting list decoder, multi-signal
decode and subtraction to C++ in `modems/jtty/`, modernised pattern.
Check the codec against the golden vectors, and the decoder against
WSJT-X's `jtty` on its sample WAVs and on corpus files made with `sjtty`
and `sjtty_qrm`; add those files to `~/src/sigid-corpus`.

Done when: every frame WSJT-X decodes in those files, SimpleDigi decodes
to the same text, and it runs in real time beside the other decoders.

## S6b. JTTY transmit (Fable 5.2)

Needs S6a and S5b. Encoder (minimum-frame packing, exchange profiles,
native function-key atoms), waveform matching `sjtty` sample for sample,
type-ahead, diddle frames, PTT toggle. Fake TCI server first; on the air
only with the user's confirmation of the dummy load in that session:
SimpleDigi on one radio, WSJT-X's beta on the other.

Done when: as section 6a of the plan.
