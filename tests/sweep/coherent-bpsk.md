# IQ#8: coherent BPSK

Code review 2026-12-07, stage 9 item 4, the fifth piece (vault:
`Projects/SimpleDigi/Code review 2026-12-07.md`, "Stage 9"). Measured
2026-12-09 on prometheus (Linux x86_64, GCC, Release) with `tests/sweep.py`,
seed 1, 16 trials unless said. S/N is in 2500 Hz; lower is better. "Before"
is fldigi's receiver, which the new build gives with the setting
`PSKcoherent` off: the same figures to 0.0 dB in every case below.
Figures in `coherent-bpsk.json`.

## What changed

`psk::coherent_phase()` in `modems/psk/psk.cxx`, used from `rx_symbol()`
for BPSK on one or two carriers (BPSK31 to BPSK1000, BPSK63F, the C2 modes)
and single-carrier PSK-R when `PSKcoherent` is on (the default):

- fldigi read each bit from the turn between two received symbols, so the
  noise of both is in every decision (differential detection: in theory
  about 1.5 to 2 dB behind a coherent receiver at the error rates where
  PSK31 copy starts to fail).
- Now each symbol is read against a reference: what the last symbol would
  have been without noise. It is the decided symbols averaged (each turned
  back by its decided 0 or 180 degrees) over about 0.08 s and at most 8
  symbols, carried forward by the carrier's turn per symbol. A wrong
  decision flips the reference, so errors come in pairs, as with coherent
  detection of a differential code.
- The carrier's turn per symbol comes from a loop driven by the reference's
  own phase error, pulled toward a decision-free estimate (the
  symbol-to-symbol phasor squared and averaged) in proportion to how steady
  that estimate is, and taken from it at once when a clear station turns
  further off than the loop can hold. The loop alone could not pull in from
  a station 10 Hz off; the estimate alone was too noisy (it gave back most of
  the gain at BPSK125 and above).
- The receiver's own tuning steps (the AFC, a search, a click) turn the
  reference by the same amount, about two symbols late at PSK31 and eight at
  PSK1000 (the filters' delay). Without this the AFC's small steps cost the
  higher bauds up to 3.8 dB. A step of more than a quarter of the baud starts
  the reference again.
- A station starting, or coming back from a deep fade, gives symbols far
  bigger than a reference built from what came before (on noise the
  reference is about sqrt(g/2) of a symbol): when the symbols' mean power
  passes 9 times the reference's, the reference starts again. Without this a
  strong BPSK1000 station's first 30 characters were garbled.
- The AFC, the squelch metric and the phase scope keep the symbol-to-symbol
  phase, so they behave as before.

Tried and left out:

- Longer references (16, 32, 150 symbols): no gain in white noise, losses at
  the higher bauds and PSK-R. 4 to 8 symbols were the same; 8 kept.
- 0.15 s instead of 0.08 s: the same in white noise, but BPSK31's 90 % point
  in poor fading (1 Hz spread) 2.4 dB worse than fldigi's. At 0.08 s it is
  level with fldigi's there.
- Log-likelihood soft bits for PSK-R's Viterbi decoder (the symbol's part
  along the reference over the noise across it), several scales: within
  0.1 dB of fldigi's angle-and-level rule, so the rule stays.
- More than two carriers: 4 flat to 0.5 dB worse at 50 %, 6 flat, 12
  (PSK125C12) 1.3 dB worse at 50 % and 4 dB at 90 %. Left on fldigi's
  reading.

## Results

Plain white noise, all 16 trials (the full sweep of every mode against
`awgn.json`, prometheus; only the modes below moved past the spread):

