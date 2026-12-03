# The modem interface

What a modem is given by the engine, and what it gives back. Written in
session S2a (2026-12-01) from `compat/HOOKS.md`, which lists every function
and global the seven unmodified modems reach for.

There are two halves to this document:

- **The interface**: six things handed to a modem, and eight kinds of event
  it emits. This is the contract new modems are written against.
- **The adapter**: how the unmodified fldigi modems, which used globals
  and called UI functions, were made to look like that (until S4f
  `compat/hooksink.h`, `compat/shim.cxx`, `compat/bridge.h`; the engine's
  side is `engine/host.cxx`, and for transmit `engine/tx.h`).

Since session S4a (2026-12-02) the interface is C++ a modem receives:
`modems/base/context.h` (the six things, as `ModemContext`),
`modems/base/modem_api.h` (what a host calls) and
`modems/base/modem_base.h` (the base class of a modernised modem). Since
S4b (2026-12-03) every modem is written against it, and since S4c fldigi's
`modem` class, which the unmodified modems derived from, is gone. Section 3
describes the adapter as it was built for those modems. The settings got a
home of their own in S4d (`host/settings_store.h`), the spectrum in S4e
(`host/audio_spectrum.h`), and in S4f the rest of the adapter went: RSID and
SigID, which listen beside a decoder, are handed a `ListenerContext`
(`host/listener.h`: the decoder's modem, its event sink, its transmit
audio) and report through `EventSink::rsid()` and `sigid()`. Section 6 and
`docs/MODERNISING.md` say how a modem moved from one to the other.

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
| **Transmit text source** | `next()` returns the next character to send, "nothing yet" or "end of transmission". The modem pulls; it never sees where text comes from. After "end of transmission" the answer is "nothing yet" for ever. | `get_tx_char` |
| **Transmit audio sink** | `write(samples, n)` at the modem's sample rate. May block until the radio wants more: that is what paces a transmission. It always returns: when a transmission is aborted the sink throws the samples away and returns at once, so the modem runs to its end quickly and nothing more reaches the radio. `aborted()` says so, for a modem that makes a whole transmission in one call (NAVTEX) and can stop part way. | `TXscard->Write` |
| **Audio clock** | The time (UTC, milliseconds) of the first sample of the block being handed over, and a count of gaps (audio lost between source and modem). Taken from the source's time stamps, not from when the decoder runs. A slot-based protocol needs it to find the slot edges and to fill in `timeMs` and `dtS`. A recording gets a time line that starts when it is opened, also when played faster than real time. | nothing: fldigi's modems do not ask what time it is |

A modem is one **decoder**: one signal, one mode, one place in the
passband. Nothing in this interface says there is only one. The host may
run many at once, each with its own six things and its own decoder number,
which the host puts on every event the decoder emits. A modem never knows
its own number or that it has neighbours.

The host keeps for itself, and the modem must not touch: which modem is
running, receive or transmit state, PTT, the audio device, the sample-rate
converter, the transmit level and soft start, CW ID and video ID
(`host/txout.h`), logging, and anything that keys hardware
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
- A modem transmits only when the host calls `tx_init()` and then
  `tx_process()`; it cannot start a transmission, key the radio or decide
  how long one may last. `tx_process()` returning a negative number means
  "I have sent my ending".

## 2. Events

Every event has a type and the fields below. The host adds to each, **at
the moment the modem emits it**: the number of the decoder it came from,
the audio-clock time of the first sample of the block the modem was being
handed, and the number of the stretch of the time line that time belongs
to (section 3, "Time"). Until the design review of 2026-12-01 the time was
put on when a batch of events was handed over, which could be many blocks
later; that was wrong and is fixed (`Host::Impl::add`). Events are plain data: they are
copied into a queue on the modem thread and taken out on the network thread
(`engine/events.h`). A modem never waits for a client and cannot tell
whether any is connected.

