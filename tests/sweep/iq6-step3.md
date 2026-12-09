# IQ#6 step 3: judging the trial decoders' text

Code review 2026-12-07, stage 9 item 2, step 3 (2026-12-08). Step 2 is in
`iq6-step2.md`.

## What changed

- **The judge** (`sigid/trials.cxx`, `judged`). Two measures of a decoder's
  text:
  - *Share*: as in step 2, the share of the characters in words shaped as
    an operator types them. Control characters (but tab and line ends) and
    characters past 126 are now junk: an Olivia decoder on noise prints
    many, and they used to part its junk into short clean "words" (the 0.54
    on noise in step 2 was that).
  - *Evidence*: what a station sends and junk hardly ever makes. A callsign
    seen twice 2 points (once 0.5), CQ, DE, PSE, QTH, 73, RST, a locator 1
    (lower-case "de" 0.5), a common English or radio word of 4 letters or
    more 1 (3 letters 0.5), each counted once. The word list
    (`sigid/trial_words.inc`, 516 words) was written without the test
    texts; "quick brown fox jumps lazy dog" are not in it.
  - A winner needs one of: evidence 2 and share 0.6; evidence 3.5 and share
    0.35 (a weak signal: `+(NACKC2RGW PSE K. THE`); or share 0.8 over 40
    characters and 8 words without evidence (an operator who writes in
    another language). With evidence, the share is taken with words parted
    at control characters, each counted as junk: an Olivia decoder's junk
    before it locks is glued to the first word (`\x08FHB\x18CQ CQ de`).
    Without evidence it is not parted: parted there, MFSK junk reads as
    words (0.9 over 24 characters on noise).
  - No other decoder may come close: within 0.3 of the share and 1.5 of the
    evidence.
- **More time for a promising trial.** At the time limit, a trial whose
  leading decoder reads well (share 0.6 over 8 characters or more, every
  other 0.3 below) but has not shown enough runs half as long again, once,
  up to 135 s; it is decided as soon as it can be.
