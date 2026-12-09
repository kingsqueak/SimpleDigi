# IQ#13: the MFSK decoder finds the station's tones

Code review 2026-12-07, stage 9 item 4 (vault:
`Projects/SimpleDigi/Code review 2026-12-07.md`, "Stage 9"). Measured
2026-12-09 on prometheus (Linux x86_64, GCC, Release) with `tests/sweep.py`,
every MFSK mode, seed 1, **8 trials** at each S/N. S/N is in 2500 Hz;
lower is better. "Before" is the decoder as it was (fldigi's); the figures
are in `mfsk-search.json`.

## What changed

fldigi's MFSK decoder reads a station only when it is tuned within about a
quarter of the gap between two tones (MFSK16 4 Hz, MFSK4 1 Hz), and its AFC
pulls in only from there. Half a tone off, every symbol reads as its
neighbour and nothing prints. New, with **AFC on** (`modems/mfsk/mfsk_search.h`,
`.cxx`; `mfsk::search_step` in `mfsk.cxx`):

- Every symbol, the spectrum of that symbol's audio at an eighth of a
  tone's steps, across the mode's width and a **reach** either side of where
  the operator tuned: a quarter of the mode's width, at least two tones, at
  most 100 Hz (MFSK4 30 Hz, MFSK16 59, MFSK8 60, MFSK32 to MFSK128 100).
  The last 128 symbols are kept.
- The mode's **comb** (N tones a tone apart) is laid across their average
  at every step within the reach. A placement scores its N tones less one
  tone outside each end (otherwise a comb a tone off scores nearly as
  well). The best is taken when:
  - its tones stand 6 sigma above the noise (the noise: the median of the
    comb's own points symbol by symbol, over ln 2: each tone is silent in
    most symbols);
  - it beats its rivals (combs whole tones away, other peaks of the score)
    by 3 sigma of noise **and** by 0.8 of a mean tone's power (on a strong
    signal any small leak passes the noise test);
  - the comb looks in use: its end tones and three quarters of its tones a
    quarter as strong as its strong ones;
  - steady carriers are left out: a point whose quietest tenth of symbols
    is most of its mean, and a tone either side, counts as the comb's mean
    tone (a guard there as the noise).
- Two finds in a row (every 4 symbols) within a quarter tone of each other,
  more than 0.3 tone from the decoder, move it there. While the search keeps
  finding the station, AFC may not take the decoder more than a quarter
  tone from the find (a **leash**); 32 symbols without a find let it go.
- AFC off: no search, as before. The operator's tuning (`set_freq`) is the
  anchor; the decoder's own moves go round it.

Cost: about 1 % of a core per MFSK decoder (Mac Studio: 4.0 s of CPU per
300 s of audio for MFSK4 and MFSK8, 0.9 s without; MFSK16 2.4 against 0.8).

## Results

### Tuned off the station: 50 % copy, and clean copy (no noise)

| Mode | On tune | 6 Hz before | 6 Hz now | 12 Hz before | 12 Hz now | 25 Hz before | 25 Hz now | 50 Hz now |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| MFSK4 | −20.1 | nothing | −12.7 | nothing | −12.8 | nothing | −12.7 | (past reach) |
| MFSK8 | −16.2 | nothing | −9.8 | nothing | −9.7 | nothing | −9.2 | −9.7 |
| MFSK11 | −16.5 | nothing | −13.0 | nothing | −13.2 | nothing | −13.6 | (past reach) |
| MFSK16 | −15.4 | −13.1 | −13.1 | nothing | −11.6 | nothing | −12.0 | −11.3 |
| MFSK22 | −14.1 | −12.6 | −12.6 | nothing | −9.4 | nothing | −9.3 | −9.4 |
| MFSK31 | −12.8 | −12.6 | −12.6 | −10.1 | −11.8 | nothing | −11.5 | −12.2 |
| MFSK32 | −12.7 | −12.4 | −12.4 | −10.5 | −10.5 | nothing | −7.7 | −7.8 |
| MFSK64 | −9.8 | −9.5 | −9.5 | −9.1 | −9.1 | −7.3 | −7.3 | −3.7 (nothing) |
| MFSK128 | −6.7 | −6.7 | −6.6 | −6.6 | −6.6 | −6.3 | −6.5 | −5.7 (−4.4) |
| MFSK64L | −8.9 | −9.0 | −9.0 | −8.8 | −8.8 | −7.8 | −7.8 | not read (as before) |
| MFSK128L | −3.8 | −3.3 | −3.4 | −3.5 | −3.5 | −4.8 | −4.8 | −3.8 |