| Event | Fields | Meaning |
|---|---|---|
| `text` | `channel` (`rx`, `echo`, `secondary`), `text` (UTF-8), `style` (`recv`, `xmit`, `ctrl`, `skip`, `altr`) | Decoded characters as they arrive, one or a few at a time. The host numbers the characters of each channel (section 5, "Decoded text as structured data"). `echo` is transmitted text coming back as it is sent. `secondary` is a second text stream some modes carry (DominoEX, THOR). |
| `message` | `kind` (`protocol.kind`, or just `kind` for the running mode's own protocol), `text`, `fields` (the protocol's own key and value pairs, such as `from`, `grid`), and, for what is about the message itself and not part of it, the reserved fields `_audioHz`, `_snrDb` (in 2500 Hz), `_slotStartMs`, `_periodMs`, `_dtS` (seconds later than the slot's start), `_replaces` (the id of the message this one corrects) | One whole message. For protocols that decode a time slot at once (FT8, FT4, JS8, WSPR), for packet-like ones, and for what FSQ, IFKP and WEFAX have to say beside their text. A slot with 30 decodes is 30 `message` events and then one `message-slot` (`protocol`, slot start, period): "that was all of this slot". The host gives each message its number (`messageId`). What a client receives is `rx.message` and `rx.slot` in `docs/PROTOCOL.md`, "Messages". |
| `status` | `slot` (`main`, `s1`, `s2`, `mode`), `text`, `timeoutS`, `dim` | A status line. `s1` and `s2` are the two small fields fldigi shows left of the waterfall (S/N, IMD, baud). `timeoutS` greater than 0 means the text should be cleared or dimmed after that many seconds. |
| `metric` | `value` (0 to 100), `squelchOpen` | Signal quality as the modem measures it: what the squelch compares with its level. |
| `frequency` | `audioHz`, `bandwidthHz` | The modem moved its carrier (AFC, signal search) or changed its width. The host sets the carrier; this reports where the modem then tracked to. |
| `scope` | `kind` (`phase`, `trace`, `video`, `xy`), samples | Data for an oscilloscope or phase display. `phase` is one phase and one quality value; `trace` and `video` are a row of real values; `xy` is a row of complex values. High rate: only produced while a client asks for it. |
| `image-row` | `imageId`, `row`, `width`, `format` (`gray8`, `rgb8`), pixels; plus `image-start` (`imageId`, `width`, `height`, `kind`: `picture`, `hell`, `fax`) and `image-end` | A received picture, one row at a time (MFSK, THOR, IFKP, Hell, WEFAX). `height` 0 at the start means open ended (Hell, WEFAX): rows come until `image-end`. One picture is open at a time; the host drops a row that belongs to no open picture, ends an open picture when the mode changes, and cuts an open-ended one every 60,000 rows. |
| `channel-text` | `channel` (index), `audioHz`, `text`; and `channel-clear` (`channel`) | The multi-signal scanner (fldigi's "PSK browser"): text decoded on a signal other than the one tuned. |

`message` is produced today by FSQ, IFKP and WEFAX. A slot-based protocol
added later is a new module that emits `message` and `message-slot`; for
**receiving** it nothing in the host or the protocol changes. For
**transmitting** in a slot something does: the character-pull transmit of
section 4 has no start time and no fixed length. That is designed as
`tx.schedule` (`docs/PROTOCOL.md`, "Transmitting in a time slot") and not
built.

A modem may also write a log line (level, text). Log lines go to the
engine's own log and are not events.

## 3. How today's modems are adapted

(Kept as the record of how the unmodified modems ran. Since S4b every modem
is modernised, since S4c fldigi's `modem` class and `active_modem` are
gone, and since S4f the shim, the hook sink and the bridge are gone too:
every row below is now an `EventSink` call, from a modem or, for RSID and
SigID, from the host's listeners. `modem_decode` keeps what the shim kept,
in `tools/decode_sink.cxx`, and prints the counts under these names.)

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
| `get_tx_char()` | transmit text source (`Host::Impl::tx_char`). The rule for every source: the text, then "end of transmission" once, then "nothing waiting" for ever. A source that keeps answering "end" makes NAVTEX build a string without end. |
| `put_image_start`, `put_image_row`, `put_image_end` (MFSK, THOR pictures) | `image-row` with its start and end |
| `put_cwRcvWPM(wpm)` | a `status`-like event of its own (`rx.cwSpeed` on the wire). A modernised CW calls `EventSink::cw_speed()`. |
| `notify_rsid`, `notify_rsid_eot`, `init_modem`, `init_modem_squelch` (RSID heard; fldigi would switch mode) | `message` (`rx.rsid` on the wire). The host reports; it does not switch. |
| `note_sigid` | `message` (`rx.sigid` on the wire) |
| `TXscard->Write()`, `Write_stereo()` | transmit audio sink (`HookSink::tx_audio`, then `Host::Impl::tx_audio`) |
| `wf->...` | spectrum service (since S4e the host's `AudioSpectrum`, `host/audio_spectrum.h`; until then the shim's `waterfall` stand-in) |
| `debug::log()` | engine log |
| `start_tx()` | dropped: NAVTEX asks fldigi's UI to switch to transmit when it has queued a message. In the engine only a client starts a transmission. |
| `put_MODEstatus(mode)` | dropped: it only repeats the mode number, which the host announces itself |
| `put_MODEstatus("text", ...)` (CW, FSQ, IFKP) | `status`, slot `mode` (Olivia and Contestia sent the mode's name this way; modernised, they leave the mode label to the host) |
| `set_scope_mode`, `center_rxfilt_at_track`, `trx_xmit_wfall_queue`, `redraw_marker`, `Fl::awake` | dropped: these told the UI how to draw |
| `QsoHelper` (NAVTEX log records), KML output | `message` (`navtex.bulletin`: the bulletin's text, with its header's parts as fields; docs/PROTOCOL.md, "NAVTEX bulletins"). No log file or KML file: a client that wants one writes it. |
| `start_deadman`, `stop_deadman` | dropped: fldigi's own transmit time-out. The host has its own (section 4), which a modem cannot switch off. |
| `MilliSleep` | no-op: modems use it to wait for hardware; the audio sink does the pacing |
| `pskmail_notify_s2n` | no-op |
| FSK and CW keying outputs, `Cserial` | gone with RTTY's and CW's modernisation (S4b): the engine keys nothing but TCI |

Group C (Hell, FSQ, IFKP, WEFAX; `compat/shim_c.cxx`, details in
`compat/HOOKS.md`) added three sink functions, each with a default body:

| Sink function | Comes from | Default | Becomes |
|---|---|---|---|
| `image_start_kind(kind, width, height)` | Hell's raster (`IMAGE_HELL`, height 0: rows keep coming), WEFAX lines (`IMAGE_FAX`, height 0 until the fax ends) | calls `image_start` | `image-start` with `kind` |
| `image_row_grey(row, width, grey)` | the same | converts to RGB, calls `image_row` | `image-row`, format `gray8` |
| `message(kind, text, fields, n)` | FSQ (`fsq.rx`, `fsq.reply`, `fsq.alert`, `fsq.file`, `fsq.fileRequest`, `fsq.imageSend`), FSQ and IFKP (`heard`, `heardAged`, `heardClear`), WEFAX (`wefax.image`, `wefax.log`) | nothing | `message` with `fields` |

All three reach clients: Hell and fax rows as pictures of `kind` `hell`
and `fax`, grey, with height 0 at the start (they did not before the
review: the host refused a picture of height 0, and WEFAX was handed
blocks longer than it accepts, so it decoded nothing at all in the
engine); `message` as `rx.message`. The test `engine_image` plays a Hell
and a WEFAX recording through the host and the WebSocket and compares the
rows with `modem_decode`'s.

`fsq.reply` is a request: the modem never transmits by itself. The engine
hands it to the clients as an `rx.message` of kind `reply`; the client that
holds transmit decides and sends the answer like any other text, behind
the lock.

**Blocks.** The host hands a modem at most 512 samples a call, also after
converting to the modem's own rate (11,025 Hz for WEFAX): that is what
fldigi's receive loop does and what the modems were written for.

**Time.** The host keeps the audio clock (`Host::Impl::clock_ms`): the time
of the first sample of the next block, taken from the source's time
stamps. It follows a live source slowly (2 % of the difference per chunk)
and jumps when more than a quarter of a second is missing; a jump, and
every new source, starts a new stretch of the time line (`disc`). The
converter from the source's rate to 8 kHz adds no delay (measured: a burst
at 1.000 s comes out at 1.000 s) but holds back about 5.6 ms of audio, and
the clock allows for what is held. Event `audio.timeline` ties sample
numbers to times for clients. While transmitting, nothing is decoded and
events carry the time of day.

**The decoder's record.** `DecoderTrack` (`engine/events.h`) is what a
client that connects in the middle needs to know of a decoder: where its
text streams are, the tracked frequency, the metric, the status lines, the
open picture, the last message number. It is filled from the events
themselves, twice: by the host as it hands events over (always right) and
by the server from the events it has sent (what clients have seen). The
snapshot uses the server's; after an overflow the server takes the host's.

**Hooks that never reached the engine** (the shim had them and they did
nothing or only counted; gone with it in S4f):

- Hardware keying: none is left. The engine transmits audio over TCI and
  nothing else; RTTY and CW go out as audio tones. (RTTY's keying of a
  rig's FSK input left the modem in S4b, and with it fldigi's SYNOP weather
  decoder, whose only outputs were a log and a KML file; CW's keyers and
  key lines (`Cserial`, FLRIG, nanoIO, WinKeyer, the KY, ICOM and Yaesu CAT
  keyers, GPIO) and its QSK channel left in S4b too.)
- Records for a log: `QsoHelper` (NAVTEX bulletins; gone with S4b, and
  with them the NAVTEX settings `NVTX_AdifLog`, `NVTX_KmlLog`, `myLocator`;
  each bulletin is now a `navtex.bulletin` message instead),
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

**Settings.** The host owns a `SettingsStore` (`host/settings_store.h`),
the rows of `host/settings_table.inc`: each setting's type, fldigi name,
default and a line of description. The modems read it as their
`SettingsSource`; the host, RSID and SigID read it by name. Since S4d
(2026-12-03) it replaces fldigi's global `progdefaults`: the table was made
from fldigi's `CONFIG_LIST`, keeping the 190 settings some code here reads,
with their defaults. The receive controls (squelch, AFC, reverse) are each
decoder's `RxControls`, set by the host from client commands; fldigi's
`progStatus` is gone.

**Modes.** The host takes the list of modes, and a new modem object for
one, from the mode registry (`modems/base/registry.h`), which each modem
adds itself to. The engine has no mode table of its own.

**RSID and SigID** run in the host's receive loop on the same audio as the
modem, as in fldigi, while their settings (`modem.rsid`, `modem.sigid`)
are on.

**Bounds.** The engine runs unattended, so nothing in it may grow without
limit: received text kept for late clients (64,000 bytes); audio waiting
for the decoder (5 s of a live source, then the oldest is dropped; a file
waits); events waiting for the network thread (20,000 or 32 MB of reliable events,
then the queue is compacted and clients are told to resynchronise; 256
spectrum and scope frames, then the oldest go and are counted); data
waiting for one client (4 MB of events or 8 MB of picture rows, then the
client is closed with status 4001; 1 MB of spectrum and scope, then the
oldest go); a picture (60,000 rows); messages kept for late clients (500);
32 clients.is dropped); 32 clients. The shim collects no text, RSIDs, SigID marks or
pictures while an engine is listening. Transmit has its own (section 4).

**Two classes of event** (`engine/events.h`). Reliable: everything a
client cannot do without (state, text, messages, status, pictures,
replies). Bulk: spectrum rows and scope frames, where a newer one makes an
older one worthless. Bulk is dropped oldest first, and every drop is
counted and shows in the frame numbers a client sees. Reliable events are
never dropped without a word: if their queue overflows, the latest of each
state event and the replies are kept, the rest is counted as lost, and the
server broadcasts `resync` and a fresh snapshot. Offsets and message
numbers are counted in the host, where the data is made, so they are right
on both sides of the hole. Per client the server keeps three queues
(control, picture rows, bulk) and always sends the lower class first.

**Limits of the adapter**, all because of the globals:

- One modem at a time in the process.
- Changing mode shuts the old modem object down and starts the new one, as
  fldigi does; modem objects are kept and reused, not deleted.
- A setting changed while a modem runs takes effect when the modem next
  reads it, which for some settings is only at restart. The host restarts
  the modem after a settings change to be sure.
- `message` has no producer of the slot-based kind yet.
- The audio clock is kept by the host and stamps every event, but no
  unmodified modem can be handed it: an event's time is the block the
  modem was given when it spoke, not the moment its signal was on the air
  (a modem's own filters and interleaver delay it by its own amount).
- The engine collects no text outside its decoders' bounded records (until
  S4f the shim had buffers of its own, which it left alone while an engine
  listened).

## 4. Transmit

Built in session S2b (2026-12-01). The pieces are `engine/tx.h` (the state
every thread shares), the transmit part of `engine/host.cxx` (runs the
modem) and of `engine/tci.cxx` (keys the radio and feeds it audio). What a
client sees is in `docs/PROTOCOL.md` under "Transmit".

```
 client --tx.send--> text queue --tx_char()--> modem.tx_process()
                     (16,000 bytes)                   |  modem thread
                                                      v
                              tx_audio(): resample to the radio's rate
                                                      |
                                                      v
                                   audio ring (blocks above 0.25 s,
                                               never over 2 s)
                                                      |  TCI thread
 radio --TX_CHRONO "give me N samples"-->  take N, pad with zeros --TX_AUDIO--> radio
```

**Who does what.** The network thread checks the lock and the holder and
turns commands into requests in `TxControl`. For `tx.start` and `tx.tune`
that is one step under the mutex (`request_start`): everything is checked,
the transmission gets its number (`txId`) and the state becomes `starting`
before any work is handed on. The modem thread runs the
transmission: between two blocks of receive audio it looks for a request,
and while transmitting each turn of its loop is one `tx_process()` call, so
commands are still handled between calls. The TCI thread is the only one
that talks to the radio: it sends the key and unkey commands and answers
each of the radio's requests for audio from the ring.

**One transmission.**

1. `tx.start`: the network thread's `request_start` sets the state to
   `starting` and posts the work with its `txId`. The modem thread takes it
   up with `TxControl::begin(txId)`, which carries it out only if it is
   still that transmission and still `starting`: then the state is `tx`,
   and the host calls `tx_init()` and starts calling `tx_process()`.
   Anything in between cancels it (`tx.stop`, `tx.abort`, a lock, the
   holder going, the source closed or changed, the radio connection lost
   or replaced, five seconds passing), and a cancelled number is never
   carried out. A transmission also belongs to the radio connection it was
   asked for on (`radio_gen`): the TCI thread keys only for its own.
2. The TCI thread sees the state and, once an eighth of a second of audio
   is waiting in the ring (or all the modem has), sends `trx:R,true,tci;`
   (transmit, with audio from this connection and not the microphone).
   Audio first, key second: the first block the radio asks for is then
   whole. A modem that hangs before it has produced anything is never keyed. The radio starts
   sending `TX_CHRONO` frames; each is answered with one `TX_AUDIO` frame of
   exactly the length asked for.
3. The modem's audio passes `tx_audio()`, which resamples it and puts it in
   the ring, waiting while the ring holds more than a quarter of a second.
   That wait is what paces the modem to the radio.
4. The text source hands out the queue. When it is empty and the
   transmission is to end (`stopWhenEmpty`, or `tx.stop`), it answers "end
   of transmission" once. The modem sends its ending and `tx_process()`
   returns a negative number.
5. The host waits until the radio has taken everything in the ring, then
   sets the state to `rx`; the TCI thread sends `trx:R,false;`. The host
   calls `rx_init()` and receiving goes on. Receive audio that arrived
   during the transmission is thrown away.

Tune is the same with a sine wave from the host in place of the modem.

**What the radio says.** `TxControl::ptt` is the TCI thread's record of
how far the radio has followed: `off`, `key_sent`, `on` (the radio reports
it transmits), `unkey_sent` (the command is with the kernel), `lost` (the
connection went before the radio said it had stopped). It is in every `tx`
event beside the state, which is what the engine is doing. A state of
`stopping` is shown from the moment a transmission is told to end or has
handed the modem the end of its text.

**Placing a transmission on a frequency (IQ sources, S3c).** With a
wideband IQ source the decoder is tuned by its frequency on the air, and
the radio transmits at its VFO plus the tone. So between `starting` and
`begin()` the modem thread (`Host::tx_place`) works out the VFO that puts
the modem's tone at `engine.txAudioHz`, asking the modem which tone it
really sends for a carrier (`set_freq`, `get_txfreq_woffset`: FSQ's fixed
1500 Hz, `TxOffset`, a carrier clamped to the modem's limits), checks the
tone against the radio's filter and the VFO against the radio's
`if_limits`, and records the wanted VFO in `TxControl` (`want_vfo`). The
TCI thread sends `vfo` only while nothing is keyed and the radio session
is the one the start was asked on, and marks it confirmed when the radio
reports that VFO (`vfo_reported`). The modem thread polls every 10 ms
(`Host::tx_poll`); once confirmed it sets the modem's carrier to the tone
and begins. The TCI thread keys only when `TxControl::placement_ok` agrees
that the VFO it last heard is the one placed. A start whose VFO is not
confirmed runs into the 5-second start limit and is cancelled with reason
`vfo`. The receive carrier is put back when the transmission ends.

**Rig commands and a keyed radio.** A frequency or mode change never
reaches a keyed radio. `rig.set` is refused from `starting` on; a request
already accepted carries the number of the radio connection it was made
on and is dropped by the TCI thread if that connection has gone or if the
radio is keyed. While an unkey is not yet confirmed it waits, and goes
out when the radio has said it stopped. A request that was
accepted just before a `tx.start` is sent to the radio ahead of the key
command, in the same queue, so the radio is tuned first and keyed second
(the client was told `ok`, and the radio is not keyed yet). Everywhere
else `send_text` refuses `vfo` and `modulation` unless the state is `rx`
and nothing is keyed.

**One key for one transmission.** The TCI thread remembers the `txId` it
keyed for. When the transmission that runs is another one (one ended and
the next began before the thread looked) the radio is unkeyed first. It
is keyed again only when it is off: it has confirmed the unkey, or it
never confirmed the key and the unkey command went 300 ms ago. A radio
that confirmed the key and does not confirm the unkey is not keyed again;
after 2 s the connection is reset, which ends the waiting transmission
(reason `radio`). The `txId` is looked at again after every wait: before
the key, straight after it, and after waiting for audio.

**Stopping at once.** `TxControl::abort` is an atomic flag any thread may
set. The TCI thread looks at it on every turn of its loop (10 ms at most,
and between any two messages from the radio) and then sends no further
audio block. Nothing it sends can block it: every frame goes into a queue
and the socket never blocks. To unkey, audio frames not yet begun are
thrown away and the unkey command goes to the front. If the kernel has
not taken the command within 100 ms the connection is reset (a TCI server
stops transmitting for a client that is gone); so the command or the
reset is out about 120 ms after the decision. If a radio that confirmed
the key does not confirm the unkey within 2 s, the connection is reset as
well. What the radio then does, and how long the network takes, the
engine cannot bound. (This document used to say "at most 20 ms". That
ignored a radio that does not read, and was not true.) `tx_audio()` stops waiting and throws samples away, so the
modem thread is free within one `tx_process()` call. Nothing waits for
anything else.

**The lock** is `TxControl::locked`, true when the engine starts and not
stored anywhere. The TCI thread looks at it itself before every key
command, again straight after it (the lock may close between the check and
the send), and before every block of audio; it unkeys when the lock
closes. A mistake elsewhere in the engine cannot key a locked engine.

**What cannot grow or run on** (each of these is enforced where the data
is, not by trusting the caller):

| What | Limit | Where |
|---|---|---|
| Queued text | 16,000 bytes | `TxControl::add_text` |
| Audio produced in one transmission | the time limit, as a count of samples | `Host::Impl::tx_audio` |
| Time keyed, on the clock | the time limit; then 5 s more before the TCI thread unkeys by itself | host loop; `TciClient` |
| Calls for text after the end | 100,000, then the transmission is aborted | `Host::Impl::tx_char` |
| The audio ring | 2 s (the writer waits at 0.25 s; over 2 s is dropped) | `TxControl::put_audio` |
| One write from a modem | cut into pieces of 512 samples, each waiting for room | `Host::Impl::tx_audio` |
| One audio frame to the radio | 65,536 samples | `TciClient` |
| Waiting for the radio to take audio | 3 s without any being taken, then abort | `TxControl::put_audio` and `drain` (the writer); `TciClient` (3 s without a request for audio, also when the modem idles and writes nothing) |
| Commands waiting for the TCI thread | 16 | `TciClient::request` |

The time limit is `engine.txMaxSeconds` (default 300), cut to 1,800 at
most; for tune `engine.txTuneMaxSeconds` (default 30), 120 at most.

**When things go wrong.** The holder's connection ends, or the holder
answers no ping and sends nothing for 10 seconds while the engine
transmits: the network thread aborts and locks. The TCI connection ends: the TCI thread aborts (the radio
is no longer ours to unkey; a TCI server drops transmit when the client
that asked for it goes). The engine is told to stop: abort, then the TCI
thread unkeys before it closes the connection. The engine crashes: a signal
handler (`engine/main.cxx`) writes a ready-made unkey frame to the TCI
socket and shuts the socket down, using only calls that are safe in a
signal handler, then lets the crash proceed. If a frame was part sent, it
is first filled up with zeros so that the unkey frame is read as a frame.
The handler gives itself 300 ms in all; the shutdown follows whatever was
sent, and a TCI server stops transmitting for a client that is gone. This
is best effort: a crash at the wrong instruction can still garble the
stream, and then the closed connection is what unkeys. Code calls `exit()` (fldigi's
WEFAX does in one place): the same function runs from `atexit`. The engine
is killed with
SIGKILL or the machine loses power: nothing can run; the radio's own
transmit time-out is the last line.

**Not built.** Transmit to a sound card (there is no sound card output
yet); the keying outputs.

**Pictures (S4g).** `tx.picture` puts one picture beside the text queue
(`TxControl::Picture`, RGB; the server turns `gray8` into RGB). On the
modem thread the host first asks decoder 0's modem whether it takes the
size (`Modem::accepts_picture`), and asks again at `tx.start`, since the
mode may have changed. The transmit loop hands it to the modem
(`send_picture`) after `tx_init` and the opening RSID, or, during a
transmission, before the next `tx_process` call, unless the text has
already ended; then it waits for the next transmission. WEFAX's
`tx.start` needs one waiting. What empties the text queue drops it too.
MFSK and IFKP take a waiting picture before they ask for the next
character (since S4g; fldigi took the character first and dropped it, and
the end of the text with it, so a transmission with `stopWhenEmpty` and no
text never ended). A picture or a fax is one `tx_process` call of seconds
to minutes; `write_tx` answers commands meanwhile (as before) and now also
sets the modem's stop flag on `tx.stop` and `tx.abort`, so both end a
picture in the middle and not when the call returns.

**Identification on transmit.** RSID, CW ID, video ID and the pretone
follow the modem settings (`modem.TransmitRSid`, `modem.CWid`,
`modem.sendid`, `modem.sendtextid`, `modem.pretone`; all off by default)
and count against the time limit like any audio. For a modernised modem
the host makes CW ID, video ID and the pretone itself (`host/txout.h`),
sample for sample what fldigi's `modem` base class makes for the others.

## 5. Room for what comes later

Five things the engine is meant to do later. Wideband IQ input is built
for one channel, and many decoders for the modes that have been
modernised (both below); the rest is not. This section
says where each fits, so that building it changes the host and not the
contract in sections 1 and 2. The client's side of each is in
`docs/PROTOCOL.md` under the same five headings.

**Many decoders at once.** A decoder on every signal in the passband, of
different modes, chosen by signal identification. The interface allows it
as it stands: a modem gets everything through its context and emits
through its sink, and the host adds the decoder number (`Event::decoder`
in `engine/events.h`). Built since S4a for the modernised modems (PSK,
and RTTY, SCAMP, Throb, DominoEX, MT63, NAVTEX, Olivia and Contestia since S4b):
a client makes decoders with `decoder.create`, all on decoder 0's audio
(section 6). Still to come: signal identification as a module on this
interface, which reads the spectrum service and emits `message` events
("a signal of mode X at frequency F"), with the host answering by creating
a decoder. What cannot do it is the adapter of section 3: the unmodified
modems shared `progdefaults`, `active_modem`, `wf` and `trx_state`, so one
process ran one of them at a time, as decoder 0. That was a limit of the
shim, removed modem by modem in milestone 4 (`docs/MODERNISING.md`;
finished 2026-12-03), and not a property of the interface. Settings are
part of the same limit: a setting is one value for the whole engine today;
with a settings view per decoder, two RTTY decoders can have two shifts.

**A rolling audio buffer.** The host will keep the last few minutes of
input. For a modem nothing changes, and that is the point: it is handed
blocks and the audio clock says when each block is from. Whether that is
now, or four minutes ago and arriving faster than real time, the modem
cannot tell and must not care. Three rules follow, and they hold already:
a modem never reads the wall clock; it takes time only from the audio
clock; and every event is stamped by the host, when it is emitted, with
the audio time of the block being decoded (`Event::time_ms`) and the
stretch of the time line it is on (`Event::disc`). The spectrum service for a decoder
running in the past must be the spectrum of that past audio, so the
service is handed per decoder and not as one global "what the waterfall
shows now". Sources already stamp what they deliver (`Host::push_audio`,
`t0_ms`) and the host counts gaps.

**Wideband IQ input.** Built in S3c (2026-12-02) for decoder 0; the
client's side is "Wideband IQ input" in `docs/PROTOCOL.md`. The source is
complex samples around the radio's DDC centre in place of real audio, and
the host puts a channeliser between source and modem (`engine/iq.h`):

- On the TCI thread, `IqDecimator` brings the radio's IQ (48 kHz to
  1536 kHz, any whole multiple of 16 kHz) to 16 kHz complex, swapping I
  and Q first when `iq.swap` is on for that server. The 9 kHz window is a
  segment of that stream: the decimator mixes the stream by the window's
  offset from the DDC centre (`set_shift`, an NCO) before its filter, so
  the user moves the window anywhere the stream reaches clean
  (`max_shift`: 0.45 × the rate − 4500 Hz either side) without a command
  to the radio. The engine never sets the DDC (`send_text` refuses a
  `dds` with a frequency).
