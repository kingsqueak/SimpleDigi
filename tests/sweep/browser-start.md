# The PSK signal browser: a new station's line starts at its first words

Measured 2026-12-09 on the Mac Studio (macOS, Apple clang, Release), against
the build before the change (commit c233b7f). S/N is in 2500 Hz.

## What was wrong

A channel of the browser (`modems/psk/viewpsk.cxx`) finds a station from
the spectrum the search keeps, which on a weak station takes about two
seconds, and then needs a DCD window (`sqldecay()` symbols) of live audio
before its DCD opens and text shows. A new station's line therefore began
7 (BPSK31) to 35 (BPSK500) characters into what it sent: the call at the
start of a CQ was lost.

## What changed

- The browser keeps the last 4 s of audio (`VPSK_REPLAY_S`). When a channel
  takes a station it reads that audio again before going on live, so the
  DCD can open on audio from before the station was found.
- Before that, short trial passes over the last 1.5 s place the station:
  its phase steps give its offset (ambiguous every baud/2 in BPSK, baud/4 in
  QPSK), and the frequencies one ambiguity either side are tried too, since
  the search can put a weak station on one of its preamble's two tones,
  half a baud out. BPSK keeps the place where the steps are clearly
  steadier; QPSK the place where its code checks clearly more often.
- Text read while the DCD is shut is held. When the DCD opens, the held
  phase steps are split where their mean changes most (a two-mean change
  point); if that split is clear (`VPSK_SPLIT`), the line starts there,
  after the decoder's own delay (`declat`), so the preamble read through
  noise is mostly left out. If it is not clear by one DCD window after the
  opening, the line starts where the DCD opened, as before.
- When the DCD shuts again before the start is clear, the text from its
  opening is shown only after the decoder's delay (`declat`), as the old
  browser did: it ran QPSK's and PSK-R's decoder only while the DCD was
  open, so a short opening on another mode's signal printed little. The new
  one decodes all the time (to read back), and without this rule printed
  twice the nonsense from other modes in QPSK31.
- A channel that takes the same signal again reads only the audio it has
  not read yet. A QPSK31 channel watches a signal for 10 s before it lets
  go, and takes it again a second later; reading those 4 s again cost CPU
  and gave another mode's signal one more chance to open the DCD.
- The NCO is a turning phasor, not a sin and cos for every sample.

## Start of the line and copy

`latestart.py` (scratchpad): 8 trials of `tests/sweep.py`'s text in each
mode, `modem_decode rx` with the browser; "late" is the characters of the
text missed before the line's first run of three right ones.

| Mode | S/N | Late, median before | Late, median after | Copy before | Copy after |
|---|---|---|---|---|---|
| BPSK31 | −12 | 7 | 0 | 0.92 | 0.98 |
| BPSK63 | −10 | 14 | 0 | 0.82 | 0.96 |
| BPSK125 | −7 | 21.5 | 0 | 0.74 | 0.93 |
| BPSK250 | −5 | 36.5 | 0 | 0.62 | 0.88 |
| BPSK500 | −2 | 35.5 | 0 | 0.54 | 0.90 |
| BPSK63F | −13 | | | 0.84 | 0.90 |
| PSK125R | −10 | | 0 | 0.84 | 0.87 |
| PSK250R | −8 | | | 0.49 | 0.57 |
| PSK500R | −5 | | | 0.50 | 0.49 |
| QPSK31 | −10 | | 0 | 0.97 | 1.00 |
| QPSK63 | −8 | | 0 | 0.91 | 0.98 |
| QPSK125 | −5 | | 0 | 0.84 | 0.97 |
| QPSK250 | −2 | | | 0.90 | 0.98 |
| QPSK500 | +1 | | | 0.96 | 0.99 |

A line can still begin with a word or two of nonsense, mostly `e` and
spaces: the preamble read through the noise, as the main decoder prints it
too (1 to 11 characters on average, more at the higher bauds).

## Other modes read as PSK

`junk.py` (scratchpad): the six other modes and the carrier of
`tests/psk_scan_check.py`, 100 s, 6 noise seeds; characters the browser
listed, all seeds together.

| Mode | 5 dB under: before | after | 10 dB over: before | after |
|---|---|---|---|---|
| BPSK31 | 8 | 16 | 716 | 1195 |
| BPSK63 | 75 | 68 | 384 | 159 |
| QPSK31 | 14 | 0 | 508 | 580 |
| PSK125R | 730 | 590 | 0 | 0 |
| QPSK63 | 0 | 0 | 36 | 41 |
| BPSK125 | 4257 | 3844 | 2431 | 2549 |
| QPSK125 | 1490 | 1129 | 324 | 340 |

Strong other modes give more nonsense in BPSK31 (a few more short rows in
100 s). Tried for it and not kept: showing replayed text only when the start
is clear (fewer, but some real lines started 3 to 11 characters late
again); watching live for less time after a replay (no change); no trial
passes (stations placed half a baud out lost their lines). In `psk_scan`
(seed 1) BPSK31 at +10 dB lists 142 characters on the Mac and 116 on Linux
against its limit of 500; QPSK31 29 on the Mac and 162 on Linux (the other
modes' signals come out slightly different there; the old browser read 70
of that Linux mix), so its limit went from 150 to 250. Noise alone still
lists nothing.

Weaker stations, 8 trials, mean characters late (median), copy: BPSK31 at
−14 dB 12.4 (0.5), 0.64; BPSK63 at −12 dB 2.1 (1.0), 0.75; QPSK31 at −13 dB
24.0 (3.0), 0.42; PSK125R at −12 dB 75.8 (95.5), 0.16. There the DCD opens
late or not at all, and lines still start late.

## CPU

`modem_decode rx` over 100 s of the six other modes at +10 dB (the whole
decoder, browser included): BPSK31 0.38 s before, 0.45 s after; QPSK31 0.40
and 0.44; BPSK125 0.40 and 0.46. `psk_scan` takes 16.9 s on the Mac (15.7 s
before).
