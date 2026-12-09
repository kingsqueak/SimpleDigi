# IQ#6 step 1: a channel of its own for each decoder

Code review 2026-12-07, stage 9 item 2, step 1 (vault: `Projects/SimpleDigi/Code
review 2026-12-07.md`, "Item 2 (IQ#6)"). Measured 2026-12-08 on prometheus
(Linux x86_64, GCC, Release).

## What changed

With an IQ source every decoder but 0 now has a channel of its own
(`engine/host.cxx`, `Dec::Own`), cut out of the 9 kHz window as decoder 0's
is, so it can sit anywhere in the window. Before, decoders 1 and up heard
decoder 0's 4 kHz channel and could only be placed inside it.

- **Placing it.** `decoder.create` with `rfHz` anywhere in the window; with
  `carrierHz` on decoder 0's dial, as before. `rx.set` with `rfHz` moves the
  decoder's own channel (its carrier stays). When decoder 0 or the window
  moves, the others stay on their frequencies on the air; one the window
  leaves behind goes to its nearest edge. `docs/PROTOCOL.md`, "Decoders".
- **Its passband suits its mode** (`IqChannel::set_band`, `engine/iq.h`): the
  mode's bandwidth and 250 Hz each side, around the signal's middle, and it
  follows AFC (re-centred once the modem has moved 62.5 Hz). The filter is
  the whole channel's 511-tap low-pass moved to the passband (complex taps),
  so a new centre swaps one filter for another that passes the signal the
  same way: a steady tone stays clean to 93 dB through a 60 Hz move (moving
  the mixers instead left a 22 dB glitch). The default, 2000 ± 2000 Hz, is
  bit for bit the old channel. CPU: 0.36 % of one M2 Max core per channel,
  narrow or whole.
- **Olivia and Contestia keep the whole 4 kHz**: their receivers search for
  the signal by their own setting, and a narrower channel gained them
  nothing (below).
- **Its own lift** (`host/level_lift.h`, `set_noise`): the noise from across
  the window (IQ#5's `IqNoise`; a narrow channel holds too little to
  measure), the cap on the loudest 8 ms from its own audio. Decoder 0's lift
  measures its whole channel, and a station 40 dB up anywhere in it turns
  the gain down for the station being copied: see below.
- **Its own spectrum** for its modem's squelch and search (`Dec::sref`
  forwards to it: a modem keeps the pointer it was made with).

## How it was measured

`tests/sweep.py --iq 48000` with `modem_decode -iqband CENTRE:WIDTH` (new):
the whole channel (`2000:4000`, the channel's own lift, as decoder 0 and as
decoders 1 and up were) against the decoder's own passband (`1500:WIDTH`,
the lift with the window's noise, as the engine now runs decoders 1 and up).
16 trials, seed 1, decoder at 1500 Hz. Conditions:

- noise only;
- a station of the same mode 40 dB stronger, 1 kHz above or below
  (`--qrm ±1000:40`);
- the signal 100 Hz off and drifting 120 Hz a minute (`--offset 100
  --drift 120`): past PSK's, RTTY's, MFSK's and THOR's pull-in, so it fails
  on both channels for them;
- drifting 120 Hz a minute from the carrier (`--drift 120`).

Figures: S/N at 50 % / 90 % copy (dB in 2500 Hz; "never": 90 % not reached
up to +30 dB), clean copy with no noise, false characters a minute on noise.

## Results

