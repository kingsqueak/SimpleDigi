# IQ#7 and IQ#17: a noise blanker, and deeper stopbands

Code review 2026-12-07, stage 9 item 3 (vault: `Projects/SimpleDigi/Code
review 2026-12-07.md`, "Stage 9"). Measured 2026-12-09 on prometheus (Linux
x86_64, GCC, Release), 16 trials, seed 1, IQ at 48 kHz unless said.

## What changed

- **Deeper stopbands (IQ#17).** The decimator's and the channels' low-pass
  filters (`engine/iq.cxx` `lowpass`) are Kaiser-windowed (beta 10) instead
  of Blackman, with the same number of taps. The decimator is now -6 dB at
  8.25 kHz (was 8 kHz), half way between the window's edge plus margin
  (5 kHz) and the first frequency that folds into the window (11.5 kHz).
  Measured on the samples (`engine/tests/iq_test.cxx`): everything from
  11.5 kHz out is at least 99.8 dB down at 48 kHz, 103 dB at 96 and 192 kHz
  (Blackman: 75 dB at worst, about 12 kHz out); a channel keeps out a tone
  100 Hz past its edges by 99.7 dB (Blackman: 79 dB at 100 Hz, 90 dB at
  200 Hz). Flat to 0.0001 dB at the window's edge. Same CPU (same taps).
  Further out the Blackman filters were deeper than the Kaiser ones (from
  about 300 Hz past a channel's edge: -114 against -109 dB at 300 Hz, -137
  against -127 at 1500 Hz), but both are past 100 dB there; what mattered
  was the old filters' weak strip just past each edge.
- **A noise blanker (IQ#7)** on the radio's stream at its own rate, ahead of
  the decimator (`engine/iq.h` `IqBlanker`, on the TCI thread in
  `engine/tci.cxx` `on_iq`). A click is a run of samples whose power stands
  15 dB (the setting) or more over the stream's 20 ms average, no longer
  than 300 µs; it is blanked whole, with 50 µs either side, faded over
  10 µs. A longer run (a station keying up) is never blanked, and the
  average, taken over the samples not blanked, follows it. The output is
  delayed by the look-ahead (22 samples, 0.46 ms, at 48 kHz). Nothing is
  blanked in the first 5 ms, while the average is a plain mean of what has
  come. Settings `engine.iqBlanker` (off) and `engine.iqBlankerDb` (15,
  6 to 40), working at once; **NB** beside **I/Q swap** in the main window.
  `modem_decode -iqnb DB`, `sweep.py --iq-nb DB`.

The clicks seen with SimpleHPSDR in November were the radio's firmware
timing, not band noise; the blanker is for real band noise (ignition,
fences, switching supplies) and stays off unless the user turns it on.

## How it was measured

`tests/sweep.py --iq 48000` with three new options: `--impulse-us` (the
length of each click: 21 µs is one sample at 48 kHz), `--iq-tone HZ:DB[:MS]`
(a carrier in the stream, DB relative to the signal, keyed every MS ms with
hard edges) and `--iq-nb DB`. A click's DB, like the tone's, is relative to
the signal's power. At -15 dB S/N the noise across a 48 kHz stream stands
28 dB over the signal, so a click at +60 dB stands about 32 dB over the
noise in its sample.

Scripts and raw results stayed on prometheus (`~/sd-iq7`, removed after).

## The filters

No interference (six modes, as `iq5` in stage 9 item 1): old and new within
0.1 dB in every figure.

| Mode | old 50 % | new 50 % | old 90 % | new 90 % |
|---|---:|---:|---:|---:|
| BPSK31 | -14.9 | -14.9 | -12.5 | -12.5 |
| QPSK31 | -15.1 | -15.2 | -12.2 | -12.2 |
| 8PSK250 | 0.3 | 0.3 | 5.5 | 5.5 |
| THOR22 | -11.6 | -11.7 | -10.3 | -10.2 |
| DOMX16 | -10.6 | -10.5 | -9.2 | -9.1 |
| PSK250RC2 | -5.3 | -5.3 | -4.1 | -4.1 |

A carrier 80 dB over the signal, landing on it from far out (the mirror at
-3500 Hz, or a fold from 15.5 kHz): no change in either build (both filters
are more than 100 dB down there).

**The old filters' weak strips, a carrier 90 dB over the signal landing on
it** (S/N for 50 % copy; "none": no copy at +30 dB):

| Case | Mode | no carrier | old | new |
|---|---|---:|---:|---:|
| Decimator: carrier 12 kHz from the stream's centre, folding to -4000 Hz where the signal is (dial -4400, signal at 400 Hz) | BPSK31 | -14.9 | none | -13.9 |
| | QPSK31 | -14.9 | none | -14.3 |
| | THOR22 | -0.7 | none | 0.5 |
| | OLIVIA-8/500 | -12.9 | -12.6 | -12.8 |
| Channel: carrier 150 Hz past the channel's edge, its mirror on a signal at 150 Hz | BPSK31 | -14.9 | none | -14.9 |
| | QPSK31 | -15.2 | none | -15.2 |
| | CW | -5.4 | none | -5.3 |

(THOR22 at 400 Hz sits on the channel's lower edge and copies poorly there
anyway.) So: a station 90 dB up 12 kHz from the window's centre, or just
outside a decoder's channel, no longer wipes out a weak signal it folds
onto; the fold still costs 0.6 to 1.2 dB at 90 dB, the leak being about
10 dB under the signal. On the waterfall the same fold was a ghost 75 dB
under the station; now 100.

## The noise blanker

S/N for 50 % / 90 % copy; "-": never reached; clean: copy with clicks but no
noise; false: characters a minute from noise alone (with the clicks).

**Plain noise, no clicks** (does the blanker cost anything?):

| Mode | off 50 % | on 50 % | off 90 % | on 90 % | false off / on |
|---|---:|---:|---:|---:|---:|
| BPSK31 | -14.9 | -14.9 | -12.5 | -12.5 | 0 / 0 |
| QPSK31 | -15.2 | -15.1 | -12.2 | -12.3 | 0 / 0 |
| THOR22 | -11.7 | -11.7 | -10.2 | -10.2 | 0 / 0 |
| DOMX16 | -10.5 | -10.7 | -9.1 | -9.2 | 0 / 0 |
| OLIVIA-8/500 | -13.3 | -13.1 | -12.3 | -12.1 | 0 / 0 |
| MFSK16 | -15.3 | -15.3 | -14.1 | -14.1 | 0 / 0 |
| RTTY | -10.4 | -10.4 | -7.6 | -7.6 | 1.5 / 2.5 |
| CW | -5.3 | -5.2 | -3.5 | -3.5 | 0.3 / 0.2 |

The 0.2 dB on OLIVIA-8/500 and DOMX16 comes from the blanker's delay, not
from blanking: with the blanker in the path at 99 dB, where it can blank
nothing and only delays the stream by 0.46 ms, the figures are the same as
at 15 dB (OLIVIA-8/500 -13.1 / -12.1, DOMX16 -10.7 / -9.2, RTTY -10.4 /
-7.6). The delay moves where the signal falls against the decoders' own
timing; it is within what a different start time gives either way.

**50 clicks a second, one sample (21 µs), +60 dB:**

| Mode | off 50 % | on 50 % | off 90 % | on 90 % | clean off / on |
|---|---:|---:|---:|---:|---:|
| BPSK31 | - | -14.8 | - | -12.4 | 3 % / 98 % |
| QPSK31 | - | -15.1 | - | -12.2 | 3 % / 100 % |
| THOR22 | - | -11.6 | - | -10.2 | 4 % / 100 % |
| DOMX16 | - | -10.6 | - | -9.3 | 1 % / 99 % |
| OLIVIA-8/500 | -12.6 | -13.1 | -11.9 | -12.1 | 100 % / 100 % |
| MFSK16 | -5.1 | -15.2 | - | -14.1 | 68 % / 100 % |
| RTTY | - | -10.4 | - | -7.5 | 12 % / 100 % |
| CW | - | -5.2 | - | -3.5 | 1 % / 83 % |

Without the blanker every mode but Olivia is wiped out (CW prints 135
false characters a minute); with it each is back to its plain-noise figure
within 0.1 dB. Olivia rides out the clicks on its own, as Kimi's survey
expected. CW's clean copy with the blanker (83 %, against 100 % on plain
noise) is a noise-free case only; it copies as on plain noise once there
is noise. The likely cause (not traced): with no noise at all its 20 ms
average falls toward zero between elements, and a click next to a key-down
becomes part of a run longer than 300 µs, which is then left alone.

**Other clicks** (BPSK31, THOR22, OLIVIA-8/500, RTTY; 50 % copy, off → on):

| Clicks | BPSK31 | THOR22 | OLIVIA-8/500 | RTTY |
|---|---:|---:|---:|---:|
| 50/s, one sample, +50 dB | -13.9 → -14.8 | -8.1 → -11.6 | -12.8 → -13.1 | -7.2 → -10.4 |
| 200/s, 100 µs, +50 dB (power-line-like bursts) | none → -14.8 | none → -11.5 | -8.5 → -12.8 | none → -10.3 |
| 50/s at 192 kHz, one sample (5 µs), +60 dB | -14.3 → -15.0 | -10.5 → -11.6 | -12.9 → -13.1 | -8.7 → -10.4 |

At 192 kHz the noise across the stream is 6 dB higher, so a click of the
same power hurts less without the blanker; with it, again as plain noise.

**The threshold**: 10, 15 and 20 dB gave the same figures within 0.1 dB
with 50 clicks a second at +60 dB (BPSK31, THOR22, OLIVIA-8/500, RTTY).
15 dB stays the default.

**A strong station keyed on and off** (a carrier 3 kHz below the signal,
keyed every 20 ms with hard edges, +30 dB):

| Mode | off 50 % | on 50 % | off 90 % | on 90 % | clean off / on |
|---|---:|---:|---:|---:|---:|
| BPSK31 | -14.9 | -14.9 | -12.3 | -12.3 | 100 % / 100 % |
| QPSK31 | -15.1 | -15.1 | -12.2 | -12.2 | 100 % / 100 % |
| THOR22 | -11.5 | -11.5 | -10.1 | -10.2 | 100 % / 100 % |
| DOMX16 | -10.4 | -10.3 | -8.6 | -8.6 | 92 % / 100 % |
| OLIVIA-8/500 | -13.2 | -13.0 | -12.2 | -12.1 | 100 % / 100 % |
| MFSK16 | -15.3 | -15.2 | -14.1 | -14.1 | 100 % / 100 % |
| RTTY | -10.3 | -10.3 | -7.4 | -7.3 | 100 % / 100 % |
| CW | -4.8 | -4.8 | -3.0 | -3.0 | 100 % / 100 % |

At +30 dB the blanker leaves the keyed station alone: its edges are runs
far longer than 300 µs, and the figures with it on and off agree within
0.2 dB. At +60 dB the same station's hard edges splatter across the
channel and every mode but Olivia is lost, with the blanker on or off
(Olivia -12.6 off, -12.3 on): that is key clicks from the station itself,
which a blanker cannot take out without blanking the station.

## What it does not do

- Clicks over the strongest stations' level only: a click must stand 15 dB
  over the whole stream's average, strong stations included.
- Every click blanks the whole stream for about 150 µs (7 samples at
  48 kHz, 25 at 192 kHz in `iq_test`): 50 clicks a second take 0.75 % of
  the time from every signal.
- Steady noise, hiss, buzz and long crashes (over 300 µs) are not touched.
- Audio sources (receiver audio over TCI, sound cards) have no blanker:
  there the radio's own does the job before the audio is made.
- Not tried on the air or on recorded band noise.