"nothing": no 50 % copy even at +30 dB (clean copy 7 to 19 %). Clean copy
with the search: 94 to 100 % (the first words go while it searches). The 6
and 50 Hz columns are from the build before the steady-carrier handling; at
12 and 25 Hz it gave the same figures as the final build.

- **On tune** the figures are unchanged in every mode, to 0.3 dB.
- **Weak stations off tune** need 4 to 8 dB more than on tune: which whole
  tone the comb sits on shows only in its two end tones, each sent one
  symbol in N (16 or 32). MFSK4 and MFSK8 are the slowest to be sure.
  Closing that needs the decoder itself: trial decoders a tone either side,
  compared by their Viterbi metric (not done).
- **MFSK64L and MFSK128L** fill their long interleavers with zeros: a short
  text is mostly the lowest tone and a few others, not a comb. The "in use"
  and "by a tone's power" tests keep the search from acting on them; it
  moved MFSK64L a tone off before they were added.
- **Noise alone**: 5 minutes, two seeds, MFSK4/8/16/31/64/128/11: no find.

### Fading, drift (station on tune)

Moderate fading: every mode within 0.1 dB at 50 %, within 0.3 dB at 90 %.
Drift 30 Hz a minute: MFSK11 now copies (−12.6 dB; nothing before), MFSK16's
90 % point −7.5 → −10.8, the rest unchanged; MFSK4 and MFSK8 copy that drift
neither way.

### A steady carrier as strong as the station, inside its width

Clean copy (no noise) and 50 % copy, before → now. 40 Hz above the middle /
60 Hz below it:

| Mode | +40 Hz before | +40 Hz now | −60 Hz before | −60 Hz now |
|---|---:|---:|---:|---:|
| MFSK4 | 100 % −9.9 | 79 % −14.4 | 79 % −19.3 | 79 % −19.3 |
| MFSK8 | 13 % | 39 % | 17 % | 9 % |
| MFSK11 | 75 % −10.9 | 63 % | 74 % −9.9 | 90 % −9.8 |
| MFSK16 | 100 % −11.9 | 100 % −11.9 | 100 % −10.3 | 91 % −10.3 |
| MFSK22 | 97 % −8.4 | 100 % −8.5 | 100 % −8.9 | 78 % −8.9 |
| MFSK31 | 100 % −5.0 | 95 % −7.4 | 21 % | 93 % −5.5 |
| MFSK32 | 100 % −7.2 | 100 % −7.0 | 100 % −5.6 | 94 % −6.7 |
| MFSK64 | 100 % −4.3 | 100 % −4.3 | 70 % +3.6 | 100 % −3.4 |
| MFSK128 | 55 % −0.5 | 95 % −0.6 | 100 % −1.2 | 98 % −1.3 |

Mixed: a carrier this strong spoils the old decoder too. The losses come
from fldigi's AFC, which the carrier drags off the station; the search then
pulls it back and each jump costs text. The leash helps on balance (without
it: MFSK16 at −60 Hz 55 %, MFSK31 at +40 Hz 78 %). With the carrier on one of
the station's tones the search still reads 2 to 4 Hz away from it (MFSK16,
MFSK22); 10 dB weaker, or 60 Hz off, under 1 Hz.

## What was dropped, and why

- Noise from the spectrum beside the comb: near the ends of the audio
  (sound card, radio filter, the decoder's Hilbert filter) it is quieter,
  and MFSK128 "found" stations in noise alone.
- The spread of each point over the symbols as the yardstick for rivals:
  it counts how unevenly the text uses the tones, which is not noise; no
  station was ever taken.
- Rivals half or three quarters of a tone away: the slopes of the right
  peak, not rivals; they held MFSK8 back long after the place was plain.
- Taking a carrier off each point (by median, then by quietest tenth): it
  pulled the reading 3 to 5 Hz away from the carrier.

## Tests

- New ctest `mfsk_search` (`tests/mfsk_search_check.py`): MFSK16 25 Hz off,
  MFSK4 12 Hz off, MFSK32 60 Hz off are found and copied (and copy nothing
  with AFC off); on tune it stays; a carrier inside the signal neither moves
  it nor costs copy against AFC off; noise alone moves nothing.
- Not done: on the air.
