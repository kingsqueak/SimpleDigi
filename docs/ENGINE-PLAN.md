# SimpleDigi engine plan

Written 2026-12-01, after the proof of concept in `engine-poc/`.

Goal: a standalone modem engine with no GUI toolkit in it, and a separate
UI that talks to it over a socket. Modems are modules, so a new protocol is
one new module and not a change to the core.

This replaces `MILESTONES.md` (FLTK removal inside the Qt application) as
the forward plan. The Qt TCIdigi stays the released program, with fixes
only, until the new UI can replace it.

Decisions already made:

- fldigi upstream is no longer tracked. The modem code is ours to change.
- The modem DSP code is kept, not rewritten. It is the part that has been
  proven on air.
- Engine in C++, in a new repository. UI in .NET and Avalonia, in a `ui/`
  directory of the same repository (decided 2026-12-01).
- The new program is named SimpleDigi (decided 2026-12-01). Repository
  `~/src/SimpleDigi`, engine binary `simpledigi-engine`.

Status values: not started, in progress, done.
Estimates are working time for one developer, and are rough.

---

## Resume here (state on 2026-12-04: S6b done, JTTY both ways on the air; section 7, the help, done: H1 to H7)

A new session should read this section first.

Where things stand:

- **2026-12-04: section 7, the help, is done** (H1 to H7, the last on
  branch `h7-help-finish`). 46 topics in `docs/help/`, none a stub; a
  tooltip on every control; tests keep both so. What it found in the
  program and did not change is listed at the end of section 7.

- **2026-12-04: SCAMPOOK and SCFSKFST removed** (branch
  `drop-scamp-ook-fst`). Both decoded nothing, not even their own
  transmission, since S1a, and are little used: dropped rather than
  fixed. Gone from `globals.h` (`NUM_MODES` 168), SCAMP's registry and
  `restart()`, the SigID signatures, `tests/baseline.json`, `check.py`
  and e2e's `TX_KNOWN_POOR` (now empty). SCAMP's protocol code is kept
  (the slow OOK mode uses it). The recordings stay in
  `~/src/sigid-corpus`; `score_class.py` skips a mode with no signature,
  so `sigid_full` scores 154 clips a set (no other clip's result changed,
  compared clip by clip). `--check-registry` 159 modes, 0 mismatched;
  ctest 45/45.

- **S6b (2026-12-04): JTTY transmit** (on branch `s6a-jtty`, after S6a).
  Section 6a. `modems/jtty/jtty_tx.{h,cxx}`: WSJT-X beta11's transmit
  path (text preparation, segments, the commit rule for typed text, the
  GFSK waveform) and `Over`, which keeps each message within the
  receiver's 80 columns and separates pieces that would run together.
  Mode `JTTY` transmits: type-ahead, diddle frames when the text runs
  dry, PTT held until `tx.stop` (32 diddles in a row end it), setting
  `jtty_exchange` (the Contest window sets it). The waveform is WSJT-X's
  sample for sample (`-ffp-contract=off`). **On the air both ways, word
  for word**, against WSJT-X 3.3.0-beta11 (unpacked in scratch, not
  installed, throwaway `--rig-name`): SimpleDigi on the Anan → WSJT-X on
  the Sun, and WSJT-X on the Anan → SimpleDigi on the Sun
  (`ref-scripts/jtty_onair.py`). Section 6 is done. **Next: section 7**
  (Help), or the open items: WSJT-X's native function-key atoms (only
  its N1MM link uses them), and re-checking each new WSJT-X tag (none
  newer than beta11 on 2026-12-04).

- **S6a (2026-12-04): JTTY receive** (branch `s6a-jtty`, off `main` after
  S5h). Section 6a. A C++ port of WSJT-X v3.3.0-beta11's JTTY receiver in
  `modems/jtty/` (codec, list decoder, multi-signal receiver with
  subtraction), mode `JTTY`, receive only; growing `rx.message`s with
  `replaces` (host field `_line`), the signal browser, the QSO frequency
  as receive text; the host refuses transmit for a mode without it. Same
  output as WSJT-X's `rjtty` on all 56 recordings of the new
  `~/src/sigid-corpus/jtty` (499 frames). Tests `jtty_vectors`,
  `jtty_corpus`, `engine_jtty`. A new WSJT-X tag: re-check the port
  against it (`git -C ~/src/wsjtx fetch upstream --tags`; the corpus
  README says how).

- **S3c's last check passed on the air (2026-12-03)**, step 2 of "Next"
  below. An engine on the Anan through SimpleHPSDR 0.18.2 (released
  2026-12-02 with its transmit-audio fix) as an I/Q source (768 kHz
  stream, window centre 14.068 MHz) sent text into the dummy load by RF
  frequency (`--tx-rf`, -30 dB); a second engine on the SunSDR2 DX
  (ExpertSDR3, TCI audio, dial 14.067 MHz DIGU) decoded it. Each time
  the engine moved the Anan's VFO so the tone went out at 1500 Hz
  (14.068 200 → VFO 14.066 700; 14.068 500 → 14.067 000; 14.068 000 →
  14.066 500), keyed only after the radio reported that VFO, and unkeyed
  clean. Decoded word for word: BPSK31, RTTY (45.45/170) and MFSK32. The
  Sun measured each signal (AFC, during the text) 1.7, 2.5 and 2.0 Hz
  below the frequency meant: the two radios' clocks (about 0.14 ppm at
  14 MHz, seen before), all the same way. Script:
  `ref-scripts/s3c_onair.sh` in the vault. No code changed. Left on the
  Anan: the 0 to 9000 Hz receive filter the engine asks for at open
  (`engine.tciFilterHz`); the engine does not put the old one back.

- **S2e (2026-12-03): sound card audio** (branch `s2e-soundcard`, off
  `main` after S2d). Section 2b. `engine/soundcard.{h,cxx}`: PortAudio
  input and output by device name (48 kHz, else 44.1), polled, no
  callbacks; a control thread that keys by VOX, rigctld (`T 1`/`T 0`) or
  a serial line (RTS/DTR), with the TCI thread's rules (keys only for its
  own radio session, unkeys first, its own time-limit watchdog, a stall
  watchdog on the card, rigctld closing the link while keyed ends the
  transmission, `soundcard_emergency_unkey()` at a crash or exit); rigctld
  polled for VFO and mode (`rig` events, the host's dial) and `rig.set`
  through it; `engine.rxPpm`/`txPpm` as fldigi's RX/TX correction (sign
  checked: txPpm 10000 plays 1500 Hz at 1485.15). Command `audio.devices`,
  `audio.open source soundcard input output`, capability
  `audio.soundcard`; new engine settings `soundInput`, `soundOutput`,
  `rxPpm`, `txPpm`, `pttMethod`, `pttPort`, `pttDelayMs`, `rigControl`,
  `rigctldHost`, `rigctldPort`; the import takes `PORTINDEVICE`,
  `PORTOUTDEVICE`, `RXCORR`, `TXCORR`, `PTTDEV` and `TTYPTT` with
  `RTSPTT`/`DTRPTT`. Test device `SIMPLEDIGI_TEST_SOUNDCARD` (test only).
  `sdcli.py --devices`, `--soundcard --input --output --ptt --ptt-port
  --rigctld --rx-ppm --tx-ppm`. UI: a "Sound card" part in the audio
  source panel (devices, PTT, port, rigctld) and a carrier warning
  outside 300 to 2700 Hz. Test `engine_soundcard`. On the air: the
  TS-590SG (USB CODEC, rigctld PTT) into the dummy load, decoded word for
  word by the SunSDR2; the 590's input needs `txLevelDb` about −30 dB
  (the −6 dB default pinned the ALC). **Not done:** the package builds
  with PortAudio. The UI panel was looked at on screen: good.

- **S2d (2026-12-03): fldigi's and TCIdigi's settings come over**
  (branch `s2d-fldigi-import`). Section 2's import box. `host/fldigi_tags.inc`
  (written by `tools/fldigi_tags.py` from TCIdigi's and fldigi's
  `configuration.h`, checked in) gives each of the 171 modem settings its
  tag in `fldigi_def.xml` and fldigi's default; `engine/fldigi_import.cxx`
  reads the file (comments skipped, XML entities undone) and plans the
  changes. The rule: **only what the operator chose comes over** (a value
  differing from fldigi's default; `VIEWERTIMEOUT` has two, 15 in fldigi
  and 300 in TCIdigi), so SimpleDigi's better defaults (`rtty_baud` 45.45,
  `contestia8bit` off, FSQ directed, Hell's Auto width) stand for whoever
  never touched them. A value the settings refuse is named and left;
  `HELL_BW0` is never taken (fldigi saved the last Hell mode's width).
  From TCIdigi also `TCI_HOST`, `TCI_PORT`, `TCI_RX` and `TX_TIMEOUT`
  (minutes) into the engine's settings; nothing from `tcidigi.ini` (it
  holds the QRZ and eQSL logins). New: `settings::check()` (set without
  writing), `type_of`, `label_of`. Command `settings.import` (`path` only
  a file named `fldigi_def.xml`, `apply`, `keys`) and
  `simpledigi-engine --import-fldigi [PATH] [--dry-run]`. UI: "Import from
  fldigi or TCIdigi…" under the settings pages: the list of changes with a
  tick box each ("from → to", choices by name), what is not taken and why,
  then "Bring them over". On the user's own `~/.tcidigi/fldigi_def.xml`
  (dry run, throwaway settings file): 13 changes (call, QTH, idle texts,
  RSID wide search and notify only, Farnsworth 18, CW matched filter,
  Olivia width, resampler, `HighFreqCutoff` 4000, SigID repeat 180, TCI
  host 192.168.16.1), 161 never chosen, 1 the same. Test `engine_import`.
  **Not looked at: the UI panel on screen** (the dev build is a bare
  executable the screen tools cannot see).

