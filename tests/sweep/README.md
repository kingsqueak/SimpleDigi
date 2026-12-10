# Sensitivity sweep and its baseline

`tests/sweep.py` measures how weak a signal each mode decodes. It is the
yardstick for decoding changes (code review 2026-12-07, stages 7 to 9): a
change to a decoder is kept only if the sweep shows it gains and loses
nothing elsewhere. The corpus test (`tests/check.py`) has four noise levels
only, too coarse to show a gain under a few dB; the sweep goes in 1 dB steps
with many trials.

## What it does

For each mode:

1. `modem_decode tx` sends a fixed text of 110 characters at 1500 Hz.
2. The transmission is put into white noise: 3 s of noise, the signal, 3 s
   more. Each trial has its own noise from a fixed seed, so a rerun on the
   same machine gives the same figures. The same trial's noise is used at
   every S/N (only its level changes), which keeps the curves smooth.
3. The mix is scaled to an RMS of −20 dBFS (as a receiver's AGC would hold
   it) and written as a float WAV.
4. `modem_decode rx` decodes it with the app's defaults (squelch on at
   level 5 and waiting for a signal, AFC on) and the mode's usual flush, and the text is scored as
   `check.py` scores it (longest matching blocks; case ignored for modes
   that have only capitals).

First every 5 dB from +30 dB down with 4 trials, to find where the mode stops
decoding; then every 1 dB across that edge with the full number of trials
(16 for the baseline).

**S/N** is the signal's power over the noise's power in 2500 Hz, the usual
amateur figure (WSJT-X's). It is not Eb/N0: a narrow mode and a wide one at
the same S/N have the same signal and noise in the receiver.

## The figures

| Column | Meaning |
|---|---|
| S/N 50 %, 90 % | the S/N at which, on average over the trials, half and nine tenths of the text's characters come out right (linear between the 1 dB points, read from the top down) |
| ± | the spread of that figure: one standard deviation from 200 bootstrap resamples of the trials |
| Clean | the share of the text decoded with no noise at all |
| False/min | characters printed per minute from noise alone (no signal), squelch as above |
| First char at 90 % | seconds from the start of the signal to the first three correct characters in a row, median over the trials, at the first 1 dB point at or above the 90 % figure |
| No noise | the same with no noise |

A `-` in S/N 90 % means the mode never reached 90 % even at +30 dB. `<N`
means it was still above the mark at the lowest S/N tried.

Hell has no text stream: it is scored by reading the raster back
(`modem_decode -ocr`), so it has no first-character time, and its "false"
figure is what the reader makes of noise (Hell prints the noise it hears;
there is no squelch to close).

## Running it

```bash
python3 tests/sweep.py --decoder build/modem_decode --trials 16 \
    --out /tmp/new.json --table /tmp/new.md --compare tests/sweep/awgn.json
```

`--modes BPSK31,QPSK31` for some modes only. Every mode at 16 trials takes
about 27 minutes on the Mac Studio (12 cores; about 50,000 decodes, JTTY's
the slowest at 1 to 2.5 s each).
It needs numpy.

`--compare` prints each mode's figures against the earlier file and marks
(`*`) and fails on a change larger than twice the combined spread and at
least 0.5 dB. A change meant to gain should show `*` on the modes it was
meant for, negative (lower S/N is better), and none elsewhere.

### Channel options

All off for the baseline; any can be combined.

| Option | What |
|---|---|
| `--fading good\|moderate\|poor\|flutter` | two-path Watterson fading, CCIR/ITU-R F.1487 (0.5 ms 0.1 Hz, 1 ms 0.5 Hz, 2 ms 1 Hz, 0.5 ms 10 Hz) |
| `--offset HZ` | the signal sent HZ away from where the decoder is set (tests AFC) |
| `--drift HZ` | the signal drifting HZ per minute |
| `--carrier HZ:DB` | a steady carrier HZ from the signal, DB relative to its power |
| `--qrm HZ:DB` | another transmission of the same mode with other text, HZ away |
| `--impulses N:DB` | N clicks a second (0.5 ms noise bursts), DB relative to the signal |
| `--impulse-us US` | each click US µs long instead (at least one sample; with `--iq`, white across the whole stream) |
| `--level DB` | the mix's RMS in dBFS: −40, −60, −80 for the low-level tests |
| `--int16` | the mix rounded to 16 bits, as a sound card delivers it |
| `--iq RATE` | see below |
| `--browser` | score the signal browser's row instead of the decoder's text: the scanner's rows (`modem_decode -scanclear`, its `scan` lines), the one within 30 Hz of the signal (and of where it drifted to) that copies most; every other row's characters count as false. No first-character time. For modes with a scanner (PSK, RTTY, CW) |
| `--args '...'` | more `modem_decode rx` options, e.g. `'-sql 30'`, `'-noafc'` or `'-nolift'` (with `--iq`) |
| `--tx-args '...'` | more `modem_decode tx` options, e.g. `'-set DOMINOEX_FEC=1'` (give the same `-set` in `--args`) |

Write a value that starts with a dash as `--args=-nolift`; a value with a
space in it (`--args '-nosql -nolift'`) works either way.

### The IQ path

`--iq 48000` (any multiple of 16 kHz) makes a wideband complex stream instead
of 8 kHz audio: the signal at RF offset dial + audio frequency, complex white
noise across the whole stream at the same S/N in 2500 Hz. `modem_decode -iq`
puts it through the engine's own `IqDecimator` and `IqChannel`
(`engine/iq.cxx`) and hands the channel's audio to the modem in 512-sample
blocks, as `Host::iq_block` and `Host::block` do. `--iq-dial` (default
−2000 Hz) is the decoder channel's dial and `--iq-shift` (default 0) the
window's centre, both from the stream's centre. `--iq-tone HZ:DB[:MS]`
adds a carrier HZ from the stream's centre, DB relative to the signal,
keyed on and off every MS ms with hard edges if MS is given (a strong
station outside the channel, for the filters' stopbands and the noise
blanker). `--iq-nb DB` turns the engine's noise blanker on at DB
(`modem_decode -iqnb`, `engine/iq.h` `IqBlanker`).

Measured at baseline: the IQ path lands within 0.3 dB of the audio path for
the six modes tried (BPSK31, QPSK31, OLIVIA-8/500, RTTY, CW, MT63-1KL), so the IQ chain in itself neither gains nor loses (as both
IQ surveys expected).

Recorded IQ can be decoded the same way, without the sweep:

```bash
build/modem_decode rx BPSK31 1500 rec.wav -iq -2000            # 2-channel WAV, I then Q
build/modem_decode rx BPSK31 1500 rec.cf32 -iq -2000 -iqraw 192000   # raw complex float32
```

What this does not cover: the host's other paths around the main decoder
(the wide RSID and SigID channels, the scanners, `FloorGain`) and a second
decoder's channel. Replaying IQ through the whole engine (`audio.open` of a
file as an IQ source) is not built yet; stage 9's changes to the host will
need it.

