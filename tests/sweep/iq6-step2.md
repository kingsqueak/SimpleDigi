# IQ#6 step 2: trial decoders for look-alikes SigID leaves undecided

Code review 2026-12-07, stage 9 item 2, step 2 (2026-12-08). Step 1 is in
`iq6.md`.

## What changed

- `sigid/trials.{h,cxx}`, `SigIdTrials`. Once a second, beside SigID: a
  signal SigID has left as "X or Y" for at least 6 s, with the same
  look-alikes for 3 calls running, in one of the three families Chris chose
  (Olivia / Contestia, MFSK, THOR / DominoEX), gets one real decoder per mode
  it may be, made by the host's registry (`ListenerContext::make_modem`).
  They are given the audio SigID already holds (up to 15 s of its 8 kHz
  ring, `SigId::recent_audio`) and then what it hears, squelch off, AFC on.
  The first pass is still SigID's own cheap check (`verify.cxx`); a trial
  that it settles first stops.
- The decoder's frequency: SigID's middle for Olivia and Contestia (their
  receiver searches); for MFSK, THOR and DominoEX the mode's comb of tones
  fitted to the last 8 s of audio within 1.5 tones of it (`tone_centre`).
  SigID's middle of MFSK16 at -5 dB was 11 Hz off, where MFSK16 copies
  nothing.
- Judging (`judge_text`, a first cut; step 3 is the real judge): the share
  of the characters (spaces and control characters aside) that lie in words
  an operator would type: letters in one case or capitalised, 1 to 12 long,
  a vowel once 4 letters, no more than 4 consonants running; or a callsign,
  locator, or number with a unit. Letters alone are not enough: a varicode
  decoder's junk is mostly common letters (THOR Micro read as DominoEX
  scored 0.98 as plain text share, 0.04 as words). A letter alone counts
  only as a, I or k, and a word with no vowel only in capitals (QTH, RST) or
  as a lower-case ham abbreviation (tnx, hw, wx): THOR4 on plain noise gave
  "c gtm rn)a a j i Jxs", 0.71 before that rule. A winner has at least 12
  characters and 4 words of two or more, 0.7 or more, and leads every other
  decoder by 0.3.
  Verdict as soon as that holds and every decoder has 12 characters (or the
  leader has 36: a wrong Olivia or Contestia decoder may print nothing);
  otherwise at the time limit, 45 characters of the slowest mode plus 10 s,
  20 to 90 s.
- A winner: `SigId::settle()`, so the signal is named by that mode alone and
  tagged again (`rx.sigid` with the single name); SigID's own check no longer
  overrides it while the signal stays in the group. No winner: tried again
  after 120 s. Trials ride out SigID losing the track, moving it or naming it
  otherwise for 10 s (its track of a weak, wide Olivia breaks up and comes
  back under a new number every few seconds; the trial follows a track with
  the same look-alikes where its decoders listen).
- At most 6 trial decoders at once in the whole program. Setting
  `modem.sigid_trials` (on by default) on the SigID page; the engine's log
  says how each was decided.
- `sigid_scan --trials`, `--trial-at HZ:MODE,...`, `--trial-squelch L`;
  ctest `sigid_trials` (tests/sigid/trials_check.py); engine_image checks
  MFSK16 at 0 dB through the engine.

## How it was measured

On prometheus (Ubuntu, GCC, Release), `sigid_scan --trials --candidates`:

1. The SigID corpus's look-alike files (72 per noise set: every Olivia,
   Contestia, MFSK, THOR and DominoEX mode), 18 to 61 s each. At the end of
   a file the trials still running are judged on what they have.
2. Long signals: 16 modes SigID leaves undecided, sent by
   `modem_decode tx` at 1500 Hz with the sweep's text, about 2 minutes (the
   fast MFSK modes 37 to 119 s), in white noise at +10, 0, -5 and -10 dB
   (S/N in 2500 Hz as `tests/sweep.py`), 4 s of noise either side.
3. Plain noise: 30 recordings of 128 s (different seeds), ten look-alike
   groups forced at 1500 Hz on each with `--trial-at`: 300 trials, for wrong
   calls on noise.

Before the trials, SigID left 11 to 14 of the 72 corpus files as "X or Y" in
each noise set.

## Results

**Wrong verdicts: none** in all runs below (and none in the earlier,
looser versions of the judge on the corpus).

Corpus, verdicts right / wrong (each file can have more than one trial):

