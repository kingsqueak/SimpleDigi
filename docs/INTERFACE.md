# The modem interface

What a modem is given by the engine, and what it gives back. Written in
session S2a (2026-12-01) from `compat/HOOKS.md`, which lists every function
and global the seven unmodified modems reach for.

There are two halves to this document:

- **The interface**: six things handed to a modem, and eight kinds of event
  it emits. This is the contract new modems are written against.
- **The adapter**: how today's unmodified fldigi modems, which use globals
  and call UI functions, are made to look like that. The adapter is real
  code now (`compat/hooksink.h`, `compat/shim.cxx`, `engine/host.cxx`). The
  interface as a C++ class a modem receives does not exist yet: it arrives
  with the first modernised modem (session S4a).

Terms: the **host** is the part of the engine that owns the modem, the audio
and the receive loop (`engine/host.cxx`). A **client** is anything on the
WebSocket (`docs/PROTOCOL.md`). A modem never sees a client.

## 1. What a modem is handed

```
                 +--------------------- host ----------------------+
 audio blocks -->|  resample to modem rate                         |
                 |        |                                        |
                 |        v                                        |
                 |   modem.rx_process(samples)                     |
                 |        |  reads            |  emits             |
                 |        v                   v                    |
                 |  settings, spectrum     event sink ---> queue --+--> clients
                 |                                                 |
 tx text ------->|  tx text source --> modem.tx_process()          |
                 |                        |                        |
                 |                        v                        |
                 |                  tx audio sink -----------------+--> radio
                 +-------------------------------------------------+
```

| Handed to the modem | What it is | Replaces (fldigi global) |
|---|---|---|
| **Settings** | Read-only view of named values: the modem's own (`rtty.shift`), the shared receive controls (squelch on, squelch level, AFC on, reverse) and station data (callsign, locator). The modem is told when a value it uses changes. | `progdefaults`, `progStatus` |
| **Spectrum service** | Power per frequency bin of the audio this modem is decoding: `power(hz)`, `power_density(centre, bandwidth)`, `peak(bands)`, with its span and bin width as properties to read. Today that is 0 to 4000 Hz in 1 Hz bins, updated every 512 samples at 8 kHz (15.6 times a second); a modem must not assume those numbers. Also the audio carrier the host has set, the sideband (USB or LSB) and the radio's dial frequency in Hz (0 if unknown). | `wf->Pwr`, `powerDensity`, `powerDensityMaximum`, `Carrier`, `USB`, `Reverse`, `rfcarrier` |
| **Event sink** | Where every result goes. One call per event; the call returns at once and never blocks. Section 2. | `put_rx_char`, `put_status`, `set_phase`, `viewaddchr`, ... |
| **Transmit text source** | `next()` returns the next character to send, "nothing yet" or "end of transmission". The modem pulls; it never sees where text comes from. | `get_tx_char` |
| **Transmit audio sink** | `write(samples, n)` at the modem's sample rate. May block until the radio wants more: that is what paces a transmission. | `TXscard->Write` |
| **Audio clock** | The time (UTC, milliseconds) of the first sample of the block being handed over, and a count of gaps (audio lost between source and modem). Taken from the source's time stamps, not from when the decoder runs. A slot-based protocol needs it to find the slot edges and to fill in `timeMs` and `dtS`. A recording gets a time line that starts when it is opened, also when played faster than real time. | nothing: fldigi's modems do not ask what time it is |

A modem is one **decoder**: one signal, one mode, one place in the
passband. Nothing in this interface says there is only one. The host may
run many at once, each with its own six things and its own decoder number,
which the host puts on every event the decoder emits. A modem never knows
its own number or that it has neighbours.

The host keeps for itself, and the modem must not touch: which modem is
running, receive or transmit state, PTT, the audio device, the sample-rate
converter, CW ID and video ID, logging, and anything that keys hardware
(`active_modem`, `trx_state`, `Cserial`, the FLRIG, nanoIO, Navigator and
WinKeyer outputs).

What the host promises a modem:

- Receive audio arrives converted to the rate the modem asked for
  (`get_samplerate()`: 8000 Hz for most, 11025 Hz for five DominoEX modes).
