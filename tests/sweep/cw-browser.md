# The CW signal browser: a narrow filter per channel

Code review 2026-12-07, stage 9 item 4, after the main decoder's narrow
filter (`cw-narrow.md`). Measured 2026-12-09 on prometheus (Linux x86_64,
GCC, Release) with `tests/sweep.py --browser` (new: it scores the browser's
row within 30 Hz of the signal; every other row's characters count as
false), CW only, seed 1, 8 trials. S/N is in 2500 Hz, the signal's average
power; lower is better. "Before" is the scanner at `4601fd0`.

## What changed

The scanner (`modems/cw/view_cw.{h,cxx}`) still finds signals with one
256-point Hann spectrum every 2 ms, but each channel now has a receiver of
its own:

- The audio mixed so its signal is at 0 Hz, through the same Hann window at
  the signal's own frequency (not the nearest 31 Hz bin), then a **narrow
  filter**: that output averaged over three quarters of a dot at the
  station's speed, and its magnitude smoothed over a third of a dot, as the
  main decoder's. Until the channel knows the speed: those of 30 WPM. The
  lengths change in a word space, and the dot and dash lengths measured are
  moved by what the new lengths add (0.4 frame a frame).
- **Following**: the turn of the signal's phase over 16 ms while the key is
  down (the Hann window keeps a carrier 60 Hz away some 35 dB down, so the
  phase method the main decoder dropped works here), half the way every
  0.5 s. The channel stays within 25 Hz of where it last read a character.
- **Starting**: 0.6 s of audio is kept and replayed into a new channel twice,
  first to measure the station's level and frequency, then to decode from
  its first dot with them. Before, the channel's peak built up during the
  replay, so the noise ahead of the first dot keyed it.
- **Squelches**: the setting (`VIEWER_cwsquelch`, 12 dB) still finds the
  signals in the spectrum. A channel keys at the setting less 5 dB over its
  narrow filter's noise, and a key-down counts only if it stood the setting
  less 4 dB high. The narrow filter's noise varies less than a bin's, so
  this is where the gain is: with the channels at the setting, the narrow
  filter gained only 1.4 to 3.4 dB.
- **Speed lock**: key-downs at the front that do not fit (noise before the
  station) are left out.
- **Noise channels**: a channel without a row is taken over by a signal
  four times stronger within two bins (two noise channels either side of a
  station kept it out for 8 s), starts again on a signal four times over its
  recent peak, and starts again (from up to 2 s back) when it has followed
  more than 8 Hz.
- **Carriers**: the key-click mask and the "top of its signal" test count
  only keyed neighbours, and a channel's noise is the quietest of the three
  bins around it. Before, a steady carrier 60 Hz away (6 dB over) hid the
  station altogether.

## Results

50 % / 90 % copy; clean is the share of the text with no noise.

| Channel | Before | Now | Clean before / now | Main decoder (`cw-narrow.md`) |
|---|---|---|---|---|
| 12 WPM | -6.1 / -4.3 | **-12.2** / -10.2 | 100 / 100 % | -11.5 / -9.5 |
| 18 WPM (`cw-browser.json`) | -6.0 / -4.3 | **-12.1** / -8.8 | 100 / 100 % | -11.5 / -8.9 |
| 25 WPM | -5.7 / -4.2 | **-11.6** / -8.3 | 100 / 100 % | -10.7 / -8.0 |
| 35 WPM | -5.8 / -3.8 | **-10.3** / -7.1 | 100 / 100 % | -9.4 / -5.3 |
| drifting 30 Hz a minute | -5.4 / -3.6 | **-11.9** / -9.0 | 100 / 100 % | -11.4 / -9.1 |
| drifting 60 Hz a minute | -4.8 / +2.2 | **-12.4** / -9.6 | 96 / 100 % | |
| another CW station, same power, 80 Hz away | -6.0 / -4.3 | **-12.1** / -8.9 | 100 / 100 % | -11.4 / -9.1 |
| another, 6 dB stronger, 150 Hz away | -6.0 / -4.3 | **-12.1** / -8.9 | 100 / 100 % | -11.4 / -9.0 |
| a steady carrier 6 dB over, 60 Hz away | nothing (0 % clean) | **-12.2** / -8.8 | 0 / 100 % | -11.1 / -8.8 |
| moderate fading | -3.4 / never | **-11.6** / never | 89 / 88 % | -9.7 / +0.1 |
| poor fading | -2.5 / never | **-10.2** / never | 74 / 70 % | -9.3 / never |
| sound card at -60 dBFS, 16 bits | -6.1 / -4.3 | **-11.8** / -8.8 | 100 / 100 % | -11.3 / -7.1 |
| IQ at 48 kHz | -6.0 / -4.3 | **-11.3** / -9.7 | 100 / 100 % | -11.4 / -8.7 |

False characters a minute from noise alone: 0.0 throughout, before and now.
Thirty minutes of noise alone (three 10-minute runs, `-scanclear`): no row
at the default 12. At 11 none either; at 10, 14 to 16 rows of E, T, I and A
in each 10 minutes (the help says so).

The 90 % figure in fading is never reached, before or now: a fade takes some
characters out whatever the S/N. Strong faded signals copy as before.

## Checked otherwise

- Thresholds tried (18 / 35 WPM, 50 %): channels at the setting less 3 dB
  -11.0 / -8.6 with the key-down height check, -12.0 / -10.7 without it but
  with "EE EI" after a station's text as its peak fell away; less 5 dB with
  the check -12.2 / -10.5, no row in 30 minutes of noise; less 6 dB one row
  of nonsense in 30 minutes; less 7 dB 30 false characters a minute. The
  height check at the setting less 4 dB instead of 5 costs 0.1 to 0.2 dB and
  takes the last "TT" off the end of a strong station's row in `cw_scan`.
- The squelch setting lower (9 dB) with the channels as before gained the
  same as lowering the channels alone, but listed noise: the finding is not
  the limit.
- Filter lengths (18 WPM, channels at the setting): a whole dot 0.8 dB better
  in white noise, not taken (it ran away on an off-air recording in the main
  decoder); the window's 32 ms taken off the average 1 dB worse; smoothing
  half a dot 0.2 dB worse.
- SimpleHPSDR's off-air recordings (`tools/cwbench/rec/r1` to `r3`, contest
  and a contact, strong signals, 8 kHz): the same text as before, a little
  more at the start of r2 and some characters better in r3.
- CPU: 40 s of seven stations in 0.18 s on the Mac Studio.
- `tests/cw_scan_check.py` (ctest `cw_scan`): new case, a station 5 dB under
  the noise while keyed (about 8.5 dB on average), 18 WPM, three noise seeds:
  97 to 100 % of its text in one row, nothing else listed. The scanner before
  listed nothing on two seeds and 9 % on the third.

## Not done

- On the air: Chris's to run.
- Flutter fading (wider than the filter), as in the main decoder.
- The squelch's default stays 12: one dB over where noise starts to be
  listed in white noise. Impulsive noise on the air may need it higher.

Scripts and raw results stayed on prometheus (`~/sd-cwb`, removed after).
