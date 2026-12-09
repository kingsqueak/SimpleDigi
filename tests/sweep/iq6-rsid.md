# IQ#6, the RSID half: decoders started from RSIDs

Code review 2026-12-07, stage 9 item 2, its second half (2026-12-09). Steps
1 to 4 (own channels, SigID's trial decoders, the judge, the Heard list's
text) are in `iq6.md`, `iq6-step2.md` and `iq6-step3.md`.

## What changed

- An RSID heard away from decoder 0 (`rx.rsid`) starts a decoder in the
  announced mode at its frequency, while `modem.rsid_decoders` is on (the
  default). It is a hidden copy of the engine's own decoder (`Dec::hidden`
  in `engine/host.cxx`): with an IQ source it gets a channel of its own
  anywhere in the window, with the IQ#6 passband and level lift; with a
  sound card it hears decoder 0's audio at its own carrier. AFC on, squelch
  on at 5 (the defaults), sidebands as decoder 0.
- None of its events go out. Its received text (printable and new lines)
  goes out about once a second as `rx.rsidText` (`station`, `mode`,
  `audioHz`, `rfHz`, `text`), station numbers from SigID's count
  (`SigIdTrials::new_serial`), and `rx.rsidTextEnd` (`station`, `reason`)
  once when it stops, only for a station that sent text.
- Not started: on decoder 0's frequency (within half of `rsid_min_bw`, at
  least 25 Hz: the client switches there, `RsidRule`), where a client's
  decoder already receives that mode, for a fax. The same RSID again keeps
  it; another mode's RSID there replaces it. At most 4; a fifth replaces
  the one quiet longest if that has been quiet 15 s.
- It stops: `quiet` (no text for 45 s of audio), `noise` (45 s of text that
  judges as no words by SigID's judge, unless it holds two 24-character
  runs of base64 letters: an flamp/flmsg transfer judges as share 0,
  evidence 0, the same as junk), `end` (its end-of-transmission RSID, only
  reported with `rsid_eot_squelch` on), `tuned` (decoder 0 or a client's
  decoder is on it in that mode now: the operator took the offer),
  `replaced`, `window` (the IQ window left it), `source`, `off`.
- Desktop app: `rx.rsidText` goes on the RSID's line in the Heard list as a
  second line of text, as SigID's stations' text does (`HeardList.Text` by
  source; a later SigID or RSID name of the same signal in the same mode
  keeps the text). `sdcli -s` prints it. Help: signals-heard.md; setting
  "Decode stations that send an RSID" on the RSID page.
- Only with **wide search** (`modem.rsidWideSearch`) does RSID hear a
  station away from decoder 0; with the narrow search every RSID heard is
  one the client switches to, so no decoder starts.

## Measured

`tests/sweep/rsid_decoders.py` (Mac Studio, 2026-12-09): each mode sends
the sweep's 110-character text with an RSID at 1000 Hz, in white noise
(S/N in 2500 Hz), 2 s before and 100 s after; decoder 0 in BPSK31 at
2500 Hz, RSID on with wide search; 3 trials each. The reference is
`modem_decode rx` in that mode at 1000 Hz on the same file (squelch 5, AFC):
what switching to the station gives. First text: seconds from the start of
the RSID to the first `rx.rsidText` (they go out once a second). Junk:
characters sent more than 5 s after the signal ended.

