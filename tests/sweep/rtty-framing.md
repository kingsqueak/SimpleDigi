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

## The signal browser (2026-12-09)

Each channel of the RTTY signal browser (`view_rtty::rx_process`) now reads
its characters with the same receiver, under the same setting. The framer
hears a channel from when it opens, so it is in step when the channel starts
to decode, and starts again when the channel takes a new station. fldigi's
receiver still runs beside it, printing nothing, for how steady the bits are
(`steady()`, part of the browser's gate); the gate is otherwise unchanged.
The AFC reads the decided stop bit as the decoder does (taken at half the
baud past that, moved only when the stop bit is in its own tone), for every
character found, shown or not, as fldigi's reading was.

`tests/sweep.py --browser`, prometheus, seed 1; before is the same build with
`rtty_framing=0`. Figures in `rtty-browser.json`.

| Channel | Trials | Before 50 % / 90 % | After 50 % / 90 % | Gain 50 % / 90 % |
|---|---|---|---|---|
| White noise | 16 | −10.2 / −6.4 | −11.3 / −7.3 | 1.1 / 0.9 |
| RTTY +6 dB 250 Hz away | 16 | −10.2 / −6.1 | −11.3 / −7.1 | 1.1 / 1.0 |
| 75 baud | 8 | about −8.0 / – | about −9.3 / – | 1.3 / – |
| Moderate fading | 16 | – / – | – / – | see below |

No false text from noise, before or after. 75 baud: the browser's row never
holds 90 % (it dips at some strong levels, before and after alike), so the
fit's figures are read off the copy curve instead. Moderate fading: the
browser's row never reaches 50 % at any level, before or after (it tops
out at 54 % before, 60 % after, at −5 dB, and settles at 41 to 42 % over
+10 dB); below 0 dB the new receiver copies more at every level (−10 dB:
27 % to 36 %; −6 dB: 49 % to 57 %). Both receivers settle at the same level, so
what loses more than half of a strong fading station is elsewhere in the
browser (its gate or hold, most likely; not looked into).

`tests/rtty_scan_check.py`, Mac, before and after: a lone station 12 dB
under the noise 40 and 37 % of its text (two seeds) to 51 and 50 %; 9 dB
under 81 and 73 % to 86 and 84 %; 6 dB under 97 and 94 % to 98 and 95 %.
Six other modes and a carrier 5 dB under the noise now print one row of
8 characters near Olivia (was none; the limit is 60): fldigi's receiver
needed a clean edge the noise-like signal seldom gave.

### The browser in fading (2026-12-09)

What held back a strong fading station was the gate's test that the signal
is keyed as RTTY is (`keyed()`): the correlation of the mark and the space
filter's power over the last 2 s, near −1 when one tone or the other is on.
Fading moves both tones up and down together over a second or so, which
reads as the two going the same way: at +20 dB in moderate fading the
correlation wandered from −0.6 to −0.25 against a limit of −0.45, and the
gate stayed shut through half the text. The station's tones, the hold, the
steadiness of the bits and the receiver's own levels (ATC) all followed the
fades; neither a squelch level nor an AGC was at fault.

Now each power is taken less its own mean over the last 0.25 s
(`VRTTY_KEYMEAN_S`, in `key_add()`) before the correlation: the keying,
a bit or a few long, stays; the fading, far slower, goes. On a steady
station the figure is what it was (median −0.50 at 9 dB under the noise,
−0.31 at 12 dB under, −0.88 at 10 dB over), so the limits stand.

`sweep.py --browser`, prometheus, seed 1, both with `rtty_framing` on;
before is `36adf93`. Copy of the text by S/N:

| Channel | −9 dB | −3 dB | 0 dB | +10 dB | +30 dB | 50 % |
|---|---|---|---|---|---|---|
| Moderate fading, before | 43 % | 57 % | 50 % | 43 % | 42 % | – |
| Moderate fading, after | 44 % | 72 % | 78 % | 79 % | 78 % | −8.2 dB |
| Poor fading, before | 44 % | 37 % | 28 % | 18 % | 17 % | – |
| Poor fading, after | 47 % | 69 % | 70 % | 63 % | 61 % | −8.4 dB |

White noise, the neighbour and 75 baud: the same figures as before to
0.1 dB; no false text in any. `tests/rtty_scan_check.py`: everything as
before, and the six other modes at 5 dB under the noise print nothing again
(8 characters before). Figures in `rtty-browser.json`, the `keyed_` runs.

What a fading station still loses in the browser (the decoder copies 90 %
at −2 dB in moderate fading): the first two or three seconds while a channel
finds it, and the gate's tail test (`VRTTY_TAIL`) in the deepest fades;
in poor fading the copy also falls a little above 0 dB, not looked into.

## Not done

- The browser in fading still copies less than the decoder (above).
- On air (Chris's).