| Mode | Condition | Whole 4 kHz channel: S/N 50 % / 90 %, clean, false | Own passband (width, Hz) |
|---|---|---|---|
| BPSK31 | noise only | -14.9 / -12.5, 100 %, 0.0/min | -14.8 / -12.5, 100 %, 0.0/min (531) |
| BPSK31 | +40 dB station 1 kHz above | -14.5 / never, 100 %, 0.0/min | -14.9 / -12.5, 100 %, 0.0/min (531) |
| BPSK31 | +40 dB station 1 kHz below | -14.6 / never, 100 %, 0.0/min | -14.9 / -12.5, 100 %, 0.0/min (531) |
| BPSK31 | 100 Hz off, 120 Hz/min drift | – / never, 23 %, 0.0/min | – / never, 20 %, 0.0/min (531) |
| BPSK31 | 120 Hz/min drift | -2.6 / 2.0, 100 %, 0.0/min | -2.6 / 2.1, 100 %, 0.0/min (531) |
| CW | noise only | -5.3 / -3.5, 100 %, 0.3/min | -5.3 / -3.5, 100 %, 0.8/min (650) |
| CW | +40 dB station 1 kHz above | -5.2 / -3.0, 6 %, 0.3/min | -5.3 / -3.5, 100 %, 0.8/min (650) |
| CW | +40 dB station 1 kHz below | -5.2 / -3.0, 6 %, 0.3/min | -5.3 / -3.5, 100 %, 0.8/min (650) |
| CW | 100 Hz off, 120 Hz/min drift | – / never, 12 %, 0.3/min | – / never, 12 %, 0.8/min (650) |
| CW | 120 Hz/min drift | -0.6 / never, 65 %, 0.3/min | -0.4 / never, 65 %, 0.8/min (650) |
| Cont-8/250 | noise only | -14.5 / -13.7, 100 %, 0.0/min | -14.4 / -13.5, 100 %, 0.0/min (719) |
| Cont-8/250 | noise only |  | -14.5 / -13.5, 28 %, 0.0/min (1000) |
| Cont-8/250 | +40 dB station 1 kHz above | -14.5 / -13.6, 100 %, 0.0/min | -14.5 / -13.5, 99 %, 0.0/min (719) |
| Cont-8/250 | +40 dB station 1 kHz above |  | -14.5 / -13.5, 100 %, 0.0/min (1000) |
| Cont-8/250 | +40 dB station 1 kHz below | -14.5 / -13.6, 100 %, 0.0/min | -14.5 / -13.5, 100 %, 0.0/min (719) |
| Cont-8/250 | +40 dB station 1 kHz below |  | -14.5 / -13.5, 100 %, 0.0/min (1000) |
| Cont-8/250 | 100 Hz off, 120 Hz/min drift | -12.8 / never, 72 %, 0.0/min | -12.7 / never, 23 %, 0.0/min (719) |
| Cont-8/250 | 120 Hz/min drift | -14.0 / -13.1, 100 %, 0.0/min | -13.9 / -13.1, 23 %, 0.0/min (719) |
| Cont-8/250 | 120 Hz/min drift |  | -13.9 / -13.1, 100 %, 0.0/min (1000) |
| DOMX16 | noise only | -10.6 / -9.2, 100 %, 0.0/min | -10.6 / -9.3, 100 %, 0.0/min (781) |
| DOMX16 | +40 dB station 1 kHz above | 0.1 / never, 100 %, 0.0/min | -10.6 / -9.1, 100 %, 0.0/min (781) |
| DOMX16 | +40 dB station 1 kHz below | -0.1 / never, 100 %, 0.0/min | -10.7 / -9.3, 100 %, 0.0/min (781) |
| DOMX16 | 100 Hz off, 120 Hz/min drift | -5.5 / never, 56 %, 0.0/min | -7.0 / never, 55 %, 0.0/min (781) |
| DOMX16 | 120 Hz/min drift | -10.4 / -9.2, 99 %, 0.0/min | -10.4 / -9.2, 100 %, 0.0/min (781) |
| MFSK16 | noise only | -15.3 / -14.1, 100 %, 0.0/min | -15.3 / -14.0, 100 %, 0.0/min (734) |
| MFSK16 | +40 dB station 1 kHz above | -15.3 / -14.0, 100 %, 0.0/min | -15.3 / -13.8, 100 %, 0.0/min (734) |
| MFSK16 | +40 dB station 1 kHz below | -15.2 / -13.8, 100 %, 0.0/min | -15.2 / -14.1, 100 %, 0.0/min (734) |
| MFSK16 | 100 Hz off, 120 Hz/min drift | – / never, 10 %, 0.0/min | – / never, 10 %, 0.0/min (734) |
| MFSK16 | 120 Hz/min drift | – / never, 19 %, 0.0/min | – / never, 19 %, 0.0/min (734) |
| OLIVIA-8/1K | noise only | -9.7 / -9.0, 100 %, 0.0/min | -8.7 / -8.0, 100 %, 0.0/min (1375) |
| OLIVIA-8/1K | noise only |  | -9.7 / -9.0, 100 %, 0.0/min (2500) |
| OLIVIA-8/1K | +40 dB station 1 kHz above | -2.5 / -1.2, 100 %, 0.0/min | -7.6 / -6.2, 100 %, 0.0/min (1375) |
| OLIVIA-8/1K | +40 dB station 1 kHz above |  | -2.5 / -1.2, 100 %, 0.0/min (2500) |
| OLIVIA-8/1K | +40 dB station 1 kHz below | -4.4 / -3.3, 100 %, 0.0/min | -7.3 / -6.2, 100 %, 0.0/min (1375) |
| OLIVIA-8/1K | +40 dB station 1 kHz below |  | -4.4 / -3.3, 100 %, 0.0/min (2500) |
| OLIVIA-8/1K | 100 Hz off, 120 Hz/min drift | -9.4 / -8.4, 100 %, 0.0/min | -8.4 / -7.4, 100 %, 0.0/min (1375) |
| OLIVIA-8/1K | 100 Hz off, 120 Hz/min drift |  | -9.4 / -8.4, 100 %, 0.0/min (2500) |
| OLIVIA-8/1K | 120 Hz/min drift | -9.4 / -8.3, 100 %, 0.0/min | -8.4 / -7.3, 100 %, 0.0/min (1375) |
| OLIVIA-8/1K | 120 Hz/min drift |  | -9.4 / -8.3, 100 %, 0.0/min (2500) |
| OLIVIA-8/500 | noise only | -13.3 / -12.3, 100 %, 0.0/min | -13.2 / -12.2, 53 %, 0.0/min (938) |
| OLIVIA-8/500 | noise only |  | -13.3 / -12.2, 53 %, 0.0/min (1438) |
| OLIVIA-8/500 | noise only |  | -13.3 / -12.2, 53 %, 0.0/min (1500) |
| OLIVIA-8/500 | +40 dB station 1 kHz above | -13.3 / -12.2, 100 %, 0.0/min | -13.2 / -12.2, 100 %, 0.0/min (938) |
| OLIVIA-8/500 | +40 dB station 1 kHz above |  | -13.2 / -12.2, 100 %, 0.0/min (1500) |
| OLIVIA-8/500 | +40 dB station 1 kHz below | -13.3 / -12.2, 100 %, 0.0/min | -13.2 / -12.2, 100 %, 0.0/min (938) |
| OLIVIA-8/500 | +40 dB station 1 kHz below |  | -13.3 / -12.2, 100 %, 0.0/min (1500) |
| OLIVIA-8/500 | 100 Hz off, 120 Hz/min drift | -12.9 / -12.1, 100 %, 0.0/min | -12.8 / -12.0, 100 %, 0.0/min (938) |
| OLIVIA-8/500 | 100 Hz off, 120 Hz/min drift |  | -12.9 / -12.1, 100 %, 0.0/min (1500) |
| OLIVIA-8/500 | 120 Hz/min drift | -12.9 / -12.0, 100 %, 0.0/min | -12.8 / -12.0, 100 %, 0.0/min (938) |
| OLIVIA-8/500 | 120 Hz/min drift |  | -12.9 / -12.0, 100 %, 0.0/min (1500) |
| QPSK63 | noise only | -12.5 / -9.5, 100 %, 0.0/min | -12.5 / -9.6, 100 %, 0.0/min (562) |
| QPSK63 | +40 dB station 1 kHz above | -11.2 / never, 100 %, 0.0/min | -12.5 / -9.4, 100 %, 0.0/min (562) |
| QPSK63 | +40 dB station 1 kHz below | -11.3 / never, 100 %, 0.0/min | -12.5 / -9.4, 100 %, 0.0/min (562) |
| QPSK63 | 100 Hz off, 120 Hz/min drift | – / never, 11 %, 0.0/min | – / never, 21 %, 0.0/min (562) |
| QPSK63 | 120 Hz/min drift | -4.7 / -3.0, 100 %, 0.0/min | -4.6 / -2.9, 100 %, 0.0/min (562) |
| RTTY | noise only | -10.4 / -7.6, 100 %, 1.5/min | -10.4 / -7.6, 100 %, 1.2/min (670) |
| RTTY | +40 dB station 1 kHz above | -10.0 / never, 100 %, 1.5/min | -10.4 / -7.4, 100 %, 1.2/min (670) |
| RTTY | +40 dB station 1 kHz below | -10.1 / never, 100 %, 1.5/min | -10.4 / -7.4, 100 %, 1.2/min (670) |
| RTTY | 100 Hz off, 120 Hz/min drift | – / never, 5 %, 1.5/min | – / never, 4 %, 1.2/min (670) |
| RTTY | 120 Hz/min drift | -10.2 / -7.2, 100 %, 1.5/min | -10.2 / -7.2, 100 %, 1.2/min (670) |
| THOR16 | noise only | -13.0 / -11.6, 100 %, 0.0/min | -13.1 / -11.5, 100 %, 0.0/min (781) |
| THOR16 | +40 dB station 1 kHz above | -13.0 / -11.8, 98 %, 0.0/min | -13.1 / -11.7, 100 %, 0.0/min (781) |
| THOR16 | +40 dB station 1 kHz below | -13.0 / -11.7, 100 %, 0.0/min | -13.1 / -11.7, 100 %, 0.0/min (781) |
| THOR16 | 100 Hz off, 120 Hz/min drift | – / never, 30 %, 0.0/min | – / never, 30 %, 0.0/min (781) |
| THOR16 | 120 Hz/min drift | -13.0 / -11.7, 100 %, 0.0/min | -13.0 / -11.7, 100 %, 0.0/min (781) |

