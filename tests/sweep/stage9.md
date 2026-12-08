# Stage 9, item 1: one noise figure for the squelches (IQ#5)

Code review 2026-12-07, stage 9 (the plan is in the vault note "Code review
2026-12-07"), item 1. Measured with `tests/sweep.py` against the stage 8
baseline (`awgn-stage8.json`, commit `bf1ba74`) and kept only where it
gained and lost nothing elsewhere. Like stage 8 this is a deliberate
exception to the "same text for the same audio" rule in
`docs/MODERNISING.md`: the squelches below no longer behave as fldigi's.

S/N figures are dB in 2500 Hz; lower is better, so a negative change is a
gain. "False/min" is characters a minute printed from noise alone at
squelch 5. Measured on the Mac Studio (macOS arm64), seed 1, 16 trials
unless a table says otherwise.

## What was built

- **The noise, measured once** (`host/noise_floor.h`). Rows of |X|² from
  independent transforms (Blackman-Harris window). Bins a radio's filter
  has emptied are left out (under a quarter of the median of the 2 s
  average); of the rest, the mean of the quietest 30 % of the values,
  divided by 0.167758, which is that mean for noise of mean 1 (a
  bin's power on noise is exponentially distributed). A signal may fill up to 70 %
  of the band without lifting the figure. When the noise rises (a row's
  quiet part more than twice the median of the others'), the older rows are
  dropped and the figure starts again from the newest.
- **Where it is measured.** With an IQ source, across the whole 9 kHz window
  (`engine/iq.h` `IqNoise`, ±4400 Hz at 16 kHz), converted to the
  channel's audio and the lift's gain; otherwise from the audio, 300 to
  3700 Hz (`host/audio_spectrum.cxx`).
- **What the modems get** (`modems/base/context.h`, `Spectrum`):
  `noise_density()`, and `band_snr(centre, width, span)`: the power in a
  band over the last `span` seconds against the noise, with its spread on
  noise alone (sigma: the Hann window's bin correlation, the number of
  rows, and 3 % for the noise figure's own error). Each 64 ms row is held
  against the noise figure in force when it was made.
- **The squelch** (`ModemBase::signal_heard()`): a signal is heard when the
  band's S/N is over 4 sigma, over 400 / width seconds (0.25 to 8 s,
  doubled up to 8 s while nothing is heard), and stays heard for 0.5 s.
  PSK (all kinds), DominoEX and THOR 8 and faster print, and set their DCD,
  only while it is heard, besides the metric over the squelch level. The
  setting "Squelch waits for a signal" (General page, on by default) turns
  it off.
- **QPSK's metric.** |mean e^{j4φ}|² falls as exp(−16v) where BPSK's
  falls as exp(−4v); while a signal is heard its fourth root puts QPSK on
  BPSK's scale, so the squelch level means the same in both.

## What it changed (full sweep, audio)

Stage 8's baseline (`awgn-stage8.json`) against stage 9's (`awgn.json`), every mode whose false text or S/N changed. `--compare` marks only the QPSK modes as moved beyond the spread; the rest is within it.

| Mode | 50 % before | after | change | 90 % before | after | change | False/min before | after | First char before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| DOMEXM | -20.4 | -20.3 | +0.1 | -18.6 | -18.5 | +0.1 | 6.8 | 0.0 | 5.6 | 5.6 |
| DOMEX4 | -16.9 | -16.8 | +0.1 | -15.4 | -15.3 | +0.0 | 12.9 | 0.0 | 4.9 | 4.9 |
| DOMEX5 | -15.8 | -15.8 | +0.0 | -14.4 | -14.4 | +0.0 | 17.0 | 0.0 | 3.1 | 3.1 |
| DOMEX8 | -14.3 | -14.2 | +0.0 | -12.4 | -12.4 | +0.0 | 22.9 | 0.0 | 2.1 | 2.1 |
| DOMX11 | -12.6 | -12.5 | +0.1 | -11.0 | -11.0 | +0.0 | 21.4 | 0.0 | 1.6 | 1.6 |
| DOMX16 | -10.8 | -10.8 | +0.0 | -9.4 | -9.4 | +0.0 | 27.3 | 0.0 | 1.1 | 1.1 |
| DOMX22 | -8.9 | -8.8 | +0.0 | -6.5 | -6.3 | +0.1 | 33.3 | 0.0 | 1.0 | 1.0 |
| DOMX44 | -5.5 | -5.4 | +0.1 | -3.1 | -2.9 | +0.2 | 37.3 | 0.0 | 0.9 | 0.5 |
| DOMX88 | -2.1 | -2.1 | +0.1 | 0.7 | 0.8 | +0.1 | 55.6 | 0.0 | 0.4 | 0.4 |
| BPSK31 | -14.9 | -14.8 | +0.0 | -12.6 | -12.5 | +0.1 | 1.7 | 0.0 | 1.9 | 2.0 |
| BPSK63 | -12.3 | -12.2 | +0.0 | -9.6 | -9.6 | -0.0 | 0.7 | 0.0 | 1.5 | 1.5 |
| BPSK125 | -8.9 | -8.9 | +0.0 | -6.2 | -6.2 | +0.0 | 1.5 | 0.0 | 1.3 | 1.3 |
| BPSK250 | -6.4 | -6.4 | -0.0 | -3.5 | -3.5 | +0.0 | 10.9 | 0.0 | 1.2 | 1.2 |
| BPSK500 | -3.4 | -3.4 | -0.0 | -0.8 | -0.8 | +0.0 | 3.8 | 0.0 | 1.1 | 1.1 |
| BPSK1000 | -1.2 | -1.1 | +0.1 | 2.2 | 2.3 | +0.1 | 10.2 | 0.0 | 0.2 | 0.2 |
| PSK125C12 | 1.9 | 2.0 | +0.1 | 6.9 | 7.2 | +0.4 | 26.7 | 0.0 | 0.2 | 0.2 |
| PSK250C6 | 0.3 | 0.4 | +0.0 | 3.8 | 3.8 | +0.0 | 62.0 | 0.0 | 0.4 | 0.4 |
| PSK500C2 | -0.8 | -0.8 | +0.0 | 2.1 | 2.1 | +0.0 | 41.2 | 0.0 | 0.6 | 0.6 |
| PSK500C4 | 2.2 | 2.2 | +0.0 | 5.6 | 5.6 | +0.0 | 77.1 | 0.0 | 0.3 | 0.3 |
| PSK800C2 | 0.4 | 0.4 | +0.0 | 3.4 | 3.4 | +0.0 | 45.0 | 1.0 | 0.4 | 0.4 |
| PSK1000C2 | 2.0 | 2.0 | -0.0 | 5.7 | 5.7 | +0.0 | 44.4 | 0.0 | 0.6 | 0.6 |
| QPSK31 | -10.7 | -15.1 | -4.4 | -9.3 | -12.4 | -3.1 | 0.0 | 0.0 | 4.1 | 3.8 |
| QPSK63 | -8.2 | -12.2 | -4.0 | -6.8 | -9.3 | -2.5 | 0.0 | 0.0 | 2.4 | 2.4 |
| QPSK125 | -4.8 | -8.9 | -4.1 | -3.4 | -6.1 | -2.7 | 0.0 | 0.0 | 1.7 | 1.7 |
| QPSK250 | -2.5 | -6.7 | -4.2 | -1.2 | -3.8 | -2.6 | 0.0 | 0.0 | 1.4 | 1.4 |
| QPSK500 | 0.2 | -3.8 | -4.1 | 1.6 | -1.1 | -2.7 | 0.0 | 0.0 | 1.2 | 1.2 |
| 8PSK125 | -2.3 | -2.3 | +0.0 | 2.7 | 2.8 | +0.0 | 1824.8 | 0.0 | 1.2 | 1.2 |
| 8PSK125FL | -4.6 | -4.6 | +0.0 | -2.7 | -2.7 | +0.0 | 881.2 | 0.0 | 4.2 | 4.2 |
| 8PSK125F | -4.5 | -4.5 | +0.0 | -2.9 | -3.0 | -0.1 | 901.0 | 0.0 | 4.5 | 4.5 |
| 8PSK250 | 0.2 | 0.2 | +0.0 | 5.2 | 5.3 | +0.1 | 3929.7 | 0.0 | 1.1 | 1.1 |
| 8PSK250FL | -1.9 | -1.9 | +0.0 | -0.2 | -0.3 | -0.0 | 2004.7 | 0.0 | 3.0 | 3.0 |
| 8PSK250F | -1.8 | -1.8 | +0.0 | -0.0 | 0.0 | +0.0 | 1986.7 | 0.0 | 3.2 | 3.2 |
| 8PSK500 | 1.8 | 2.1 | +0.2 | 7.9 | 7.9 | +0.0 | 8655.0 | 77.8 | 1.1 | 1.1 |
| 8PSK500F | 2.1 | 2.1 | +0.0 | 3.8 | 3.8 | -0.0 | 5697.9 | 0.0 | 1.9 | 1.9 |
| 8PSK1000 | 4.4 | 4.5 | +0.1 | 9.9 | 10.0 | +0.1 | 17879.0 | 179.0 | 1.1 | 1.1 |
| 8PSK1000F | 4.3 | 4.4 | +0.1 | 7.0 | 7.0 | +0.0 | 11696.8 | 0.0 | 1.4 | 1.4 |
| 8PSK1200F | 5.1 | 5.2 | +0.0 | 7.7 | 7.7 | +0.0 | 14361.7 | 0.0 | 1.9 | 1.9 |
| THOR8 | -15.8 | -15.7 | +0.1 | -14.7 | -14.6 | +0.1 | 72.2 | 0.0 | 12.6 | 12.6 |
| THOR11 | -14.8 | -14.7 | +0.0 | -13.5 | -13.5 | +0.0 | 95.0 | 0.0 | 9.2 | 9.2 |
| THOR16 | -13.1 | -13.1 | +0.0 | -11.8 | -11.8 | +0.0 | 140.4 | 0.0 | 6.3 | 6.3 |
| THOR22 | -11.7 | -11.7 | +0.0 | -10.3 | -10.3 | +0.0 | 199.0 | 0.0 | 4.7 | 4.7 |
| THOR25 | -10.7 | -10.7 | +0.0 | -10.0 | -10.0 | +0.0 | 218.3 | 0.0 | 8.5 | 8.5 |
| THOR32 | -9.8 | -9.8 | -0.0 | -8.3 | -8.3 | +0.0 | 275.3 | 0.0 | 3.2 | 3.2 |
| THOR44 | -8.5 | -8.4 | +0.0 | -7.2 | -7.2 | +0.0 | 405.5 | 0.0 | 2.4 | 2.4 |
| THOR56 | -6.7 | -6.7 | +0.0 | -5.5 | -5.4 | +0.0 | 587.4 | 0.0 | 1.9 | 1.9 |
| THOR50x1 | -7.4 | -7.4 | -0.0 | -6.3 | -6.3 | -0.0 | 428.0 | 0.0 | 5.8 | 5.8 |
| THOR50x2 | -7.7 | -7.6 | +0.0 | -7.1 | -7.1 | +0.0 | 440.8 | 0.0 | 5.8 | 5.8 |
| THOR100 | -3.2 | -3.2 | -0.0 | -2.2 | -2.2 | +0.0 | 915.1 | 0.0 | 3.0 | 3.0 |
| PSK125R | -10.4 | -10.4 | -0.0 | -9.3 | -9.3 | +0.0 | 1.0 | 0.0 | 4.5 | 4.5 |
| PSK500R | -4.7 | -4.7 | +0.0 | -3.5 | -3.5 | -0.0 | 12.2 | 0.0 | 3.2 | 3.2 |
| PSK1000R | -2.0 | -2.1 | -0.1 | -1.0 | -1.1 | -0.0 | 115.2 | 0.0 | 1.6 | 1.6 |
| PSK63RC4 | -6.9 | -6.8 | +0.1 | -6.0 | -6.0 | +0.0 | 11.2 | 0.0 | 2.6 | 2.6 |
| PSK63RC5 | -6.3 | -6.3 | +0.0 | -5.1 | -5.1 | +0.0 | 19.3 | 0.0 | 5.8 | 5.8 |
| PSK63RC10 | -2.8 | -2.8 | +0.0 | -1.4 | -1.4 | +0.0 | 45.0 | 0.0 | 2.6 | 2.6 |
| PSK63RC20 | -0.6 | -0.6 | +0.0 | 0.8 | 0.8 | +0.0 | 84.0 | 0.0 | 1.4 | 1.4 |
| PSK63RC32 | 1.6 | 1.6 | +0.0 | 2.9 | 2.9 | +0.0 | 131.2 | 0.0 | 0.8 | 0.8 |
| PSK125RC4 | -5.4 | -5.4 | +0.0 | -4.1 | -4.1 | +0.0 | 17.2 | 0.0 | 2.9 | 2.9 |
| PSK125RC5 | -3.7 | -3.7 | +0.0 | -2.7 | -2.7 | +0.0 | 44.4 | 0.0 | 2.6 | 2.6 |
| PSK125RC10 | -0.6 | -0.6 | +0.0 | 0.8 | 0.8 | +0.0 | 31.3 | 0.0 | 1.4 | 1.4 |
| PSK125RC12 | -0.3 | -0.3 | +0.0 | 1.0 | 1.0 | +0.0 | 48.6 | 0.0 | 1.1 | 1.1 |
| PSK125RC16 | 0.9 | 0.9 | +0.0 | 2.5 | 2.5 | +0.0 | 126.6 | 0.0 | 0.8 | 0.8 |
| PSK250RC2 | -5.3 | -5.3 | +0.0 | -4.0 | -4.0 | +0.0 | 57.2 | 0.0 | 3.2 | 3.2 |
| PSK250RC3 | -3.7 | -3.7 | +0.0 | -2.6 | -2.6 | +0.0 | 48.0 | 0.0 | 2.1 | 2.1 |
| PSK250RC5 | -1.1 | -1.1 | +0.0 | -0.1 | -0.1 | +0.0 | 34.0 | 0.0 | 2.1 | 2.1 |
| PSK250RC6 | -0.4 | -0.4 | +0.0 | 1.0 | 1.0 | +0.0 | 46.5 | 0.0 | 1.8 | 1.8 |
| PSK250RC7 | 0.6 | 0.6 | +0.0 | 1.8 | 1.8 | +0.0 | 84.4 | 0.0 | 1.5 | 1.5 |
| PSK500RC3 | 0.0 | 0.0 | -0.0 | 0.9 | 0.9 | +0.0 | 133.5 | 0.0 | 1.8 | 1.8 |
| PSK500RC4 | 0.1 | 0.1 | +0.0 | 1.6 | 1.6 | +0.0 | 61.7 | 0.0 | 1.4 | 1.4 |
| PSK800RC2 | -1.0 | -1.0 | +0.0 | 0.4 | 0.4 | +0.0 | 116.5 | 0.0 | 1.7 | 1.7 |
| PSK1000RC2 | 0.4 | 0.4 | +0.0 | 2.4 | 2.4 | +0.0 | 134.2 | 0.0 | 1.4 | 1.4 |

Every other mode is unchanged. In short:

- QPSK31 to QPSK500 gain 4.0 to 4.4 dB at 50 % and 2.5 to 3.1 dB at 90 %:
  they now copy as weak signals as BPSK does at 50 %.
- The noise text at squelch 5 goes to 0 in every gated mode except 8PSK500
  (8,655 a minute to 78), 8PSK1000 (17,879 to 179) and PSK800C2 (45 to 1).
- Nothing lost beyond the spread. The largest moves the wrong way are
  PSK125C12 at 90 % (+0.35 dB, spread ±1.2; at 32 trials the gate on and
  off read 6.8 and 6.4), 8PSK500 at 50 % (+0.24, ±0.3) and DOMX44 at 90 %
  (+0.23). BPSK31's first character at 90 % comes 0.16 s later (2.02 s):
  the squelch now waits for the energy to show.

## Through the IQ path (`--iq 48000`)

Six modes, the noise from the IQ window, against the same modes as audio:

| Mode | 50 % audio | IQ | change | 90 % audio | IQ | change | False/min audio | IQ | First char audio | IQ |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| BPSK31 | -14.8 | -14.9 | -0.1 | -12.5 | -12.5 | +0.0 | 0.0 | 0.0 | 2.0 | 1.9 |
| QPSK31 | -15.1 | -15.1 | -0.1 | -12.4 | -12.2 | +0.2 | 0.0 | 0.0 | 3.8 | 3.8 |
| 8PSK250 | 0.2 | 0.3 | +0.0 | 5.3 | 5.5 | +0.2 | 0.0 | 0.0 | 1.1 | 1.2 |
| THOR22 | -11.7 | -11.6 | +0.0 | -10.3 | -10.2 | +0.1 | 0.0 | 0.0 | 4.7 | 4.7 |
| DOMX16 | -10.8 | -10.5 | +0.3 | -9.4 | -9.1 | +0.3 | 0.0 | 0.0 | 1.1 | 1.1 |
| PSK250RC2 | -5.3 | -5.3 | -0.0 | -4.0 | -4.1 | -0.1 | 0.0 | 0.0 | 3.2 | 3.2 |

The noise text there was 365 a minute in 8PSK250 until each row was held against its own noise figure (see below); now none.

## Left out, and why

| Mode | Why |
|---|---|
| MFSK (all) | gated, lost 0.3 to 2.3 dB: its slow modes copy below where 8 s of energy shows a signal |
| FSQ | copies at −8.6 dB in its band; gated, it lost 1.4 dB |
| IFKP | copies at −9.5 dB in its band; gated, it lost 1.8 dB |
| THOR Micro, THOR 4, 5 and 25x4 | lost 0.6 to 1.9 dB even with 8 s of energy |

An energy test has a floor: a mode that copies at an S/N in its own band
under about −7 dB cannot wait for it without losing copy. These modes keep
their own squelch, as before (MFSK's false text was already near 0 after
stage 8's soft decisions).

## Tried and dropped

| What | Why |
|---|---|
| The noise as the median of the band | a signal over half the band (PSK1000RC2) read as noise |
| The squelch shut until the noise has been measured for 4 rows | fast modes and recordings that start with their signal lost their first characters |
| A rise in the noise judged on the last 4 rows | too slow: 8PSK1000F printed noise for a quarter of a second after a quiet start |
| A rise judged on one row's 2 s average | the empty-bin filter biased it and it restarted on every row: no copy at all |
| A rise judged against the median of the rows | restarted on a clean signal's own skirts |
| Every row held against the current noise figure | over IQ the lift moved by a dB on steady noise, and the older rows, made at a higher gain, read as a signal: 8PSK250 printed 365 characters a minute |

## Still open

- 8PSK500 and 8PSK1000 still print 78 and 179 characters a minute from
  noise in the sweep, and over IQ noise 8PSK1000 and 8PSK1000F were seen to
  open on a single 4-sigma excursion in 12 s (half a second, about 60
  characters). On noise alone the band S/N's measured spread over a 1 kHz
  band is about 15 % wider than sigma says; the noise figure's own error
  (taken as 3 %) is probably larger on short spans. Before this stage these
  modes printed 8,655 to 17,879 characters a minute.
- The "and metrics" half of IQ#5: the modems' S/N and IMD readouts and the
  metrics behind them still use their own estimates.
- The level lift still takes its noise from the channel's 300 to 3700 Hz; it
  could take the window's.
- QPSK soft decisions in `viewpsk` (the browser); the help's level advice
  (stage 8).
