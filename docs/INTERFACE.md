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
| **Spectrum service** | Power per Hz of the receive audio, 0 to 4000 Hz, updated every 512 samples at 8 kHz (15.6 times a second): `power(hz)`, `power_density(centre, bandwidth)`, `peak(bands)`. Also the audio carrier the host has set, the sideband (USB or LSB) and the radio's dial frequency in Hz (0 if unknown). | `wf->Pwr`, `powerDensity`, `powerDensityMaximum`, `Carrier`, `USB`, `Reverse`, `rfcarrier` |
| **Event sink** | Where every result goes. One call per event; the call returns at once and never blocks. Section 2. | `put_rx_char`, `put_status`, `set_phase`, `viewaddchr`, ... |
| **Transmit text source** | `next()` returns the next character to send, "nothing yet" or "end of transmission". The modem pulls; it never sees where text comes from. | `get_tx_char` |
| **Transmit audio sink** | `write(samples, n)` at the modem's sample rate. May block until the radio wants more: that is what paces a transmission. | `TXscard->Write` |
| **Audio clock** | The time (UTC, milliseconds) of the first sample of the block being handed over, and a count of gaps (audio lost between source and modem). Taken from the source's time stamps, not from when the decoder runs. A slot-based protocol needs it to find the slot edges and to fill in `timeMs` and `dtS`. A recording gets a time line that starts when it is opened, also when played faster than real time. | nothing: fldigi's modems do not ask what time it is |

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

Every event has a type and the fields below. Events are plain data: they are
copied into a queue on the modem thread and taken out on the network thread
(`engine/events.h`). A modem never waits for a client and cannot tell
whether any is connected.

| Event | Fields | Meaning |
|---|---|---|
| `text` | `channel` (`rx`, `echo`, `secondary`), `text` (UTF-8), `style` (`recv`, `xmit`, `ctrl`, `skip`, `altr`) | Decoded characters as they arrive, one or a few at a time. `echo` is transmitted text coming back as it is sent. `secondary` is a second text stream some modes carry (DominoEX, THOR). |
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
| `get_tx_char()` | transmit text source (S2b; returns "end" until then) |
| `TXscard->Write()` | transmit audio sink (S2b) |
| `wf->...` | spectrum service (the shim's `waterfall` class is the service) |
| `debug::log()` | engine log |
| `start_tx()` | a request from the modem to the host to start transmitting (S2b; ignored now) |
| `put_MODEstatus(mode)` | dropped: it only repeats the mode number, which the host announces itself |
| `put_MODEstatus("text", ...)` (Olivia, Contestia; arrives with Group B) | `status`, slot `mode` |
| `set_scope_mode`, `center_rxfilt_at_track`, `trx_xmit_wfall_queue`, `redraw_marker`, `Fl::awake` | dropped: these told the UI how to draw |
| `QsoHelper` (NAVTEX, SYNOP log records), KML output | dropped for now; later a `message` event with fields |
| `pskmail_notify_s2n`, `start_deadman`, `stop_deadman`, `MilliSleep`, FSK keying outputs, `Cserial` | host business; no-ops until transmit (S2b) |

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

**Modes.** The host asks a mode table for the list of modes and for a new
modem object (`engine/modes.cxx`). On branch `engine-host` this is a copy of
the table in `tools/modem_decode.cxx`; once session S1b's registry
(`modems/base/registry.h`) is merged, `modes.cxx` becomes a thin wrapper
around it.

**Limits of the adapter**, all because of the globals:

- One modem at a time in the process.
- Changing mode shuts the old modem object down and starts the new one, as
  fldigi does; modem objects are kept and reused, not deleted.
- A setting changed while a modem runs takes effect when the modem next
  reads it, which for some settings is only at restart. The host restarts
  the modem after a settings change to be sure.
- `image-row` and `message` have no producer.
- The audio clock is kept by the host (`engine/host.cxx`, `clock_ms`) and
  stamps the spectrum rows, but no unmodified modem can be handed it.
- While an engine is listening, the shim does not collect text in its own
  buffers (`poc::rx_text`), which would grow for as long as it ran.

## 4. What changes when a modem is modernised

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

When a modem has no global left, the host can run two of them at once (two
decoders on one receiver, or one per receiver), each with its own context
and its own instance number on its events. The event types and the queue
stay as they are. The client protocol already has the `instance` field for
this (`docs/PROTOCOL.md`); what it will still need then is a way to start
and stop instances and a per-instance part in the state snapshot.

A new protocol that was never in fldigi is written straight against
section 1 and 2 and needs no shim.
