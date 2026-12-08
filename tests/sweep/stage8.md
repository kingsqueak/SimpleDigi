# Stage 8: decoding gains from level and soft decisions

Code review 2026-12-07, stage 8 (the plan is in the vault note "Code review
2026-12-07"). Each change was measured with `tests/sweep.py` against the
stage 7 baseline (`awgn-stage7.json`, commit `012b3e8`) and kept only if it
gained and lost nothing elsewhere. This is the deliberate exception to the
"same text for the same audio" rule in `docs/MODERNISING.md`: the modems
below decode differently from fldigi's.

S/N figures are dB in 2500 Hz; lower is better, so a negative change is a
gain. "False/min" is characters a minute printed from noise alone at
squelch 5. Measured on the Mac Studio (macOS arm64), seed 1, 16 trials
unless a table says otherwise.

## What was kept

| Item | Change | Measured |
|---|---|---|
| IQ#1 level | `host/level_lift.h`: an IQ source's quiet channel raised to the level the modems were made for, in the engine (`Host::block`, IQ sources only) and `modem_decode -iq` | IQ at −80 dBFS: CW, DominoEX, Feld Hell, PSK-R, SCAMP and THOR decode where they decoded nothing, NAVTEX gains 16.7 dB, JTTY 0.5; each now as at a sound card's level. Sound-card audio unchanged |
| IQ#2 DominoEX | an erasure is 128 (the Viterbi decoder's "no idea"), not 0 | no change (FEC mode only, off by default); kept as the correct value |
| IQ#3 QPSK | soft decisions (max-log of the differential phasor) in place of hard 0/255 | squelch off: 1.0 to 1.6 dB in every QPSK mode; at squelch 5 up to 0.25 dB (the squelch decides, see below) |
| IQ#2 THOR | soft bits from every tone the nibble could have been, in place of one confidence for all four bits; a symbol no transmitter could make, and the first after a preamble, still punctured as fldigi did; the decoder flushed when a picture ends | white noise: up to 0.8 dB at 50 %, 1 dB at 90 % (THOR100, THOR25x4); moderate fading: 0.3 to 1 dB at 50 %, 0.7 to 2.2 dB at 90 % |
| IQ#4 MFSK | max-log of tone energies in place of the sum of magnitudes | white noise: 0.3 to 1.1 dB at 50 %, up to 1.8 dB at 90 %; false text on noise at squelch 5 from 100 to 1,357 a minute down to about 0; fading 0.4 to 0.9 dB |

## Tried and dropped

| Item | Why |
|---|---|
| IQ#4 PSK-R: the soft bit from the differential phasor's projection, in units of its mean size, in place of fldigi's phase with an odd amplitude penalty | gained 0.1 to 0.4 dB in every PSK-R mode, but lost the last characters of a short PSK1000RC2 transmission (about 1.5 s) whenever the level moved during it; a reference that rose fast and fell slowly made it worse. fldigi's metric is not upset by the same dip |
| Olivia/Contestia `SoftDecode_Test()` (Kimi's item 15) | 0 to 0.3 dB, all inside the spread; not worth a second soft path |
| The lift on a sound card's audio as well | it restored every mode with the audio at −80 dBFS (table below), but a strong station starting over quiet noise makes the cap drop the gain by 10 dB or more at once. The CW scanner, whose own thresholds depend on the level, then lost one station's text and listed a station that was not there (`tests/cw_scan_check.py`, noise 30 dB down), and DOMEX5's corpus recording lost its first words. Without the cap a steady 8 dB lift still changed the scanner's first letters. A sound card's level is the user's to set, so its audio is left as it is |
| Sharing THOR's transition metric with DominoEX | DominoEX's soft path is only its FEC (MultiPSK) mode, off by default, and measured no gain from the erasure fix; nothing to share into |

## Found, not acted on (for stage 9)

- IQ#1's other half is still to do: a sound card's audio still meets the
  modems' fixed thresholds (JTTY's integers, CW's noise floor and its
  scanner, PSK-R's squelch, RTTY), and the help's advice (docs/help/levels.md,
  the meter's tooltip) of a peak of −40 to −10 dBFS on band noise lets the
  noise fall to about −50 dBFS RMS, where Feld Hell loses 10 dB and PSK-R 8
  (measured with the noise at −40 dBFS RMS). Ratios in the modems would
  make the level not matter; until then the advice should be about −20 to
  −10 dBFS peak.

- QPSK's squelch, not its decisions, is what costs it against BPSK: with
  squelch off QPSK31 copies 50 % at −15.2 dB, 4.5 dB better than
  at squelch 5 (−10.7). Its squelch metric is |mean of cos 4φ|, which falls apart
  on a weak signal long before the Viterbi decoder does. Squelch off is no
  answer (QPSK prints 160 to 3,000 false characters a minute from noise);
  a squelch from a real S/N estimate (IQ#5, stage 9) is.
- The lift raises the audio by the noise in 300 to 3700 Hz of the 8 kHz
  channel. With a narrow radio filter that band is mostly empty and the cap
  (−10 dBFS for the loudest 8 ms) is what sets the level; with stage 9's
  noise estimate from the whole IQ window it could go by the real noise.

## The level lift (IQ#1)

An IQ radio's channel comes at about −80 dBFS. The modems' fixed numbers (THOR's and DominoEX's floor of 1e-10,
PSK-R's squelch at 3e-5, CW's noise floor over 1e-4, SCAMP's and JTTY's
integers) were all set for audio near −20 dBFS. Measured without the lift
(`--level`, the frozen stage 7 decoder): at −30 dBFS PSK63RC5 already loses
0.7 dB; at −40 Feld Hell loses 10 dB and PSK-R 8; at −80 (an IQ channel as
the radio sends it) CW, Feld Hell, THOR and PSK-R decode nothing, SCAMP
loses 18 dB and DominoEX 24. From −30 to −6 dBFS nothing else changes.

With an IQ source the lift measures the noise floor (the 20th percentile of the power over
300 to 3700 Hz of a 512-sample transform, median of the last 8) and raises it to −23 dBFS when
it is lower; it never lowers anything, so a channel already at that level
is untouched. It is capped so the loudest 8 ms stay under −10 dBFS,
the cap reacts within a block when a station starts, and the gain climbs
at most 20 dB a second. The recording, the monitor and the waterfall's
scale stay at the source's level. Four faults were found and fixed on the
way, all by the sweep: the first block was passed at the source's level and
the next raised by up to 60 dB (NAVTEX lost a third of its text); a station
starting after a quiet spell got the quiet spell's gain for its first
block; one starting late in a block after digital silence was raised 9 dB
too far (SITOR-B lost its first words); and with the median, a signal
filling most of the band (PSK1000RC2) read as noise, so the gain flipped by
4 dB in mid-transmission.

### −80 dBFS through the IQ path (`--iq 48000`, 8 trials): stage 7 decoder against stage 8

| Mode | 50 % before | after | change | 90 % before | after | change | False/min before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| CW | - | -5.3 |  | - | -3.5 |  | 0.0 | 0.3 |
| DOMX11 | - | -12.2 |  | - | -9.9 |  | 27.0 | 20.5 |
| FELDHELL | - | -14.0 |  | - | -11.3 |  | 0.0 | 261.2 |
| MFSK16 | -15.0 | -15.3 | -0.3 | -13.5 | -14.2 | -0.7 | 143.8 | 0.0 |
| NAVTEX | 8.5 | -8.2 | -16.7 | 8.9 | -6.0 | -14.9 | 0.0 | 0.0 |
| MT63-1KL | -6.4 | -6.4 | +0.0 | -5.7 | -5.7 | +0.0 | 0.0 | 0.0 |
| BPSK31 | -15.1 | -15.0 | +0.0 | -12.7 | -12.7 | +0.0 | 0.2 | 0.2 |
| QPSK31 | -10.7 | -10.8 | -0.1 | -9.2 | -9.3 | -0.1 | 0.0 | 0.0 |
| PSK63RC5 | - | -6.1 |  | - | -5.1 |  | 0.0 | 0.0 |
| PSK250R | - | -7.5 |  | - | -6.4 |  | 0.0 | 0.0 |
| 8PSK250 | 0.1 | 0.1 | +0.1 | 5.6 | 5.5 | -0.0 | 3909.7 | 3969.6 |
| OLIVIA-8/500 | -13.3 | -13.3 | +0.0 | -12.2 | -12.2 | +0.0 | 0.0 | 0.0 |
| Cont-8/500 | -11.5 | -11.5 | +0.0 | -10.8 | -10.8 | +0.0 | 0.0 | 0.0 |
| RTTY | -10.2 | -10.2 | +0.0 | -7.5 | -7.5 | +0.0 | 111.8 | 1.5 |
| SCAMPFSK | - | -10.0 |  | - | -6.2 |  | 0.0 | 2.6 |
| THOR16 | - | -12.9 |  | - | -11.7 |  | 0.0 | 131.9 |
| THROB2 | -13.7 | -13.7 | -0.0 | -11.5 | -12.1 | -0.6 | 0.0 | 0.0 |
| FSQ | -18.2 | -18.2 | -0.0 | -15.5 | -15.5 | +0.0 | 199.4 | 204.7 |
| IFKP | -17.4 | -17.5 | -0.0 | -14.9 | -14.8 | +0.0 | 122.5 | 126.2 |
| JTTY | -15.5 | -16.0 | -0.5 | -13.6 | -14.2 | -0.6 | 0.0 | 0.3 |

### −80 dBFS audio, with the lift on audio too (dropped; 8 trials)

What lifting a sound card's audio gained, before it was dropped (see above):
the stage 7 decoder against the lift on all audio. Stage 8 as committed
decodes audio at this level as stage 7 did.

| Mode | 50 % before | after | change | 90 % before | after | change | False/min before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| CW | - | -5.3 |  | - | -3.5 |  | 0.0 | 0.3 |
| DOMX11 | 11.8 | -12.6 | -24.4 | - | -11.1 |  | 27.8 | 20.8 |
| FELDHELL | - | -14.4 |  | - | -11.5 |  | 0.0 | 254.2 |
| MFSK16 | -15.0 | -15.3 | -0.3 | -13.7 | -13.6 | +0.0 | 146.4 | 0.0 |
| NAVTEX | -3.4 | -8.1 | -4.7 | -2.3 | -6.5 | -4.1 | 0.0 | 0.0 |
| MT63-1KL | -6.5 | -6.5 | +0.0 | -6.0 | -5.8 | +0.1 | 0.0 | 0.0 |
| BPSK31 | -14.8 | -14.8 | -0.0 | -12.6 | -12.6 | +0.0 | 1.7 | 0.6 |
| QPSK31 | -10.7 | -10.7 | -0.0 | -9.2 | -9.3 | -0.1 | 0.0 | 0.0 |
| PSK63RC5 | - | -6.3 |  | - | -5.1 |  | 0.0 | 18.9 |
| PSK250R | - | -7.7 |  | - | -6.5 |  | 0.0 | 12.0 |
| 8PSK250 | 0.1 | 0.1 | -0.1 | 5.3 | 5.3 | +0.0 | 3929.7 | 3877.6 |
| OLIVIA-8/500 | -13.4 | -13.4 | +0.0 | -12.4 | -12.4 | +0.0 | 0.0 | 0.0 |
| Cont-8/500 | -11.6 | -11.6 | +0.0 | -10.7 | -10.7 | +0.0 | 0.0 | 0.0 |
| RTTY | -10.4 | -10.4 | +0.0 | -7.5 | -7.4 | +0.0 | 118.0 | 2.0 |
| SCAMPFSK | 7.4 | -9.9 | -17.4 | 8.0 | -3.0 | -11.0 | 0.0 | 0.0 |
| THOR16 | - | -13.1 |  | - | -11.6 |  | 0.0 | 143.4 |
| THROB2 | -14.1 | -14.0 | +0.1 | -12.4 | -11.8 | +0.6 | 0.0 | 0.0 |
| FSQ | -18.0 | -18.0 | +0.0 | -15.4 | -15.4 | -0.0 | 209.8 | 210.8 |
| IFKP | -17.5 | -17.5 | +0.0 | -15.0 | -15.0 | -0.0 | 116.3 | 116.7 |
| JTTY | -16.0 | -15.9 | +0.1 | -14.3 | -14.3 | -0.0 | 0.0 | 0.0 |

## Fading (moderate, Watterson; 8 trials)

Stage 7 decoder against stage 8. False/min is measured on noise alone, as
in white noise.

| Mode | 50 % before | after | change | 90 % before | after | change | False/min before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| MFSK16 | -13.4 | -14.0 | -0.6 | -9.1 | -9.7 | -0.6 | 146.4 | 0.0 |
| MFSK32 | -11.7 | -12.2 | -0.4 | -6.2 | -7.1 | -0.9 | 292.3 | 0.0 |
| THOR8 | -12.7 | -13.6 | -1.0 | -7.5 | -9.7 | -2.2 | 65.2 | 72.2 |
| THOR16 | -9.5 | -10.3 | -0.8 | -3.4 | -4.7 | -1.3 | 146.9 | 140.4 |
| THOR22 | -8.8 | -9.6 | -0.8 | -2.0 | -3.5 | -1.5 | 201.8 | 199.0 |
| THOR56 | -3.2 | -3.5 | -0.3 | 2.8 | 2.0 | -0.7 | 520.5 | 587.4 |
| PSK250R | -7.2 | -7.2 | +0.0 | 1.1 | 1.1 | +0.0 | 0.0 | 0.0 |
| PSK63RC5 | -2.7 | -2.7 | +0.0 | 2.0 | 2.0 | +0.0 | 19.3 | 19.3 |
| QPSK31 | -8.8 | -8.9 | -0.1 | -3.4 | -3.9 | -0.5 | 0.0 | 0.0 |
| BPSK31 | -13.4 | -13.4 | +0.0 | -4.7 | -4.7 | +0.0 | 1.7 | 1.7 |
| RTTY | -8.2 | -8.2 | +0.0 | 0.9 | 0.9 | +0.0 | 2.0 | 2.0 |
| OLIVIA-8/500 | -11.8 | -11.8 | +0.0 | -8.4 | -8.4 | +0.0 | 0.0 | 0.0 |

## QPSK with squelch off

The soft decisions gain little at squelch 5 (up to 0.25 dB) because the
squelch, not the decoder, decides when QPSK prints. With it off:

| Mode | 50 % before | after | change | 90 % before | after | change | False/min before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| QPSK31 | -13.9 | -15.2 | -1.2 | -10.8 | -12.4 | -1.6 | 162.3 | 162.3 |
| QPSK63 | -11.3 | -12.3 | -1.0 | -8.1 | -9.3 | -1.2 | 333.7 | 332.6 |
| QPSK125 | -7.8 | -8.9 | -1.2 | -4.5 | -6.1 | -1.6 | 749.0 | 675.0 |
| QPSK250 | -5.7 | -6.7 | -1.0 | -2.3 | -3.8 | -1.5 | 1491.8 | 1477.6 |
| QPSK500 | -2.8 | -3.9 | -1.1 | 0.2 | -1.1 | -1.3 | 3042.8 | 2968.5 |

## DominoEX with FEC on (`-set DOMINOEX_FEC=1` both ends)

| Mode | 50 % before | after | change | 90 % before | after | change | False/min before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| DOMEX4 | -16.1 | -16.1 | +0.0 | -15.1 | -15.1 | +0.0 | 1.5 | 1.0 |
| DOMEX8 | -13.3 | -13.3 | +0.0 | -12.0 | -12.0 | +0.0 | 2.9 | 2.6 |
| DOMX11 | -11.7 | -11.7 | +0.0 | -10.5 | -10.5 | +0.0 | 1.7 | 2.7 |
| DOMX16 | -10.0 | -10.0 | +0.0 | -8.8 | -8.8 | +0.0 | 5.2 | 2.8 |
| DOMX22 | -8.5 | -8.5 | +0.0 | -7.3 | -7.3 | +0.0 | 5.4 | 5.1 |

## The corpus (`tests/baseline.json`)

`tests/check.py` on the recordings fldigi made (`~/src/sigid-corpus`):
no recording lost a right character, and `tests/baseline.json` was updated
to match. Right characters rose in MFSK128L (clean 274 to 305, white noise
at 0 dB 282 to 308, 3 dB 294 to 304), MFSK64L clean (145 to 147), and by
one in THOR25x4, THOR50x1, THOR50x2 and THOR56. What fell in a few is the
match (right characters over all printed), because more is printed before
the message:

- MFSK64L and MFSK128L lock on sooner and print one more round of the idle
  preamble ("tnetR tn") before "CQ"; the message after it has fewer errors
  (MFSK64L's "T fq590SG" is "TS-590SG", MFSK128L's "WX is ,�4zdeb5 C" is
  whole).
- THOR8 and THOR11 print one stray character before "CQ" (stage 7 did the
  same in some recordings: "vCQ" in THOR11 clean).

THOR4, THOR5, THOR16, THOR22, THOR44, THOR56 and THOR100 printed fewer
wrong characters in some channels.

## The tuning runs

Every variant against the stage 7 baseline, in white noise (audio at
−20 dBFS, where the lift never acted, so these measure the metrics alone). The scale is
how far from 128 (the Viterbi decoder's "no idea") a metric of one mean
level puts a bit. For MFSK the scale matters: at 9 and under the bits round
towards 128 and copy is lost, from 18 up noise prints again.

| Variant | Modes | 50 % change | 90 % change | False/min before (sum) | after (sum) |
|---|---:|---:|---:|---:|---:|
| QPSK soft, scale 1e9 (the same as hard) | 5 | +0.0 to +0.0 | +0.0 to +0.0 | 0 | 0 |
| QPSK soft, scale 50 | 5 | -0.1 to -0.0 | -0.2 to -0.0 | 0 | 0 |
| QPSK soft, scale 100 (kept) | 5 | -0.1 to -0.0 | -0.2 to -0.0 | 0 | 0 |
| QPSK soft, scale 200 | 5 | -0.1 to -0.0 | -0.2 to -0.0 | 0 | 0 |
| THOR tone metric, scale 16 | 6 | -0.9 to -0.2 | -1.0 to -0.2 | 1913 | 1976 |
| THOR tone metric, scale 32 (kept) | 6 | -0.9 to -0.2 | -1.0 to -0.2 | 1913 | 2001 |
| THOR tone metric, scale 64 | 6 | -0.9 to -0.1 | -1.0 to -0.3 | 1913 | 2000 |
| THOR tone metric, energies | 6 | -0.8 to -0.2 | -1.0 to -0.2 | 1913 | 1980 |
| MFSK max-log of magnitudes, 32 | 6 | +0.3 to +1.7 | -0.1 to +1.4 | 2423 | 0 |
| MFSK max-log of energies, 32 | 6 | -0.9 to -0.3 | -1.3 to +0.1 | 2423 | 2499 |
| MFSK max-log of magnitudes, hard pick doubled | 6 | -0.7 to -0.1 | -1.1 to +0.7 | 2423 | 2618 |
| MFSK max-log of energies, 3 | 6 | +2.2 to +5.0 | +2.5 to +4.5 | 2423 | 0 |
| MFSK max-log of energies, 6 | 6 | +0.3 to +2.1 | +0.1 to +1.6 | 2423 | 0 |
| MFSK max-log of energies, 9 | 6 | -0.7 to +0.8 | -1.2 to +0.4 | 2423 | 0 |
| MFSK max-log of energies, 12 | 6 | -1.0 to -0.1 | -1.6 to -0.3 | 2423 | 0 |
| MFSK max-log of energies, 14 (all 11 rates) | 11 | -1.4 to -0.1 | -1.8 to +0.8 | 4414 | 0 |
| MFSK max-log of energies, 16 (all 11 rates; kept) | 11 | -1.1 to -0.2 | -1.8 to +0.2 | 4414 | 2 |
| MFSK max-log of energies, 18 | 6 | -1.1 to -0.5 | -1.7 to -0.6 | 2423 | 15 |
| MFSK max-log of energies, 24 | 6 | -1.0 to -0.4 | -1.5 to -0.6 | 2423 | 1198 |
| MFSK max-log of energies, 96 | 6 | -0.6 to -0.1 | -1.3 to +0.9 | 2423 | 2587 |
| PSK-R projection, 32 | 7 | -0.2 to +0.0 | -0.2 to +0.2 | 98 | 105 |
| PSK-R projection, 96 (dropped) | 7 | -0.2 to -0.1 | -0.4 to -0.1 | 98 | 98 |
| PSK-R projection, 256 | 7 | -0.1 to -0.0 | -0.3 to -0.1 | 98 | 105 |
| Olivia/Contestia SoftDecode_Test() (dropped) | 7 | -0.3 to +0.0 | -0.3 to +0.0 | 0 | 0 |

## Every mode that moved, white noise

The whole sweep, all 155 text modes, stage 7 baseline against stage 8
(`awgn.json`, which is now the baseline for later changes). Listed: every
mode whose S/N moved by 0.25 dB or more, whose false text changed by more
than 15 % (and 3 a minute), or whose clean copy changed.

| Mode | 50 % before | after | change | 90 % before | after | change | False/min before | after |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| MFSK8 | -15.3 | -16.3 | -1.0 | -11.7 | -12.2 | -0.5 | 0.0 | 1.4 |
| MFSK16 | -15.0 | -15.4 | -0.4 | -13.6 | -14.1 | -0.5 | 146.4 | 0.0 |
| MFSK32 | -12.2 | -12.7 | -0.5 | -10.6 | -11.5 | -0.9 | 292.3 | 0.0 |
| MFSK4 | -19.1 | -20.1 | -1.1 | -17.5 | -18.7 | -1.2 | 0.0 | 0.2 |
| MFSK11 | -16.3 | -16.5 | -0.3 | -15.0 | -15.2 | -0.2 | 100.0 | 0.0 |
| MFSK22 | -13.5 | -13.9 | -0.4 | -12.0 | -12.4 | -0.4 | 198.6 | 0.0 |
| MFSK31 | -12.6 | -12.8 | -0.2 | -11.2 | -11.6 | -0.3 | 242.6 | 0.0 |
| MFSK64 | -9.3 | -9.8 | -0.5 | -7.8 | -8.6 | -0.8 | 627.6 | 0.0 |
| MFSK128 | -5.9 | -6.7 | -0.8 | -3.7 | -5.5 | -1.8 | 1357.1 | 0.0 |
| MFSK64L | -8.0 | -9.0 | -1.0 | -5.3 | -5.2 | +0.2 | 487.0 | 0.0 |
| MFSK128L | -4.0 | -4.2 | -0.2 | -0.5 | -0.9 | -0.4 | 962.2 | 0.0 |
| QPSK63 | -8.1 | -8.2 | -0.1 | -6.5 | -6.8 | -0.2 | 0.0 | 0.0 |
| THORM | -22.2 | -22.4 | -0.1 | -20.6 | -21.0 | -0.5 | 18.8 | 19.9 |
| THOR4 | -18.7 | -18.9 | -0.1 | -17.6 | -18.0 | -0.4 | 36.9 | 35.7 |
| THOR5 | -17.5 | -17.8 | -0.2 | -16.3 | -16.5 | -0.2 | 53.5 | 56.1 |
| THOR8 | -15.6 | -15.8 | -0.2 | -14.3 | -14.7 | -0.4 | 65.2 | 72.2 |
| THOR16 | -12.9 | -13.1 | -0.2 | -11.5 | -11.8 | -0.3 | 146.9 | 140.4 |
| THOR44 | -8.2 | -8.5 | -0.2 | -6.9 | -7.2 | -0.3 | 422.8 | 405.5 |
| THOR56 | -6.4 | -6.7 | -0.3 | -5.1 | -5.5 | -0.4 | 520.5 | 587.4 |
| THOR25x4 | -10.3 | -10.6 | -0.3 | -9.3 | -10.1 | -0.8 | 222.1 | 200.6 |
| THOR100 | -2.5 | -3.2 | -0.8 | -1.3 | -2.2 | -1.0 | 941.3 | 915.1 |