- **The winner keeps decoding** its signal for as long as SigID keeps it
  (`SigIdTrials::stations()`, at most 4 in the program, beside the 6 trial
  decoders; its text is kept to 8 KB). It follows SigID's track, or a
  renumbered track where it listens that SigID names as its mode or as a
  group holding it, and stops after 20 s without (log: "SigID: stopped
  decoding ..."). Step 4 shows the text in the Heard list.
- `sigid_scan --judge TEXT`; `--trials` prints a `"kept"` line per winner
  still decoding at the end of a file. ctest `sigid_trials` checks nine
  texts through the judge and that each winner goes on decoding.

## How it was measured

On prometheus (Ubuntu, GCC, Release), `sigid_scan --trials --candidates`,
and step 2's build from its commit on the same files for comparison:

1. Plain noise: 60 recordings of 128 s (30 more seeds than step 2), ten
   look-alike groups forced at 1500 Hz on each: 600 trials.
2. The SigID corpus's look-alike files, four noise sets, as in step 2.
3. Long signals, 120 s at 1500 Hz with 4 s of noise either side:
   - step 2's 16 modes x 4 S/N with the sweep text (64 files), and
   - the same 16 modes x 5 S/N (+10, 0, -5, -10, -14 dB in 2500 Hz) x
     three other texts, each with its own noise seed (240 files): an
     English rag-chew in lower case, a QSO in German, and one in capitals
     with RST and "TNX FER CALL OM".

## Results

**Wrong verdicts: none.** **Plain noise, 600 trials: no winner.** The
highest evidence any decoder reached on noise was 1.0 (2 needed); the
highest share over 40 characters 0.35 (0.8 needed without evidence). Step
2's margin was 0.54 against 0.7.

Corpus: the same as step 2 (right 15 / 21 / 18 / 19, wrong 0 in clean /
awgn10 / awgn3 / awgn0).

Long signals, right verdicts: step 3 131 of 304 files, step 2 125. Cell =
right / files and the median seconds from the start of the file (4 s of
noise first); `sigid`: SigID named it itself, `none`: trials, no winner,
`-`: SigID never had it as these look-alikes.

Three new texts (3 files a cell), step 3:

| mode | +10 | 0 | -5 | -10 | -14 |
|---|---|---|---|---|---|
| Cont-64/1K | sigid, - | 1/3 48 s | none | - | - |
| Cont-64/500 | 3/3 55 s | 2/3 51 s | 2/3 63 s | none, - | - |
| DOMEXM | 3/3 44 s | 3/3 43 s | 3/3 39 s | 3/3 47 s | 1/3 96 s |
| MFSK128 | 3/3 12 s | 3/3 12 s | - | - | - |
| MFSK128L | 3/3 37 s | none | none | none | - |
| MFSK16 | 3/3 19 s | 3/3 19 s | 3/3 20 s | 3/3 30 s | - |
| MFSK64 | 3/3 13 s | 3/3 13 s | 1/3 25 s | - | - |
| MFSK64L | 3/3 30 s | 3/3 38 s | 1/3 57 s | none | - |
| OLIVIA-64/1K | 3/3 42 s | 2/3 43 s | none | - | - |
| OLIVIA-64/500 | 3/3 71 s | 3/3 89 s | 3/3 84 s | none | - |
| OLIVIA-8/125 | 3/3 50 s | 3/3 50 s | 3/3 51 s | 3/3 50 s | 1/3 51 s |
| THOR4 / DOMEX4 | sigid | sigid | - | 3/3 40 s / 26 s | none |
| THORM | 3/3 60 s | 3/3 60 s | 2/3 67 s | 1/3 113 s | - |

(Cont-16/250 and Cont-8/125: SigID names them itself or never has them.)

Against step 2's judge on the same 304 files:

- Better: MFSK64L at 0 dB 3/3 (step 2 0/3), at +10 3/3 (2/3), at -5 1/3
  (0/3), and at 0 dB on the sweep text; MFSK128L at +10 3/3 (1/3); Olivia
  64/1K at +10 3/3 (2/3); Olivia 64/500 at -5 3/3 (2/3). Faster: Olivia
  8/125 50 s (58), THOR Micro 60 s (68), DominoEX Micro at -5 56 s (71).
- Worse, 4 files: THOR Micro at -10 dB (sweep text, and one of three new),
  Olivia 64/500 at -5 dB (sweep text), Olivia 8/125 at -14 dB (one of
  three). Each is a short text with at most 1 point of evidence: `' jumps
  over'`, `E K.the quick brown fox jumps`, `abend lieber Freund, da` (20
  characters of German). Step 2 named them on 12 to 24 characters; that
  is the margin on noise step 3 was to widen (noise reaches 0.63 share over
  24 to 30 characters). Three of the four trials started late and were
  still running when the 128 s file ended, which an operator's station
  would not do.

CPU (SigID, its trials and the kept winners, one core of prometheus): 3.8 %
of real time averaged over the long files, 14 % at most (MFSK128 at 0 dB:
the kept MFSK128 decoder runs on for a minute after its verdict).

## What it shows

- Evidence is what tells text from junk: noise never reached half of what a
  verdict needs, and the right decoder usually has it as soon as the first
  CQ and callsign are through.
- The word shape share alone is safe only over long texts (40 characters);
  that is what non-English operators get, so they are named later.
- As in step 2, below 0 dB SigID's detection, not the judge, is the limit
  for the wide modes (Olivia/Contestia 64-tone, MFSK64/128 and L).

## Left open

- Step 4: show each kept winner's text in the Heard list
  (`SigIdTrials::stations()`; the engine does not send it yet).
- SigID's tracking of weak, wide signals (as in step 2).
- Not measured: a slower PC; IQ sources in the engine (three wide SigIDs,
  each with its own trials, sharing the caps).

Scratch on prometheus: `~/sd-iq6s2` (`gen2.py`, `run3.sh`, `run2b.sh`,
`summ3.py`; `long3/`, `noise/`; results `s3-*.jsonl`, `out3/`; step 2's
build `build2/`, its results `out2b/`).