- **S4j (2026-12-03): the S4h follow-ups** (branch `s4j-followups`). Every
  fault S4h found and left is fixed:
  - **RSID was deaf near the carrier on LSB or with reverse.** The narrow
    search mirrors its window into the flipped spectrum; fldigi worked out
    the new top from the new bottom, so the window was empty unless it
    reached above about 2.7 kHz. Now `[1023 - high, 1023 - low]`.
  - **RSID's own setting changes are announced:** a new `EventSink` call
    `setting_changed(name)` (RSID's `set_setting`), which the engine sends
    as a `settings` event: the RTTY speed, bits and shift of a heard RTTY
    code, DominoEX's FEC, and `rsid` turned off by `rsid_auto_disable`.
  - **RSID no longer overwrites the custom Olivia and Contestia mode**
    (`oliviatones`, `oliviabw`, `contestia...`, and the integration depth):
    every Olivia and Contestia code has a fixed mode of its own, which reads
    none of them (S4b). `reset_fec_depth` is gone.
  - **RSID's 8-bit ASCII RTTY code** tested `rtty_bits == 1` (7-bit), so it
    was never sent; it tests 2.
  - **PSK's snap to a signal and the signal search have commands:**
    `rx.set` `snap` (true: the modem looks near the carrier for a signal and
    moves onto it, `Modem::snap_to_signal()`, fldigi's click on the
    waterfall without Shift) and the new command `rx.search` (`direction`
    `up` or `down`: `searchUp()`/`searchDown()`, PSK, RTTY and SCAMP; reply
    `moved`). The UI: a click on the waterfall snaps, Shift+click tunes
    exactly, the wheel never snaps; two buttons ◀ ▶ beside the carrier box
    search down and up ("No signal found above" when there is none).
  - **Decoder 0's receive settings work at once:** `settings.set` of
    `engine.afc`, `squelch`, `squelchLevel`, `reverse` goes through `rx.set`
    and `engine.gainDb` through `audio.set` (they waited for the next
    start); and every change the engine makes to its own `engine.` settings
    (`rx.set`, `mode.set`, `rx.search`, `audio.set`, `tx.set`, `audio.open`,
    `audio.close`, the IQ swap list) is a `settings` event
    (`Host::engine_setting_changed`), so a settings window shows what is in
    force. `engine.mode` and `engine.carrierHz` stay "at start" (their
    labels say so).
  - **CW:** `CWspeed` may be fractional: the modem kept it in ints, so 18.5
    never matched and the receive filters were rebuilt and speed tracking
    reset at every block, and Farnsworth was not applied at 15.5 over 15
    (now doubles; whole speeds give the same samples as before). `CWpost`
    is now the silence at the end of a transmission (at least
    `QSKrisetime`), so a slow relay does not cut the last element; it no
    longer enters the letter gap (fldigi: with `CWpre` and `CWpost`
    together at 3 dots or more, the letter gaps doubled). Help rewritten.
  - **MT63's start tones fade out** (fldigi compared the block number with
    the seconds and faded over the sample rate: no fade, a click).
  - **OLIVIA-8/2K's video ID** says "OL8/2K" (was "OL8/1K").
  - **THOR's and DominoEX's carrier detector (`ThorCWI`, `DomCWI`) reads
    the last ten symbols** (it read slots 1 to 10 of the pipe). Measured
    (THOR16 and DominoEX16 with a steady carrier inside, at levels where it
    lowers the copy to 85% and 70%, or to 0): neither setting helps at any
    value, before or after the fix; THOR with soft symbols on (the default)
    ignores it entirely (the soft decoder replaces the hard decoder's pick);
    at 0.98 and above DominoEX gets worse. At the user's word the detector
    and both settings are removed (`s4j-cwi-removal`): the hard decoders
    take the strongest bin, as with the setting at 0 on real audio. (THOR's
    soft decoder keeps its own repeated-tone mask, which no setting drives.)
  - **`HighFreqCutoff` is on the page "All modes"**: `tools/settings_groups.py`
    now puts a setting the modems' shared code reads on "general", and
    ignores comments (context.h's example line named `ACQsn`).
  Tests: `modern_alone` sends MFSK16 with RSID reversed at 1000 Hz and
  hears it with the narrow search (it failed before the fix), with
  `rsid_auto_disable` reporting its change; new e2e test `engine_search`
  (rx.search up and down on a BPSK31 signal with band noise, snap, the
  refusals, the live engine settings and their events). `allmodes_ref.sh`
  before (main `e6f06f6`, rebuilt) and after (1433 files): only CW (the
  tail; text the same), MT63 (the fade; the text the same, a few more
  start-tone characters before it) and DominoEX's `ids.rx` (the junk
  decoded during the noiseless pretone and IDs: the steady pretone is now
  what the carrier detector sees; the message text the same) differ.
  `ctest` 35 of 35, `dotnet test` 40 of 40.
  **On the air** (`s4j_onair.sh`; the Anan into the dummy load at -30 dB,
  the SunSDR2 DX receiving, 14.067 MHz; MFSK16 with RSID at 1000 Hz): both
  DIGU (control): heard at 998 Hz, text decoded; the SunSDR2 on DIGL 2 kHz
  higher (the signal mirrored at 1000 Hz): heard at 993 Hz, text decoded,
  while `main`'s engine decoded the text and heard no RSID; both DIGU with
  reverse on: heard at 1003 Hz, text decoded. BPSK31 at 1500 Hz:
  `rx.search` up from 1000 Hz moved to 1465 Hz (fldigi's search stops on
  the signal's skirt) and PSK settled on 1499 Hz within 2 s; up again:
  `moved` false; at 1520 Hz with AFC off it stayed at 1520, with `snap` it
  went to 1499. Both radios left on 14.067 MHz DIGU.

- **S4i (2026-12-03): each Hell mode receives through its own filter
  width** (branch `s4i-hell-filter`). The receive filter was one width,
  `HELL_BW` 245 Hz, for all seven Hell modes (fldigi too: its per-mode
  widths `HELL_BW_FH` ... were written, never read), so X5, X9 and Hell 80
  were received through a filter far too narrow. `HELL_BW` 0, the new
  default ("Auto"), takes fldigi's default width for the mode
  (`feld::mode_filter_width`: Feld Hell 245, Slow Hell 30, X5 1225, X9
  2205, FSK Hell 245 250, FSK Hell 105 120, Hell 80 450 Hz), at the same
  half cutoff; another value is the width for every mode, as before (limits
  0 to 4000 Hz). Corpus (`check.py`, `-ocr`): X5 38-47% to 98.6-98.9%, X9
  19-23% to 99.4% (57% at 0 dB), Hell 80 18-90% to 97.3%; the other four
  the same. `tests/baseline.json` has the new scores; X5 and Hell 80 left
  `known_poor`, X9 stays for its 0 dB clip. `allmodes_ref.sh` before and
  after (1433 files): only Hell's lines differ (X5, X9, Hell 80, and Slow
  Hell's signal metric on one corpus clip, text the same).
  **On the air** (`s4i_onair.sh`: the Anan into the dummy load at -30 dB,
  the SunSDR2 DX receiving at 14.067 MHz; an engine draws the columns live
  while `tci_rx.py` records the same audio, read back with `-ocr` by this
  build and by `main`): Feld Hell 92% both (control); X5 100% (`main` 43%),
  X9 100% (`main` 17%), Hell 80 100% (`main` 79%) on the second pass; the
  first Hell 80 pass, 85% (`main` 68%), had two jumps in the raster from an
  audio hiccup (peak above full scale) that did not come back. The live
  strips read cleanly in all four modes. ctest 34 of 34, dotnet 40 of 40,
  GCC clean, `--check-registry` 160 modes, 0 mismatched.

- **S4h (2026-12-03): the settings are written for operators** (branch
  `s4h-settings-text`). Every setting, the modems' and the engine's, has a
  label (a few words) and help (what it does on the air and when to change
  it), written to the note "Goals for the end user" from what the code
  really does, not from fldigi's wording (researched setting by setting by
  four agents reading the code, then checked and edited). The table's row is
  `SD_ROW(TYPE, name, default, label, doc)`, with optional
  `SD_LIMITS(name, min, max, low, high, unit)` and
  `SD_CHOICES(name, "value=label|...")` after it (80 settings have one or
  the other); the RTTY choice list moved from `engine/settings.cxx` into
  the table; the engine's own 22 settings got the same (`E`, `L`, `C` in
  `engine_table()`). `SettingsStore` checks at construction that every row
  has a label and that every default is allowed by its own limits, and
  `SettingsStore::refuse()` says why a value is not. `settings.list` gives
  `label`, `min`, `max`, `common` and `unit`; `settings.set` answers
  `out_of_range` outside `min`/`max` or for a value not among the
  `choices` (it was accepted); a settings file's refused value is skipped;
  `modem_decode -set` refuses one too. Limits that guard real faults the
  research found: `CWrisetime` over 15 ms (past 120 ms it wrote beyond the
  edge array at low speeds), `sample_converter` outside 0 to 4 (RSID
  aborted the engine at every start), `VIEWERchannels` over 30 (the
  scanners' arrays hold 30), `WEFAX_Shift` 0 (a divide by zero on
  receive), `rtty_shift` negative (read before its table). Hard limits
  follow what the code takes, not fldigi's dialog ranges (four were
  widened so the reference scripts' test values still pass); `common` is
  the usual range. UI: the label is the title, the help a line under it,
  the unit beside the box, the box's tooltip the limits and usual range, a
  value outside the usual range gets "Unusual value: most stations use ..."
  in the warning colour, a value outside the limits is refused before it is
  sent, and the search reads the help too.
  **Defaults changed:** `rtty_baud` 45 to 45.45 baud (the amateur standard,
  and the only RTTY speed RSID knows: with 45, RTTY never sent an RSID;
  now it does); `contestia8bit` off (Contestia cannot send characters above
  127: each went out as "?" and a stray letter; off sends a dot);
  `fsqQTCtext` empty (every "&" query was answered "cq cq cq de nocall");
  at the user's word, `fsq_directed` and `fsq_lowercase` on (FSQCALL
  practice: other FSQ programs know the sender by its check code, and calls
  are matched exactly, in lower case; three tests that expected the
  sender's call in capitals were changed).
  **Settings removed** (they changed nothing; S4d and S4f's rule): the
  seven PSKmail ones (`PSKsweetspot`, `Pskmails2nreport`,
  `PSKmailSweetSpot`, `Server*`; now constants beside `mailserver`, so the
  dead code stays dead unchanged), `CWrange`, `CWlowerlimit`,
  `CWupperlimit` (they fed a speed range nothing read; code gone),
  `CW_backslash` (Morse has no backslash), `sigid_wf_labels` (always on),
  and `slowcpu` (at the user's word: obsolete; measured first: with it off,
  THOR and DominoEX on the corpus were 23 cases better, 17 worse, 6 below
  baseline, 12 good characters more in 20,000, so the code keeps the path
  it ran by default, 3 paths and 4 extra tones). 173 modem settings left.
  Checked: `allmodes_ref.sh` before and after (1433 files) the same but
  RTTY (45.45 baud; the ID transmission now carries RSID), FSQ (directed:
  the check code and a lower-case call; 27.4 s where it was 25.3) and the
  wall clock in IFKP's lines; `--check-registry` 160
  modes, 0 mismatched; `ctest` 34 of 34 (Clang; `engine_tx` now expects `out_of_range` for a 99999 s limit, which was accepted and cut to 1800); `dotnet test` 40 of 40 (a new test:
  labels, limits, the unusual-value line); the GCC build clean.
  Found and not fixed (follow-ups; all fixed in S4j but Hell's, fixed in S4i): **Hell's receive filter is one width,
  `HELL_BW` 245 Hz, for every Hell mode** (fldigi's slider moved to each
  mode's width when the mode changed; nothing does here, so X5, X9 and Hell
  80 are received through a filter far too narrow; fixed in S4i); RSID
  is deaf on LSB or with reverse when it searches near the carrier (a
  mirrored window that is empty below about 2.7 kHz, from fldigi);
  `rsid_auto_disable` and RSID's RTTY/Olivia/Contestia writes change the
  store without a `settings` event; RSID overwrites the custom Olivia and
  Contestia tones and width; PSK's snap-to-signal (`SearchRange`, `ACQsn`)
  is never started (no `searchUp`/`searchDown` caller); `CWspeed` should be
  whole (it is compared with ints); `CWpost` never sends silence;
  `rtty_bits` and `rtty_baud` are unchecked in `view_rtty.cxx` and
  `host.cxx` (the limits now keep them in range); RSID tests `rtty_bits ==
  1` for 8-bit ASCII (should be 2); MT63's start-tone fade compares blocks
  with seconds; THOR's and DominoEX's CWI detector reads fixed slots;
  OLIVIA-8/2K's video ID says "OL8/1K"; the engine's start-up settings
  (`mode`, `carrierHz`, `afc`, `squelch`, `gainDb` ...) take effect only at
  the next start. The user went through the settings
  window (an engine on the radio's TCI server at port 50001): "looking good". Not done:
  `HighFreqCutoff` sits on the PSK page but limits every mode (moved in S4j).

- **S4g (2026-12-03): the engine sends pictures** (`9206cc6`, in `main`
  and pushed; branch `s4g-tx-picture`, deleted). New command `tx.picture` (`width`, `height`,
  `format` `rgb8` or `gray8`, `data` in base64, `grey`; capability
  `tx.picture`): one picture waits beside the text queue
  (`TxControl::Picture`), announced in the `tx` event's new `picture`
  (null when none). The host asks decoder 0's modem whether it takes the
  size (new `Modem::accepts_picture`: MFSK16/32/64/128 up to 4095 x 4095,
  THOR11/16/22/25/32/44/56 its six sizes, IFKP, FSQ and WEFAX any), again
  at `tx.start`, and hands it over (`send_picture`) after `tx_init` and
  the opening RSID, or mid-transmission at the next step unless the text
  has ended. WEFAX's `tx.start` now works with a picture waiting and
  answers the new error word `no_picture` without one (was
  `not_implemented`). What empties the text queue drops the picture.
  `write_tx` now also sets the modem's stop flag on `tx.stop`/`tx.abort`,
  so a picture or fax (one `tx_process` call of minutes) stops in the
  middle: 0.5 s in the test, where before it ran to the end. MFSK and IFKP
  take a waiting picture before asking for a character (fldigi took one
  and dropped it, and the ETX with it: with `stopWhenEmpty` and no text a
  picture transmission never ended); `compat/HOOKS.md` records it. The
  limits: 4095 a side, 4,000,000 pixels (12 MB RGB fits the 16 MiB
  WebSocket message in base64). `sdcli.py --picture FILE [--grey]` sends a
  binary PPM/PGM. Test `engine_tx_picture`: the refusals (locked, monitor,
  BPSK31, THOR's sizes, bad base64, lengths, format, ranges), the `tx`
  event's `picture`, `tx.abort` dropping it, a picture for the wrong mode
  at `tx.start`, WEFAX without one; then through the fake radio MFSK16
  (colour, no text, ends by itself), MFSK32 (grey, then all of the text),
  IFKP, received by a second engine and compared; THOR44 and FSQ compared
  as signals with `modem_decode`'s own transmission (relative difference
  0.00001 and 0.00000), because their received pictures depend on fldigi's
  receive (THOR places a picture by where the signal falls in its 512-sample
  blocks: the same audio with a lead of 256 or 512 samples lands sideways,
  0 or 320 in place; FSQ lands poorly in `modem_decode`'s own loopback);
  WEFAX576 400 x 60 received as 68 lines with all 60 picture lines' ramps
  right; `tx.stop` in the middle of a 400-line fax. `engine_tx_modes`
  expects `no_picture` for WEFAX. Picture references (`mfsk_ref.sh`,
  `thor_ref.sh`, `ifkp_ref.sh`, `fsq_ref.sh`, `wefax_ref.sh`) before and
  after: THOR, FSQ and WEFAX the same; MFSK's and IFKP's picture cases
  change as meant (the first letter of the text is no longer lost:
  "Sending Pic:64x48C;pic CQ" where it was ";ic CQ"); `allmodes_ref.sh`
  the same but the wall clock in FSQ's and IFKP's lines.
  Checked: `ctest` 34 of 34 (Clang; `engine_protocol` first failed on the
  snapshot's new `picture` and passed once the test expected it), the GCC
  build clean with the touched tests passing under it, `dotnet test` 39 of
  39.
  On the air (`s4g_onair.sh`, 14.067 MHz DIGU, the Anan into the dummy
  load at -30 dB, the SunSDR2 DX receiving): MFSK32 64 x 48 colour, then
  text: received with a mean difference of 7.3 of 255, the text whole
  after it; THOR44 59 x 74: 6.5, in place (the first word after the
  picture garbled while THOR resynchronised); IFKP 160 x 120: 3.1, text
  whole; WEFAX576 400 x 60 at 1900 Hz: 68 lines, all 60 picture lines'
  ramps right (the receiver also opened short pictures on noise after the
  stop tone). Not done: the UI has no picture button yet.

- **S4f (2026-12-03): the bridge and the shim are gone** (branch
  `s4f-bridge-shim`, in main, deleted). Nothing of fldigi's
  program is left around the modems: `compat/bridge.{h,cxx}`,
  `compat/hooksink.h`, `compat/shim.cxx`, `compat/shim_c.cxx`, `poc.h`,
  `poc_c.h`, the stand-in headers in `compat/include` but
  `tcidigi_version.h`, and of `compat/fldigi` all but `globals.h` (the mode
  table), `ascii.h`, `gettext.h` and `util.h` (with them fldigi's
  `regex.c`, `threads`, `qrunner`/`REQ()`, `debug`/`LOG_*`, `trx.h` with
  `trx_state`, `TXscard` and `ReedSolomon`, `locator`, `re`, `strutil`,
  `timeops`; 10,900 lines). RSID and SigID listen beside a decoder with a
  `simpledigi::ListenerContext` from the host (`host/listener.h`: the
  decoder's modem, its event sink, its transmit audio) in place of
  `main_modem`, `main_tx` and fldigi's UI functions; they report through
  two new `EventSink` calls, `rsid()` and `sigid()`, and RSID's status and
  log lines through `status()` and `log()`. RSID is `cRsId(store, listener)`;
  its display-only calls (`set_*_tab_widgets`, `toggleRSID`'s, `note_qrg`,
  PSKmail and KISS) are gone, and so are its `LOG_VERBOSE`/`LOG_DEBUG`
  lines, which fldigi's log level never wrote. SigID's file statics and the
  global `SigID` are a class the host owns, `SigIdReceiver` (`start`,
  `receive`, `labels`; `sigid_go` and `note_sigid` were fldigi's UI). The
  engine's decoder is a plain `EventSink` (no `HookSink`, no `tx_char`, no
  `fatal`); `Host::Impl` owns the RSID, the SigID and decoder 0's
  listener, and `set_mode` keeps the listener's modem decoder 0's.
  `modem_decode` has a sink of its own, `tools/decode_sink.{h,cxx}`, which
  keeps what the shim kept (text, pictures, Hell columns, messages, RSIDs,
  SigID marks, the -maxtx and -maxtext limits) and prints the same "UI hook
  calls" line under the same names; `read_pnm` moved to `tools/pnm.cxx`, the
  Hell column type to `tools/hell_ocr.h`; `tools/hooks_report.sh` went with
  the shim (`compat/HOOKS.md` is kept as the record). Tests: `modern_alone`
  now links RSID, SigID and the settings store too (still nothing of
  fldigi's) and runs two RSIDs and two SigIDs, each beside its own decoder
  on one mix (MFSK16 with RSID at 1000 Hz, MFSK32 with RSID at 2000 Hz):
  each RSID hears only its own signal's code (it searches 200 Hz around its
  own modem's carrier) with the switch request, each SigID keeps its own
  marks. `modern_guard` reads `modems/rsid` and `sigid` too, names
  `main_modem`, `main_tx`, `ReedSolomon` and `SigID`, and lets a file
  include its own directory's header and name a global in a string.
  Four RSID settings nothing reads any more left the table (186 rows):
  `rsid_mark` and `rsid_squelch` only chose between fldigi's display calls
  (`note_qrg`; `init_modem_squelch` or `init_modem`), `retain_freq_lock` and
  `ENABLE_RSID_MATCH` were read only in a commented-out print; none changed
  anything in the engine, and `settings.set` on one now answers
  `unknown_setting`, as for S4d's unused ones (found by `engine_protocol`,
  whose `settings.list` check puts no setting on the page "unused").
  Checked: `allmodes_ref.sh` before and after (1433 files: 133 RSIDs heard,
  25 SigID marks) the same but the wall clock in FSQ's and IFKP's lines and,
  in the hook line, the RSID display calls that are gone; `ctest` 33 of 33
  (Clang), `dotnet test` 39 of 39, the GCC build clean.
  On the air (`s4f_onair.sh`, 14.067 MHz, the Anan into the dummy load at
  -30 dB with RSID on, the SunSDR2 DX receiving with RSID and SigID on,
  decoder 0 RTTY at 1500 Hz, decoder 1 MFSK16 at 1500 Hz): MFSK16 with RSID
  at 1500 Hz gave `rx.rsid` MFSK16 at 1499 Hz with `switchRequested`, a SigID
  mark ("Cont-16/250 or MFSK16", 23 %), and decoder 1 decoded the text;
  sent at 1000 Hz with decoder 0 at 1500 Hz it was not heard (RSID looks
  200 Hz around decoder 0's carrier); decoder 0 moved to 1000 Hz, sent
  again: heard at 998 Hz, so the search follows the listener's modem. SigID
  also marked "CW" at the signal's frequency some seconds into each heard
  transmission (57 %, 28 %); SigID's decisions did not change (the
  reference is the same), so that is how it reads MFSK16 on the air, not
  this step's doing; not looked into. (Run on the engine built before
  RSID's private `log` was renamed `log_line`, which changes nothing.)
  Not run: GitHub's Linux and Windows jobs (Windows still links `winmm`,
  which nothing uses now; not taken out untried). Next: the engine needs a
  command to send a picture; the settings' text and defaults are rewritten
  for the user (the note "Goals for the end user"); section 5.

- **S4e (2026-12-03): the spectrum has a home of its own** (`b11c0f1`, in `main` and pushed; branch
  `s4e-spectrum-home`, deleted). fldigi's waterfall stand-in is gone: the global
  `wf`, `compat/include/waterfall.h`, the shim's FFT and the bridge's
  `global_spectrum()`. In their place: `simpledigi::AudioSpectrum`
  (`host/audio_spectrum.{h,cxx}`), the same arithmetic (8192-point
  Blackman-windowed FFT every 512 samples at 8 kHz, power at each whole
  hertz to 4000 Hz, `power_density`, and fldigi's `powerDensityMaximum` as
  `peak()`), with the sideband and the dial set by the host. A host owns
  one: the engine's is in `Shared` (every decoder's `ctx.spectrum`, and the
  spectrum frames sent to clients; `update_ref()` sets its dial and
  sideband), `modem_decode` has its own. `wf->Carrier()` and
  `wf->Reverse()` were written and read by nothing, so they went. RSID read
  the waterfall's `Reverse()` and `USB()`; it reads the main modem's
  `get_reverse()` now, the same value (the operator's reverse, swapped
  again on lower sideband). `modern_alone` links `host/audio_spectrum.cxx`
  with no shim and checks it (a sine's level and bin, feeding in odd pieces
  gives the same numbers, `peak()`, `power_density()`, `clear()`, two PSK
  decoders sharing one, BPSK31 finding its signal from 700 Hz with
  `searchUp()`), and `modern_guard` now reads `host/` too. Checked:
  `allmodes_ref.sh` before and after (1433 files) the same but the wall
  clock in FSQ's and IFKP's lines; `ctest` 33 of 33 (Clang), `dotnet test`
  39 of 39, the GCC build. On the air (`s4e_onair.sh`, Anan into the dummy
  load, SunSDR2 DX receiving, 14.067 MHz): RTTY at 1500 Hz and BPSK31 at
  1000 Hz decoded in full by two decoders sharing the spectrum, their S/N
  read from it, the spectrum rows' peaks where the signals were; MFSK16
  with RSID: heard as MFSK16 at 1499 Hz with the receiver's reverse off,
  not heard with it on (RSID looks in the mirrored band), as before.
  Noticed: at `--tx-level -12` the Sun's TCI audio came in at about +13
  dBFS (clipping; S4d used the same level); -30 gave about -5 dBFS. RSID is
  not sent for BPSK31, RTTY or CW (fldigi's default mode set), so an RSID
  check needs another mode. Not run: GitHub's Linux and Windows jobs.
  Next: the bridge, the shim and RSID's and SigID's remaining globals
  (`main_modem`, `main_tx`, the hooks) (done: S4f, above); the engine
  needs a command to send a picture; and the settings' text and defaults
  are rewritten for the user (the note "Goals for the end user").

- **S4d (2026-12-03): the settings have a home of their own** (`2357110`,
  and the tx.start fix `444a32e`; made on the branch `s4d-settings-home`,
  rebased onto the README commit `9862524`, in `main` and pushed). fldigi's
  global `progdefaults` (`compat/fldigi/configuration.h`, 2,900 lines, 885
  settings) and `progStatus` (`status.h`, `squelch_status.h`) are gone. In
  their place: `simpledigi::SettingsStore` (`host/settings_store.{h,cxx}`),
  the rows of `host/settings_table.inc`, made once from fldigi's
  `CONFIG_LIST` with the 190 settings some code reads, fldigi's names (the
  keys clients use) and fldigi's defaults (the three that were expressions
  carry a comment naming them). A host owns one: the engine's is
  `settings::modem()`, `modem_decode` has its own; modems get it as their
  `SettingsSource` (the bridge's `global_settings()` is gone), and the host,
  RSID and SigID read it by name (`get_int("rsid_min_bw")`, a wrong name or
  type aborts: a mistake in the program). RSID takes the store when made
  (`cRsId(store)`), writes the RTTY, DominoEX, Olivia and Contestia
  settings into it when it hears a code, as fldigi did, and applies
  Olivia's and Contestia's "reset FEC" depth itself (the shim's copy of the
  rule is gone); SigID is told with `sigid_use_settings()`. fldigi's mode
  sets are constants now: RSID's `tx_modes` member (every mode but CW,
  BPSK31, RTTY; `modem_decode -rsid` sets all), video ID likewise, CW ID
  every mode but CW, RSID receive every mode. `tools/settings_groups.py`
  reads the table and finds `get_*("name")`/`set("name", ...)` readers, and
  says on stderr when a row is read by nothing. A client sees the 190
  settings with the same type, default, text, page, choices and order as
  before; the 685 "unused" ones and two read only in comments
  (`data_io_enabled`, `report_when_visible`) are gone, so `settings.set` on
  one answers `unknown_setting` and a settings file's value for one is
  skipped (`docs/PROTOCOL.md`). `modem_decode -set` checks the value's type
  now (`-set rtty_shift=x` is refused). Checked: `allmodes_ref.sh` before and
  after (1433 files: every transmission, decode, RSID and SigID result) the
  same but the wall clock in FSQ's and IFKP's lines; `--check-registry` 160
  modes, 0 mismatched; `settings.list` compared key by key; `ctest` 33 of
  33 (Clang), `dotnet test` 39 of 39, the GCC build. On the air
  (`s4d_onair.sh`, Anan into the dummy load, SunSDR2 DX receiving, 14.067
  MHz): OLIVIA-8/500 with the IDs switched on through `settings.set`
  (opening and closing RSID, a 1 s pretone, a text video ID, the CW ID);
  the Sun heard both RSIDs as OLIVIA-8/500, RSID wrote `oliviatones`/
  `oliviabw` (set to 1/1 before) back to 2/2 in its store, Olivia decoded
  the text, a CW decoder the CW ID, SigID named the pretone CW.
  **Found on the air and fixed (its own commit):** the engine sent the
  pretone, the video ID and the opening RSID inside `tx_start()`, before it
  answered `tx.start`; with the IDs on, the reply came about 10 s after the
  radio was keyed, `sdcli` gave up at its 10 s and its leaving unkeyed the
  radio (in `main` too; nobody had sent IDs through the engine before).
  They go in the first transmit step now, the same audio in the same order,
  and the reply comes at once, as `docs/PROTOCOL.md` says (step 2).
  `engine_tx` checks it (a 4 s pretone and an RSID: the reply in under
  1.5 s; it failed on the old engine at 6.1 s). Not run: GitHub's Linux and
  Windows jobs. Next: the spectrum (`wf`) gets its own home (done: S4e), then the
  bridge, the shim and RSID's and SigID's remaining globals (`main_modem`,
  `main_tx`, the hooks) go; the engine needs a command to send a picture;
  and the settings' text and defaults are rewritten for the user (the note
  "Goals for the end user").

- **S4c (2026-12-03): fldigi's `modem` class is gone** (branch
  `s4c-remove-fldigi-modem`, rebased on `main` at `7f8099c`, in the first
  checkout `~/src/SimpleDigi`; fast-forwarded into `main` and pushed). No modem derived from it
  after WEFAX, so `modems/base/modem.{h,cxx}` (1700 lines), `active_modem`
  and the registry's old factory went: a mode's row has one factory,
  `make(mode, ctx)` (it was `make_modern`; `modern()` is gone and
  `mode.list`'s `multiDecoder` is always true). The engine lost its
  "not modernised" branches (the `not_implemented` answers of `mode.set`
  and `decoder.create`, the transmit audio that came through the shim,
  `legacy_tx_audio`) and now deletes decoder 0's modems too when it ends.
  RSID's tones always go through `main_tx`. From the shim went what only
  the class used and stand-ins nothing used: `set_scope_mode`,
  `center_rxfilt_at_track`, `trx_xmit_wfall_queue`, `pskmail_notify_s2n`,
  `start/stop_deadman`, `MilliSleep`, `put_MODEstatus(trx_mode)`,
  `psk_browser_keeps_text`, `waterfall::powerDensityMaximum`,
  `debug::elog`, `bHistory`, `bHighSpeed`, `PERFORM_CPS_TEST`, `RXscard`,
  the test-signal widgets, the `trx_*` declarations, the hook sink's
  `mode_status` and `tx_audio`, six stand-in headers (`compat/HOOKS.md`
  lists them); found with `nm` over the build's objects: what is left in
  `compat/` is referenced. Also fixed, found by building with GCC 16
  (`build-gcc`; they were in `main` too, so GitHub's Linux job would have
  failed on them): `dominoex.cxx` lacked `<cstring>`, `navtex.cxx`
  `<climits>` (`7f8099c` has the same lines). Checked: a reference of every mode before and after
  (`allmodes_ref.sh`, 1433 files: a transmission plain and with RSID, CW
  ID, video ID and a pretone, its decode with RSID and SigID, the clean
  and awgn3 corpus clips, `--check-registry`) is the same except the wall
  clock in FSQ's monitor line and IFKP's heard time; `ctest` 33 of 33
  (Clang, full corpus and SigID), `dotnet test` 39 of 39, a fresh
  configure and build, the GCC build. Found with GCC: CW decoded nothing
  (in `main` too): fixed in its own session, `7f8099c` (`abs()` of a
  double was `int abs(int)` under libstdc++; `std::fabs` now), on which
  this branch was rebased. Not run: GitHub's Linux and Windows
  jobs, the radios (nothing that transmits changed in a way the reference
  does not cover). Left for later, each a step of its own: the settings
  (`progdefaults`) and the spectrum (`wf`) get homes of their own, and
  then the bridge, the shim and RSID's and SigID's globals go; the engine
  needs a command to send a picture (WEFAX, MFSK, THOR, IFKP and FSQ
  pictures cannot be sent from a client yet).

- **S4b for WEFAX is done (2026-12-03) and in `main`: every modem is
  modernised.** (`743a2fb`, pushed; branch `s4b-modernise-wefax`, made from
  `s4b-modernise-ifkp`, worktree `~/src/SimpleDigi-s4b`, fast-forwarded.) WEFAX (IOC 576, IOC 288) uses
  no global: settings in `modems/wefax/wefax_settings.h` (9 read; the file
  says which are not read any more: the picture windows' slant, centring,
  noise and alignment settings and the two folders). The static class
  `wefax_pic` is gone: its calls are members of the modem (`wefax-pic.cxx`,
  headless), fax lines leave as grey image rows of kind fax, the end of a
  fax as `image_end` and a `wefax.image` message, the log record as
  `wefax.log`. A picture to send comes through `send_picture`; the XML-RPC
  queue and file sending are gone. The modem's statics (AFC, phasing,
  correlation, filters, deviation) are members. Kept from fldigi:
  `rx_init`/`tx_init` move the modem to `WEFAX_Center` whatever the host's
  carrier (AFC searches around the host's carrier, `Spectrum::peak()`); the
  APT tones are fixed audio frequencies (300/675 Hz start, 450 Hz stop)
  heard by every WEFAX decoder. Gone with it from the shim, as WEFAX was
  their last user: `activate_wefax_image_item`, `start_tx`,
  `qrunner::flush`, `logbook.h`, the `picture` widget stand-in,
  `picture_sender`/`send_picture(path)` and `Fl_Shared_Image`
  (`compat/picture.cxx` keeps `read_pnm`); `wefax_fax_row_store` became
  `fax_image_start`/`fax_image_row`, which the bridge calls. Checked against
  a reference made before the change (`wefax_ref.sh`, 130 files: pictures
  of four sizes, colour and grey, sent in both modes with each setting it
  reads, an invalid shift, `TxOffset`, no picture; decoded in the other
  mode, at another carrier, AFC on and off, each filter, the correlation
  settings, `WEFAX_MaxRows`, `WEFAX_AdifLog`, lead and tail, 10 Hz off,
  noisy, two faxes at once): every transmission, decode and picture the
  same, also with the heap scribbled; the hook counts lose the menu item,
  the mode status, the scope mode and one `put_freq`. Tests: `modern_alone`
  sends an IOC 576 fax at 1100 Hz and an IOC 288 fax at 2600 Hz (shift 850)
  side by side and two AFC decoders sharing one FFT spectrum each end its own
  fax; an aborted transmission stops. `engine_decoders` runs a WEFAX576 and
  a WEFAX288 decoder on one mix, each picture's line count and the last
  picture equal to `modem_decode`; the engine and UI checks that a mode is
  refused as a second decoder are gone (every mode is `multiDecoder`). Full
  `ctest` (33) and the UI's `dotnet test` (39) pass; `--check-registry`
  160 modes, 0 mismatched; `modern_guard`, `nm` clean. Not on the air:
  the engine cannot send a fax, and a real broadcast (NMF Boston, all four
  frequencies, `wefax_onair.sh`) could not be heard: the SunSDR2 DX gave
  the same flat noise on every frequency, WWV and 14.074 MHz FT8 included.
  Not run: GitHub's Linux and Windows jobs. Next was: no modem derives
  from fldigi's `modem` class any more, so the class, `active_modem` and
  the rest of the shim that only it needed can go (done: S4c, above), and
  the engine needs a command to send a picture (WEFAX transmit is refused).

- **S4b for IFKP is done (2026-12-03) and in `main`** (`7f962e5`, pushed
  with WEFAX; branch `s4b-modernise-ifkp`, worktree `~/src/SimpleDigi-s4b`). IFKP (1 mode) uses
  no global: settings in `modems/ifkp/ifkp_settings.h` (2 read: `ifkp_baud`,
  `ifkp_freqlock`; the file says which are not read any more and why:
  `myCall` and `ifkp_lowercase` went into a member nothing read, the two log
  files, the avatar file, the sweet spot). The heard list is the modem's own
  (`HeardList`, moved to `modems/base/heard_list.h`, shared with FSQ;
  `ifkp_station.cxx` and `ifkp_heard.h` are gone), and so is the call search
  (fldigi: a file static, one buffer for every IFKP). Received pictures and
  avatars go through two `RxPicture`s and now end (`image_end`); a picture to
  send comes through `send_picture` (59x74: the avatar, `pic%A`; any other
  scaled to 160x120, `pic%S`/`pic%s`), an avatar through `send_avatar(rgb)`
  (null: Tux). The colour/grey choice, the avatar header and the picture
  headers are members. Gone: the shim hooks `activate_ifkp_image_item`,
  `btnOffsetOn`, `ctrl_freq_offset`, `zdate`, `ztime`, `TempDir`, `AvatarDir`;
  `ifkp_modem` and the IFKP members of fldigi's `modem` class; `re.h` in the
  `fl_digi.h` stand-in. `tools/settings_groups.py`: a modem's setting the
  engine host also reads, not named after the modem, stays on "All modes"
  (`myCall` would have moved to FSQ's page; `TxOffset`, there since FSQ, and
  `sample_converter`, on RSID's, go back to "All modes"). Checked against a
  reference made before the change (`ifkp_ref.sh`, 185 files: every speed,
  the frequency lock off at four carriers, `TxOffset`, Latin-1; colour, grey,
  scaled pictures and the avatar sent and received; decoded on and off
  frequency, with each squelch, at each receive speed, lead and tail; "de
  CALL" with good and bad calls; every picture header sent as text; the
  corpus clips; a two-signal recording): every transmission, decode, heard
  event and received picture the same, also with the heap scribbled (the old
  binary's output changed in 74 files with the heap scribbled: uninitialised
  members, now zeroed). Differences: a picture ends (`image_end`); the hook
  counts lose the menu item and one `put_freq`. Tests: `modern_alone` runs
  two IFKP stations at once (text, then a colour and a grey picture, then an
  avatar) and two decoders, each with its own call search, heard list and
  pictures (fails with the call buffer or the colour choice shared: tried);
  `engine_decoders` runs two IFKP decoders (1000 and 2000 Hz, lock off), each
  text equal to `modem_decode`, its own `heard`, the picture on decoder 1 row
  for row. Full `ctest` (33) and the UI's `dotnet test` (39) pass;
  `--check-registry` 160 modes, 0 mismatched; `modern_guard`, `nm` clean. On
  the air (`ifkp_onair.sh`, 14.067 MHz DIGU, the Anan into the dummy load at
  -12 dB sending from KC2RGW; the SunSDR2 DX receiving with two IFKP decoders
  at 1500 Hz in one engine): "cq cq de kc2rgw kc2rgw s4b ifkp test 12345 k"
  and, at 2x, "de kc2rgw second frame at double speed 67890 sk" came out the
  same on both decoders, each with its own `heard` kc2rgw (48 dB); noise
  characters between frames at the engine's squelch level 5, as in fldigi.
  Not run: GitHub's Linux and Windows jobs.

- **S4b for FSQ is done (2026-12-03) and in `main`** (`d8e9a03`,
  pushed; branch `s4b-modernise-fsq`, worktree `~/src/SimpleDigi-s4b`,
  fast-forwarded). FSQ (1 mode) uses
  no global: settings in `modems/fsq/fsq_settings.h` (11 read; the file
  says which are not read any more and why: the sounder, the notifier's
  time-out and the two log files). The heard list is the modem's own
  (`modems/fsq/heard_list.h`, `simpledigi::HeardList`, events `heard`,
  `heardAged`, `heardClear`; fldigi had one for the program); IFKP keeps one
  for the program in `modems/ifkp/ifkp_station.cxx` until it is modernised.
  The receive and monitor panes are `fsq.rx` messages and styled text
  (`put_rx_char` with a style); the protocol's requests stay `message`
  events (`fsq.reply`, `fsq.alert`, `fsq.file`, ...); received pictures go
  through the modem's `RxPicture` and now end (`image_end`); a picture to
  send comes through `send_picture` (160x120 colour, 120x150 grey). The
  file and function statics, the SELCAL state and the speed that '>' and
  '<' change are members ('>'/'<' no longer write `fsqbaud`); times come
  from the audio clock when the host has one. The call sign pattern is a
  `std::regex`: the program links fldigi's bundled `regex.c`, whose
  `regcomp` takes another `regex_t` than the system's header (crashed).
  Gone: the shim hooks `display_fsq_rx_text`, `display_fsq_mon_text`,
  `write_fsq_que`, `fsq_que_clear`, `enableSELCAL`/`btn_SELCAL`,
  `zshowtime`, and the FSQ members of fldigi's `modem` class. The bridge
  keeps FSQ's styled text (control and alert lines) for `modem_decode -v`
  ("fsq monitor" lines) and leaves CW's prosigns as text. Kept as it was:
  FSQ transmits at 1500 Hz whatever the carrier (and the host's IDs with
  it, `get_txfreq_woffset`); the receiver does not depend on the speed
  setting; a received picture starts a fixed amount late. Checked against
  a reference made before the change (`fsq_ref.sh`, 208 files: sent with
  each setting it reads, every speed, pictures colour and grey, scaled;
  decoded off frequency, with each squelch, hits and averaging setting;
  every protocol trigger, relayed and plain, '#' and '&' variants, aged
  heard list, sequences; the corpus clips; a two-signal recording): every
  transmission, decode, message and received picture the same, also with
  the heap scribbled. Differences: a picture now ends (`image_end`); the
  alert's monitor lines are printed one per line; the hook counts lose the
  three FSQ hooks. Tests: `modern_alone` runs two FSQ transmitters
  (different calls, 4.5 and 6 baud, directed) and two decoders, one created
  mid-recording, each with its own heard list and reply, and a picture
  read back (fails with a shared heard list or a shared symbol length:
  tried); `engine_decoders` runs two FSQ decoders at 1500 Hz on two
  stations' calls, each text equal to `modem_decode`, and checks the
  `rx.message` kinds. Full `ctest` and the UI's `dotnet test` (39) pass;
  `--check-registry` 160 modes, 0 mismatched; `modern_guard`, `nm` clean.
  On the air (`fsq_onair.sh`, 14.067 MHz DIGU, the Anan into the dummy
  load at -12 dB sending from KC2RGW, directed; the SunSDR2 DX receiving as
  N0CALL with two FSQ decoders at 1500 Hz in one engine): "n0call? " gave
  each decoder `heard` (KC2RGW, 49 dB), `fsq.reply` "KC2RGW snr=49 db" and
  the directed line; "allcall s4b fsq test from kc2rgw 12345" gave each
  `heard` and the line "KC2RGW: fsq test from kc2rgw 12345"; the control
  text's times came from the audio clock. The missing "s4b" is FSQ's
  addressing: after `allcall` a word that looks like a call sign is taken
  as another addressee (fldigi's binary does the same with that audio).
  Not run: GitHub's Linux and Windows jobs.

- **S4b for Hell is done (2026-12-03) and in `main`** (`5af554c`,
  pushed; branch `s4b-modernise-feld`, worktree `~/src/SimpleDigi-s4b`,
  fast-forwarded). Hell (`feld`, 7 modes) uses no global: settings in
  `modems/feld/feld_settings.h` (`HELL_BW`, `HellRcvHeight`,
  `HellBlackboard`, `HellXmtWidth`, `HellXmtIdle`, `HellPulseFast`,
  `hellagc`, `feldfontnbr`). A received column leaves through the modem's
  event sink as a row of an open-ended grey picture of kind hell
  (`image_start_kind`, `image_row_grey`); the open picture's width and row
  count, two statics in the shim's `put_rx_data` shared by every Hell modem,
  are members (`feld::put_rx_data`). The bridge hands Hell's picture events
  to `compat/shim_c.cxx`, where `modem_decode` keeps the columns for `-ocr`
  and `-image`; `-ocr` finds the modem through `simpledigi::main_modem` and
  reads the font from its settings. Gone: fldigi's raster mutex, the unused
  global `feldmsg`, the hooks `put_rx_data`, `FHdisp` (`Raster`) and
  `sldrHellBW` with the stand-in `FL/Fl_Value_Slider.H` and the
  `PocValuator` widgets; the writes of each mode's filter width into
  `HELL_BW_FH` ... `HELL_BW_HELL80`, which nothing read (they leave the Hell
  settings page with `HellMarquee`; `HellRcvWidth` was already off it). The
  15 fonts are `const`. Fixed in passing: a column height above 42 wrote past
  the column buffer (now kept to 1 to 42). Kept as it was: every mode's
  receive filter becomes the one working width `HELL_BW` (245 Hz) at half
  the cutoff at the first block, as in fldigi, part of why X5 and X9 blur
  (`compat/HOOKS.md`, Hell). Checked against a reference made before the
  change (`hell_ref.sh`, 902 files: every mode sent with each setting Hell
  reads, all 15 fonts, idle dots, `TxOffset`, 900 Hz, sweet spot settings;
  each decoded with `-ocr` and `-image`; the default transmission off
  frequency, with and without squelch, with each column height, AGC speed,
  reverse video and filter width, with lead and tail; the corpus clips; a
  two-signal recording): every transmission, read-back text and raster the
  same, also with the heap scribbled. Only hook counts differ: no mode
  status or scope mode, `put_freq` once. Tests: `modern_alone` runs a
  FELDHELL and an FSKH245 transmitter (font 0, idle dots) and three
  decoders (columns of 20 and 14 pixels, one in reverse video), each its own
  picture read back as its own text (fails with the picture state shared
  again: tried); `engine_decoders` runs FELDHELL at 1000 Hz on decoder 0 and
  FSKH245 at 2000 Hz on decoder 1, every column of each equal to
  `modem_decode -image` alone. The tests that used FELDHELL as their mode
  without a second decoder use WEFAX576. Full `ctest` (33 tests, with
  `corpus_full` and `sigid_full`) and the UI's `dotnet test` (39) pass;
  `--check-registry` 160 modes, 0 mismatched; `modern_guard`, `nm` clean.
  On the air (`hell_onair.sh`, 14.067 MHz DIGU, the Anan into the dummy
  load at -12 dB, the SunSDR2 DX receiving, both decoders in one engine,
  each decoder's columns drawn as a strip by `hell_onair_rx.py`): FELDHELL
  at 1000 Hz on decoder 0 read "...CQ DE KC2RGW S4B FELDHELL TEST 12345
  K..."; FSKH245 at 2000 Hz on decoder 1 read "..KC2RGW FSKH245 TEST 67890
  CAFE SK..."; one picture each for the whole window. While the FELDHELL
  signal was on, the FSKH245 decoder's raster went dark with its pattern:
  an FSK discriminator follows the phase of whatever is strongest, and with
  nothing in its own band a signal 1 kHz away is that. The old modem draws
  the same raster from the same audio (checked offline); kept.
  Not run: GitHub's Linux and Windows jobs.

- **S4b for CW is done (2026-12-03) and in `main`** (branch
  `s4b-modernise-cw`, worktree `~/src/SimpleDigi-s4b`, fast-forwarded). CW uses no
  global: settings in `modems/cw/cw_settings.h` (49 of fldigi's 84 CW
  fields; the file says what is not read and why); the file and function
  statics, the keying edge and "first character" are members; the Morse
  table (`cMorse`), one static table for the program that each `init()`
  rewrote, is each modem's own, built from its own settings; the
  detector's thresholds, which fldigi wrote into `CWupper`/`CWlower` at
  each sample, are members. The measured speed is a new event,
  `EventSink::cw_speed()` (the bridge hands it to `put_cwRcvWPM`; the
  engine's `rx.cwSpeed`, with its decoder). The pretone is the host's
  (the engine's exception for CW is gone; the host's is fldigi's CW
  pretone sample for sample, with and without `TxOffset`). Deleted, as
  hardware or never run: every keyer and key line (DTR/RTS, CAT keying,
  WinKeyer, nanoIO, FLRIG, GPIO) and their timing tests, with their shim
  hooks and stand-in headers; the QSK signal on the right audio channel
  (`QSK`, `QSKamp`, `QSKfrequency`; the left channel was the same); the
  speed keys (`incWPM`, `decWPM`, `toggleWPM`, which wrote `CWspeed`;
  `defCWspeed`); the multi-channel viewer `view_cw`, which ran only while
  fldigi's viewer window or channel list was shown and so never ran here.
  Settings pages: the keying, QSK-channel, viewer and speed-key settings
  leave the CW page; `pretone` moves to "All modes". Checked against a
  reference made before the change (`cw_ref.sh`, 175 files: sent with each
  setting CW reads, with `TxOffset`, RSID and CW ID, at five carriers and
  six speeds, each decoded with the same settings; the default
  transmission decoded off frequency, with and without squelch, with lead
  and tail and with each receive setting; the corpus clip of five channels
  on, 5 Hz off and at a wrong carrier; a two-signal recording): every
  transmission bit for bit the same, every decode the same, also with the
  heap scribbled. Only hook counts differ: no scope mode, scope threshold
  line, viewer clears or keying-thread start; `put_freq` once (the host's)
  instead of two or three times; the filter width now reported
  (`put_Bandwidth`, two or three). Inherited and kept: a tone at a
  multiple of 400 Hz (800, 1200, 2000 Hz) decodes as garbage
  (`compat/HOOKS.md`, CW); its fix is a change of its own. Tests:
  `modern_alone` runs two CW transmitters (18 and 28 wpm, one with its own
  prosign characters) and three decoders, two showing SK as different
  characters (fails with one shared table: tried); `engine_decoders` runs
  CW at 700 Hz on decoder 0 and at 1500 Hz on decoder 1, each equal to
  `modem_decode` alone and each reporting its own speed (17 and 24 wpm).
  Full `ctest` (33 tests, with `corpus_full` and `sigid_full`) and
  the UI's `dotnet test` (39) pass. On the air (`cw_onair.sh`, Anan into
  the dummy load, SunSDR2 DX receiving, 14.067 MHz, both decoders in one
  engine): 18 wpm at 1000 Hz on decoder 0 copied as "RQ CQ DE KC2RGW
  KC2RGW S4B CW TEST 18 WPM 0123456789 K" (only the first dash lost, so C
  became R), at 17 to 18 wpm; 25 wpm at 1500 Hz on decoder 1, sent after
  `settings.set modem.CWspeed 25` on the sending engine, copied as "E
  AC2RGW DE KC2RGW CAFÉ 25 WPM TEST <BT> <AS>SK<AR>" (the first K lost
  while tracking climbed from 18; the prosigns and the É right), its speed
  rising from 18 to 24 wpm while decoder 0's stayed at 17 to 18.
  Not run: GitHub's Linux and Windows jobs.

- **S4b for MFSK and THOR is done (2026-12-03) and in `main`**
  (`9a13b8f`, pushed; branch `s4b-modernise-mfsk` in the worktree
  `~/src/SimpleDigi-s4b`; one change, since both send pictures). MFSK (11 modes) and THOR (15) use no global:
  settings in `modems/mfsk/mfsk_settings.h` and
  `modems/thor/thor_settings.h`; the pictures, S/N history, CW
  interference counters and THOR's secondary-channel and Doppler state are
  members, so two decoders keep two pictures. Pictures: a received one goes
  into `simpledigi::RxPicture` (`modems/base/rx_picture.h`), which sends
  `image_start/row/end` to the modem's event sink (the bridge forwards them
  to the shim's image hooks); one to send is `Modem::send_picture(rgb, w,
  h, grey)` after `tx_init()`, pixels in memory (`modem_decode tx -image`
  reads the file). MFSK keeps its picture speed (`set_picture_speed`);
  THOR takes only its own sizes and its avatar through `send_avatar()`
  (`thor_avatar_image_file` is no longer read). THOR's turning off of the
  soft start is `TxAudio::soft_start_cancel()`/`soft_stop_cancel()`. Shim
  hooks 41 and 44 (the "send picture" menu items) are gone; `qrunner::flush`
  (WEFAX) and `AvatarDir` (IFKP, gone with IFKP's S4b) stay. Checked against references made
  before the change (MFSK 475 files, THOR 1068: every mode sent with each
  setting, decoded on and off frequency, with and without squelch, a
  colour and a grey picture in each mode, the corpus clips, a two-signal
  recording; THOR also the secondary text, CW interference, a picture after
  a long soft start, a 160x120 picture): every transmission, decode and
  received picture the same, also with the heap scribbled; only hook counts
  differ (no mode status, scope mode or menu item; one starting frequency
  report fewer for MFSK, two for THOR, whose constructor calls `init()`).
  Settings pages unchanged apart from `thor_avatar_image_file`. Tests:
  `modern_alone` runs MFSK16 + MFSK32 (colour, and grey at double speed
  without a soft start) and THOR8 + THOR44 (a colour picture without a soft
  start, and an avatar), each decoder with its own text and picture;
  `engine_decoders` runs MFSK16 + MFSK32 and THOR8 + THOR44 on two decoders
  each, the same as `modem_decode` alone, a picture each. The tests that
  used MFSK16 as their mode without a second decoder use FELDHELL. Inherited
  and kept (`compat/HOOKS.md`): pictures land in place only in some modes,
  MFSK drops the character it was about to send when a picture starts, an
  avatar sent with `softTHOR` off is not received (`docs/MODERNISING.md`,
  "Things MFSK and THOR taught"). On the Mac Studio: `ctest` 33 of 33 (with
  `corpus_full` and `sigid_full`), `dotnet test` 39 of 39,
  `--check-registry` 160 modes, 0 mismatched. On air (14.067 MHz, the Anan
  into the dummy load at -12 dB, the SunSDR2 DX receiving): MFSK16 at
  1000 Hz (with an "é") and THOR16 at 2000 Hz (with an "ñ"), each copied
  exactly on its own decoder of one engine; no picture, since the protocol
  has no command to send one yet. Not run: GitHub's Linux and Windows jobs.

- **S4b for Olivia and Contestia is done (2026-12-03) and in `main`**
  (`2094411`, pushed; branch `s4b-modernise-olivia`; one change, since they
  share Jalocha's MFSK core). Olivia (19 modes) and
  Contestia (20) use no global: settings in
  `modems/olivia/olivia_settings.h` (`olivia*`) and
  `modems/contestia/contestia_settings.h` (`contestia*`, `rx_lowercase`);
  `rx_process`'s three statics are members; fldigi's mutex is gone. The
  fixed modes no longer write their tones and bandwidth into the
  settings: only the variable modes (OLIVIA, CONTESTIA) read them, and
  "reset FEC" makes the modem use the mode's own integration depth
  (`olivia_fec_depth()`) instead of writing it into the setting (RSID
  still writes these and calls the shim's hook). A latent fault fixed:
  Jalocha's `Preset()` narrows the receive tune margin to fit below the
  first carrier and kept it narrowed, so the margin depended on where the
  modem stood at its first preset (fldigi: the waterfall's carrier; the
  new base class: 1000 Hz, which changed 31 Olivia reference files); each
  preset for a new carrier now starts from the setting
  (`docs/MODERNISING.md`, "Things Olivia taught"). Checked against a
  reference made before the change (1730 files: all 39 modes sent with
  each setting they read, with `TxOffset`, at 900 Hz and with Latin-1
  letters; decoded on and off frequency, with and without squelch, with
  each receive setting, 7- and 8-bit crossed; the variable modes with five
  tone/bandwidth settings; the corpus clips of five channels on and 5 Hz
  off; an Olivia + Contestia recording): every transmission bit for bit
  the same, every decode, S/N and offset line the same, also with the
  heap scribbled. Only hook counts differ (no mode label or scope mode
  from the modem, one starting frequency report fewer, no settings-tab
  hook). Settings pages unchanged. Tests: `modern_alone` runs an
  OLIVIA-8/250 without start tones, an OLIVIA set to 16/1K by its
  settings 180 Hz off, a receiver moved from 600 Hz (fails without the
  margin fix), and two Contestia modes, one printing in lower case;
  `engine_decoders` runs OLIVIA-8/250 on decoder 0 and Cont-16/500 on
  decoder 1, each equal to `modem_decode` alone. RSID chose the code it
  sends for a fixed Olivia or Contestia mode from those two settings (which
  fldigi's modes had written); a fixed mode now sends its own code from
  RSID's table, and only the variable modes read the settings (all 39
  transmissions with RSID bit for bit as before). On the Mac Studio:
  `ctest` 33 of 33 (with `corpus_full` and `sigid_full`), `dotnet test`
  39 of 39, `--check-registry` 160 modes, 0 mismatched. On air (14.067 MHz,
  the Anan into the dummy load at -12 dB, the SunSDR2 DX receiving):
  OLIVIA-8/500 at 1000 Hz (with an "é") and Cont-8/500 at 2000 Hz, each
  copied exactly on its own decoder of one engine. Not run: GitHub's Linux
  and Windows jobs.

- **S4b for NAVTEX is done (2026-12-02) and in `main`** (`1e414fd`,
  pushed; branch `s4b-modernise-navtex` in the worktree
  `~/src/SimpleDigi-s4b`, which can be deleted). NAVTEX and
  SITOR-B use no global: settings in `modems/navtex/navtex_settings.h`
  (`ITA2`, which RTTY reads too, and `NVTX_MinSizLoggedMsg`); ten
  function statics are members; the filter mutex is gone. Taken out, as
  dead in SimpleDigi: the logging of each message to the logbook and to a
  KML file with the station list behind it (all stand-ins that dropped
  what they got; `NVTX_AdifLog`, `NVTX_KmlLog` and `myLocator` leave the
  Settings window), fldigi's XML-RPC `get_message`/`send_message` and the
  queue of received messages nothing read; with them the shim's
  `QsoHelper` and the stand-ins `kmlserver.h`, `record_loader.h` and
  `coordinate`. A complete message still goes to the log; a `message`
  event for it (INTERFACE.md's plan) is its own change. AFC searches
  around the carrier the host set, as both hosts' waterfalls always made it
  do (`docs/MODERNISING.md`, "Things NAVTEX taught"). Two faults fixed in
  passing, which no reference file shows: the text's ETX was put in the
  message and used as a table index (reading memory before the tables;
  after receiving, a stray code could have been sent), and an abort did
  not stop a NAVTEX transmission part way (it is made in one
  `tx_process()` call; `TxAudio::aborted()` is new for it). Checked
  against a reference made before the change (69 files: both modes, sent
  with each setting NAVTEX reads and with `TxOffset`; decoded on
  frequency, 10, 30 and 80 Hz off with AFC, 5 Hz off without, with lead and
  tail, ITA2 and US TTY crossed; a message cut off and flushed by the
  600 s timeout; the corpus clips of five channels on and 5 Hz off; a
  NAVTEX + SITOR-B recording): every transmission bit for bit the same,
  every decode, status, S/N and log line the same, also with the heap
  scribbled. Only the mode label from the modem is missing, and with the
  logging settings on two log lines and the logbook record. Tests:
  `modern_alone` runs a NAVTEX and a SITOR-B (ITA2) modem and a NAVTEX with
  no spectrum, checks the echo and an abort part way; `engine_decoders`
  runs NAVTEX on decoder 0 and SITOR-B on decoder 1, each equal to
  `modem_decode` alone. On the Mac Studio: `ctest` 33 of 33 (with `corpus_full` and
  `sigid_full`), `dotnet test` 39 of 39, `--check-registry` 160 modes,
  0 mismatched. On air (14.067 MHz DIGU, the Anan into the dummy load at
  -12 dB, the SunSDR2 DX receiving): NAVTEX at 1000 Hz and SITOR-B at
  2200 Hz, each copied exactly on its own decoder of one engine (NAVTEX
  with its ZCZC header and NNNN). Not run: GitHub's Linux and
  Windows jobs.

- **S4b for MT63 is done (2026-12-02) and in `main`** (`7be1e28`,
  pushed; branch `s4b-modernise-mt63` in the worktree
  `~/src/SimpleDigi-s4b`, which can be deleted). MT63 (6 modes) uses no global:
  settings in `modems/mt63/mt63_settings.h` (the seven `mt63_*`); the
  global `startflag` and the two static status lines are members;
  fldigi's mutex around the DSP (one for all MT63s, held against its UI
  thread) and `Fl::awake()` are gone, since a host calls a modem from one
  thread; a buffer that was never deleted is. The saved carrier and the
  waterfall's are not read; `mt63_at500` and `mt63_centered` are, since
  they hold the modem at a fixed place on every `set_freq()`. Checked
  against a reference made before the change (326 files: all six modes,
  each sent with each MT63 setting, at three carriers, with `TxOffset`
  and with characters above 127; decoded on frequency, 3 and 20 Hz off,
  without squelch, at squelch 30, with lead and tail, with long
  integration, 7- and 8-bit crossed, fixed positions on and off; the
  corpus clips of five channels; an MT63-500S + MT63-1KL recording): every
  transmission bit for bit the same, every decode and S/N and offset
  status line the same, also with the heap scribbled. Only hook counts
  differ, as for the others (no mode label or scope mode from the modem,
  one starting frequency report fewer, except with `mt63_at500` or
  `mt63_centered`). Settings pages unchanged. Tests: `modern_alone` runs
  an MT63-500S without start tones, an MT63-1KL with long integration and
  an MT63-500S with no spectrum; `engine_decoders` runs MT63-500S on
  decoder 0 and MT63-1KL on decoder 1, each equal to `modem_decode` alone.
  On the Mac Studio: `ctest` 33 of 33 (with `corpus_full` and
  `sigid_full`), `dotnet test` 39 of 39, `--check-registry` 160 modes,
  0 mismatched. On air (14.070 MHz DIGU, the Anan into the dummy load at
  -12 dB, the SunSDR2 DX receiving): MT63-1KS at 1000 Hz and MT63-500L at
  2200 Hz (with an "é"), each copied exactly on its own decoder of one
  engine. Not run: GitHub's Linux and Windows jobs.

- **S4b for DominoEX is done (2026-12-02) and in `main`** (`28b0506`,
  pushed; branch `s4b-modernise-dominoex`, which can be deleted). DominoEX (9 modes, 8000 and
  11025 Hz) uses no global: settings in
  `modems/dominoex/dominoex_settings.h` (`DOMINOEX_BW`, `secText`,
  `DOMINOEX_FILTER`, `DOMINOEX_FEC`, `DomCWI`, `slowcpu`, `softDOMINOEX`,
  and `SoftStart`, which it reads to time the tone of its soft stop); five
  file and function statics (the S/N line and history, the secondary text
  position, the FEC character table) are members; two declared, never
  defined functions (`afc`, `reset_afc`) and an unused global (`usingFEC`)
  are gone. As for Throb, the sweet spot settings and the saved carrier are
  not read. Checked against a reference made before the change (482
  files: all nine modes, each sent with each setting DominoEX reads, with
  idle time so the secondary text is sent, with FEC, and with `TxOffset`;
  decoded on and off frequency, without squelch, with lead and tail, FEC
  and plain crossed; the corpus clips of five channels; a clip with a CW
  carrier, decoded with three `DomCWI` values; a DOMX16 + DOMX22
  recording). The secondary text was compared too, through a test-only
  patch to `modem_decode` (`docs/MODERNISING.md`, "Things DominoEX
  taught"). Every transmission bit for bit the same, every decode and every
  secondary character the same, also with the heap scribbled. Only hook
  counts differ (no mode label or scope mode from the modem, one starting
  frequency report fewer), as for the others. Settings pages unchanged.
  Tests: `modern_alone` runs a DOMX16 with secondary text, a DOMEX8 with
  FEC and a DOMX16 with no spectrum; `engine_decoders` runs DOMX16 on
  decoder 0 and DOMX22 (11025 Hz) on decoder 1, each equal to
  `modem_decode` alone (its `reference()` now reads `modem_decode`'s bytes
  as the engine does: UTF-8, else Latin-1). On the Mac Studio: `ctest` 33
  of 33 (with `corpus_full` and `sigid_full`), `dotnet test` 39 of 39,
  `--check-registry` 160 modes, 0 mismatched. On air (the Anan into the
  dummy load at -12 dB, the SunSDR2 DX receiving): DOMX16 at 1000 Hz and
  DOMX22 at 2000 Hz, each copied exactly on its own decoder of one engine.
  Not run: GitHub's Linux and Windows jobs.

- **S4b for Throb is done (2026-12-02) and in `main`** (`8a587b7`,
  pushed; branch `s4b-modernise-throb` in the worktree
  `~/src/SimpleDigi-s4b`, which can be deleted). Throb (6 modes)
  uses no global: one setting of its own in `modems/throb/throb_settings.h`
  (`rx_lowercase`); the global S/N status buffer is a member. The sweet
  spot settings and the saved carrier, which fldigi's Throb read only to
  choose where to start, are not read: the host sets the carrier. Checked
  against a reference made before the change (164 files: all six modes,
  each sent with each setting Throb read and with `TxOffset`, decoded on
  and off frequency, with and without squelch and AFC; the corpus clips of
  five channels; a THROB2 + THRBX2 recording): every transmission bit for
  bit the same, every decode character for character, and the same with
  the heap scribbled. Only hook counts differ (no mode label or scope mode
  from the modem, one starting frequency report fewer), as for PSK, RTTY
  and SCAMP. Tests: `modern_alone` runs a THROB2 and a THRBX2 modem (one
  printing in lower case) and one with no spectrum; `engine_decoders` runs
  THROB2 on decoder 0 and THRBX2 on decoder 1, each equal to
  `modem_decode` alone. `--check-registry` 160 modes, 0 mismatched. On
  air (14.070 MHz DIGU, the Anan into the dummy load at -12 dB, the
  SunSDR2 DX receiving): THROB2 at 1000 Hz and THRBX2 at 2000 Hz, each
  decoded without a fault on its own decoder of one engine.

- **S4b for SCAMP is done (2026-12-02) and in `main`** (`0c8dd15`,
  pushed; branch `s4b-modernise-scamp`, which can be deleted). SCAMP (6 modes) uses no global:
  settings in `modems/scamp/scamp_settings.h` (`ScampResync`,
  `ScampRepeat`, its only two). Its viewer `view_scamp`, a copy of RTTY's
  signal browser that fldigi never made (the pointer was always null), is
  deleted, and with it SCAMP's reading of 13 RTTY settings and its need for
  RTTY to be built; so are two sleep functions nothing called. Checked
  against a reference made before the change (212 files: all six modes,
  each sent with each SCAMP setting and with RTTY's changed, decoded on and
  off frequency, with and without squelch and AFC; the corpus clips of
  five channels; a recording with two signals): every transmission bit for
  bit the same, every decode character for character, and the same with
  the heap scribbled. Only hook counts differ (no mode label or scope mode
  from the modem, one starting frequency report fewer), as for PSK and
  RTTY. A change a user can see: `RTTY_BW` is read by nothing now and
  leaves the Settings window, and `UOSrx` moves from "All modes" to RTTY's
  page. One fault fixed in passing, which no reference file shows:
  `searchDown()` found a signal and did not move to it. Tests:
  `modern_alone` runs two SCAMPFSK modems (one sent with resync and
  repeated frames) and one with no spectrum; `engine_decoders` runs
  SCAMPFSK on decoder 0 and SCFSKSLW on decoder 1, each equal to
  `modem_decode` alone. On the Mac Studio: `ctest` 33 of 33 (with
  `corpus_full` and `sigid_full`), `dotnet test` 39 of 39,
  `--check-registry` 160 modes, 0 mismatched. Not done: on air, and
  GitHub's Linux and Windows jobs.
  **Known and not changed: SCAMPOOK and SCFSKFST decode nothing**, not even
  their own transmission (the corpus baseline has 0 for both since it was
  made). (Both removed on 2026-12-04: little used, not worth a fix. See
  the resume section.)

- **S4b for RTTY is done (2026-12-02) and in `main`** (`4a99528`,
  pushed; branch `s4b-modernise-rtty`, which can be deleted). RTTY uses no global: settings in `modems/rtty/rtty_settings.h`,
  its scanner `view_rtty` a plain class on the modem's context, eleven
  globals and function statics made members. Checked against a reference
  made before the change (273 files: every baud rate, shift, bit length
  with each parity, stop length and RTTY setting; transmitted, decoded on
  and off frequency, with and without squelch and AFC; the corpus clips; a
  recording with two signals): every transmission bit for bit the same,
  every decode character for character, and the same again with the heap
  scribbled. The only differences are hook counts (no mode label or scope
  mode from the modem, one starting frequency report fewer, and two
  bandwidth reports fewer: the scanner had reported its own). Taken out,
  as dead in SimpleDigi: the keying of a rig's FSK input (FLRIG, nanoIO,
  Navigator, WinKeyer, serial DTR/RTS; `fsk.cxx`) and the SYNOP weather
  decoder (`synop.cxx`, whose only outputs were a log record and a KML
  file, both stand-ins). Their settings (`useFSK`, `fsk_*`,
  `flrig_fsk_*`, `use_FLRIG_FSK`, `PseudoFSK`, `Synop*`, and
  `PreferXhairScope`, `RTTYsweetspot`) are no longer read and drop out of
  the Settings window; `RTTY_BW` is now on SCAMP's page. Tests:
  `modern_alone` runs two RTTY modems with different settings (45/170 and
  75/850) and one with no spectrum service; `engine_decoders` runs two
  RTTY decoders in one engine, each equal to modem_decode alone.
  On air (2026-12-02, 14.070 MHz DIGU): the Anan (SimpleHPSDR, TCI
  50001) sent RTTY 45/170 into the dummy load at 1000 Hz and then at
  2200 Hz, at -12 dB; one engine on the SunSDR2 DX (TCI 40001), with
  RTTY decoder 0 at 1000 and decoder 1 at 2200, read each on its own
  decoder, one character wrong in each, from the dummy load's leak at
  about -20 dB S/N. `docs/MODERNISING.md` has "Things RTTY taught".

- **S4a (modernise PSK) is done (2026-12-02) and in `main`** (branch
  `s4a-modernise-psk`, which can be deleted; built and tested on the Mac
  Studio only). Section 4 has the detail and `docs/MODERNISING.md` the
  steps for the next modem. In short: PSK (53 modes) uses no global; the
  engine runs up to 32 decoders at once (`decoder.create`, PROTOCOL.md
  "Decoders"), decoder 0 of any mode and the others of modernised modes;
  CW ID, video ID and the pretone are the host's for a modernised modem.
  Checked on the Mac Studio: `ctest` 33 of 33 (with `corpus_full` and
  `sigid_full`), `dotnet test` 39 of 39, and all 53 PSK modes against a
  reference made before the change (530 files: text, S/N and transmitted
  audio equal; only the reported frequency differs, by 1 Hz). On the radios (Anan into a dummy
  load, ExpertSDR3 receiving): BPSK31 at 1000 Hz and BPSK63 at 1800 Hz
  sent one after the other, each decoded by its own decoder in one
  receiving engine. **Not run: GitHub's Linux and Windows jobs** (see
  below). Kimi reviewed the diff (static, read only): two findings,
  both real and fixed before the commit (a scope frame could follow its
  decoder's `decoder.destroyed`; `reverse` was dropped by a modem whose
  host has no spectrum service).
- **The repository is public since 2026-12-02** (the user's decision;
  no release has been made). Before that the tree, all history and
  GitHub's side were searched for private information: none found. With
  it the limit on GitHub Actions minutes is gone. S4a was then pushed
  and `main` fast-forwarded to it (the user's word).
- **CI no longer runs on a push** (user, 2026-12-02): `ci.yml` starts by
  hand (`gh workflow run CI --ref BRANCH`) or on a pull request. The two
  runs the S4a push started were cancelled, so **S4a has not been built
  or tested on Linux and Windows**; start CI by hand when that result is
  wanted.
- **S4b**, one session per modem, per `docs/MODERNISING.md`: RTTY,
  SCAMP, Throb, DominoEX, MT63 and NAVTEX done (above): group A is
  finished. Group B: Olivia, Contestia, MFSK, THOR and CW done (above):
  group B is finished. Group C: Hell (`feld`), FSQ and IFKP done (above);
  WEFAX is the last, a modem that draws pictures and owns dialogs.
- What S4a left open: extra decoders hear decoder 0's audio only (with an
  IQ source: its one channel), do not transmit, and are made by a client
  only; no decoder is started by SigID yet; the UI shows decoder 0 and
  ignores the others; `stream.set` `decoders` is still not built; a
  setting is one value for all decoders.

- Before S4a, `main` held everything up to and including S3c: S3b and
  S3c were
  merged on 2026-12-02 (fast-forward to `157a822`) and pushed to the
  GitHub repository `kingsqueak/SimpleDigi`. Checked on that
  code before the merge: GitHub's Linux and Windows jobs green; on the
  Mac Studio `ctest` 29 of 29 and `dotnet test` 38 of 38. The branches
  `s3b-settings-packaging`, `claude/s3c-wideband-iq-b5c317`, `ui-shell`
  and `review-fixes` hold nothing that is not in `main` and can be
  deleted.
- Session S2c is finished and merged (2026-12-02): all 20 findings of the
  design review are fixed, and so are the points of Kimi's second and
  third reviews. The protocol is version 2 and breaks version 1. Summary
  and the list of protocol changes for a UI author:
  the note "SimpleDigi S2c review fixes 2026-12-01" (kept with the
  project's notes, outside this repository).
  The third review (of `97bd595`) is answered in `200498d`: the radio is
  not keyed again before it confirmed the unkey, the `txId` checks,
  `rx.cleared.timeMs`, and the cause of the red CI on Linux and Windows
  (a fault in the test `engine_protocol_v2`, not in the numbering: an
  engine that is still starting sends events just after the snapshot).
  The review is in
  the note "SimpleDigi design review 3 (Kimi) 2026-12-02".
- **S3a (UI shell) is done (2026-12-02) and merged into `main`** (branch
  `ui-shell`, which can be deleted): see `ui/README.md`. A .NET 10 / Avalonia 12 client
  of protocol version 2: it connects with the token (or as a monitor),
  starts the engine as a child when none answers and stops it on close,
  reconnects and restarts a dead engine, and rebuilds from the snapshot and
  `rx.history` by text address. Waterfall with click and wheel tuning, an
  auto-levelled floor, span and zoom; receive pane with echo in red;
  messages; pictures (Hell as a strip, fax, MFSK) with Save as PNG; mode
  list from the engine with recent-mode chips; carrier, AFC, squelch, REV;
  radio dial; TCI and WAV sources; level meter with the clipping advice of
  `audio.level`; the signal browser; SigID and RSID tags on the waterfall
  and a Heard list (click: tune and switch mode); an RSID switch offered,
  not obeyed. Transmit: Unlock/Lock, Send, RX, Tune, level, macros (right
  click to edit), ABORT and Escape always live, an ON AIR lamp until the
  radio confirms the unkey, a red banner for `ptt` `lost`; closing the
  window locks. Tests: 12 (`dotnet test ui/SimpleDigi.slnx`), three of them
  against the real engine; CI runs them. Checked by hand against the fake
  TCI server only: live decodes, click to tune, a transmission and its
  echo, lock, a SigID tag click, the engine killed and restarted.
  Added after: SigID and Follow switches (decoder 0 moves by itself to
  each new signal SigID names, holding back while transmit is unlocked,
  while the current signal prints, and for 10 s after any move), an RF
  scale in MHz along the waterfall's bottom edge (USB and LSB).
- `engine_tx_safety` is flaky on GitHub's macOS and Windows runners: its
  timing limits (an unkey reset within about 2 s, a reconnect before the
  modem thread reaches a start) were missed by loaded runners on
  2026-12-02, three different checks, while the same commit passed all
  27 tests on the Mac Studio. One of the three is answered: the test held
  a start for a fixed time and now holds it until it has seen the
  reconnect (`f1adec0`; S3b's macOS run on GitHub failed on exactly that
  check). S3c's own safety tests
  wait on events, not on times. The unkey limit has not been looked at.
- **macOS CI runs on the Mac Studio for now** (user, 2026-12-02): build
  and test locally (a throwaway worktree and build folder) and count that
  as the macOS result; GitHub's Linux and Windows jobs still count. Until
  there is a CI job for public DMG packages (S3b).
- **S3b (settings pages and packaging) is in `main`** (written
  2026-12-02, `818c802`). Settings: `settings.list` gives
  each setting a `group`, some `choices`, and lists the `pages`
  (PROTOCOL.md, "Settings pages"; an addition, still version 2); the UI's
  Settings window is built from that list alone, with a search and a
  *Default* button. Packaging: `scripts/` and
  `.github/workflows/packages.yml`, after SimpleHPSDR's; `ui/README.md`,
  "Packages". Checked on the Mac Studio: `ctest` 27 of 27, `dotnet test`
  26 of 26, both DMGs built, bundle check clean, each started with
  `--smoke` (the Intel one under Rosetta), the Settings window used by
  hand on a throwaway settings file. **Not checked: the Linux packages
  and the Windows installer have never been built or started.** The
  Packages workflow does that. It is started by hand only, when the user
  says so (2026-12-02: no package builds on a push; there is more work
  to do before any release), so S3b's packaging stays unchecked on Linux
  and Windows until then.
- **S3c (wideband IQ, section 3b) is in `main`**, written and tried on
  a radio on 2026-12-02. Section 3b has the detail. On the Anan through
  SimpleHPSDR: receive right with `iq.swap` off; a transmission into a
  dummy load keyed only after the radio reported the VFO, and a second
  receiver (ExpertSDR3 on a coupler) measured it within 1.7 Hz of the
  frequency meant. The text did not decode cleanly there, and the fault
  was SimpleHPSDR's: dropouts and phase jumps in its TCI transmit audio.
  That is fixed in SimpleHPSDR's pull request 12 (its engine:
  `kingsqueak/station-engine` pull request 1), measured clean on the air
  from local test builds, not yet merged or released. Note:
  "TCI transmit dropouts 2026-12-02" (SimpleHPSDR's).
- **Next, in this order:**
  1. ~~The user releases SimpleHPSDR with its transmit fix~~ done:
     0.18.2, 2026-12-02 (pull request 12 and station-engine pull
     request 1 merged).
  2. ~~With that SimpleHPSDR, send text again into the dummy load and
     decode it on the second receiver~~ done 2026-12-03 (above).
  3. ~~S4a~~ done (above). ~~S4b~~ done.
  Still open after these: the Packages workflow run once on GitHub (S3b's
  Linux and Windows packages, S2e's PortAudio in them; by hand, on the
  user's word); section 3's "Done
  when", a real PSK31 or RTTY contact made with the UI (needs an
  antenna, and the contact fields and log of S5a). **Section 5 is planned
  (2026-12-04)** from the user's answers to the review note
  `Projects/SimpleDigi/Section 5 review 2026-12-03.md`: sessions S5a to
  S5h, then section 6 (JTTY, S6a and S6b) and section 7 (Help). S5a is
  done (2026-12-04, branch `s5a-log`), S5b too (2026-12-04, branch
  `s5b-macros`), S5c too (2026-12-04, branch `s5c-online`), S5d too
  (2026-12-04, branch `s5d-nbems`; on the air flmsg and flamp passed, flarq
  needs a second transmitter; occasional PSK decode errors on the
  Anan→Sun path are still to be explained), S5e too (2026-12-04, branch
  `s5e-reporting`; PSK Reporter and spotting passed on the air into a local
  collector; the S5d decode errors on the Anan→Sun path were fixed in
  SimpleHPSDR's engine, the user said, and S5e's on-air text came through
  clean), S5f too (2026-12-04, branch `s5f-contests`; all UI, checked on
  screen with the fake radio), S5g too (2026-12-04, branch `s5g-cluster`; all UI,
  checked on screen with a fake cluster and the fake radio), S5h too
  (2026-12-04, branch `s5h-extras`: recording, the audio monitor, transmit
  to a WAV file, text capture, the event log). Section 5's sessions are all
  done; its "Done when" (a real contact worked, logged, uploaded, and an
  flmsg message passed, TCIdigi closed) needs the air. S6a (JTTY receive)
  and S6b (JTTY transmit) are done (2026-12-04, branch `s6a-jtty`; on the
  air both ways with WSJT-X's beta). **Next: section 7** (Help).
- Open from S3c: SimpleHPSDR acknowledges `tx_filter_band_ex` and does not
  apply it (its task); whether `iq_stop` at close stops IQ for other
  clients of the same TCI server is not known; one decoder only; the
  window is fixed at 9 kHz; no IQ from recordings.
- **The user's goals for the UI, help and tooltips (2026-12-03):** the vault
  note `Projects/SimpleDigi/Goals for the end user.md` is the guideline for
  all UI, operating documentation and tooltip work. Users are operators, not
  signal analysts: a full Help section in simple, concise language with
  practical examples of how each option changes common use of a mode;
  defaults set for the most common use; a hint when a setting is outside its
  common range; meters that show plainly what normal is; short, practical
  tooltips. The settings' `doc` text (`host/settings_table.inc`, fldigi's
  wording) is the first thing to rewrite to that standard.
- Open in the UI (the scope display came 2026-12-05: `ScopeView` beside the
  waterfall, with a tuning verdict in words, `ScopeTuning.cs`): macros are plain text, the WAV and
  TCI choices live in a flyout, settings that are a number standing for a
  choice show the number (only RTTY's five have names so far). The list of
  findings below is kept as the record of what S2c fixed.
- In `main`: all modems of groups A, B and C, the mode registry, RSID and
  SigID, the engine host (receive and transmit), the WebSocket protocol,
  the transmit lock and watchdog, and the command-line client
  `clients/sdcli.py`.
- Sessions S0, S0b, S1a, S1b, S1c, S2a and S2b are finished.
- Branches and worktrees (cleaned up 2026-12-02): every merged branch is
  deleted, here and on GitHub, so the branches this section says "can be
  deleted" are gone. Left: `main`, checked out in the worktree
  `~/src/SimpleDigi-engine`, and `claude/s3c-wideband-iq-b5c317` (also on
  GitHub, merged) in `~/src/SimpleDigi/.claude/worktrees/s3c-wideband-iq-b5c317`,
  kept while the S3c session is open. The worktrees `~/src/SimpleDigi-s3b`,
  `-s4a` and `-s4b` are removed. The first checkout `~/src/SimpleDigi` is
  clean, at `main`'s commit with no branch (`main` cannot be checked out
  twice): start new work there with `git switch -c <branch>`.
- Transmissions into a real radio so far: all into a dummy load (S3c
  2026-12-02, then the on-air checks of S4b to S4j, S2e and S3c's text
  check on 2026-12-03). Every session that transmits asks the user first
  whether the radio is on a dummy load.

**Done in S2c: every finding of the design review fixed.** The user's
instruction (2026-12-01) was to fix all of them, not a selection.

The review is in the project notes:
the note "SimpleDigi design review (Kimi) 2026-12-01"
(20 findings, with file and line for each, against `1ebec3c`). It covers
`docs/INTERFACE.md`, `docs/PROTOCOL.md` and the code in `engine/`.
Findings 1, 4, 5 and 13 were confirmed against the code; 2 and 3 are real
but narrow races; the others are design points not yet checked line by
line, so check each against the code before changing it.

Order to fix them in:

- [x] **Transmit safety, before any real-radio test.**
  - [x] 1. The WebSocket accepts any connection: no `Origin` check, no
        token. A web page can connect on loopback, unlock and key the
        radio; `--bind lan` exposes the same to the network. Reject
        origins not on an allow list, and require a token for control
        commands, with a receive-only role without it.
  - [x] 2. A `tx.start` waiting behind a busy modem thread can survive a
        source close and reconnect, and key the new radio session. Add a
        `starting` state and transmission id taken under the `TxControl`
        mutex; source changes and radio loss cancel it.
  - [x] 3. A `rig.set` accepted just before a transmission begins can
        reach the radio while keyed. Recheck in the TCI thread before
        sending, and clear queued requests when the connection is lost.
  - [x] 4. "Unkey within 20 ms" is not true: a stalled audio send can
        delay it about 2 seconds. Make the unkey path independent of the
        audio send, or document the real bound.
- [x] **Bugs.**
  - [x] 13. Hell and WEFAX pictures never reach a client: the modems
        start an image with height 0, the host rejects height below 1,
        and `kind` and grey rows are lost on the way. Add an engine-level
        test, since the modem-level tests do not go through the host.
  - [x] 5. Events are dropped silently when the event queue is full.
        Never drop control or result events without a gap marker that
        forces clients to resynchronise.
  - [x] 14. Reserved options (`stream.set` `decoders`, `rx.history`
        `annotations`, `audio.open` `kind:"iq"`) succeed while doing
        nothing. Answer `not_implemented`.
  - [x] 15. `rx.history` `maxChars` counts bytes, not characters.
  - [x] 16. Command ids are not validated as the document says.
  - [x] 17. `rx.clear` is not announced to other clients.
  - [x] 20. Wrong field types are taken as `false`; the JSON parser
        accepts unpaired surrogates.
- [x] **Protocol design, before the UI (S3a) is written against it.**
      These change the protocol, so raise its version and update both
      documents, `sdcli.py` and the tests together.
  - [x] 6. Control events queue behind spectrum frames for a slow client.
        Separate queues, control first.
  - [x] 7. No version negotiation: the client never says what it speaks.
  - [x] 8. Events are stamped when a batch is flushed, not when the audio
        was decoded; scope frames use wall-clock time. Stamp at emission,
        and define a sample-count timeline for slot protocols.
  - [x] 10. `mode` and `rx` events and scope frames carry no decoder id.
  - [x] 11. No session id, event sequence or state revision, so a client
        cannot detect an engine restart or resume without duplicates. The
        state snapshot omits live decoder state.
  - [x] 12. The wideband frequency model contradicts itself between the
        two documents. Define source offset, decoder `audioHz` and
        absolute `rfHz`.
  - [x] 18. `rx.message` has no defined ranges, message id, slot id or
        slot-complete marker.
  - [x] 19. `tx.state` mixes "the host finished" with "the radio
        confirmed unkey"; add a transmission id and explicit phases.
  - [x] 9. Transmit is a character stream with no way to send a frame in
        a given time slot. Design the scheduled request now, so the
        protocol has room for it; building it can wait for the first slot
        protocol.

How to run it: this is design work that can key a transmitter, so it is a
Fable 5.2 session (call it S2c), in `~/src/SimpleDigi` on a new branch.
All tests against the fake TCI server only. When it is done, have the
changed documents reviewed again (Grok or Kimi) before S3a starts.

Done in S2c (2026-12-01): all 20 are fixed on the branch `review-fixes`
of `~/src/SimpleDigi` (seven commits, `f0f1a39` to `97bd595`, not merged
and not pushed: the coordinator session checks and merges). Kimi's second
review is in the project notes (`SimpleDigi design review 2 (Kimi) 2026-12-01.md`,
with what was done about each point); the last commit is the answer to it. The protocol
is now version 2 (`simpledigi-v2`); `docs/PROTOCOL.md` ends with the list
"What changed from version 1", which is what the UI session (S3a) reads
first. Finding 9 is design only: `tx.schedule` and `tx.cancel` are
described and answer `not_implemented`. `ctest` is 27 of 27.

Other things still open:

- (Done in S4g, 2026-12-03: `tx.picture`; WEFAX transmits.)
- (Answered 2026-12-03: `rig.set` `frequencyHz` "not moving the SunSDR2"
  was the radio's VFO lock, which was on. Unlocked, ExpertSDR3 takes
  `vfo:R,0,HZ` anywhere and moves its DDS itself; `dds` gets through the
  lock, so the engine does not send it (a fix that did was reverted).
  A `rig.set` the radio has not reported after 2 s now brings `rigWarning`
  in the `rig` event, asking whether its VFO is locked; checked on the
  SunSDR2 with its lock on.)
- Milestone 2 leftovers: settings import from `fldigi_def.xml`, sound
  card audio.
- The SimpleHPSDR TCI audio level: its master AF level also sets the TCI
  audio; -28 dB stops the clipping seen on 2026-12-01.
- (Answered 2026-12-01: the UI goes in a `ui/` directory of the engine
  repository, `~/src/SimpleDigi`. One repository for everything.)
- Then S3a (UI shell), S3b, S4a (modernise PSK), S4b, per
  `ENGINE-SESSIONS.md`.
- Open questions 2 to 4 at the end of this document.
- Standing request from the user: propose new functions and layouts for
  the UI, not fldigi parity by default.

---

## Shape of the system

```
 radio  <--TCI-->  +---------------- engine process ----------------+
                   | audio in/out   rig control   spectrum service  |
                   |        \            |             /            |
                   |         modem host (one or more modems)        |
                   |                     |                          |
                   |        event queue / command handler           |
                   +--------------- WebSocket server ---------------+
                                         |
                              Avalonia UI, CLI, scripts
```

- **Engine process** (`simpledigi-engine`). Owns audio, rig
  control, the receive and transmit loops, settings and the modems. Runs
  with no UI attached.
- **Protocol.** One WebSocket. Commands and events are JSON text frames;
  spectrum rows and scope data are binary frames. This is the same split
  TCI and StationEngine use.
- **UI.** A client. It holds no modem state: it can be closed and reopened
  while the engine keeps decoding.

### The modem interface

What the proof of concept showed the PSK modem actually needs:

| Today (global) | In the engine |
|---|---|
| `progdefaults`, `progStatus` | a settings object handed to the modem |
| `wf->powerDensity()`, `wf->Pwr()` | a spectrum service handed to the modem |
| `put_rx_char`, `put_Status1`, `set_phase`, ... | events on a sink handed to the modem |
| `get_tx_char` | a transmit text source |
| `TXscard->Write` | a transmit audio sink |
| `active_modem`, `trx_state` | owned by the modem host |

Events are typed, and text is only one type:

- `text` (a character or a run of characters, with a style)
- `message` (a whole decoded frame with time, frequency and S/N: for
  protocols that decode a time slot at once, such as FT8 or JS8)
- `status`, `metric`, `frequency`, `scope`, `image-row`, `channel-text`
  (the multi-signal scanner)

Getting `message` into the interface from the first day is what lets
slot-based protocols be added later without bending the core.

---

## 0. Repository, build and regression harness

Status: done (S0 and S0b, 2026-12-01).
Estimate: 1 week.

- [x] New repository, GPL-3.0-or-later, CMake, C++17.
- [x] Bring in `engine-poc/` as the starting point, and the modem,
      filter and FFT sources it compiles, as real files (no symlinks).
- [x] `check.py` becomes the regression test: every mode in
      `~/src/sigid-corpus` (156 recordings, four noise levels), score
      stored as a baseline file, test fails if a score drops.
      (S0: covers the four PSK modes built so far; each new modem adds
      its own.)
- [x] CI on GitHub Actions for Linux, macOS and Windows from the first
      commit. Windows is the unknown: fldigi's code assumes MinGW there.
      (Green on all three 2026-12-01, kingsqueak/SimpleDigi.)
- [x] Record the same corpus through the Qt TCIdigi once, so the baseline
      is "what TCIdigi decodes today" and not "what the engine decodes".
      (S0b, 2026-12-01: `~/src/sigid-corpus/baseline-tcidigi.json`, made
      by TCIdigi's `scripts/sigid/baseline_corpus.py`; SimpleDigi is
      compared with it by `tests/compare_tcidigi.py`. Box ticked
      2026-12-03.)

Done when: PSK builds and passes on all three systems in CI.

## 1. Every modem headless, unmodified where possible

Status: done 2026-12-01 (groups A, B and C; packet left out). Estimate: 3-5 weeks.

Same method as the proof of concept: stub headers and a shim, modem source
left alone, each modem checked against the corpus as it comes in. Order is
by how tied each one is to the UI (measured 2026-12-01: FLTK includes,
queued UI calls, distinct UI hooks):

| Group | Modems | Notes |
|---|---|---|
| A, no FLTK | PSK (done), MT63, DominoEX, Throb, Navtex, SCAMP, RTTY, packet | RTTY reads 42 settings |
| B, light | MFSK, Olivia, Contestia, THOR, CW, RSID | image send and receive in MFSK and THOR; CW reads 93 settings |
| C, heavy | Hell (17 files), FSQ, IFKP, WEFAX (17 FLTK includes) | these draw pictures or own dialogs |
| Later or dropped | SSB, WWV, FMT, DTMF, fft-monitor | decide per item |

- [x] Group A in, corpus green (packet left out: not built in TCIdigi).
- [x] Group B in, corpus green. Image data leaves as `image-row` events.
- [x] Group C in. WEFAX may need its picture code split from its DSP.
      (S1c: Hell, FSQ, IFKP and WEFAX all in; WEFAX's DSP reached its UI
      only through one static class, replaced by a headless one. Hell is
      scored by reading its raster back with its font; FSQ and IFKP
      protocols are message events and never transmit by themselves.)
- [x] The mode table (`mode_info`) becomes a registry that modems add
      themselves to.
- [x] RSID and SigID run in the engine.

Done when: every mode in the corpus decodes at or above its baseline.

## 2. Engine host

Status: in progress (receive side done in S2a and merged into `main` at
`3e80dd7`, 2026-12-01; live receive from the radio through the
command-line client confirmed the same day; transmit done in S2b the same
day and merged into `main` at `1ebec3c`, tested
against the fake TCI server only: the transmission into a dummy load has
not been made).
Estimate: 3-4 weeks.

- [x] Receive loop: audio blocks to modem and spectrum service.
- [x] TCI client for audio and rig control, from `src/rigcontrol/tci.cxx`.
      (S2a: receive audio and rig state in. S2b: setting the radio's
      frequency and mode, PTT and transmit audio.)
- [x] Transmit path: text queue, PTT, transmit audio, tune. (S2b. Every
      mode transmits through the fake TCI server and is decoded from what
      it received, except WEFAX: pictures only, and there is no command
      for sending a picture yet.)
- [x] Transmit safety: the engine starts with transmit locked. A client
      has to unlock it. Tests run against the fake TCI server only.
      (S2b: lock and holder; PTT watchdog for a holder that is killed or
      falls silent, a time limit, a radio that stops taking audio, a
      stopped or crashed engine; hard limits on text, time and buffers.)
- [x] Event queue in place of `REQ()`: modems never call into a client.
- [x] WebSocket server, protocol version in the greeting.
- [x] Settings: one file, read and written by the engine. Import from
      `~/.tcidigi/fldigi_def.xml` for the settings that still exist.
      (S2a: the file. S2d, 2026-12-03: the import, `settings.import`,
      `--import-fldigi`, and a button in the UI's settings window.)
- [x] A command-line client for testing: watch decodes, change mode and
      frequency, send text. (`clients/sdcli.py`; send text since S2b:
      `--unlock --tx TEXT`.)
- [x] Sound card audio (PortAudio) after TCI works. Section 2b, session S2e
      (on the air 2026-12-03 with the TS-590SG into the dummy load).

Done when: the engine decodes live from the radio and sends a test
transmission into a dummy load, driven from the command line.

## 2b. Sound card audio (S2e)

Status: written and tested in S2e (2026-12-03, branch `s2e-soundcard`)
against the engine's test device and a fake rigctld (`engine_soundcard`);
**on the air 2026-12-03**: the TS-590SG through its USB Audio CODEC, PTT
and dial through rigctld (`-m 2037`, 115200), BPSK31 at 1500 Hz into the
dummy load, decoded word for word by the SunSDR2 over TCI at 1500 Hz;
tune and unkey clean (`ref-scripts/s2e_onair.sh` in the vault). The 590's
USB input is hot: the default `txLevelDb` of −6 dB pinned its ALC, −30 dB
was right, so a sound card now has its own `engine.soundTxLevelDb` (−30)
and `engine.soundGainDb`. Receive the other way round (the Anan sending,
the 590's card receiving): decoded word for word; with the 590's AGC off
its USB output clipped the card at 0 dBFS, with AGC on it peaked at
−7 dBFS. **Open:** the package builds with PortAudio (FetchContent of PortAudio 19.7.0,
written, never run). The UI panel looked at by the user 2026-12-03: good.

For a radio without TCI (a TS-590SG, an IC-7300, any rig with a USB sound
card or an interface such as a SignaLink). Asked 2026-12-03: is a sound
card accurate enough, now that everything was built on I/Q? Yes. What a
sound card carries is audio the radio has already demodulated, the same
0 to 4000 Hz path as TCI audio and WAV recordings (section 3b: "Audio
sources stay as they are"). The decoders do not know which source feeds
them. What limits a sound card source is the radio, not the card:

- **Width.** The radio's receive filter (2.4 to 3 kHz on most SSB/DATA
  filters) decides what reaches the card; the card at 48 kHz would carry
  20 kHz. A sound card source has a waterfall of about 3 kHz that follows
  the VFO, as in fldigi. The 9 kHz window is for TCI IQ only.
- **AGC.** The radio's AGC acts on the whole passband: one strong signal
  pumps the gain for the weak ones. Only IQ avoids that.

Decided 2026-12-03:

- [x] **PortAudio input and output**, chosen by device name (as fldigi
      saves them; an index changes when a device is plugged in). A
      command `audio.devices` lists them; `audio.open` with
      `source: "soundcard"`, `input` and `output` (names; empty: the
      system's default). The card is opened at 48 kHz (44.1 kHz where it
      will not do 48) and the engine resamples to 8 kHz as it does for
      TCI audio. Remembered as the start-up source like TCI.
- [x] **Sample-rate correction** (`engine.rxPpm`, `engine.txPpm`), as
      fldigi's RX and TX correction. A card's clock may be tens to a few
      hundred ppm off its nominal rate. On frequency that does not matter
      (100 ppm at 1500 Hz is 0.15 Hz, and the RF frequency comes from the
      radio's VFO), but on timing it does: WEFAX and Hell pictures slant,
      long MFSK and THOR pictures skew. Separate input and output devices
      have separate clocks, so the two are set apart. Applied to sound
      card sources only (over TCI the radio's clock is the only one).
      The import (S2d) brings fldigi's `RXCORR` and `TXCORR` over.
- [x] **PTT** (`engine.pttMethod`): `vox` (the engine only plays audio;
      the radio keys on it), `rigctld` (hamlib's `rigctld` over TCP,
      `T 1` and `T 0`), `rts` or `dtr` on a serial port (`engine.pttPort`).
      The safety rules of S2b hold unchanged: locked at start, the holder,
      the time limit with the transmit thread's own watchdog, the card that
      stops taking audio (stall), and the unkey when the engine crashes or
      stops (rigctld: `T 0` written to the socket; serial: the lines
      dropped). The import brings `PTTDEV` with `RTSPTT` or `DTRPTT` over.
- [x] **Rig control through rigctld** (`engine.rigctldHost`,
      `engine.rigctldPort`): the VFO and mode are read twice a second and
      set by `rig.set`, so `rfHz`, the dial in the UI and logging work.
      Rig commands are never sent while keyed, as with TCI. Without
      rigctld the engine knows only audio Hz, as fldigi does without CAT.
- [x] **The radio's filters are not known** with a sound card: the
      transmit check (`tx_filter`) passes, and the UI warns while the
      carrier sits outside 300 to 2700 Hz, a usual SSB transmit filter.
- [x] **Drive level**: the help for the sound card source tells the
      operator to set the output so the radio's ALC barely moves.
- [x] UI: "Sound card" beside TCI and recording, with the two devices,
      the PTT method and its port or rigctld address.

Later, not in S2e: **I/Q from a stereo sound card** (SoftRock-style
receivers, older Flex and Elecraft setups). At 48 kHz that is ±24 kHz,
enough for the 9 kHz window, and the channelizer of section 3b takes it
unchanged; but a card's I/Q needs image (gain and phase) and DC
correction that TCI's does not.

Done when: the engine decodes from the radio's sound card and sends a
test transmission into a dummy load keyed through rigctld, driven from
the command line; tests with a fake rigctld cover PTT, the watchdog and
the stall.

## 3. Avalonia UI

Status: in progress (S3a and S3b done 2026-12-02 and in `main`; S3b's
Linux and Windows packages not yet run). Estimate: 4-6
weeks to daily use.

- [x] Shell, connection to the engine, engine started as a child process.
- [x] Waterfall from spectrum frames, click to tune.
- [x] Receive and transmit text panes, macros.
- [x] Mode and frequency controls, AFC, squelch, RSID.
- [x] Multi-signal browser.
- [x] Settings pages, generated from the engine's settings list where
      possible so a new modem brings its own settings. (S3b: `settings.list`
      gives each setting a `group` and lists the `pages`; the groups are
      found from which modem's source reads a setting,
      `tools/settings_groups.py`. 270 of fldigi's 865 settings are read by
      engine code; the rest are `unused` and not shown.)
- [ ] Packaging: reuse the SimpleHPSDR pipeline (DMG, deb, RPM, Arch,
      Windows), with the engine binary inside the package. (S3b: scripts
      and `.github/workflows/packages.yml` written. Both DMGs built and
      started on the Mac Studio. The Linux and Windows parts have never
      run: the workflow has to be run on GitHub once, then tick this.)

Done when: a normal PSK31 or RTTY contact can be made with it.

## 3b. Wideband IQ input and tuning by RF frequency

Status: written and tried on a radio in S3c (2026-12-02), merged into
`main`. Tests against the fake TCI server: `engine_iq`,
`engine_tx_safety` part D, the UI's `WidebandIqWindow`. On the Anan
through SimpleHPSDR: receive, a dummy-load transmission keyed after the
VFO report, and the carrier measured by a second receiver within 1.7 Hz.
Text sent this way (BPSK31, RTTY, MFSK32) decoded word for word on the
SunSDR2 on 2026-12-03, with SimpleHPSDR 0.18.2's transmit-audio fix; each
signal within 2.5 Hz of the frequency meant, the two radios' clock
difference.

The 0 to 4000 Hz audio window comes from fldigi's superhet days: a crystal
filter of about 3 kHz, and audio offsets near 1500 Hz to keep transmit
harmonics outside the transmit filter. With an SDR over TCI neither holds.
TCI can deliver IQ in place of demodulated audio, which bypasses the
radio's receive filter and its AGC (one strong signal no longer pumps the
gain for every weak one). The protocol already has room for it ("Room for
what comes later", point 3).

**The window is 9 kHz wide** (decided 2026-12-02): the digital-mode
segments these modes use are about that wide, and the user moves the
window's centre to cover the rest. TCI's lowest IQ rate (48 kHz) is
decimated to the 9 kHz window in the engine; nothing wider is shown or
decoded.

- [x] TCI IQ in the engine's TCI client: `iq_samplerate`, `iq_start`,
      `iq_stop`, the IQ stream, decimated to the 9 kHz window. The window's
      centre is the radio's DDC centre (`dds`), kept apart from the VFO
      (`vfo`), so the window does not move when the VFO does.
- [x] **I/Q orientation: a swap, off by default, remembered per server**
      (decided 2026-12-02). Not every source follows the convention (I in
      phase, Q lagging, so a signal above the centre appears above it); a
      swapped stream mirrors the window. The user had to swap I/Q in
      another app to work with SimpleHPSDR; a read-only check of its code
      found SimpleHPSDR's TCI IQ on convention and the swaps in the apps
      that use it (project notes: "SimpleHPSDR IQ orientation 2026-12"), so off
      matches ExpertSDR3 and SimpleHPSDR. A setting `iq.swap` (`false` by
      default), stored per TCI server (host and port, plus the device name
      TCI reports) and applied whenever that server is opened again. No
      auto-detection: it would have to trust the window's centre, which is
      a likelier fault than the orientation. The state reports the swap in
      use. The UI offers the switch beside the source, with a hint to check
      a known station's side of the dial.
- [x] The user moves the window's centre (a command, `rig.set` with
      `centerRfHz` or the like; drag or step in the UI). Moving it is a rig
      command and follows the same rule: never while keyed. **Changed
      2026-12-02 after the first look at a real radio (SimpleHPSDR, 768 kHz
      IQ):** the window is a segment of the radio's stream, moved by the
      engine's own mixer, and the radio's DDC is never set, so other
      programs on the radio keep their view and an operator does not see
      the radio retune. It goes as far as the stream reaches
      (`centerMinHz`/`centerMaxHz`; ± 341 kHz at 768 kHz, ± 17 kHz at 48).
- [x] The filters (decided 2026-12-02): at open the engine asks for a
      0 to 9000 Hz receive filter (`engine.tciFilterHz`), and the transmit
      filter follows the receive filter (`tx_filter_band_ex`), at open and
      whenever the receive filter changes on the radio, so that nothing can
      be sent where the operator does not see it. A radio that keeps
      narrower filters gets a warning in the UI. A transmission is refused
      (`tx_filter`) where it would not fit both filters, with audio sources
      as well as IQ. The UI warns while an audio source's carrier sits
      outside them.
- [x] A channelizer: decoder 0 fed from its own channel, mixed down from
      the IQ stream to the 8 kHz the modems want, named by `rfHz`. Audio
      sources (TCI audio, WAV) stay as they are, 0 to 4000 Hz.
- [x] The spectrum of the 9 kHz window as `stream` 1 (signed `startHz`,
      -4500 to +4500, `refRfHz` the centre).
- [x] Protocol, additively: `audio.open` `kind: "iq"` with a sample rate;
      `rx.set` and `tx.*` taking `rfHz`; `audio` and state gaining `kind`,
      `centerRfHz`, `spanHz` (9000); ranges following the window.
- [x] **Transmit on the frequency we receive on.** The stations we talk to
      expect the answer on their own frequency, not split: the transmitted
      signal's frequency on the air is the decoder's `rfHz` (AFC included),
      within 1 Hz. With an SDR the engine places it by moving the VFO so
      that the transmit tone falls at a clean audio offset inside the
      transmit filter (`engine.txAudioHz`, default 1500), instead of
      transmitting at whatever offset the signal has on the waterfall. The
      DDC centre stays, so receive does not move.
- [x] The safety rules hold as they are: the VFO move is a rig command
      sent before keying, never to a keyed radio; the radio is keyed only
      after it has reported the new VFO (a `rig` event with that
      frequency); a start whose VFO move is not confirmed within the start
      limit is cancelled and never keys. The `tx` event names the `rfHz`
      sent on. Refused (with a reason) when the radio cannot set its VFO
      or the offset would fall outside its transmit filter. (Built: the
      confirmation is the radio's own `vfo` report, checked by the TCI
      thread before it keys; reasons `vfo` and `tx_filter`; the filters
      checked are the receive and transmit filters TCI reports, where both
      pass.)
- [x] The fake TCI server learns IQ (a WAV or a synthetic tone at a given
      RF offset, normal or swapped) and records the VFO at key time, so a test can measure
      that transmit RF equals receive RF.
- [x] UI: the waterfall shows the 9 kHz window (stream 1) with a scale in
      MHz; clicking tunes by `rfHz`; the window's centre can be dragged or
      typed; the dial (VFO) and the window centre are shown apart.
      (Built: drag the waterfall's scale, or type in Centre; Dial and
      Centre side by side; "I/Q swap" beside the source.)

Done when: the UI shows a 9 kHz window from a TCI IQ source, the user
moves its centre, clicking any signal in it decodes that signal, and a transmission
to the fake TCI server is measured on the same RF frequency, within 1 Hz,
as the signal it answers.

Decoding several of the signals in that window at once still waits: S4a
made several decoders possible, but all of them hear decoder 0's one
4 kHz channel. A decoder on another channel of the window needs a channel
filter per decoder (or per group of decoders) in the host. Until then the
wide window shows activity and decoder 0 moves to what is clicked or
picked from the Heard list.

## 4. Modernise the modems

Status: done (2026-12-03). PSK is done (S4a, 2026-12-02) and sets the pattern;
RTTY, SCAMP, Throb, DominoEX, MT63 and NAVTEX are done (S4b, 2026-12-02),
and Olivia, Contestia, MFSK, THOR, CW, Hell, FSQ, IFKP and WEFAX (S4b,
2026-12-03): every modem is modernised.

The first three boxes are ticked for the pattern and for PSK; each stays
true only for the modems in the table of `docs/MODERNISING.md`, and the
work is finished when that table says "yes" in every row.

- [x] Replace global settings with a per-modem settings object. (A
      modem declares its settings in a struct, `SD_SETTING`; its base
      class fills it from a `SettingsSource`. PSK: `psk_settings.h`.)
- [x] Remove `active_modem`, `wf` and `trx_state` from modem code. (PSK.
      RSID and SigID, which are not modems, ask the host through
      `compat/bridge.h` instead of `active_modem`.)
- [x] Split the `modem` base class: DSP interface on one side; CW ID,
      video ID and audio output in the host. (`simpledigi::Modem` and
      `ModemBase` in `modems/base/`; `host/txout.h` sends CW ID, video ID
      and the pretone, sample for sample as fldigi's did. fldigi's `modem`
      class stayed for the modems not yet converted, and went in S4c,
      2026-12-03, with `active_modem`.)
- [x] More than one modem at once (two decoders, or one per receiver).
      (The engine runs up to 32 decoders, of any mode since S4b.
      `decoder.create`, `decoder.destroy`, `decoder.list`.)

Each step is checked by the corpus. PSK, RTTY, SCAMP, Throb, DominoEX, MT63
and NAVTEX are done, which finishes group A; Olivia, Contestia, MFSK,
THOR and CW are done, which finishes group B. Of group C (Hell, FSQ, IFKP,
WEFAX), all four are done, which finishes group C and the section.

What S4a built, and where:

- `modems/base/modem_api.h` (`simpledigi::Modem`, what a host sees),
  `context.h` (the six things a host hands a modem), `modem_base.{h,cxx}`
  (the base class of a modernised modem). None includes an fldigi header.
- `compat/bridge.{h,cxx}`: the old world as those interfaces (the global
  settings, the waterfall's spectrum, the shim's hooks), so one engine
  runs modernised and unmodified modems side by side.
- `modems/psk/`: no global left; 27 function and file statics became
  members. Decode results bit for bit as before for all 53 modes (text,
  S/N, transmitted audio), except that the frequency reported to the host
  is 1 Hz lower in most files: fldigi rounded it twice.
- `engine/host.cxx`: `Shared`, `Dec` (one decoder), `Host::Impl`.
  `engine/server.cxx`: a record per decoder (snapshot, history, tracks).
- Guards that keep it so: the test `modern_alone` links PSK with
  `ModemBase` and the DSP library and nothing else, and runs two PSK
  modems at once; `modern_guard` refuses a forbidden header or name in a
  modernised directory; `engine_decoders` runs two decoders in a real
  engine and compares each with `modem_decode` alone; `host_ids` checks
  the host's CW ID, pretone and video ID.
- A change a user can see: the settings `StatusDim` and `StatusTimeout`
  are on the page "general" of `settings.list`, not "psk" (PSK no longer
  reads them; the host does).

## 5. Parity

Status: in progress (S5a to S5g done 2026-12-04). Planned 2026-12-04 from the user's answers in the
vault note `Projects/SimpleDigi/Section 5 review 2026-12-03.md` (the review
of everything fldigi and TCIdigi do besides the modems). New protocols
moved to section 6, so this section is parity only.

**Where each feature lives.** Engine: whatever needs the audio, the decoded
text or the radio, must keep running with no window open, or serves other
programs. UI: whatever is for the operator: the log, lookups, macros, the
DX cluster.

What the user decided (2026-12-04):

- **Logging** (UI). Contact fields, a local ADIF log, worked-before,
  country from `cty.dat`. The user's own log is the **QRZ logbook**, so
  logging straight to it comes first among the online parts, then
  **eQSL** (popular with digital-mode operators). QRZ and HamQTH lookup.
  Each logged contact also goes out as **WSJT-X-style UDP** ("logged
  ADIF"), which Log4OM, MacLoggerDX, N1MM, Wavelog, Cloudlog and
  GridTracker take; that and the ADIF file cover every other logger.
  Logins in the system keychain, not a text file. **No LoTW or TQSL.**
- **Contests** (UI). The user does not contest, but others do, so it is
  supported: serial numbers, exchanges, dupe check, Cabrillo export,
  Field Day class and section. Held, not planned: fldigi's networked
  Field Day logger and WAE QTC.
- **Macros** (UI). As proposed: a macro engine in the UI whose actions
  become engine commands, reading fldigi's `.mdf` files and marking the
  tags it cannot run. The carry-over and drop lists in the review note
  stand as written (no `<EXEC>`, `<RIGCAT:>`, `<FLRIG:>`, `<TALK:>`,
  `<WX>`, `<MAPIT>`, `<ALERT:>` and the rest of that list).
- **Reporting** as proposed: PSK Reporter and callsign spotting in the
  engine (spots as a `message` event, so the UI can make calls in the
  received text clickable); notifications in the UI (sound or highlight;
  no "run a program"); a DX cluster panel in the UI over telnet, filtered
  to digital-mode spots, click to tune and set the mode.
- **Radio control.** rigctld as it is (S2e) is enough. **No flrig, no
  linked Hamlib**, no SimpleDigi-started rigctld. Dropped: rigcat's XML
  rig files, C-Media and GPIO PTT (the keyers went in S4).
- **NBEMS** (engine). flmsg, flamp and flarq must work with SimpleDigi:
  the ARQ socket (port 7322) and the part of XML-RPC those programs call,
  as an engine listener, off by default and loopback only (XML-RPC has no
  authentication). SimpleDigi's own message programs may come later.
- **KISS and the Packet modem: held, out of this plan.** The user may
  write a packet terminal and engine as a program of its own.
- **Receive and transmit extras** as proposed: save received text to a
  file (UI); record received audio to WAV, write a transmission to WAV,
  and later an audio monitor to a sound card output (engine); check that
  the per-mode carrier defaults cover fldigi's sweet spot. Dropped: KML,
  WX/METAR, WWV, FMT, DTMF, SSB, test-signal generation.
- **General.** An event log viewer in the UI. Help, written to the vault
  note "Goals for the end user", is large enough to be a section of its
  own (section 7). Check for updates goes with release work; translations
  and a touch layout are later.

Sessions (briefs in `ENGINE-SESSIONS.md`). S5a and S5b give section 3's
"Done when": a real contact made and logged with the UI.

- [x] S5a: contact fields, local ADIF log, worked-before, `cty.dat`.
      (2026-12-04. All UI: a new library `ui/src/SimpleDigi.Logbook`
      (ADIF read and write with unknown fields kept, bands, callsigns,
      Maidenhead, `cty.dat`, `ContactLog`: append on each contact, merge
      without duplicates, delete, export ADIF/CSV/text), a contact bar under
      the receive controls (call green when not in the log, amber when a dupe
      on this band and mode; country, zones, distance and bearing, worked
      before), "More" for state, county, power, time on, frequency, notes; a
      Log window (new, open, merge, export, delete, my locator, country file
      update from country-files.com at a click). A double-click on a word in
      the received text fills the call or locator; a right-click offers each
      field. The frequency is the decoder's on the air (IQ) or the dial plus
      the carrier (minus on LSB); the mode from `mode.list`'s `adifMode` and
      `adifSubmode`; STATION_CALLSIGN from `modem.myCall`. `cty.dat` of
      2026-11-30 is bundled (fldigi and WSJT-X ship it too). Log file:
      `logbook.adi` beside `engine.json`. Tests: `LogbookTests`, dotnet
      76/76. Looked at on screen with a throwaway settings folder. **Not
      done:** the import into another logger (the "Done when"), the
      right-click menu and typing in the Call box by keyboard were not tried
      on screen (the screen tools work in the background).)
- [x] S5b: macros, with `.mdf` import.
      (2026-12-04. A new UI library `ui/src/SimpleDigi.Macros`: `Mdf`
      (fldigi's `.mdf` read and write, the old 12-slot layout, FLTK `@`
      label symbols shown as ▶| and the like), `MacroTags` (fldigi's whole
      tag table, each tag marked runs, later or dropped as the review note's
      group 2 says), `MacroExpander` (fldigi's `expandMacro` rules, the
      newline an action tag takes with it included, `strftime` in the C
      locale for the date tags) and `MacroRunner` (actions become engine
      commands: `<TX>`/`<RX>`, `<IDLE:>`, `<WAIT:>`, `<TUNE:>`, `<TIMER:>`,
      `<SKED:>`, `<ID>`, `<CWID>`, `<MODEM:>`, `<GOFREQ>`, `<QSY:>`, `<AFC>`,
      `<SQL>`, `<REV>`, the RsID tags, `<@…>` after the transmission,
      `<FILE:>` from `macros/` beside the settings). Nothing keys without the
      TX unlock; any operator action (Send, Stop, Abort, Tune, lock) cancels
      a waiting or repeating macro; a timer repeats only after a normal end.
      Engine: `tx.start` gains `modeId` and `cwId` (one-off mode ID and CW
      ID for that transmission). UI: a "Macros ▾" menu (import and export
      `.mdf`, add, station details, contest counter reset), F1–F12, ⚠ on a
      macro with tags it cannot run and the list in its edit flyout, a
      waiting/repeating line with Cancel. Import also reads name, locator,
      antenna and the contest counter settings from `fldigi_def.xml` beside
      the file. Tests: `MacroTests` (the user's macro layout with generic
      values, expansions compared with fldigi's rules), `MacroEngineTests`
      (the real engine on the fake TCI server: echo exact, RsID, timer and
      Cancel, idle and ID), e2e `ids_run`. On the air (2026-12-04, dummy
      load; `MacroEngineTests.OnAir`, run only with a go-ahead file named by `SIMPLEDIGI_ONAIR`):
      an engine on the Anan (TCI 50001, I/Q, 14.068 500 MHz, -30 dB) sent 12
      macros, 10 of them from the user's own `~/.tcidigi/macros/macros.mdf`
      (RsID CQ, ANS, Test, SlwCQ, the contest replies with `<CNTR>`, CW-CQ,
      CQ + with `<IDLE:>`, CQ-ID with `<ID>`); each echo matched the text
      TCIdigi's rules give, and an engine on the SunSDR2 DX (TCI 40001, dial
      14.067 MHz DIGU, BPSK31) decoded each word for word.
      **Not done:** `<REPEAT>`, `<UNTIL>`, `<AFTER>`, `<LOCK>`, `<PAUSE>`,
      the in-stream `<!…>` tags (shown with ⚠ and left out); contest tags
      (`<CNTR>` runs, the exchanges wait for S5f). On screen (the
      `make-dmg.sh` bundle, throwaway settings): the macro row, ▶| labels, ⚠
      and the Macros menu looked at; the edit flyout and station details
      were not opened (Avalonia's popups are out of reach of the background
      screen tools). dotnet 95/95, ctest 37/37.)
- [x] S5c: QRZ logbook and eQSL logging, QRZ and HamQTH lookup, UDP to
      loggers, logins in the keychain.
      (2026-12-04. A new UI library `ui/src/SimpleDigi.Online`: `QrzLookup`
      (xmldata.qrz.com, session kept, logs in again when it ends; the name
      is the first word of `fname`), `HamQthLookup` (hamqth.com/xml.php,
      the nickname), `QrzLogbook` (logbook.qrz.com/api: INSERT with the
      record's ADIF, STATUS to test the key; QRZ's "duplicate" counts as
      sent), `EqslUpload` (importADIF.cfm by GET, as fldigi and TCIdigi
      send it; the card message with {CALL} {NAME} {MODE}), `WsjtxUdp`
      (WSJT-X's "QSO Logged" type 5 and "Logged ADIF" type 12, schema 2,
      both sent as WSJT-X does; default 127.0.0.1:2237, multicast works),
      `SecretStore` (macOS Keychain through the Security framework, Windows
      Credential Manager, Linux `secret-tool` with the secret on stdin;
      items `qrz.password`, `qrz.apikey`, `hamqth.password`,
      `eqsl.password` under the service "SimpleDigi"), `OldLogins`
      (TCIdigi's `tcidigi.ini` over its `fldigi_def.xml`, Qt's INI quoting).
      UI: Log window, "Online…" (a window, not a flyout: lookups, QRZ,
      HamQTH, eQSL, UDP; "From TCIdigi…" fills the fields and Save puts the
      secrets in the keychain; tests of the API key and the lookup);
      contact bar "Look up" (fills only empty fields; the result on a line
      under them) and "QRZ ↗" (the call's qrz.com page); a call picked from
      the text is looked up at once (a switch). Each logged contact goes to
      UDP, the QRZ logbook and eQSL as set, in the background (a macro does
      not wait); the results in the status line; an upload that worked is
      marked in the ADIF (`QRZCOM_QSO_UPLOAD_STATUS`/`_DATE`,
      `EQSL_QSL_SENT`/`EQSL_QSLSDATE`) and in the Log window's "Sent to"
      column; "Send selected" sends the chosen contacts not sent yet.
      fldigi's `<EQSL>` and `<EQSL:message>` macro tags now run. Tests:
      `OnlineTests` (fake HTTP answers, a UDP listener decoding both
      messages, the INI reader, the real Keychain), dotnet 119/119.
      **Done when, met on 2026-12-04** (with the user's OK to move the
      logins and upload one test contact): the logins came over from
      `~/.tcidigi/tcidigi.ini` into the Keychain with "From TCIdigi…"
      (`ui.json` holds none); the API key test answered "logbook of KC2RGW",
      the QRZ lookup of KC2RGW gave the full record. The Anan (engine on TCI
      50001, I/Q, -30 dB, dummy load) sent a BPSK31 exchange from "N0CALL"
      at 14.068 500 MHz; the UI on the SunSDR2 (TCI 40001, dial 14.067 DIGU)
      decoded it; a double-click on N0CALL filled the call and the lookup
      said "Not found"; Log contact sent it to the QRZ logbook (fetched back
      by the API: log id 1540077546, 20m PSK31, 15:43 UTC), to eQSL
      (accepted) and by UDP to a listener that decoded both messages field
      by field. **The user deletes that test contact from the QRZ logbook
      and the eQSL outbox.** Not tried: a real logger on the UDP (none is
      installed here), HamQTH with a login (the user has none), Windows and
      Linux keyrings (code only), the eQSL upload of a contact with a
      non-ASCII field.)
- [x] S5d: NBEMS (ARQ socket and XML-RPC subset) for flmsg, flamp, flarq.
      (2026-12-04, branch `s5d-nbems`. `engine/nbems.{h,cxx}` on the
      network thread: fldigi's ARQ socket (7322) and the 30 XML-RPC
      methods flmsg 4.0.24 and flamp 2.2.14 call (taken from their
      binaries; replies in fldigi 4.2.13's XmlRpc++ form). Settings
      `engine.nbems` (off), `engine.nbemsArqPort`, `engine.nbemsXmlrpcPort`;
      127.0.0.1 only, retried every 10 s while a port is taken. They
      transmit for the client that holds transmit, through TxControl, so
      every rule holds; while transmit is locked their text is dropped and
      the `nbems` event says so (`note`, `noteIsProblem`). A backlog of up
      to 4 MB feeds the 16000-byte queue about 4000 bytes at a time; `^r`
      ends a transmission; ACK (0x06) to ARQ clients at its end. Received
      bytes go raw to the ARQ clients and to `rx.get_data`; `[WRAP:beg]` to
      `[WRAP:end]` goes to flmsg, or to `~/.nbems/WRAP/recv/extract-*.wrap`
      when flmsg is not running. Timing (`main.get_tx_timing`,
      `get_char_timing`, `get_char_rates`) from a spare modem that counts
      the samples of a transmission. UI: the `nbems` note in the notice
      line (red for a problem), the port error at connect. Test
      `engine_nbems`. **The real programs, two engines on two linked fake
      radios** (`ref-scripts/s5d_nbems_rig.py` in the vault): flmsg A's
      radiogram reached flmsg B byte for byte (BPSK125); flamp sent a
      3440-byte file, 54 of 54 blocks, identical (BPSK500); flarq
      connected both ways and sent a 1620-byte file, identical, the two
      engines taking turns to transmit. flmsg logs "type error" on
      `main.get_rsid`/`get_txid`: it wants another type than fldigi's own
      boolean, the same against fldigi. **On the air** (user's go-ahead,
      dummy load; `ref-scripts/s5d_nbems_onair.py`): engine A on the Anan
      (TCI 50001, audio, 14.067 MHz DIGU, −30 dB) sent, engine B on the
      SunSDR2 DX (TCI 40001) received with its transmit locked throughout.
      flmsg's radiogram arrived twice (BPSK125), each time with one wrong
      character (`ed` → 0x88 in a header line; `T` → `S ` in the text);
      flamp's 3440-byte file (BPSK250) arrived with 51 of 54 blocks, and
      after resending the missing ones (25, 34, 54, then 25) identical.
      Engine B's own decoded text has the same errors, so NBEMS passed on
      what the decoder gave; the same runs over the fake radios were
      clean: **about one decode error in 300 to 1600 characters on the
      Anan→Sun path at strong signal, not explained yet** (earlier on-air
      checks were BPSK31, MFSK32, RTTY). **Not done:** flarq on the air
      (it needs the receiving station to answer, and the Sun does not
      transmit on this bench); KISS; PSKmail's timed tune; starting flmsg
      for a received message; `text.clear_rx` does nothing. The
      `engine_nbems` test got a 0.3 s cushion in its fake-radio link (a
      late hand-over put silence into the signal: one bad flmsg file in
      about nine runs) and looks for the abort's end after the long
      transmission's own start; 9 runs clean since. dotnet 119/119,
      ctest 38/38.)
- [x] S5e: PSK Reporter and callsign spotting (engine), notifications (UI).
      (2026-12-04, branch `s5e-reporting`. **Spotting**: `engine/spotter.h`,
      fldigi's rule (DE, CQ or QRZ, then a call, then the same call within
      32 characters), the UI's callsign pattern; each decoder's received
      text gives `rx.message` protocol `spot`, kind `callsign` (call,
      after, confirmed 0/1, start/end in characters of the text, the
      modem's S/N and IMD when it shows them, rfHz). **PSK Reporter**:
      `engine/pskreporter.{h,cxx}` in the server loop, a sending thread of
      its own; IPFIX over UDP as https://pskreporter.info/pskdev gives it:
      receiver callsign, locator, decoding software, antenna, rig and a
      persistent identifier (kept in `pskreporter-id` beside the
      settings); per sender call, 5-byte frequency, sNR, iMD (when it is
      more than the noise floor), mode (ADIF submode), sender locator
      (logged contacts), information source (1 automatic, 2 log, 3
      manual) and flowStartSeconds. Not sent: messageBits, deltaT and
      fractionalFrequency (slot modes only) and the 0x80 test flag.
      Confirmed spots with a known RF frequency, once a call a band in 30
      minutes (again when a locator or the log adds to it); every 5
      minutes from when it is turned on; formats in the first three
      datagrams then every 30 minutes; the sequence counts records; what
      waits is sent at stop. Settings `engine.pskReporter` (off),
      `engine.pskReporterServer` (report.pskreporter.info:4739),
      `engine.locator`, `engine.antenna`, `engine.rig`; command
      `spot.report` (a logged contact); event `pskreporter`; capabilities
      `spots`, `pskreporter`. **UI**: calls spotted in the receive pane
      underlined, a click puts one in the Call box (and looks it up);
      alerts (Alerts window: my call, watched calls, a new CQ not in the
      log, words or patterns; a highlight, a 🔔 notice, the system's
      sound, once in 2 minutes each); the Online window's PSK Reporter
      panel (switch, "Your radio", status); locator and antenna kept the
      same in the window and the engine; a logged contact goes to PSK
      Reporter as source 2. Tests `engine_spot` (spotter, datagrams byte
      for byte), `engine_spots` (e2e, a local collector), UI AlertTests.
      **On the air** (dummy load; `ref-scripts/s5e_onair.py` in the vault):
      engine A on the Anan sent BPSK31 at −30 dB, engine B on the Sun
      (myCall N1RX, PSK Reporter to a collector on 127.0.0.1, never to
      pskreporter.info) decoded it word for word, spotted N0CALL and
      K0TEST (intro then confirmed, rf 14.068 498 MHz, S/N 29–33 dB) and
      sent two datagrams with every receiver field, sNR, mode PSK31,
      source 1, sequence 0 then 1. Then the app on the Sun's audio: the
      calls underlined, K0TEST (watched), "sked" (pattern) and N1RX (my
      call) highlighted with the notice and sound, a click on K0TEST
      filled the Call box; the panel said "Reporting: 0 sent, 2 waiting"
      and the quit flushed one 368-byte datagram. **Not done:** a spot
      from a real station on pskreporter.info's map (needs an antenna);
      spots are not shown for decoders other than the first in the UI;
      PSK Reporter has no "upload now". dotnet 123/123, ctest 40/40.)
- [x] S5f: contests: serial numbers, exchanges, dupe check, Cabrillo,
      Field Day class and section.
      (2026-12-04, branch `s5f-contests`. All UI; the engine is unchanged.
      `ui/src/SimpleDigi.Logbook/Contest.cs`: the contests offered (ARRL
      Field Day, Winter Field Day, ARRL RTTY Roundup, CQ WPX RTTY, CQ WW
      RTTY, NAQP RTTY, and Other with its Cabrillo name typed), each with
      its Cabrillo name, ADIF CONTEST_ID, what is sent and received (report,
      number, free text, class and section) and its dupe rule (once a band,
      or once a band in each of CW, phone and digital); the dupe check
      (the call as sent, so /P is another station; only contacts since the
      contest's start); ARRL and RAC sections (2024 list, with DX) and the
      class patterns for a hint; `Cabrillo.Write` (3.0, CRLF, the header
      categories, one QSO line a contact oldest first, kHz below 30 MHz and
      the band names from 50 MHz, CW/PH/FM/RY/DG; a macro's kept exchange
      "599 007 NY" does not send the report and number twice). Macros: the
      contest tags now run, as fldigi fills them: `<SERNO>` and `<CNTR>`
      the counter, `<LASTNO>` one less, `<XIN>` the exchange received,
      `<XOUT>`/`<X1>` mine, `<CLASS>`/`<FDCLASS>`, `<SECTION>`/`<FDSECT>`
      theirs, `<MYCLASS>`, `<MYSECTION>`; `<XBEG>`…`<XEND>` and
      `<SAVEXCHG>` keep what was sent for the log (STX_STRING). fldigi's own
      `<SAVEXCHG>` never runs (its `<SAVE` check comes first and saves the
      macro file); SimpleDigi runs it as documented. `<LOG>` logs with the
      counter as it was at the tag, so fldigi's `<LOG><INCR>` logs the
      number before the step. UI: "Contest…" in the contact bar (the
      Contest window: contest mode, the contest, my exchange, class and
      section with a hint when they look wrong, next number, start, digits,
      leading zeros, "Start the contest" (dupes count from then, the number
      starts again), the Cabrillo header, "Export Cabrillo…"); in contest
      mode a second contact-bar row (their number, exchange, or class and
      section, a hint for an unknown section, and "you send 599 007"); the
      Call box amber and "DUPE: worked 18:15 on 20m DG in this contest";
      each contact logged gets CONTEST_ID, STX (the number a macro sent,
      else the counter at `<LOG>`, else now), STX_STRING, SRX, SRX_STRING,
      and for Field Day CLASS, ARRL_SECT and MY_ARRL_SECT; the number steps
      on after a log unless a macro's `<INCR>` already did. Log window:
      Export ▾ "Cabrillo (for a contest)…" (the selected contacts, else the
      contest's). Tests: `ContestTests` (tags, kept exchange, dupe rules,
      mode groups, classes and sections, Cabrillo lines for Field Day, WPX,
      Roundup and Other), `MacroTests` updated; dotnet 131/131. **On screen**
      (the `make-dmg.sh` bundle, throwaway settings, the engine on the fake
      TCI radio at 14.070 MHz, nothing keyed): CQ WPX RTTY with a seeded log:
      K1ABC amber "DUPE: worked 18:00 on 20m", W2XYZ (worked before the
      contest's start) new; the Exch macro sent "G4ABC 599 007 K", Log+1
      (`<LOG><INCR>`) logged STX 7 and the next number became 008, the Log
      contact button then logged DL9ZZ with STX 8 and next 009; ARRL Field
      Day: W1FD (worked on 20m PSK) a dupe on RTTY and new once the mode was
      CW, "Check section XX?" for a wrong section, the class and section
      tags filled, K2FD logged with CONTEST_ID ARRL-FIELD-DAY, STX_STRING "2A
      ENY", CLASS 1D, ARRL_SECT EMA. **Not done:** the Cabrillo file written
      from the app (the save panel could not be confirmed with the
      background screen tools; the writer itself is tested), the contest
      list chosen in the window (its drop-down is a popup out of their
      reach: set in ui.json for the check), a Cabrillo file through a
      contest's own log checker, scoring and multipliers (left to the
      sponsor's checker), the networked Field Day logger and WAE QTC (held).)
- [x] S5g: DX cluster panel.
      (2026-12-04. All UI; the engine is unchanged. `ui/src/SimpleDigi.Online`:
      `DxSpots.cs` reads the live "DX de" line and the lines of sh/dx (DX
      Spider, AR-Cluster, CC Cluster; a skimmer's "-#", a locator after the
      time, fldigi's `[nn]` hertz), and finds the mode: a SimpleDigi mode named
      in the comment (PSK31 is BPSK31, OLIVIA 8/500, MT63, THOR 22, DominoEX 4,
      RTTY...), another digital mode (FT8, FT4, JS8...), CW or phone, or, with
      none named, by the frequency (FT8/FT4/JS8 windows, the data parts of the
      HF bands); RTTY is spotted on its mark, so the decoder goes 85 Hz below.
      `ClusterClient.cs`: telnet (options refused, IAC taken out), the call at
      the login prompt, a password at a password prompt, lines handed on,
      connecting again after a lost connection (30 s, 1, 2, then 5 minutes).
      UI: "Cluster…" in the contact bar opens the DX cluster window: address,
      port, a ▾ of five clusters that answered (VE7CC, AE5E, NC7J, W3LPL, RBN),
      login (empty: MYCALL), password in the keychain (`cluster.password`),
      Connect; filter "Modes SimpleDigi works" (default) / "All digital modes"
      / "Everything", "This band only", alerts for watched calls (S5e's list),
      "Last 30 spots on connecting" (sh/dx 30), "Connect when SimpleDigi
      starts"; the list (UTC, kHz, call, mode, new / new band from the log,
      comment, country from cty.dat, spotter; the same call within 1 kHz
      replaces its older spot; an hour's spots kept; new spots wait while the
      pointer is on the list); the cluster's text; a command line and "Spot
      the contact" (writes `dx 14082.9 W2XYZ RTTY`, sent only with Send). A
      click (or the arrow keys) on a spot: its mode, the call in the Call box
      with a lookup, and the tuning: an audio source puts the dial on a round
      100 Hz with the signal at the carrier (kept if the mode fits 300 to 2700
      Hz there, else 1500), on LSB the other way; an IQ source moves the
      decoder inside the window, the window inside the stream (the decoder
      follows at the next `audio` event: the engine moves the window on its
      own thread and refuses an `rfHz` outside the old one), or the radio's
      dial beyond the stream, then the window and decoder; refused while
      transmitting. Tests: `ClusterTests` (parsing, modes, filter, telnet, the
      client against a loopback cluster: login, password, spots, a command,
      connecting again, refused); dotnet 187/187. **On screen** (the
      `make-dmg.sh` bundle, throwaway settings, the engine on the fake TCI
      radio, a fake cluster on 127.0.0.1, nothing keyed): login N0CALL from
      MYCALL, sh/dx 30 filled the list, bells gone, FT8/CW/phone hidden and
      shown by the filter, This band only, new / new band from a seeded log,
      the watched call's alert, Spot the contact; audio source: K1ABC PSK31
      14070.6 → dial 14.069 600, carrier 1000; OH2BBB MFSK32 switched the
      mode; W2XYZ RTTY 14083.0 → dial 14.081 900, carrier 1015; IQ: decoder
      moved inside the window, window to 14.082 915, and EA8AA Olivia 7072.5
      retuned the radio to 7.071 000 and the decoder to 7.072 500 in
      OLIVIA-8/500; a lost connection said so and tried again. **Not done:** a
      real cluster logged into (only their banners were read, no call sent),
      the ▾ list (a popup), a real pointer's hold on the list (the screen
      tools select by accessibility).)
- [x] S5h: text capture, RX audio to WAV, TX to WAV, audio monitor, event
      log viewer. (2026-12-04, branch `s5h-extras`. Engine: `audio.record`
      (the 8 kHz audio decoder 0 hears, after the gain, into a 16-bit WAV;
      the time spent transmitting left out; 24 h at most; a file that is
      there only with `overwrite`), `tx.wav` (text in decoder 0's mode as a
      transmission would send it, level, soft start, IDs and RSID as the
      settings say, into a WAV at the modem's rate or `sampleRate`, faster
      than real time; nothing keyed, no lock or radio needed), the audio
      monitor `engine/monitor.{h,cxx}` (PortAudio output fed from `block()`,
      200 ms jitter buffer, drops rather than waits; settings
      `engine.monitor`, `monitorOutput`, `monitorLevelDb`; test device
      `SIMPLEDIGI_TEST_MONITOR`); events `audio.record`, `audio.monitor`,
      snapshot `record`, `monitor`, capabilities of the same names and
      `tx.wav`. Test `engine_extras`. UI: "Record and listen" in the audio
      source panel and a ● REC button that stops it; Save… and Capture… by
      the received text (capture appends with a time, frequency and mode
      line at each change, kept on across restarts, `ui.json`
      `CapturePath`/`CaptureOn`); "Send the text box to a WAV file…" in
      Macros ▾; an Events window (connection, audio source, radio,
      transmissions with why they ended, RSID, recordings, every notice;
      problems in red; copy, save, the engine's log file). **On screen**
      (the `make-dmg.sh` bundle, throwaway settings, a WAV source): REC and
      its stop, the recording decodes, the Events window, the monitor's
      error in the notice line, capture resumed at start and wrote the text.
      The monitor opened this Mac's default output and played, not listened
      to. **Not done:** the save dialogs and the audio panel's popup clicked
      (the screen tools cannot reach them in the background); the carrier
      defaults against fldigi's sweet spot (listed in section 5's
      proposal) were not looked at.)

Done when: the user can work and log a contact, upload it to the QRZ
logbook and eQSL, and pass a message with flmsg through SimpleDigi, with
TCIdigi closed.

## 6. New protocols

Status: done for JTTY (S6a receive and S6b transmit, 2026-12-04). The engine is ready for them: `message` and
`message-slot` events, the audio clock (UTC of each block), and
`tx.schedule` (designed; answers `not_implemented`). No FT8, FT4 or JS8:
WSJT-X and JS8Call already do those (user, 2026-12-04).

### 6a. JTTY

Asked for by the user (2026-12-04). JTTY is the keyboard mode new in the
WSJT-X 3.3.0 betas (source: `github.com/WSJTX/wsjtx`, `lib/jtty/`; a
local checkout is `~/src/wsjtx`, the user's fork, at beta2; upstream was
at `v3.3.0-beta11`, 2026-11-26, when this was written). It suits
SimpleDigi because, unlike the other WSJT modes, it has no T/R periods:
a transmission starts whenever the operator keys and lasts as long as
there is text, like RTTY.

What it is (from `lib/jtty/jtty_design.md` and
`jtty_source_encoding.txt`):

- 4-GFSK at 31.25 baud, 127 Hz wide; 1.888 s frames, each carrying one
  "source atom" protected by a CRC and a tail-biting convolutional code
  (list decoder), with an end-of-message bit. Diddle frames keep a
  transmission going when the operator stops typing.
- Source coding packs text into atoms: compact callsign atoms, typed
  exchange atoms (STRUCT30: serials, states, grids, Field Day
  class/section, control phrases such as TU, AGN?) and five-character
  TEXT5 atoms; the encoder picks the fewest frames. Exchange profiles:
  unknown, Field Day, RTTY Roundup. Text is upper case; characters
  outside the set become `#`.
- Receive decodes every signal in the passband, frame by frame, with
  signal subtraction and adaptive decoding for overlaps and fading.
- WSJT-X's code is Fortran (about 7,000 lines in `lib/jtty/`, the two
  decoders about 2,900 of them) with C++ glue. Its licence is GPLv3, as
  SimpleDigi's is.

The plan:

- A C++ port as a modem module in `modems/jtty/`, written to the
  modernised pattern (section 4), not Fortran linked in: a Fortran
  compiler in every package build (macOS, Linux, Windows) costs more than
  the port. Each decoded frame is a `message` event (the line grows a
  frame at a time, as in WSJT-X); the "All decodes" view is the signal
  browser, the "QSO frequency" view decoder 0.
- Checked bit for bit against WSJT-X: the golden vectors in
  `jtty_source_encoding.txt`, the encoder against `sjtty`'s waveforms,
  the decoder against `jtty` on WSJT-X's sample WAVs and on corpus files
  made with `sjtty` and `sjtty_qrm` (noise, fading, overlapping signals).
- Transmit: text typed ahead, sent a frame at a time, diddle frames when
  the buffer runs dry, PTT toggled as WSJT-X's F9. The native function
  keys (F1 to F8, typed call and exchange atoms) become macros (S5b).
- **Risk: the protocol is still in beta.** A breaking change to the codec
  went in between beta2 and beta11 (`feat(codec)!`). The port follows a
  named WSJT-X tag, and the module says which; it is re-checked against
  each new tag until WSJT-X releases 3.3.0.

Sessions:

- [x] S6a: JTTY receive (source codec, list decoder, multi-signal decode,
      subtraction), checked against WSJT-X. **Done 2026-12-04** (branch
      `s6a-jtty`), following WSJT-X **v3.3.0-beta11** (`JTTY_WSJTX_TAG`
      in `modems/jtty/jtty_codec.h`). `modems/jtty/`: the source codec
      (`jtty_codec`), CRC-12, the K=10 tail-biting code and the WAVA list
      decoder with its ladder (`jtty_fec`), the receiver (`jtty_rx`: the
      analytic signal, sync search on channel 0 and the fixed channels,
      peak-up, subtraction, sticky sync, the re-sweeps of earlier windows,
      message assembly, expiry), and the modem (`jtty`: receive only, at
      12 kHz, settings `jtty_low_hz`, `jtty_high_hz`, `jtty_ftol_hz`).
      Mode `JTTY` (ADIF MFSK / JTTY, as WSJT-X logs it). Each frame a
      message grows by is an `rx.message` (protocol `jtty`, kind `text`,
      `fields.state` growing, complete, expired or ended) that replaces
      the message's last one (the host's new `_line` field); every signal
      is a row of the signal browser ("All decodes"); the messages within
      `jtty_ftol_hz` of the carrier are the decoder's receive text ("QSO
      frequency"). The host refuses `tx.start`, `tx.tune` and `tx.wav` for
      a mode without transmit (`not_implemented`). Checked: WSJT-X's
      representative vectors, 703 messages packed and 1,160 frames unpacked
      as WSJT-X's Fortran does them, 600 noisy frames through the frame
      decoder with WSJT-X's results (`jtty_vectors`); on the 56 recordings
      of `~/src/sigid-corpus/jtty` (WSJT-X's sample and `sjtty`/`sjtty_qrm`
      files: AWGN to −16 dB, ITU channels, Doppler spread, crowded
      passbands) every one of the 499 frames WSJT-X's `rjtty` decodes is
      decoded to the same line, with the same detail of how it was found
      (`jtty_corpus`, `tools/jtty_decode`); in the engine, two JTTY
      decoders beside three others take WSJT-X's 48 s sample well within
      real time (`engine_jtty`). Not done: a check on the air (no JTTY
      station heard yet), and the UI has nothing JTTY-specific (the
      messages list, the signal browser and the receive pane show it).
- [x] S6b: JTTY transmit (encoder, waveform, type-ahead and diddle), then
      on the air against WSJT-X's beta on the other radio. **Done
      2026-12-04** (branch `s6a-jtty`). `modems/jtty/jtty_tx.{h,cxx}`:
      ports of WSJT-X's `prepareTransmitText`, `nextTransmitTextSegment`,
      `planIncrementalCommit`, `stripJttyFillerText` and the waveform
      (`gen_jttywave` through `gen_ft8wave_samples` and `render_gfsk`'s
      real path: 4-GFSK, BT 2, a ramp of an eighth of a symbol at each
      end of a segment), built with `-ffp-contract=off` so it matches
      WSJT-X's kernel as x86-64 builds compute it, bit for bit. The
      encoder (minimum-frame packing, the exchange profiles) was already
      S6a's. `Over` cuts text into segments as WSJT-X does and puts right
      two things WSJT-X's window gets wrong, within the protocol: it
      follows the receiver's message and ends it at a word boundary
      before 80 columns (a receiver drops the rest), keeping 21 free
      while open; and it puts a diddle frame between two pieces that
      would run together ("HELLO" + "WORLD"). The modem: words commit
      when less than a frame is queued, a partial word after 1.5 s idle,
      diddle when the text runs dry, the end of the text (or
      `tx.stop afterQueue`) ends the message, `tx.stop` mid-frame ramps
      down; 32 diddles in a row end the transmission. Received diddle is
      hidden. Setting `jtty_exchange` (none, Field Day, RTTY Roundup),
      set by the Contest window. JTTY's carrier is its lowest tone, as in
      WSJT-X; the mode's new `signalCentreHz` lets the waterfall draw the
      signal band and take clicks around its middle. Checked: frames,
      tones and the waveform of 35 cases made by WSJT-X's own code
      (`tests/jtty/txref.f90`) identical, the `Over` cases and a loopback
      through the receiver (`jtty_tx`); a keyed over through the fake
      radio, type-ahead in two pieces, its echo equal to what a receiver
      decodes (`engine_jtty`); the full suite passes. **On the air**
      (dummy load, −30 dB, 14.067 MHz): SimpleDigi on the Anan sent two
      lines, WSJT-X 3.3.0-beta11 on the Sun decoded both word for word
      (S/N 17 and 10); WSJT-X on the Anan sent a line from its Tx box,
      SimpleDigi on the Sun decoded it word for word (S/N 16). Not done:
      WSJT-X's native function-key atoms (typed Call8/STRUCT30 actions;
      WSJT-X's own window sends its macros as text at the same number of
      frames, only its N1MM link uses them).