### The noise figure

With `--iq`, `modem_decode` also measures the noise across the whole 9 kHz
window and gives it to the squelches, as the engine does with an IQ source
(`engine/iq.h` `IqNoise`, stage 9); with audio the noise comes from the
audio itself. `--args '-set SquelchSignal=0'` turns off the squelch's wait
for a signal.

### The level lift

With `--iq`, `modem_decode` raises the quiet channel to the level the modems
were made for, as the engine does with an IQ source (`host/level_lift.h`,
stage 8): noise under −23 dBFS is brought up to it, but its loudest moments
never past −10 dBFS. Audio (no `--iq`) is never lifted, as a sound card's
is not. `--iq 48000 --level -80` measures the lift, and adding
`--args=-nolift` measures a modem's own behaviour at that level.

## The baseline

| File | What |
|---|---|
| `awgn.json`, `awgn.md` | **the baseline**: white noise only, audio path, −20 dBFS, 16 trials, seed 1, with stage 8's decoding changes and stage 9's squelch (item 1); MT63 measured again 2026-12-08 with its own random generator; CW 2026-12-09 with its narrow filter (stage 9 item 4) |
| `awgn-stage8.json`, `awgn-stage8.md` | the same before stage 9: commit `bf1ba74` |
| `awgn-stage7.json`, `awgn-stage7.md` | the same before stage 8: commit `9275ec1` (`80ef8b3` and the code review's stages 1 to 6) |
| `stage8.md` | stage 8's changes, each against the stage 7 figures: what was kept, what was dropped and why |
| `stage9.md` | stage 9's changes against the stage 8 figures: the noise figure and the squelch that waits for a signal (item 1), what was left out and why |
| `iq6.md` | stage 9 item 2 step 1 (IQ#6): decoders 1 and up on channels of their own with a passband to suit the mode, against the whole 4 kHz channel; clean, a station 40 dB up 1 kHz away, drift |
| `iq7.md` | stage 9 item 3 (IQ#7, IQ#17): the noise blanker on the IQ stream (plain noise, clicks, bursts, a keyed station) and the deeper IQ stopbands (a station 90 dB up just past each filter's edge) |
| `cw-narrow.md`, `cw-narrow.json` | stage 9 item 4 (IQ#11): the CW decoder's narrow filter that finds the station and follows its speed, at 12 to 35 WPM, tuned off, drifting, fading, beside another station or a carrier, quiet and IQ; why three quarters of a dot and the search's following (the JSON: 18 WPM, prometheus) |
| `rtty-framing.md`, `rtty-framing.json` | stage 9 item 4 (IQ#9): the RTTY receiver that finds whole characters, against fldigi's: white noise, fading, drift, tuned off, a neighbour, IQ, quiet 16-bit, 75 baud; false text and the gate left out; the S/N meter's floor (the JSON: before and after, prometheus) |
| `rtty-browser.json` | the same receiver in the RTTY signal browser (`rtty-framing.md`, "The signal browser"): `sweep.py --browser`, white noise, a neighbour, 75 baud, fading, against `rtty_framing=0`; and the `keyed_` runs, the gate's keyed test with the fading taken out, against `36adf93`; prometheus |
| `coherent-bpsk.md`, `coherent-bpsk.json` | stage 9 item 4 (IQ#8): BPSK and PSK-R read against the station's carrier, against fldigi's symbol-to-symbol reading: white noise, fading, drift, tuned off, IQ; what was tried and left out (the JSON: before, after and setting off, prometheus) |
| `coherent-browser.json` | the same receiver in the PSK signal browser (`coherent-bpsk.md`, "The signal browser"): `sweep.py --browser`, BPSK and PSK-R, against `PSKcoherent=0`, prometheus |

Measured on macOS arm64. The JSON keeps each mode's whole curve (mean copy
and false characters at each S/N) as well as the figures. Compare a new
change with `awgn.json`; when a stage changes decoding, its sweep becomes
the new `awgn.json` and the old one is kept beside it.

### Reproducing it

- Same seed, same machine: the figures and curves come out identical
  (checked on six modes, 2026-12-07).
- Another seed (`--seed 2`, 2026-12-07): 288 of the 307 figures within
  0.5 dB of the baseline, median difference 0.08 dB, largest 2.8 dB.
  `--compare` marks five modes as moved beyond the spread: MFSK31, MFSK32,
  NAVTEX, PSK125C12 and 8PSK500 (their 90 % figures mostly; MFSK31 and
  NAVTEX 50 % by 0.6 dB). Their curves are bumpy, and 16 trials understate
  the spread there. For those modes, take a difference under 2 dB as noise,
  or measure with `--trials 48`.

### Measuring a change

Measure with the same seed as the baseline (the default, 1). Every trial
then has exactly the same noise as before, so a difference comes from the
change and not from the luck of the noise. Read the stated spread as how far
the figure itself is from the truth, which is what matters when comparing
modes with each other.

Linux (x86-64, GCC 15) and the Mac (arm64, Apple clang) decode the same
recording bit for bit the same (checked 2026-12-08 on MT63-1KS). If another
machine gives other figures, find where before allowing for it: make the same
recording on both and compare the files, then decode each file on both. A
difference in the recording is not the modem's.

**MT63** fills its interleaver and jams with random bits. They came from the
C library's `rand()`, which differs between glibc and Apple's libc, so the
same text made a different signal on Linux: MT63-1KS's 50 % point read
0.6 dB worse there, with the decoder bit for bit the same. MT63 now uses a
generator of its own (`std::minstd_rand`, restarted at each transmission),
the same everywhere; its rows in `awgn.json` were measured again with it
(the file's `remeasured`), and Linux gives the same figures and curves. The
fill alone moved MT63's figures by up to 0.9 dB: an MT63 figure holds for
this one fill, and a change to MT63's transmitter can move it by that much
with no change in decoding.

**Olivia and Contestia** still take their phase turns from `rand()`, so their
signal differs between Linux and the Mac. Measured with a generator of their
own, their figures moved 0.3 dB at most, but `psk_scan`'s check that an
Olivia signal makes no false PSK rows failed with that phase pattern; they
are left as they were until the PSK browser is settled.