- On the modem thread, `IqSpectrum` makes the spectrum of the 9 kHz window
  (stream 1, for clients), and `IqChannel` cuts the decoder's channel out
  of it: the 4 kHz above the channel's dial, mixed down to the 8 kHz real
  audio every modem expects (upper sideband). The modem is handed that
  audio as from any other source.
- A modem's frequencies (its carrier, what it asks the spectrum service,
  the `frequency` event) are offsets within its channel. The host knows
  where the channel sits: `rfcarrier()` reports the channel's dial and
  `USB()` true, so every `rfHz` the host works out is right without the
  modem knowing the source is IQ. `rx.set rfHz` moves the channel so the
  carrier lands on that frequency; moving the window's centre moves the
  channel with it, so the decoder keeps its frequency on the air.
- The spectrum service handed to a modem still covers its channel, 0 to
  4000 Hz in 1 Hz bins (the shim's `waterfall`); the wide spectrum of the
  whole window is a different thing, for clients and later for signal
  identification.

Not built: a window wider than 9 kHz, a channel per decoder for many
decoders, and IQ from a recording.

## 6. What changes when a modem is modernised

Done for PSK in session S4a; the steps, and how to know a modem is done, are
in `docs/MODERNISING.md`. Per modem, checked against a reference of every
one of its modes and by the corpus:

1. The modem's constructor takes a `ModemContext` holding the six things
   in section 1. The host builds it.
2. `progdefaults.x` becomes a member of the modem's own settings struct,
   which the base class fills from the settings view when the modem is made
   and when the host says a value changed (`settings_changed()`). The modem
   declares its settings (name, type, default, text) in a table beside the
   struct. `progStatus`'s receive controls become the decoder's
   `RxControls`.
3. `wf->` becomes the spectrum service in the context.
4. `put_rx_char()` and the rest become members of the base class that call
   the event sink in the context. The shim hooks that modem used are
   deleted when no other modem uses them.
5. `get_tx_char()` and `TXscard->Write()` become the transmit text source
   and audio sink. The modem writes plain samples: the transmit level, the
   limiter and the soft start are the host's (`host/txout.h`), and so are
   CW ID, video ID and the pretone, which the host sends for every modem,
   modernised or not, before `tx_init()` and after the modem's ending.
6. `active_modem` and `trx_state` go: the host tells the modem what to do
   by calling it.
7. Every `static` variable in the modem's code becomes a member: with two
   modems in one process a static is shared.

When a modem has no global left, the host can run many of them at once,
each with its own context and its own decoder number on its events. The
engine does: `decoder.create` (`docs/PROTOCOL.md`, "Decoders")
makes a decoder beside decoder 0 on the same audio. In `engine/host.cxx`
each decoder is a `Dec`: the modem, its receive controls, its carrier, and
the making of its events. Decoder 0 is the one that transmits and the one
RSID and SigID listen beside, reporting to decoder 0's events. (Until S4b
it was also the only one that could run a modem not yet modernised.) The event
types and the queue are as they were.

Two tests hold a modernised modem to it: `modern_alone` links the modernised
modems, RSID and SigID with the host's pieces and nothing of fldigi's, so a
global is a link error, and runs two of each modem (and two RSIDs and two
SigIDs) on one stream of audio;
`modern_guard` reads their sources for an include or a name that is not
allowed.

A new protocol that was never in fldigi is written straight against
section 1 and 2 and needs no shim.
