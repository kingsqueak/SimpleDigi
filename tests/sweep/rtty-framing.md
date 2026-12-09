# IQ#9: an RTTY receiver that finds whole characters

Code review 2026-12-07, stage 9 item 4, the fourth piece (vault:
`Projects/SimpleDigi/Code review 2026-12-07.md`, "Stage 9"). Measured
2026-12-09 on prometheus (Linux x86_64, GCC, Release) with `tests/sweep.py`,
RTTY 45.45 baud 170 Hz unless said, seed 1. S/N is in 2500 Hz; lower is
better. "Before" is fldigi's receiver, which the new build gives with the
setting `rtty_framing` off: the same figures to 0.05 dB (plain noise,
16 trials). Figures in `rtty-framing.json`.

## What changed

`modems/rtty/rtty_framer.{h,cxx}`, used from `rtty::rx_process` when
`rtty_framing` is on (the default):

- fldigi decided each sample mark or space, waited for a clean
  mark-to-space edge whose straddle looked right, and read each bit from one
  hard sample at its middle. A noise spike on the edge started a character
  in the wrong place and the next ones were read out of step.
- Now the soft level (fldigi's "optimal ATC" figure, mark positive) is taken
  eight times a bit and a Viterbi search finds the most likely run of frames
  through it. States: each step of the start bit, of each data bit as mark
  and as space, of the stop bit, and one idle state for steady mark between
  characters. A step adds its level, weighted sin² across the bit (the
  middle counts most), with the sign the state expects; a data bit takes
  whichever value fits. A stop bit may end from 7/8 of a bit, so a station
  sending 1 stop bit (or slightly fast) stays in step with 1.5 set; idle may
  be any length.
- A character is decided half a frame after its stop bit begins (about
  80 ms at 45.45 baud): the best path's state that far back is looked at,
  once per step, so nothing comes out twice.
- AFC: the reading is the mark tone's phase turn summed over the middle half
  of the decided stop bit. fldigi drops a reading past half the baud
  (26 Hz at 45.45); this one is right that far off, so it is taken at that
  limit instead. It moves the frequency only when the stop bit's own tone
  has at least twice the other's power, so the frames the search finds in
  noise after a station stops do not walk it away (without this the
  decoder ended 3 to 6 Hz off after a station; now 2 to 3, fldigi 1 to 2).
- The S/N meter (both receivers): fldigi added 1e-8 to each power and took
  noise under 1e-6 for an empty spectrum, which is noise near −50 dBFS. On
  quieter input the meter read 5.3 whatever it heard, just over the default
  squelch of 5, and noise printed (IQ#1, left from stage 8). Now 1e-30 and
  1e-25: only true silence.

## Results

| Channel | Trials | Before 50 % / 90 % | After 50 % / 90 % | Gain 50 % / 90 % |
|---|---|---|---|---|
| White noise | 16 | −10.4 / −7.5 | −11.5 / −8.4 | 1.1 / 0.9 |
| Fading moderate | 16 | −8.1 / +0.5 | −9.3 / −2.0 | 1.2 / 2.5 |
| Fading poor | 16 | −8.3 / +0.5 | −9.6 / −2.4 | 1.4 / 2.9 |
| Drift 60 Hz/min | 16 | −10.2 / −7.4 | −11.5 / −8.2 | 1.3 / 0.8 |
| 30 Hz off tune | 16 | +0.1 / +7.1 | −3.5 / +6.7 | 3.5 / 0.4 (spread 1.8) |
| RTTY +6 dB 250 Hz away | 16 | −10.4 / −7.4 | −11.6 / −8.2 | 1.3 / 0.8 |
| IQ 48 kHz | 8 | −10.2 / −7.5 | −11.3 / −8.4 | 1.2 / 0.9 |
| −60 dBFS, 16-bit | 8 | −10.4 / −7.5 | −11.5 / −8.3 | 1.0 / 0.9 |
| 75 baud | 8 | −8.3 / −5.2 | −9.7 / −6.3 | 1.3 / 1.1 |

Ideal non-coherent FSK with perfect timing reaches 50 % (7 bits a
character right half the time) near −12.0 dB here, so white noise is now
within about 0.5 dB of it; the gain left is in fading.

First character at the 90 % point: 1.1 s (was 1.0), the half frame of
decision delay. Clean copy 100 % (fading 99 %, as before).

**False text** (noise alone, squelch on at 5): 6.0 a minute (was 2.0). The
search finds frames in noise more readily than fldigi's edge test. A gate
that let text through only while most of the last few frames had a space
start bit and a mark stop bit brought it to 2.5, at no cost in white noise
but 0.4 dB at 50 % in fading and the first characters of each over (held
characters released when the gate opened let the noise back to 5.5). Left
out: false text is the squelch's to keep out, and RTTY's is still far below
MFSK's or DominoEX's. In 10 minutes of noise at −20 dBFS: 63 characters,
fldigi's 13. At −60 dBFS 16-bit, before the meter fix 284 a minute (fldigi's
117), after it 5.0 (fldigi's 1.8 to 2.0).

A steady carrier 6 dB over the station 120 Hz away (35 Hz outside the mark
tone) defeats both receivers (clean copy 3 % and 0 %): the AFC follows the
carrier. Not changed here.

## Tried and not kept

All at 8 trials, white noise and moderate fading, 50 %:

- Weights across the bit: flat, the middle quarter only, the middle half,
  sin: within 0.3 dB of sin²; the middle quarter lost 0.4.
- Soft level: square-law (mark² − space²), linear (mark − space), square-law
  over the noise floor: the same in white noise; in fading 0.1 to 0.4 dB
  worse at 50 % and 1.9 dB at 90 %. fldigi's ATC kept.
- Decision delay a third, a half, one and two frames: the same.
- The mark/space filter's width factor (fldigi 1.4) at 1.0, 1.2, 1.7: the
  same or worse.
- A gate on each frame's own start and stop levels: 0.3 to 1.9 dB lost for
  little less false text.

## Not done

- The signal browser's RTTY channels (`view_rtty`) still use fldigi's
  receiver.
- On air (Chris's).