| set | right | wrong | no winner |
|---|---|---|---|
| clean | 15 | 0 | 5 |
| awgn10 | 21 | 0 | 6 |
| awgn3 | 18 | 0 | 7 |
| awgn0 | 19 | 0 | 8 |

The no-winner cases are slow Olivia/Contestia (64/500, 64/1K, 8/125) in
files of about 20 s, where the decoders print a few characters at most, and
THOR4 at awgn3/0, and files SigID had put in the wrong group (Cont-4/2K as
Olivia 4/1K, MFSK64L as Olivia 32/1K).

Long signals, when the trials named the mode (seconds of audio from the
start of the signal, priming included):

| mode | +10 dB | 0 dB | -5 dB | -10 dB |
|---|---|---|---|---|
| Cont-16/250 | SigID | SigID | not found | 23 s |
| Cont-64/1K | 33 s | 31 s | no winner | not found |
| Cont-64/500 | 59 s | 59 s | 60 s | not found |
| Cont-8/125 | SigID | SigID | not found | not found |
| DOMEX4 | SigID | SigID | not found | 26 s |
| DOMEXM | 43 s | 37 s | 71 s | 46 s |
| MFSK128 | 12 s | 13 s | not found | not found |
| MFSK128L | not found | no winner | no winner | no winner |
| MFSK16 | 26 s | 19 s | 19 s | 19 s |
| MFSK64 | 14 s | 12 s | no winner | not found |
| MFSK64L | 25 s | not found | not found | no winner |
| OLIVIA-64/1K | 34 s | 33 s | no winner | not found |
| OLIVIA-64/500 | 76 s | 63 s | 121 s | no winner |
| OLIVIA-8/125 | 54 s | 42 s | 46 s | 54 s |
| THOR4 | SigID | SigID | not found | 38 s |
| THORM | 61 s | 61 s | 61 s | 94 s |

"SigID": SigID settled it itself (its check, or a plain name). "not found":
SigID never had the signal as these look-alikes for long (track lost, or
named as another family). "no winner": trials ran and decided nothing.
Every "no winner" here is a signal SigID had put in the wrong group (MFSK64
at -5 dB as Olivia 4/1K, MFSK128L as Olivia 8/1K or 4/250, Olivia-64/1K at
-5 dB as Olivia 4/500 or DominoEX 16): the right decoder was never among
the trials, and none of the wrong ones read as text (best 0.22).

Plain noise, 300 forced trials: **no winner**. The highest word share of a
decoder with 12 characters or more was 0.54, against 0.7 needed; most are
0.00 to 0.20. (Before the lone-letter and no-vowel rules one THOR4 trial on
one noise recording won with 0.71: that is the margin step 3 has to widen.)

CPU (sigid_scan, SigID and its trials together, one core of prometheus): 4.1
% of real time averaged over the long files, 11.5 % at most (Olivia 64/1K
trials, 2 Olivia receivers). Six decoders at once is the cap.

## What it shows

- Trials settle what SigID's own check cannot: MFSK16 from Contestia 16/250
  at every S/N tried, MFSK64 from MFSK64L, the slow Olivias and Contestias,
  THOR Micro from DominoEX Micro, down to -10 dB where SigID keeps the
  signal. The time is the decoders' own: 12 to 25 s for MFSK, 30 to 60 s for
  Olivia/Contestia 64-tone and 8/125, about 60 s for THOR Micro.
- Below 0 dB **SigID's detection is the limit**, as the plan expected: its
  track of a weak, wide signal breaks up, or it names the wrong family, and
  no trial starts with the right decoder.
- Word shape is enough for a first cut: no wrong verdict and no winner on
  noise, but the margin on noise is narrow (0.54 against 0.7). The
  minimum of 12 characters and 4 words is what lets THOR Micro (12
  characters in 60 s) be named at all.

## Left open

- Step 3, the judge: callsigns, CQ/DE, RST and common words; Contestia sends
  capitals only. Measure as the plan says (right mode, time, wrong calls on
  noise, S/N down to each decoder's limit), with more trials than the one
  noise seed per cell here.
- The winner stops with the others; step 3 keeps it running, step 4 shows
  its text in the Heard list.
- SigID's tracking of weak, wide signals (Olivia 64-tone, MFSK64/128L below
  0 dB): the track splits and is renumbered, and the family is misnamed.
  SigID's own work, not the trials'.
- THOR4 / DOMEX4 in short corpus files: no winner in 15 to 20 s.
- Not measured: a slower PC (the plan asks about Windows), and IQ sources
  in the engine (three wide SigIDs, each with its own trials, sharing the
  cap of six).