Done when: SimpleDigi and WSJT-X's beta copy each other's JTTY on the
air, both ways, word for word.

## 7. Help

Status: done, H1 to H7 (2026-12-04, branches `h1-help-framework`, `h2-help-getting-started`, `h3-help-main-window`, `h4-help-modes-1`, `h5-help-modes-2`, `h6-help-logging-online`, `h7-help-finish`). Help, tooltips and a beginners' guide
written to the vault note "Goals for the end user" (plain, practical
language: the readers are operators, not signal analysts).

**How it is delivered.** The topics are Markdown files in `docs/help/`, one
per topic, built into the UI as resources. `docs/help/contents.md` is the
table of contents: its headings are the sections, its links the topics, in
order. The library `ui/src/SimpleDigi.Help` (no UI toolkit) loads them,
reads the small Markdown subset they use and searches them; the Help window
(`Views/HelpWindow`) shows them, and each window has a **?** button (and
F1) that opens its own topic. A topic not written yet carries the line
`<!-- stub: Hn -->` naming the session that writes it. The same files can
later be made into one web or PDF manual.

Sessions, each on its own branch, H2 to H6 in any order, H7 last:

| Session | What | Done when |
|---|---|---|
| H1 | Framework: the Help library and window, search, the **?** buttons, the whole outline as stub topics | Every topic opens; a test fails on a broken link, a topic missing from the contents, or a window whose topic does not exist |
| H2 | Getting started: connecting a radio (TCI, sound card, IQ), levels, reading the waterfall, a first contact | A new operator gets from install to a contact from this alone |
| H3 | The main window: tuning, AFC/SQL/REV, receive and transmit, RSID and SigID, recording, capture, macros and the tag reference, Settings, Events | Every control of the main window is described |
| H4 | Modes, part 1: choosing a mode, PSK, RTTY, CW, JTTY | Each has what it is for, when to pick it, and what its options do on the air, with examples |
| H5 | Modes, part 2: MFSK, Olivia, Contestia, MT63, Thor, DominoEX, Throb, Hell, FSQ, IFKP, SCAMP, Navtex, WEFAX | As H4 |
| H6 | Logging and online: the log, call lookup, contests and Cabrillo, the DX cluster, alerts, PSK Reporter and the online logs, NBEMS | Each window has its topic |
| H7 | Tooltips checked against the goals note and the missing ones added, troubleshooting, glossary, a consistency pass | No control lacks a tooltip; no stub is left (the test that counts stubs then demands zero) |

