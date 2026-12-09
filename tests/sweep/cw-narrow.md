# IQ#11: a CW filter that finds the station and follows its speed

Code review 2026-12-07, stage 9 item 4, the first piece (vault:
`Projects/SimpleDigi/Code review 2026-12-07.md`, "Stage 9"). Measured
2026-12-09 on prometheus (Linux x86_64, GCC, Release) with `tests/sweep.py`,
CW only, seed 1; 16 trials for the plain sweeps, 8 for the others. S/N is
in 2500 Hz, the signal's average power; lower is better. "Today" is
fldigi's receiver as it was (150 Hz filter), which the new build gives with
the setting `CWnarrow` off: the same figures to 0.1 dB.

## What changed

The CW decoder's receive front end is new (`modems/cw/cw_rx.h`, `cw_rx.cxx`;
the state machine is in `cw.cxx`, from `rx_FFTprocess` to `snap_to_signal`):

- The audio is mixed so the carrier is at 0 Hz and taken to 800 complex
  samples a second (±125 Hz around the carrier, more if the width setting
  is wider). The width setting (`CWbandwidth`, 150 Hz) is what the decoder
  reads while it **hunts**, as before.
- A 64-point spectrum every 20 ms across ±109 Hz, kept for 2 s, finds
  **keyed** tones: loud frames 15 dB over the window's quiet ones, and its
  own quiet frames 6 dB under its loud ones (a steady carrier has none).
  Two searches running (0.5 s apart) must agree, after at least 1.5 s of
  spectra. The decoder moves onto the one nearest where the operator tuned
  (within 100 Hz) and **locks**.
- Locked, it decodes from a **narrow filter**: the complex signal averaged
  over three quarters of a dot at the station's speed (50 ms at 18 WPM;
  about 20 Hz wide). Until the speed tracking has six dot-dash pairs from
  the station, the length is that of 30 WPM, so a fast station is not
  smeared out of reach; after that it follows the speed, changing only in a
  word space. The detector's smoothing is a third of a dot at the same speed.
- Locked, the speed tracking reads a dash less a dot (two dots, whatever the
  filter adds to both) instead of their mean.
- Locked, the same search every 0.5 s within ±8 Hz keeps the decoder on the
  station (30 % of the way each time, at most 2 Hz). When it has not found
  the station for 4 s, the decoder hunts again **from where the operator
  tuned**.
- A retune (`set_freq` by more than half a hertz) and a click (`snap`) hunt
  again. With AFC off it never moves, and locks only on a station within
  4 Hz of where it is tuned.
- The metric's absolute noise test (`noise_floor > 1e-4`, fldigi's) is now
  `> 1e-12`: the narrow filter's noise, or a quiet sound card, fell under it.
- The setting **Narrow filter that finds and follows the station**
  (`CWnarrow`, on) replaces **Narrow filter matched to your speed**
  (`CWmfilt`, off), which set the filter to 2 Hz per WPM of the operator's
  own transmit speed.

## Before: where the gain was

Baseline at four sending speeds (the receiver starts at 18 WPM and tracks):
the 150 Hz filter against fldigi's matched filter (2 Hz per WPM of 18: 36 Hz).

| Sent at | 150 Hz, 50 % / 90 % | 36 Hz, 50 % / 90 % |
|---|---|---|
| 12 WPM | -4.8 / -3.1 | -9.6 / -7.2 |
| 18 WPM | -5.3 / -3.5 | -10.3 / -7.8 |
| 25 WPM | -5.5 / -3.7 | -10.4 / -7.7 |
| 35 WPM | -5.5 / -3.1 | -9.8 / -5.6 |

Narrower was better at every speed, down to the narrowest tried (fldigi's
filter told the right speed, 50 % copy):

| Width | 12 WPM | 18 WPM | 35 WPM |
|---|---|---|---|
| 20 Hz | -11.1 | -11.1 | -10.4 |
| 30 Hz | -10.8 | -10.7 | -10.2 |
| 45 Hz | -10.0 | -9.7 | -9.5 |
| 70 Hz | -8.4 | -8.0 | -7.5 |
| 100 Hz | -7.1 | -6.6 | -5.9 |

But only on the station: tuned off it, 18 WPM, 50 % copy:

| Off by | 30 Hz filter | 45 Hz | 150 Hz |
|---|---|---|---|
| 10 Hz | -9.0 | -8.8 | -5.3 |
| 20 Hz | -3.7 | -5.6 | -5.3 |
| 40 Hz | nothing (18 % clean) | nothing (36 % clean) | -5.2 |

Hence finding the station and staying on it.

## The length of the narrow filter

Fixed length (in dots at 30 WPM) against following the speed, 50 % copy, the
smoothing a third of a dot:

| Length | 12 WPM | 18 WPM | 25 WPM | 35 WPM |
|---|---|---|---|---|
| fixed, 1 dot at 30 WPM | -10.3 | -10.8 | | -9.8 |
| 0.75 dot, following | -11.6 | -11.4 | -10.5 | -9.2 |
| 1 dot, following | -12.5 | -12.0 | -11.0 | -9.7 |

A whole dot measured best in white noise but was dropped:

- **It runs away.** An average as long as a dot bridges the one-dot spaces
  inside a character. On an off-air contest recording (SimpleHPSDR's
  `tools/cwbench/rec/r1.wav`, K1XM calling CQ at 30 WPM, tuned 30 Hz off) a
  few wrong pairs (a fade, another station) read the station slower, the
  filter grew, read it slower still: 11 WPM after 40 s and nothing but M's
  from there. At three quarters of a dot it held 29 WPM for the whole two
  minutes, tuned on the station or 30 or 60 Hz off.
- First tries also corrected the element timings for the filter's stretch
  (learned from the dots and dashes). In fading that estimate was wrong and
  copy of strong signals fell (noise-free, moderate fading: 88 % against
  today's 95 %; poor: 67 % against 82 %). Without it, as now, fading copy is
  today's, for 0.3 dB in white noise.

## After

`fin-*` runs, the build committed. 50 % / 90 % copy; clean is the share of
the text with no noise; first character at 90 %.

| Channel | Today | New | Clean today / new | First char today / new |
|---|---|---|---|---|
| 12 WPM | -4.8 / -3.1 | **-11.5** / -9.5 | 100 / 100 % | 3.1 / 6.4 s |
| 18 WPM (16 trials, `cw-narrow.json`) | -5.5 / -3.6 | **-11.5** / -8.9 | 100 / 100 % | 2.2 / 4.3 s |
| 25 WPM | -5.5 / -3.7 | **-10.7** / -8.0 | 100 / 99 % | 1.6 / 3.1 s |
| 35 WPM | -5.5 / -3.1 | **-9.4** / -5.3 | 96 / 95 % | 3.9 / 5.3 s |
| 40 Hz off | -5.4 / -3.7 | **-11.5** / -9.1 | 100 / 100 % | |
| 95 Hz off | nothing (22 % clean) | **-11.9** / -9.2 | 22 / 99 % | |
| drifting 30 Hz a minute | -5.5 / -3.7 | **-11.4** / -9.1 | 100 / 100 % | |
| another CW station, same power, 80 Hz away | +0.9 / never | **-11.4** / -9.1 | 77 / 100 % | |
| another, 6 dB stronger, 150 Hz away | -5.4 / -3.5 | **-11.4** / -9.0 | 100 / 100 % | |
| a steady carrier 6 dB over, 60 Hz away | nothing (0 % clean) | **-11.1** / -8.8 | 0 / 97 % | |
| moderate fading | -3.3 / +5.7 | **-9.7** / +0.1 | 95 / 94 % | |
| poor fading | -3.1 / never | **-9.3** / never | 82 / 81 % | |
| flutter fading | never | never | 48 / 45 % | |
| sound card at -60 dBFS, 16 bits | -5.4 / -2.4 | **-11.3** / -7.1 | 94 / 94 % | |
| IQ at 48 kHz | -5.4 / -3.6 | **-11.4** / -8.7 | 100 / 98 % | |

False characters a minute from noise alone: unchanged (0.0 to 0.6).

`--compare tests/sweep/awgn.json` (18 WPM): CW -5.3 to -11.5 at 50 %, -3.5 to
-8.9 at 90 %, both past the spread, as meant.

- **The cost is the first characters.** The decoder hunts with the wide
  filter until two searches agree on the station (1.5 to 2 s of it sending),
  so at the 90 % S/N the first three correct characters come about 2 s
  later. On a signal strong enough for the wide filter the text starts at
  once, as before.
- **Flutter** (auroral, 10 Hz Doppler spread) is wider than the narrow
  filter; neither receiver reads it.
- **Drift faster than about 100 Hz a minute** takes the station out of the
  decoder's reach of where it was tuned (120 Hz a minute: 81 % copy at 0 dB);
  30 and 60 Hz a minute copy at 98 to 100 %.

## Checked otherwise

- Following: first tried from the narrow signal's phase turn (sample to
  sample, summed over a quarter second). A steady carrier 60 to 100 Hz away,
  heard through the average's sidelobes, pulled the decoder 15 to 22 Hz off
  the station; with it 6 dB over and 60 Hz away the station copied 13 %.
  Taking only key-down time, less the key-up average, did not cure it. The
  keyed-tone search does: 92 to 97 % copy in five cases (carrier 60 to
  200 Hz away, 0 to 6 dB over), on the station within 0.1 Hz.
- Hunting from where the decoder last was, not where it was tuned: in one
  trial of seven a station 6 dB stronger 150 Hz away was nearer from there,
  and the decoder fought its reach limit for the whole recording.
- Noise alone, ten minutes: no lock at any threshold from 14 to 17 dB.
- Off-air recordings (SimpleHPSDR `tools/cwbench/rec/r1` to `r3`, contest
  and a contact, strong signals): on a par with today's, tuned on or 30 Hz
  off; the same rough patches (fades, another station) in the same places.
  In a contact the first letters of each over can go while the decoder
  hunts for the other station.
- `tests/cw_narrow_check.py` (ctest `cw_narrow`): tuned 40 Hz off, found and
  copied where the 150 Hz filter copies nothing; 12 and 30 WPM; a steady
  carrier passed over; noise alone does not move it.
- All ctest on prometheus (54 passed, 4 skipped: no corpus, no WSJT-X);
  the CW, settings and import tests on the Mac.

## Not done

- On the air: Chris's to run.
- The signal browser's CW scanner (`view_cw`) is unchanged: a later session.
- The start-up at a fast station (the tracking starts from the transmit
  speed, so the first words of a 35 WPM station can go) is as it was.

Scripts and raw results stayed on prometheus (`~/sd-cw`, removed after).