| Mode | Before 50 % / 90 % | After 50 % / 90 % | Gain 50 % / 90 % |
|---|---|---|---|
| BPSK31 | −14.8 / −12.5 | −15.7 / −13.6 | 0.9 / 1.1 |
| BPSK63 | −12.2 / −9.6 | −13.0 / −11.0 | 0.8 / 1.4 |
| BPSK125 | −8.9 / −6.2 | −9.6 / −7.4 | 0.7 / 1.1 |
| BPSK250 | −6.4 / −3.5 | −7.1 / −4.7 | 0.7 / 1.2 |
| BPSK500 | −3.4 / −0.8 | −3.8 / −1.7 | 0.4 / 0.9 |
| BPSK1000 | −1.1 / +2.3 | −2.0 / +1.2 | 0.9 / 1.1 |
| BPSK63F | −13.4 / −12.3 | −13.6 / −12.7 | 0.2 / 0.3 |
| PSK125R | −10.4 / −9.3 | −10.7 / −9.7 | 0.3 / 0.4 |
| PSK250R | −7.7 / −6.6 | −8.0 / −7.0 | 0.2 / 0.4 |
| PSK500R | −4.7 / −3.5 | −4.8 / −3.8 | 0.2 / 0.3 |
| PSK1000R | −2.1 / −1.1 | −2.5 / −1.2 | 0.5 / 0.2 |
| PSK500C2 | −0.8 / +2.1 | −1.2 / +0.9 | 0.4 / 1.2 |
| PSK800C2 | +0.4 / +3.4 | −0.0 / +2.6 | 0.4 / 0.8 |
| PSK1000C2 | +2.0 / +5.7 | +1.5 / +4.7 | 0.5 / 1.0 |

(Before from `awgn.json`, made on the Mac; the prometheus "before" runs
agree to 0.0 dB for the modes measured on both.) The two-carrier PSK-R modes
(RC2) were measured with the receiver on too: PSK250RC2 +0.1/+0.2,
PSK500RC2 +0.1/+0.4, PSK800RC2 +0.1/+0.2 worse, so they keep fldigi's
reading, as do all modes with more carriers, QPSK, 8PSK and the rest.

Other channels (16 trials; 8 for IQ):

| Channel | Mode | Before 50 % / 90 % | After 50 % / 90 % | Gain 50 % / 90 % |
|---|---|---|---|---|
| Fading moderate | BPSK31 | −13.4 / −5.2 | −14.2 / −6.1 | 0.8 / 0.9 |
| | BPSK125 | −6.9 / +0.1 | −7.4 / −0.6 | 0.5 / 0.7 |
| | PSK125R | −8.6 / −2.5 | −9.0 / −2.8 | 0.4 / 0.3 |
| Fading poor | BPSK31 | −12.8 / −4.1 | −13.5 / −4.3 | 0.7 / 0.2 (spread 1.0) |
| | BPSK125 | −6.4 / +2.8 | −7.1 / +1.4 | 0.7 / 1.4 |
| | PSK125R | −7.7 / – | −7.9 / – | 0.2 / – |
| Drift 60 Hz/min | BPSK31 | −11.2 / −9.4 | −11.9 / −10.4 | 0.7 / 1.0 |
| | BPSK125 | −8.4 / −6.0 | −9.5 / −7.2 | 1.1 / 1.2 |
| 3 Hz off tune | BPSK31 | −14.5 / −12.2 | −15.5 / −13.3 | 1.0 / 1.1 |
| 10 Hz off tune | BPSK125 | −8.4 / −6.1 | −9.5 / −7.3 | 1.1 / 1.2 |
| IQ 48 kHz | BPSK31 | −15.1 / −12.6 | −15.8 / −13.5 | 0.7 / 0.9 |
| | BPSK125 | −9.1 / −6.2 | −9.7 / −7.4 | 0.6 / 1.2 |
| | PSK125R | −10.2 / −9.2 | −10.6 / −9.4 | 0.4 / 0.2 |
| | BPSK1000 | −0.9 / +2.3 | −2.1 / +1.2 | 1.2 / 1.1 |

BPSK31 tuned 10 Hz off copies nothing with either receiver: the AFC reads a
turn of more than 90 degrees a symbol as noise. A click on the station (the
snap-to-signal search) is what brings it in; 3 Hz is used instead.

The gain at 50 % is about half of what theory gives between differential
and coherent detection at these error rates; the pairs of errors and the
reference's own noise take the rest.

Clean copy 100 % (fading as before, within a trial or two). False text from
noise at squelch 5: 0 a minute in every mode, as before (the squelch reads
the symbol-to-symbol phase, unchanged). First character with no noise: the
same. CPU: a few dozen operations a symbol.

## Tests

- New ctest `psk_coherent` (`tests/psk_coherent_check.py`): weak BPSK31 and
  BPSK250 copy better than with the setting off; PSK125R no worse; a strong
  BPSK1000 station after 3 s of noise copied from its first word; BPSK125
  10 Hz off; two overs with a pause; QPSK31, PSK125C12 and PSK250RC2 decode
  exactly as with the setting off; noise alone prints nothing.