No screenshots for now: they go stale with every UI change.

**H1 (2026-12-04).** `docs/help/`: `contents.md`, 46 topics in 5 sections,
of which `using-help.md` is written and 45 are stubs. `SimpleDigi.Help`:
`Markdown` (headings, paragraphs, one level of list, tables, fenced code,
`>` notes, bold, italic, code, links), `HelpLibrary` (contents, `Search`,
`Problems`), `HelpContext` (the topic of each window). `HelpWindow`: the
contents or the search's hits on the left, the topic on the right, Back and
Forward, links inside the text; it belongs to no window, so it can go
behind the main window, and it closes with it. **?** in all 8 windows; F1 in
all but the main one, where F1 to F12 are the macro keys. UI tests 202 (15
new, `HelpTests`). On screen (test copy, no radio): **?** from the main and
Settings windows, a link, Back, the search, closing the main window with
Help open. Not checked on screen: F1, Ctrl/Cmd+F, Alt+arrows and Escape
(the background screen tools cannot send them), and a link to a heading
inside a topic (no topic has one yet).

**H2 (2026-12-04).** The seven stub topics of "Getting started" are written:
`welcome`, `connect-radio` (TCI), `sound-card`, `iq-input`, `levels`,
`waterfall-basics`, `first-contact`. Each says what to do in order, what
should then be on screen, and has a table of what to try when it is not.
Facts were taken from the code (the audio panel, the engine settings' own
help, the waterfall control, the default macros), not from fldigi's manual.
Left to their own sessions: JTTY's look on the waterfall (H4), the tag
reference and the Settings window (H3). `HelpTests`: H2 is out of the
sessions a stub may name, and `GettingStartedIsWritten` keeps the section
from going back to stubs. UI tests 203. On screen (test copy, no radio):
all seven read through in the Help window. For H3 to H6: the reader shows
one level of list only, so a list inside a list item comes out flat and
restarts the numbering; use a table or one paragraph instead.