- Each block goes to the modem first and to the spectrum service second, as
  in fldigi's receive loop. A modem therefore sees the spectrum of the
  blocks before the one it is working on.
- All calls into one modem come from one thread (the modem thread). The
  modem needs no locks.
- When a finite source ends (a file), the host feeds silence for the number
  of seconds the mode asks for (`flush_s` in the mode registry) so long
  interleavers can print their last text.
- A NUL character in text is dropped (Throb sends one for an idle symbol).

## 2. Events

Every event has a type and the fields below. The host adds two more to
each: the number of the decoder it came from, and the audio-clock time of
the block being decoded when it was emitted. Events are plain data: they are
copied into a queue on the modem thread and taken out on the network thread
(`engine/events.h`). A modem never waits for a client and cannot tell
whether any is connected.

| Event | Fields | Meaning |
|---|---|---|
| `text` | `channel` (`rx`, `echo`, `secondary`), `text` (UTF-8), `style` (`recv`, `xmit`, `ctrl`, `skip`, `altr`) | Decoded characters as they arrive, one or a few at a time. The host numbers the characters of each channel (section 4, "Decoded text as structured data"). `echo` is transmitted text coming back as it is sent. `secondary` is a second text stream some modes carry (DominoEX, THOR). |
| `message` | `timeMs` (UTC start of the frame or slot, Unix ms), `freqHz` (audio frequency), `snrDb`, `dtS` (time offset from the slot edge, seconds), `text`, `fields` (protocol's own key and value pairs, such as `call`, `grid`, `crcOk`) | One whole decoded frame. For protocols that decode a time slot at once (FT8, FT4, JS8, WSPR) and for packet-like ones (a NAVTEX bulletin, an AX.25 frame). A slot with 30 decodes is 30 `message` events. |
| `status` | `slot` (`main`, `s1`, `s2`, `mode`), `text`, `timeoutS`, `dim` | A status line. `s1` and `s2` are the two small fields fldigi shows left of the waterfall (S/N, IMD, baud). `timeoutS` greater than 0 means the text should be cleared or dimmed after that many seconds. |
| `metric` | `value` (0 to 100), `squelchOpen` | Signal quality as the modem measures it: what the squelch compares with its level. |
| `frequency` | `audioHz`, `bandwidthHz` | The modem moved its carrier (AFC, signal search) or changed its width. The host sets the carrier; this reports where the modem then tracked to. |
| `scope` | `kind` (`phase`, `trace`, `video`, `xy`), samples | Data for an oscilloscope or phase display. `phase` is one phase and one quality value; `trace` and `video` are a row of real values; `xy` is a row of complex values. High rate: only produced while a client asks for it. |
| `image-row` | `imageId`, `row`, `width`, `format` (`gray8`, `rgb8`), pixels; plus `image-start` (`imageId`, `width`, `kind`) and `image-end` | A received picture, one row at a time (MFSK, THOR, IFKP, Hell, WEFAX). No modem in the engine emits it yet: it arrives with Group B (S1b). |
| `channel-text` | `channel` (index), `audioHz`, `text`; and `channel-clear` (`channel`) | The multi-signal scanner (fldigi's "PSK browser"): text decoded on a signal other than the one tuned. |

`message` is in the interface from the first day even though no modem here
emits it yet. A slot-based protocol added later is a new module that emits
`message` and nothing in the host or the protocol changes.

A modem may also write a log line (level, text). Log lines go to the
engine's own log and are not events.

## 3. How today's modems are adapted

The modem sources are unmodified. They still read `progdefaults`, call
`put_rx_char()` and so on. Three pieces sit between them and the interface:

1. **`compat/shim.cxx`** defines every global and UI function the modems
   need (as before), and each UI function now also calls
   `simpledigi::hook_sink` when one is installed.
2. **`compat/hooksink.h`** is that sink: a class with one virtual function
   per group of UI calls, each doing nothing by default. `modem_decode`
   installs none, so it behaves as before.
3. **`engine/host.cxx`** installs a sink that turns each call into a typed
   event and puts it in the queue.

| fldigi call | Becomes |
|---|---|
| `put_rx_char(c, style)` | `text`, channel `rx` |
| `put_echo_char(c, style)` | `text`, channel `echo` |
| `put_sec_char(c)` | `text`, channel `secondary` |
| `put_status`, `put_Status1`, `put_Status2` | `status`, slot `main`, `s1`, `s2` |
| `callback_set_metric(m)` | `metric` |
| `put_freq(f)`, `put_Bandwidth(bw)` | `frequency` |
| `set_phase(phase, quality, highlight)` | `scope`, kind `phase` |
| `set_scope(data, n)`, `set_video(data, n)`, `set_zdata(data, n)` | `scope`, kind `trace`, `video`, `xy` |
| `viewaddchr(ch, freq, c)`, `viewclearchannel(ch)` | `channel-text`, `channel-clear` |
| `get_tx_char()` | transmit text source (S2b). The rule for every source: the text, then "end of transmission" once, then "nothing waiting" for ever. A source that keeps answering "end" makes NAVTEX build a string without end. |
| `put_image_start`, `put_image_row`, `put_image_end` (MFSK, THOR pictures) | `image-row` with its start and end |
| `put_cwRcvWPM(wpm)` | a `status`-like event of its own (`rx.cwSpeed` on the wire) |
| `notify_rsid`, `notify_rsid_eot`, `init_modem`, `init_modem_squelch` (RSID heard; fldigi would switch mode) | `message` (`rx.rsid` on the wire). The host reports; it does not switch. |
| `note_sigid` | `message` (`rx.sigid` on the wire) |
| `TXscard->Write()` | transmit audio sink (S2b) |
| `wf->...` | spectrum service (the shim's `waterfall` class is the service) |
| `debug::log()` | engine log |
| `start_tx()` | a request from the modem to the host to start transmitting (S2b; ignored now) |
| `put_MODEstatus(mode)` | dropped: it only repeats the mode number, which the host announces itself |
| `put_MODEstatus("text", ...)` (Olivia, Contestia) | `status`, slot `mode` |
| `set_scope_mode`, `center_rxfilt_at_track`, `trx_xmit_wfall_queue`, `redraw_marker`, `Fl::awake` | dropped: these told the UI how to draw |
| `QsoHelper` (NAVTEX, SYNOP log records), KML output | dropped for now; later a `message` event with fields |
| `pskmail_notify_s2n`, `start_deadman`, `stop_deadman`, `MilliSleep`, FSK keying outputs, `Cserial` | host business; no-ops until transmit (S2b) |

Group C (Hell, FSQ, IFKP, WEFAX; `compat/shim_c.cxx`, details in
`compat/HOOKS.md`) added three sink functions, each with a default body:

| Sink function | Comes from | Default | Becomes |
|---|---|---|---|
| `image_start_kind(kind, width, height)` | Hell's raster (`IMAGE_HELL`, height 0: rows keep coming), WEFAX lines (`IMAGE_FAX`, height 0 until the fax ends) | calls `image_start` | `image-start` with `kind` |
| `image_row_grey(row, width, grey)` | the same | converts to RGB, calls `image_row` | `image-row`, format `gray8` |
| `message(kind, text, fields, n)` | FSQ (`fsq.rx`, `fsq.reply`, `fsq.alert`, `fsq.file`, `fsq.fileRequest`, `fsq.imageSend`), FSQ and IFKP (`heard`, `heardAged`, `heardClear`), WEFAX (`wefax.image`, `wefax.log`) | nothing | `message` with `fields` |

`engine/host.cxx` does not override `message` yet, so the engine drops those
events; Hell and fax rows reach clients as ordinary pictures (height 0).
`fsq.reply` is a request: the modem never transmits by itself, and the host
decides, behind its transmit lock, whether to send the answer FSQ's
protocol asks for.

**Hooks that do not reach the engine yet** (the shim has them; they do
nothing or only count):

- Transmit, for S2b: `start_tx`, `start_deadman`, `stop_deadman`,
  `MilliSleep`, `TXscard->Write`, and every keying output (`Cserial`, the
  FLRIG, nanoIO, Navigator, WinKeyer, and the KY, ICOM and Yaesu CW keyers,
  `set_CWwpm`).
- Records for a log: `QsoHelper` (NAVTEX bulletins, SYNOP weather reports),
  `note_qrg` (the frequency before an RSID switch).
- PSKmail and KISS: `pskmail_notify_s2n`, `pskmail_notify_rsid`,
  `bcast_rsid_kiss_frame`.
- `rsid_eot_squelch` (fldigi closes the squelch at an end-of-transmission
  RSID; the engine reports the RSID with `endOfTransmission` instead).
- Drawing only, dropped for good: `set_scope_mode`, `set_scope_xaxis_1`,
  `center_rxfilt_at_track`, `trx_xmit_wfall_queue`, `redraw_marker`, the
  `set_..._tab_widgets` calls and the "send picture" menu items.

**Threads and `REQ()`.** In fldigi a modem runs on the receive thread and
uses `REQ(function, args)` to queue a call for the UI thread. In the engine
the modem thread declares itself the UI thread (`FLMAIN_TID`), so `REQ()`
calls the function directly, the function is a shim hook, the hook calls the
sink, and the sink queues an event. The queue between threads is the event
queue; nothing of fldigi's `qrunner` runs.

**Settings.** `progdefaults` is still the struct the modems read. Its fields
come from the macro list in `configuration.h`, which names each one and
gives its type, default and a line of description; the engine builds its
settings table from that same list (`engine/settings.cxx`), so every fldigi
setting of type bool, int, double or string can be read and set by its
fldigi name with no table written by hand. The receive controls in
`progStatus` (squelch, AFC, reverse) are set by the host from client
commands.

**Modes.** The host takes the list of modes, and a new modem object for
one, from the mode registry (`modems/base/registry.h`), which each modem
adds itself to. The engine has no mode table of its own.

**RSID and SigID** run in the host's receive loop on the same audio as the
modem, as in fldigi, while their settings (`modem.rsid`, `modem.sigid`)
are on.

**Bounds.** The engine runs unattended, so nothing in it may grow without
limit: received text kept for late clients (64,000 bytes); audio waiting
for the decoder (5 s of a live source, then the oldest is dropped; a file
waits); events waiting for the network thread (20,000, then spectrum,
scope and picture rows are dropped; 200,000, then everything); data waiting
for one client (1 MB, then bulk frames are skipped; 8 MB, then the client
is dropped); 32 clients. The shim collects no text, RSIDs, SigID marks or
pictures while an engine is listening. Transmit will need the same: a hard
limit on the length of a transmission and on queued text (S2b).

**Limits of the adapter**, all because of the globals:

- One modem at a time in the process.
- Changing mode shuts the old modem object down and starts the new one, as
  fldigi does; modem objects are kept and reused, not deleted.
- A setting changed while a modem runs takes effect when the modem next
  reads it, which for some settings is only at restart. The host restarts
  the modem after a settings change to be sure.
- `message` has no producer of the slot-based kind yet.
- The audio clock is kept by the host (`engine/host.cxx`, `clock_ms`) and
  stamps the spectrum rows, but no unmodified modem can be handed it.
- While an engine is listening, the shim does not collect text in its own
  buffers (`poc::rx_text`), which would grow for as long as it ran.

## 4. Room for what comes later

Five things the engine is meant to do later. None is built; this section
says where each fits, so that building it changes the host and not the
contract in sections 1 and 2. The client's side of each is in
`docs/PROTOCOL.md` under the same five headings.

**Many decoders at once.** A decoder on every signal in the passband, of
different modes, chosen by signal identification. The interface allows it
as it stands: a modem gets everything through its context and emits
through its sink, and the host adds the decoder number (`Event::decoder`
in `engine/events.h`, always 0 today). Signal identification is itself a
module on this interface: it reads the spectrum service and emits
`message` events ("a signal of mode X at frequency F"), and the host
answers by creating a decoder. What cannot do it is the adapter of
section 3: the unmodified modems share `progdefaults`, `active_modem`,
`wf` and `trx_state`, so one process runs one of them at a time. That is a
limit of the shim, to be removed modem by modem in milestone 4, and not a
property of the interface. Settings are part of the same limit: a setting
is global today; with a settings view per decoder, two RTTY decoders can
have two shifts.

**A rolling audio buffer.** The host will keep the last few minutes of
input. For a modem nothing changes, and that is the point: it is handed
blocks and the audio clock says when each block is from. Whether that is
now, or four minutes ago and arriving faster than real time, the modem
cannot tell and must not care. Three rules follow, and they hold already:
a modem never reads the wall clock; it takes time only from the audio
clock; and every event is stamped by the host with the audio time of the
block being decoded (`Event::time_ms`). The spectrum service for a decoder
running in the past must be the spectrum of that past audio, so the
service is handed per decoder and not as one global "what the waterfall
shows now". Sources already stamp what they deliver (`Host::push_audio`,
`t0_ms`) and the host counts gaps.

**Wideband IQ input.** The source may be complex samples at 48 to 192 kHz
around a centre frequency, in place of real audio. Between source and
modem the host then puts a channeliser: it shifts and filters one signal
out and hands the modem real audio at the modem's own rate. So:

- A modem's audio is its own channel. Frequencies a modem uses (its
  carrier, what it asks the spectrum service, the `frequency` event) are
  offsets within that channel. The host knows where the channel sits and
  turns them into frequencies on the air.
- The spectrum service handed to a modem covers that modem's channel. Its
  span and resolution are properties the modem reads (`span_hz`,
  `hz_per_bin`), not the constants 0 to 4000 Hz and 1 Hz that the shim's
  `waterfall` class has. The wide spectrum of the whole input is a
  different thing, for clients and for signal identification.
- The radio's dial frequency, sideband, and from them the frequency on the
  air of any offset, come from the spectrum service, as `rfcarrier()` and
  `USB()` do today.

Today the host brings every source to real 8 kHz first
(`engine/host.cxx`), because that is what the shim's spectrum and the
corpus baseline assume. That 8 kHz stage is the adapter's, and is what a
channeliser replaces.

**Several clients, and clients on other machines.** A modem never sees a
client, so nothing here changes. The host side (who receives which events,
who may transmit) is in the protocol document.

**Decoded text as structured data.** Two additions to section 2, neither
of which changes an existing event:

- Text has stable positions. The host counts the characters of each
  decoder's text stream per channel; the count is the offset of the next
  character and never goes back.
- A ninth event, `annotation`: `channel`, `start` and `end` (offsets),
  `kind` (`callsign`, `grid`, `name`, `report`, ...), `value`,
  `confidence`. It says what a span of text already emitted is. The first
  producer will be a text analyser in the host, the same for every mode;
  a modem that knows more (a protocol with a callsign field) may emit
  annotations itself, with offsets relative to the text it has emitted
  since it started. A slot-based protocol puts the same facts in the
  `fields` of its `message` events.

## 5. What changes when a modem is modernised

Per modem, in milestone 4, checked by the corpus at each step:

1. The modem's constructor takes a context object holding the six things
   in section 1. The host builds it.
2. `progdefaults.x` and `progStatus.x` become reads from the settings view.
   The modem declares its settings (name, type, default, range, text), so
   the settings list sent to clients comes from the modem and a new modem
   brings its own settings page.
3. `wf->` becomes the spectrum service in the context.
4. `put_rx_char()` and the rest become calls on the event sink in the
   context. The shim hooks that modem used are deleted when no other modem
   uses them.
5. `get_tx_char()` and `TXscard->Write()` become the transmit text source
   and audio sink.
6. `active_modem` and `trx_state` go: the host tells the modem what to do
   by calling it.

When a modem has no global left, the host can run many of them at once,
each with its own context and its own decoder number on its events. The
event types and the queue stay as they are, and the client protocol
already carries `decoder` on every event and command
(`docs/PROTOCOL.md`).

A new protocol that was never in fldigi is written straight against
section 1 and 2 and needs no shim.