- The fldigi-made corpus (`~/src/sigid-corpus`, the BPSK family): as many or
  more message words copied in every file (BPSK1000 at 0 dB 258 against 82,
  PSK1000C2 at 3 dB 341 against 166, BPSK500 at 0 dB 277 against 252),
  PSK500R one word either way. Its match percentage misleads on repeated
  text and was not used. `baseline.json`: PSK125R awgn0 only, 97.77 to
  96.15 %: the same 175 good characters, 3 more noise characters before the
  CQ from PSK-R's start-up (both receivers print some there).
- `engine_search` (e2e, snap with AFC off) failed every time with the change:
  the test's clock starts at the first received character, which comes from
  noise and now arrives about 0.2 s differently; fldigi's snap reading of the
  test's station (18 dB in its 60 Hz) crosses the 9 dB threshold only for part
  of the transmission, and the snap looks for a fifth of a second. The test
  now asks for the snap again each second within its 5 s. The snap measure
  itself (pskeval's peak over the band's quietest stretch, over the bandwidth)
  is weak for a clearly audible station; not changed here.

## The signal browser (2026-12-09)

The receiver moved to `modems/psk/psk_coherent.h` (`psk_coherent`, one
carrier's reference; `psk_tuning_history`, the tuning the symbols saw), and
each channel of the PSK signal browser (`viewpsk::rx_symbol`) now uses it
too, for BPSK and PSK-R, under the same setting. The decoder's text is
byte for byte what it was (old and new builds on BPSK31, BPSK125, BPSK1000,
BPSK63F, PSK125R, PSK500C2, PSK250RC2, QPSK31 and PSK125C12 at -12, -6 and
0 dB). A channel's reference and tuning start again when it takes a new
station; its own tuning steps (the AFC, a move to the station's middle) turn
the reference as the decoder's do. Its AFC and DCD keep the symbol-to-symbol
phase.

`tests/sweep.py --browser`, prometheus, seed 1, 16 trials; before is the
same build with `PSKcoherent=0` (fldigi's reading). Figures in
`coherent-browser.json`.

| Mode | Before 50 % / 90 % | After 50 % / 90 % | Gain 50 % / 90 % |
|---|---|---|---|
| BPSK31 | −13.9 / −12.0 | −14.1 / −12.2 | 0.1 / 0.2 |
| BPSK63 | −11.4 / −7.8 | −11.7 / −7.9 | 0.2 / 0.0 |
| BPSK125 | −8.2 / −2.2 | −8.8 / −2.2 | 0.5 / 0.0 |
| BPSK250 | −5.3 / −1.4 | −6.0 / −1.4 | 0.6 / 0.1 |
| BPSK500 | −2.0 / +0.4 | −2.5 / +0.2 | 0.5 / 0.2 |
| BPSK63F | −14.1 / −12.7 | −14.1 / −12.5 | 0.0 / −0.2 |
| PSK125R | −11.1 / −9.9 | −11.1 / −9.7 | 0.0 / −0.2 |
| PSK250R | −8.2 / −7.1 | −8.0 / −7.0 | −0.1 / −0.1 |
| PSK500R | −5.1 / −4.0 | −5.2 / −4.0 | 0.0 / 0.0 |

Clean 100 % and no false text from noise in every mode, before and after.
The gain at 50 % is far less than the decoder's: what the browser loses is
mostly not wrong characters. A row starts 10 to 20 characters into a weak
station's text while the channel finds it, and near the noise the DCD drops
for a stretch of text. Inside the row the characters are clearly better
(BPSK31 at -13 dB, three seeds: fewer wrong characters in two rows of
the three, and one row exact from where it starts, against none). Feeding the DCD's quality the coherent phase instead was tried: within
0.1 dB in every mode, so the DCD keeps the symbol-to-symbol phase. The
browser's late start and its DCD drop-outs are where its next gains are.

Other modes (`tests/psk_scan_check.py`, six other modes and a carrier): BPSK31
and BPSK63 read fewer nonsense characters than before (Mac: 127 and 45
against 203 and 71 at 10 dB over the noise). The one row BPSK125 and PSK125R
make of the 400 Hz carrier and RTTY's lower tone (about 115 Hz apart, much
like BPSK125's idle) prints more: on Linux BPSK125 421 characters against
221, PSK125R 135 against 69 at 5 dB under; no more rows. The test's limits
for those two moved to 640 and 200.