**H3 (2026-12-04).** The eleven stub topics of "The main window" are
written: `main-window` (a tour, part by part, with the yellow lines and the
keys), `tuning` (the marks, every way to tune, AFC, SQL, REV, the reports),
`receive` (colours, picking words, Save, Capture), `signals-heard` (Heard,
RSID, SigID, Follow, the signal browser), `transmit` (the lock, the buttons,
the transmit line, the safeguards, identification), `macros`, `macro-tags`
(every tag of `MacroTags.All`, grouped, with those not carried out and
why), `messages-pictures`, `recording` (recording, playing, listening, the
text box to WAV), `settings` (pages, search, hints, import, the settings
most stations change, where they are kept) and `events` (the reasons a
transmission ends, reporting a problem). Facts from the code: the main
window's XAML and view models, the macro expander and runner, the settings
tables. `HelpTests`: H3 out of the sessions a stub may name;
`MainWindowIsWritten`; `TagReferenceNamesEveryTag` fails when a tag in
`MacroTags.All` is not named in `macro-tags.md`. Three stale notes in
`MacroTags` (S5e, S5h) now name what does the job instead. UI tests 205.
Not read on screen in the Help window (the reader's subset was checked:
no nested lists, every table row as wide as its header, links by the
tests). Noticed for H7: the main window cannot send a picture
(`tx.picture` has no UI), and FSQ's reply requests are listed but not
offered to the operator.