| Mode | S/N dB | RSID heard | Copy, RSID decoder | Copy, decoder 0 on it | First text, s | Junk after, chars | Ended, s after the signal |
|---|---|---|---|---|---|---|---|
| BPSK63 | +10 | 3/3 | 100 % | 100 % | 3.9 | 0-0 | quiet, 44-45 |
| BPSK63 | +0 | 3/3 | 100 % | 100 % | 4.1 | 0-0 | quiet, 44-49 |
| BPSK63 | -5 | 3/3 | 100 % | 100 % | 3.8 | 0-0 | quiet, 44-44 |
| BPSK63 | -10 | 3/3 | 86 % | 85 % | 3.9 | 0-0 | quiet, 44-45 |
| MFSK16 | +10 | 3/3 | 100 % | 100 % | 8.5 | 6-9 | quiet, 51-52 |
| MFSK16 | +0 | 3/3 | 100 % | 100 % | 8.5 | 2-9 | quiet, 51-52 |
| MFSK16 | -5 | 3/3 | 100 % | 100 % | 8.1 | 3-9 | quiet, 52-52 |
| MFSK16 | -10 | 3/3 | 100 % | 100 % | 8.8 | 0-7 | quiet, 49-51 |
| MFSK32 | +10 | 3/3 | 100 % | 100 % | 5.4 | 0-0 | quiet, 48-49 |
| MFSK32 | +0 | 3/3 | 100 % | 100 % | 5.5 | 0-0 | quiet, 48-49 |
| MFSK32 | -5 | 3/3 | 100 % | 100 % | 6.0 | 0-0 | quiet, 48-49 |
| MFSK32 | -10 | 3/3 | 95 % | 97 % | 5.1 | 0-0 | quiet, 47-47 |
| OLIVIA-8/500 | +10 | 3/3 | 100 % | 100 % | 8.1 | 5-7 | quiet, 52-52 |
| OLIVIA-8/500 | +0 | 3/3 | 100 % | 100 % | 8.4 | 5-7 | quiet, 52-52 |
| OLIVIA-8/500 | -5 | 3/3 | 100 % | 100 % | 8.8 | 5-7 | quiet, 52-52 |
| OLIVIA-8/500 | -10 | 3/3 | 99 % | 99 % | 9.8 | 2-3 | quiet, 50-50 |
| Cont-8/250 | +10 | 3/3 | 57 % | 57 % | 9.3 | 6-7 | quiet, 52-53 |
| Cont-8/250 | +0 | 3/3 | 57 % | 57 % | 9.5 | 6-8 | quiet, 52-53 |
| Cont-8/250 | -5 | 3/3 | 57 % | 57 % | 9.7 | 6-9 | quiet, 52-53 |
| Cont-8/250 | -10 | 3/3 | 57 % | 57 % | 9.6 | 5-9 | quiet, 52-53 |
| THOR16 | +10 | 3/3 | 100 % | 100 % | 5.5 | 8-16 | quiet, 54-54 |
| THOR16 | +0 | 3/3 | 100 % | 100 % | 6.6 | 8-16 | quiet, 53-54 |
| THOR16 | -5 | 3/3 | 100 % | 100 % | 8.8 | 11-12 | quiet, 53-54 |
| THOR16 | -10 | 3/3 | 100 % | 100 % | 4.1 | 4-12 | quiet, 51-53 |
| DOMX16 | +10 | 3/3 | 100 % | 92 % | 2.7 | 0-0 | quiet, 45-46 |
| DOMX16 | +0 | 3/3 | 100 % | 94 % | 2.4 | 0-0 | quiet, 46-46 |
| DOMX16 | -5 | 3/3 | 98 % | 88 % | 2.6 | 0-0 | quiet, 45-46 |
| DOMX16 | -10 | 3/3 | 87 % | 29 % | 2.6 | 0-0 | quiet, 44-46 |
| MT63-1KS | +10 | 3/3 | 100 % | 100 % | 13.2 | 0-0 | quiet, 48-49 |
| MT63-1KS | +0 | 3/3 | 100 % | 100 % | 13.3 | 0-0 | quiet, 48-49 |
| MT63-1KS | -5 | 3/3 | 44 % | 43 % | 13.4 | 0-0 | quiet, 43-45 |
| MT63-1KS | -10 | 3/3 | 0 % | 0 % | - | 0-0 | no text, no end |

- **The RSID's decoder copies as decoder 0 tuned to the station**, within
  one trial's difference (MFSK32 at -10 dB: 95 % against 97 %, one trial).
  DominoEX 16 copies better (87 % against 29 % at -10 dB): the RSID sets
  `DOMINOEX_FEC` as the station announces it (rsid.cxx), the reference ran
  with the setting as it was.
- Contestia's 57 % on both sides is the score, not the decoding: this run
  compared Contestia's capitals with the mixed-case text (fixed in the
  script since). Both sides are equal.
- RSID was heard in every file, down to -10 dB; MT63-1KS decodes nothing
  at -10 dB either way, and its decoder sends no text, so no end either.
- After the station stops: 0 to 16 characters of junk (THOR the most), then
  `quiet` 44 to 54 s after the signal. The `noise` rule never fired: the
  squelch at 5 keeps noise out. It stays as a backstop for a decoder whose
  squelch lets noise through steadily.
- Not measured: the IQ path's sensitivity (its channel is step 1's, measured
  equal to the whole channel in `iq6.md`); a slow Windows PC with four
  Olivia or MT63 decoders running; a real NBEMS transfer.

## Tests

- `engine_image` (e2e): an RSID on decoder 0's frequency starts nothing;
  MFSK16 at 1000 Hz with decoder 0 in BPSK31 at 1500 Hz: one station's text
  `CQ CQ de SD1TEST SD1TEST pse k`, `rx.rsidTextEnd` reason `quiet`, no
  `decoder.created` and no other decoder's events, `state.get` lists
  decoder 0 alone; with `modem.rsid_decoders` off, nothing is decoded.
- `engine_iq` (e2e): an RSID 3.7 kHz below the window's centre, outside
  decoder 0's channel: its decoder reads the station on its own channel at
  the right RF; decoder 0 does not move.
- UI `HeardTests`: the RSID's line gets the text and keeps it through later
  SigID and RSID names; text with no RSID line makes one in place of
  SigID's line for the same signal.