## What it shows

- **A strong station beside the signal.** On the whole channel a station
  40 dB stronger 1 kHz away costs PSK, RTTY, CW and DominoEX dearly: BPSK31,
  QPSK63 and RTTY never reach 90 % copy (they stall near 85 %), CW's clean
  copy drops to 6 %, DominoEX 16's 50 % point moves from −10.6 to +0.1 dB. On
  its own passband each copies as in plain noise. The cause is the level
  lift, not the modems' filters: with the lift off, BPSK31 on the whole
  channel copies −14.9 / −12.5 dB with the station there. The lift measures
  the whole 4 kHz, and the strong station's loudness caps its gain.
  Decoder 0 still has this (see "Left open").
- **MFSK16, THOR16, Olivia and Contestia** lose nothing to the strong
  station on the whole channel, and their own passband changes nothing.
- **Plain noise:** every mode within 0.1 dB of the whole channel, on its
  own passband (the spread is 0.1). False text unchanged (RTTY 1.5 → 1.2,
  CW 0.3 → 0.8 a minute: a few characters in 16 trials).
- **Drift** (120 Hz a minute from the carrier): the passband follows AFC;
  every mode as on the whole channel.
- **Olivia and Contestia keep the whole channel.** Narrower than their own
  search (`modem.oliviasmargin`, 8 half tone steps either side by default)
  Olivia-8/1K lost 1 dB in noise (but gained 4–5 dB beside the strong
  station). At widths that hold the search (Olivia-8/500 1500, 8/1K 2500,
  Contestia-8/250 1000 Hz) every S/N figure is the whole channel's and the
  strong station, inside their search, costs what it did. A noise-free
  signal then lost text on the narrow channel (Olivia-8/500 53 % clean,
  Contestia-8/250 28 %), lift on or off, which never happens on the whole
  channel; not chased further.
- The "100 Hz off" rows: past PSK's, RTTY's, MFSK's, THOR's and CW's
  pull-in on either channel; they show nothing about the passband.

## Left open

- **Decoder 0's lift** is still measured on its whole 4 kHz channel, so a
  strong station anywhere in it costs a weak one being copied up to 15 % of
  its text (BPSK31, QPSK63, RTTY) or most of it (DominoEX, CW). Decoder 0 could
  take its noise from the window as the others now do (IQ#5's open item),
  with the cap measured on a passband around its carrier.
- Olivia's noise-free failure on a narrow channel, and whether a passband
  narrower than Olivia's search should come with a narrower search.
- The first ~350 ms of a new IQ source: until the window's noise is known a
  narrow channel's squelch measures its noise from its own audio.