**H4 (2026-12-04).** Five stub topics of "Modes" are written:
`choosing-a-mode` (what to pick for what, the trade between speed, getting
through and width, how to read a mode's name, a row for every family),
`mode-psk` (which of the fifty-odd, what B, Q, 8, F, FL, R and C mean on the
air, tuning, a clean signal, S/N and IMD with their normal ranges, the
settings), `mode-rtty` (the standard 45.45/170, REV, letters and figures
with the two return-to-letters settings, receiving, sending, contests),
`mode-cw` (sent as a tone through the sideband transmitter, so the radio
stays on USB; receiving and what helps a poor signal; speed, prosign keys,
spacing, edges; a contact) and `mode-jtty` (what it is beside RTTY and FT8,
frames, the three places decodes go, how typing is sent, contest exchanges,
the beta it follows). `waterfall-basics` gained JTTY's row. Facts from the
code: the modes' registers and settings tables, `psk.cxx` (IMD, snap),
`jtty.h`, `jtty_tx.h`, `PROTOCOL.md`. Two setting texts were wrong and are
put right in `host/settings_table.inc`: `SearchRange` and `ACQsn` said the
program does not snap to signals, which it has done since S4j. `HelpTests`:
H4 out of the sessions a stub may name; `ModesPartOneIsWritten` (the five
are written, and Choosing a mode links to every mode's topic). Not read on
screen in the Help window. Noticed for H7: the signal browser's title says
"(PSK, RTTY)" though JTTY uses it; RTTY's **Show the real mark and space on
the scope** is a setting with no scope in the UI to show it; in CW and JTTY
AFC and REV (and SQL in JTTY) do nothing and stay enabled.

**H5 (2026-12-04).** The other thirteen topics of "Modes" are written, so
the section has no stub left: `mode-mfsk`, `mode-olivia`, `mode-contestia`,
`mode-mt63`, `mode-thor`, `mode-dominoex`, `mode-throb`, `mode-hell`,
`mode-fsq`, `mode-ifkp`, `mode-scamp`, `mode-navtex`, `mode-wefax`. Each
has which mode of the family to pick (speed, width, what for), tuning,
what AFC, SQL and REV do in it, receiving, sending, its settings by the
labels the Settings window shows, and a table of what to try. Facts from
the code (the registers, the modems, `settings_table.inc`, the host and the
UI); speeds in words a minute are worked out from the symbol rates or are
the figures commonly given, and are marked as rough. Points worth knowing:
AFC does nothing in Olivia, Contestia, MT63, Thor, DominoEX, Hell, FSQ,
IFKP and SCAMP; FSQ always sends at 1500 Hz and a click moves only the
receiver; SimpleDigi answers no FSQ query by itself, the answer is an
`fsq reply` row for the operator to send; IFKP prints only above the SQL
slider, SQL on or off; Hell text is in the Picture tab only; nothing saves
a fax or a picture but **Save as PNG…**. Four setting texts promised files
or said there is no log, and are put right in `host/settings_table.inc`:
`add_fsq_msg_dt`, `always_append`, `WEFAX_MaxRows`, `WEFAX_AdifLog`.
`messages-pictures` gained FSQ pictures and lost "saved" for faxes.
`HelpTests`: H5 out of the sessions a stub may name;
`ModesPartTwoIsWritten` (no stub in the section, and each topic names its
Settings page). Not read on screen in the Help window. Noticed for H7 or
a later session, none of it changed here:

- AFC, SQL and REV stay enabled in modes where they do nothing (the engine
  does not tell clients a mode's capabilities).
- IFKP: the squelch level gates printing with SQL off (`ch_sqlch_open` is
  never set); its heard list never ages.
- FSQ: `fsq.file` and `fsq.fileRequest` are only Messages rows, nothing
  keeps or sends a file; there is no heard-list view; a picture is sent
  around the receive carrier, not at 1500 Hz.
- Plain Throb sends `-` as the pair its receiver reads as `=`.
- `WEFAX_Shift` may be set from 10 to 1500 in the table, but the modem
  takes only 100 to 1000 and uses 800 otherwise; REV is offered and does
  nothing; a `wefax log` message reaches no log.
- `THOR_BW` and `DOMINOEX_BW` say "raise it if the signal drifts", and the
  default 2.0 is already the most allowed.
- Thor: pictures land shifted in most of the modes that can send them;
  picture tones follow the receive carrier, not the transmit one.
- DominoEX with FEC on: the idles at the start and end look as if they
  print `_` at the other station (read from the code, not tested).
- Navtex: no list of bulletins already received (`PROTOCOL.md` says a
  receiver keeps one), so repeats are listed again.
- The Picture tab does not come to the front when a picture or Hell text
  starts.
- `UiSettings` lists the recent mode "OLIVIA 8/500"; the mode is
  "OLIVIA-8/500".
- `PROTOCOL.md` says a fax is sent at 120 lines a minute; the modem uses
  the setting (60 for IOC 288).

**H6 (2026-12-04).** The seven topics of "Logging and online" are written,
so only H7's two stubs (`troubleshooting`, `glossary`) are left: `log` (the
contact row, picking from the text, worked before, the Log window, where
the file is, merging and exporting), `lookup` (the country and distance
line, QRZ and HamQTH, what a lookup fills), `contest` (before the contest,
the seven contests, the serial number, dupes, macros, JTTY, the Cabrillo
file and what to check in it), `cluster` (connecting, the list, the Show
choices, tuning to a spot, spotting, commands), `alerts` (the four kinds,
watching for stations and words, the two-minute rule), `online` (the QRZ
logbook, eQSL, UDP to another logger, sending again after a failure, PSK
Reporter) and `nbems` (turning it on, sending with transmit unlocked,
receiving, where messages are saved). `nbems` is now titled "NBEMS: flmsg,
flamp and flarq": flamp works too. Facts from the code, gathered by three
read-only Explore agents and spot-checked. From memory, not from the code:
the flmsg side (AutoSend, its checksum error), the cluster commands
`sh/dx 30`, `help` and `bye`, the usual NBEMS modes by path, and what a
free QRZ account returns. `HelpTests`: H6 out of the sessions a stub may
name; `LoggingAndOnlineIsWritten` (no stub in the section; each window's
topic names the button that opens it). UI tests 208. Table shapes checked
by script; not read on screen in the Help window.

Noticed in the code while writing H6, none of it changed:

- **Clear** leaves **Their power**: `ClearContact` resets every contact
  field but `ContactPower`, so it carries into the next contact.
- **Look up** is enabled with "Look up with" at Nothing (it then says to
  choose one).
- The Log window has no search, no sorting and no editing of a contact.
- New-band and new-mode calls have no colour of their own, only the text.
- An unreadable log file sends contacts to `simpledigi-unsaved.adi` in the
  temporary folder for the session, with one notice; nothing offers to
  merge it back.
- A lookup's failure shows only on the lookup line, not in Events.
- The Online window opens only from the Log window, and PSK Reporter and
  the UDP link sit behind a tooltip that names neither.
- Contest dupes ignore `CONTEST_ID`: any contact since the start counts.
  Winter Field Day gets no JTTY exchange. No cut numbers. Cabrillo's
  `ADDRESS-COUNTRY` has no field; `CLAIMED-SCORE` is always empty.
- fldigi's import can bring `CONTESTDIGITS` up to 9; the window allows 6.
- PSK Reporter's "locator is not set" text says 4 or 6 characters; 8 is
  taken too.
- The Engine page's note says changes there are for the next start, but
  the NBEMS and PSK Reporter settings apply at once.
- NBEMS has no status anywhere in the UI (the engine's `nbems` event
  carries listening, the ports and the clients); a message program's text
  is dropped, not held, while transmit is locked.
- `settings.md` names "flmsg and flarq" on the Engine page: flamp too (H7).

**H7 (2026-12-04).** The help is finished: no stub is left.

- **Tooltips.** Every button, tick box, list to choose from, text box,
  slider, menu entry and tab in the nine windows has one (about 75 added).
  Fourteen were reworded to the goals note: what the control does for the
  operator and what is normal, not what it is inside the program (AFC,
  REV, SQL and its slider and meter, the receive meter and Gain with their
  normal range, transmit Level, the lock, SigID, Settings, Zoom, the
  station call and QTH). Left without one on purpose: the lists, the
  waterfall and the picture (a tip would cover what they show), and a
  setting's switch or list, whose help is written beside it.
- **`troubleshooting`**: what to look at first, then in the order things
  depend on each other (nothing on the waterfall, nothing prints, rubbish,
  cannot transmit, nobody answers, the frequency, the log and online
  services, the program itself, asking for help), each leading to the
  table at the end of the topic concerned.
- **`glossary`**: about 75 words in five groups (on the air, signals and
  modes, the radio and the computer, in SimpleDigi, logging and online).
- **Consistency.** The signal browser's title names JTTY; `settings.md`
  names flamp; the recent mode "OLIVIA 8/500" is "OLIVIA-8/500" (the chip
  did nothing); `THOR_BW` and `DOMINOEX_BW` no longer say to raise a
  setting that is at its most.
- **Tests.** `NoStubIsLeft` replaces the test that listed the sessions a
  stub may name; `WhenSomethingIsWrongIsWritten`; `EveryControlHasATooltip`
  reads every window's XAML and fails on a control without one.

Still open from the lists above (H3 to H6), all of them changes to the
program and not to the help: controls that stay enabled where they do
nothing (AFC, SQL, REV by mode; **Look up** with no service chosen), no
way to send a picture, **Clear** leaving **Their power**, the Log window's
missing search and editing, NBEMS with no status in the window, and the
modem items under H5.

---

## Risks

- **Windows.** Untested. Found out in milestone 0, not at the end.
- **The heavy modems.** Group C may take longer than all of A and B.
- **Parity is the long tail.** The modems are about 56,000 lines; the
  features in section 5 are most of the rest of the program. Smaller since
  the 2026-12-04 decisions: no LoTW, flrig, Hamlib, KISS or Packet.
- **JTTY is in beta.** Its codec changed between betas; section 6a
  follows a named WSJT-X tag.
- **Two programs for a while.** Fixes to the Qt TCIdigi and work on the
  engine will compete for time.

## Open questions

1. (Answered: SimpleDigi.)
2. Engine repository on GitHub, SourceForge, or both as now?
3. (Answered 2026-12-04 in the vault note `Projects/SimpleDigi/Section 5
   review 2026-12-03.md`; written into sections 5 and 6.)
4. Windows: is it a release target from the start, or after macOS and
   Linux work?

---

## Reminder: SimpleHPSDR needs a release (noted 2026-12-02)

Done: SimpleHPSDR 0.18.2 was released on 2026-12-02 with these steps
(found 2026-12-03). Kept as the record.

For the user to do. It is not SimpleDigi work, but step 2 of "Next" in the
resume section waits on it: the fix for the dropouts and phase jumps in
SimpleHPSDR's TCI and voice transmit audio is written and measured on the
air, and it runs here only from a local test build (the app still says
0.18.1). It is not merged and not released.

1. Merge `kingsqueak/station-engine` pull request 1 into `simplehpsdr`.
2. Tag the merged engine commit `v2.0.68-simplehpsdr.60` (the build
   scripts refuse an engine commit without a release tag).
3. Move the app's submodule pointer to the merged commit (pull request 12
   of `kingsqueak/SimpleHPSDR` pins the branch commit `93469c0`), then
   merge pull request 12.
4. Version 0.18.2 with a What's New entry, the Packages run, the tag, the
   GitHub release, and the DMG installed here.

Detail: SimpleHPSDR's notes (the 2026-12-02 entry and "TCI transmit
dropouts 2026-12-02").
