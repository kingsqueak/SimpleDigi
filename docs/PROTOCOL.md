# The client protocol

How a client (the Avalonia UI, `clients/sdcli.py`, a script) talks to
`simpledigi-engine`. Protocol version **1**. Written in session S2a
(2026-12-01); transmit and rig control added in session S2b the same day.

Borrowed from what is already in use here:

- From **TCI**: one WebSocket carries everything; text frames for control,
  binary frames for bulk data; the server speaks first and describes itself.
- From the **Zeus StationEngine** contract: binary frames are little-endian
  with a fixed 16-byte header (type, flags, sequence, time); JSON field
  names are camelCase; the engine binds to loopback unless told otherwise;
  changes are additive and unknown things are ignored, not errors.
- Unlike Zeus, commands do not go over a separate HTTP API. A second
  transport would be a second thing to implement in every client, and the
  engine has no web server.

## Transport

- One WebSocket (RFC 6455), `ws://HOST:PORT/`. Default port **52701**.
  Default bind `127.0.0.1`; `--bind lan` (or `"bind": "lan"` in the settings
  file) listens on all interfaces.
- No TLS, no compression, no authentication. Like TCI, it is meant for the
  same machine or a trusted LAN. Do not expose it to the internet.
- **Text frames** are one JSON object each, UTF-8.
- **Binary frames** are spectrum, scope and picture data, server to client only.
  A client never sends a binary frame; the engine closes the connection if
  one arrives.
- Several clients may be connected at once. All see the same events.
  Commands from any of them act on the one engine.
- The engine answers WebSocket pings. It sends pings only to the client
  that holds transmit, and only while transmitting (see "The lock"); a
  client must answer them, as every WebSocket library does by itself.

## Greeting

The engine sends two text frames as soon as the WebSocket opens:

```json
{"event":"hello","protocol":"simpledigi","version":1,"engine":"0.1.0","clientId":3,
 "capabilities":["rx","tx","rig","spectrum","scope","images","rsid","sigid","audio.tci","audio.wav","settings"]}
{"event":"state", ...}
```

- `version` is the protocol version, an integer. It goes up only for a
  change that would break an existing client. A client that sees a higher
  number than it knows should say so and may carry on.
- `capabilities` lists what this build of the engine can do. A client checks
  it before offering a feature. `tx` means the `tx.*` commands work and
  `rig` means `rig.set` does; an engine without them answers
  `not_implemented`. Having `tx` in the list does not mean transmitting is
  allowed: the engine starts locked (see "Transmit").
- `clientId` is this connection's number. It is how the engine names the
  client that holds the right to transmit (`holder` in the `tx` event).
- `state` is the full snapshot described under "State". With it a client
  can attach at any moment and show the right thing at once.

## Rules for compatibility

- New fields may be added to any object. Ignore fields you do not know.
- New events, commands and binary frame types may be added. Ignore events
  and binary types you do not know. An unknown command gets
  `unknown_command`.
- Fields are never renamed or given a new meaning within a version.
- Binary type numbers are never reused.

## Commands and replies

A command is `{"cmd": NAME, ...fields}`. A client may add `"id"`: a string,
or a whole number up to 2^53 (the engine keeps numbers as 64-bit floating
point, so a larger integer would come back rounded). The reply carries it
back so replies can be matched to commands. `"id": null` is the same as no id.

`"decoder"` (a whole number, default 0) says which decoder a command is
for. Every event that comes from a decoder carries it. This engine runs one
decoder, number 0, and answers `out_of_range` to any other; see "Room for
what comes later" for how more are added.

Every command gets exactly one reply, sent only to the client that asked:

```json
{"reply":"mode.set","id":7,"ok":true}
{"reply":"mode.set","id":7,"ok":false,"error":"unknown_mode","message":"no mode named BPSK32"}
```

`error` is one of a fixed set of words (below); `message` is text for a
person. A reply may carry more fields; they are listed with each command.
A change made by a command is also announced to **all** clients as an event,
so a client updates its display from events, not from replies. The event
may arrive before or after the reply.

Error words: `bad_json`, `bad_request` (a field is missing or of the wrong
type), `unknown_command`, `unknown_mode`, `unknown_setting`, `out_of_range`,
`not_implemented`, `tx_locked`, `not_holder`, `busy` (not while
transmitting), `no_radio` (needs a connected radio), `not_authorized`,
`failed` (the engine tried and could not; see `message`). A client treats an error
word it does not know as `failed`.

### Engine

| Command | Fields | Reply fields | Does |
|---|---|---|---|
| `ping` | | | Nothing. For checking the link. |
| `state.get` | | `state` | Returns the snapshot. |
| `engine.quit` | | | Saves settings and stops the engine. |

### Modes and receive

| Command | Fields | Does |
|---|---|---|
| `mode.list` | | Reply has `modes`: a list of `{"name","longName","bandwidthHz","adifMode","adifSubmode"}`, from the engine's mode registry, plus `sampleRate` for modes the engine has already run. **Clients take the list of modes from here and do not hard-code it.** |
| `mode.set` | `mode` (name from the list, case ignored) | Starts that modem at the current carrier. Event `mode`. |
| `rx.set` | any of `carrierHz` (number, 0 to 4000), `afc` (bool), `squelch` (bool), `squelchLevel` (0 to 100), `reverse` (bool) | Sets the receive controls. Event `rx`. |
| `rx.history` | `maxChars` (optional) | Reply has `text`, the most recent received text the engine kept (up to 64,000 bytes, channel `rx` only), and `offset`, the stream offset of its first character. For a client that connects after decoding began. |
| `rx.clear` | | Empties that history. |

### Audio

| Command | Fields | Does |
|---|---|---|
| `audio.open` | `source`: `"tci"` with `host`, `port`, `receiver` (default 0); or `"wav"` with `path`, `pace` (`"realtime"` or `"fast"`, default realtime), `loop` (bool) | Closes any open source and opens this one. Event `audio`. A TCI source that drops is retried every 3 seconds, and is remembered: the engine reconnects to it the next time it starts. A recording is not remembered. |
| `audio.close` | | Event `audio` with state `closed`. |
| `audio.set` | `gainDb` (-60 to 60) | Gain applied to receive audio before the modem: the attenuator for a TCI server that sends audio at full scale with no level control of its own. Kept in the settings file. Event `audio`; the `audio.level` events show its effect (`postPeakDbfs`, `postRmsDbfs`). |

### High-rate streams

| Command | Fields | Does |
|---|---|---|
| `stream.set` | `spectrum`: `{"enabled", "loHz", "hiHz", "every"}`; `scope`: `{"enabled"}`; `images`: `{"enabled"}`; reserved: `events`, `decoders` | Per client. Both streams are off until asked for. `loHz` and `hiHz` choose the slice (default 0 to 4000); `every` sends one row in N (default 1). The reply repeats the settings in force. |

### Settings

| Command | Fields | Does |
|---|---|---|
| `settings.list` | `prefix` (optional) | Reply has `settings`: a list of `{"key","type","value","default","doc"}`. `type` is `bool`, `int`, `double` or `string`. |
| `settings.get` | `key` | Reply has `value`. |
| `settings.set` | `key`, `value` | Event `settings`. The running modem is restarted so the value takes effect. |
| `settings.save` | | Writes the settings file now. It is also written when the engine stops. |

Keys are `modem.NAME` for the modems', where `NAME` is the fldigi variable
name (`modem.rtty_shift`, `modem.PSKsweetspot`), and `engine.NAME` for the
engine's own (port, bind, start-up audio source, mode, carrier). The
`engine.` values are what the engine starts with: `mode.set`, `rx.set` and
`audio.open` keep them up to date, and setting one with `settings.set`
changes the file, not the running engine. The exceptions are the transmit
limits `engine.txMaxSeconds` and `engine.txTuneMaxSeconds`, which are read
each time a transmission starts.

### Rig

| Command | Fields | Does |
|---|---|---|
| `rig.set` | either or both of `frequencyHz` (10,000 to 25,000,000,000) and `modulation` (a name the radio knows, such as `DIGU`: letters, digits, `-` and `_`, 16 at most) | Tunes the radio and sets its mode, over TCI, on the receiver given to `audio.open`. The reply says only that the request was sent; the change arrives as a `rig` event when the radio reports it. `no_radio` without a connected TCI server, `busy` while transmitting. |

`rig.set` does not need the transmit lock opened: changing frequency does
not key the radio.

### Transmit

| Command | Fields | Reply fields | Does |
|---|---|---|---|
| `tx.unlock` | | | Allows transmitting and makes this client the holder. `not_holder` if another client holds it. Event `tx`. |
| `tx.lock` | | | Forbids transmitting. A transmission in progress is aborted. Any client may send it. Event `tx`. |
| `tx.send` | `text` (1 to 16,000 bytes of UTF-8) | `queued` | Appends to the transmit text queue. May be sent before `tx.start` or during a transmission. `out_of_range` if the queue would then hold more than 16,000 bytes; nothing is added in that case. |
| `tx.start` | `stopWhenEmpty` (bool, default true) | | Keys the radio and sends the queue in the current mode at the current carrier. With `stopWhenEmpty` the transmission ends by itself when the queue is empty; without it the modem idles until `tx.stop`. |
| `tx.stop` | `afterQueue` (bool, default false) | | Ends the transmission cleanly: the modem finishes the character or frame it is in and sends its ending, then the radio is unkeyed. Text still queued is dropped, unless `afterQueue` is true: then it is sent first. Sent right behind a `tx.start` that has not begun yet, it cancels that start (which then answers `failed`). |
| `tx.abort` | | | Unkeys now and empties the queue. Any client may send it, in any state; it is never refused. |
| `tx.tune` | `on` (bool) | | A steady carrier at the audio carrier frequency, for tuning. Ends with `on: false`, `tx.abort`, or by itself after `engine.txTuneMaxSeconds`. |
| `tx.set` | `levelDb` (-60 to 0) | | Level of the transmit audio. Kept in the settings file (`engine.txLevelDb`). Event `tx`. |

`tx.send`, `tx.start`, `tx.stop`, `tx.tune` and `tx.set` are obeyed only
from the holder: `tx_locked` while the engine is locked, `not_holder` from
any other client. `tx.start` and `tx.tune` also answer `no_radio` when no
TCI server is connected and `busy` when a transmission or tune is already
running. `tx.start` answers `not_implemented` in a mode that sends only
pictures (WEFAX): there is no command for sending a picture yet.

While the engine transmits it does not receive (the decoder is not fed),
and `mode.set`, `rx.set` with `carrierHz` or `reverse`, `settings.set` of a
`modem.` key, `audio.open` with a recording and `rig.set` answer `busy`.
`audio.open` with a TCI source and `audio.close` are obeyed: they abort the
transmission first.

Transmitted text comes back, as the modem sends it, in `rx.text` events
with `channel` `echo`.

#### The lock

- The engine **starts locked, every time**. The lock is not in the settings
  file and no option opens it at start-up.
- `tx.unlock` opens it for one client, the holder. Nothing is keyed by
  unlocking.
- It closes again on `tx.lock` from any client, when the holder's
  connection ends for any reason, and when the engine stops. Closing it
  aborts a transmission and empties the text queue.
- While it transmits, the engine sends the holder a WebSocket ping every 2
  seconds. If nothing at all arrives from the holder for 10 seconds, the
  engine takes it as gone: a client on another machine that loses power or
  network cannot leave the transmitter on. A client that transmits must
  therefore keep reading its connection.
- While it is closed the engine's TCI client refuses to send the command
  that keys the radio, whatever the rest of the engine asks of it.

#### What stops a transmission

Every transmission ends in an `tx` event with `state` `rx` and a `reason`:

| `reason` | Why |
|---|---|
| `done` | The queue was sent (`stopWhenEmpty`), or the modem ended by itself. |
| `stopped` | `tx.stop`, or `tx.tune` with `on: false`. |
| `aborted` | `tx.abort`. |
| `locked` | `tx.lock`. |
| `client_gone` | The holder's connection ended, or nothing came from the holder for 10 seconds. The engine unkeys, empties the queue and locks. |
| `timeout` | The transmission reached `engine.txMaxSeconds` (default 300; the engine never allows more than 1,800), or a tune reached `engine.txTuneMaxSeconds` (default 30, at most 120). Both are read when a transmission starts. |
| `radio` | The TCI connection was lost or closed, the radio asked for no audio for 3 seconds while keyed, or it asked at a sample rate the transmission was not made for. |
| `engine_exit` | The engine is stopping. |

These limits are hard and no command lifts them:

| What | Limit |
|---|---|
| Text waiting to be sent | 16,000 bytes |
| One transmission | `engine.txMaxSeconds`, at most 1,800 s, counted both as audio produced and on the clock |
| One tune | `engine.txTuneMaxSeconds`, at most 120 s |
| Transmit audio waiting for the radio | about a quarter of a second in normal running, never more than 2 seconds |
| Radio keyed with no audio being asked for | 3 seconds |

The radio is unkeyed by the engine's TCI client, on its own thread, as soon
as the lock closes, an abort is asked for, or its own clock says the
transmission has run a few seconds past the limit; it does not wait for the
modem. When the engine stops (also on SIGINT and SIGTERM) it unkeys before
closing the connection. If the engine crashes, or code in it calls
`exit()`, a handler sends the unkey command and closes the TCI connection
before the process dies (best effort, within 300 ms). If the
engine is killed outright (SIGKILL, power loss) nothing in it can run: then
only the TCI server's own handling of a lost client, and the radio's own
transmit time-out, stop the transmitter. **Set the radio's transmit
time-out.**

## Events

An event is `{"event": NAME, ...fields}`, sent to every client.

Every `rx.*` event also carries:

- `decoder`: which decoder it came from (always 0 for now).
- `timeMs`: the time, on the engine's audio time line (Unix milliseconds),
  of the audio the event is about. For live audio that is close to now;
  for a recording it is the recording's own time line, also when played
  fast. It is not the time the event was sent.

| Event | Fields | When |
|---|---|---|
| `hello` | see Greeting | Once, first. |
| `state` | see State | Once after `hello`. |
| `mode` | `mode`, `bandwidthHz`, `sampleRate` | The mode changed. |
| `rx` | `carrierHz`, `afc`, `squelch`, `squelchLevel`, `reverse` | A receive control changed. |
| `rx.text` | `channel` (`rx`, `echo`, `secondary`), `offset`, `audioHz`, `text`, `style` (`recv`, `xmit`, `ctrl`, `skip`, `altr`) | Decoded text. Characters that arrive close together are sent as one event. `offset` is the position of the first character of `text` in that decoder's stream for that channel, counted in characters (Unicode code points) from when the decoder started; it never goes back, also not after `rx.clear`. `audioHz` is where the decoder was tuned. |
| `rx.message` | `timeMs`, `freqHz`, `snrDb`, `dtS`, `text`, `fields` | One whole decoded frame from a slot-based or packet protocol. No mode emits it yet. |
| `rx.status` | `slot` (`main`, `s1`, `s2`, `mode`), `text`, `timeoutS`, `dim` | A status line changed. `mode` is the mode label as the modem words it (for Olivia and Contestia it shows tones and bandwidth); no modem on this branch sends it yet. |
| `rx.metric` | `value` (0 to 100), `squelchOpen` | Signal quality, at most 5 a second. |
| `rx.frequency` | `audioHz`, `bandwidthHz` | The modem's tracked carrier or width changed (AFC), at most 5 a second. |
| `rx.channelText` | `channel`, `audioHz`, `text` | Text from the multi-signal scanner. |
| `rx.channelClear` | `channel` | That scanner channel went quiet. Sent only for a channel that has shown text (`rx.channelText`) since it was last cleared. |
| `audio` | `source` (`none`, `tci`, `wav`), `state` (`closed`, `connecting`, `running`, `ended`, `error`), `detail`, `sampleRate`, `gainDb` | The audio source changed state. `ended` means a file was played to its end and the decoder has been flushed. |
| `audio.level` | `peakDbfs`, `rmsDbfs`, `clippedPct`, `clipping`, `overPct`, `postPeakDbfs`, `postRmsDbfs`, `postClipping`, `gainDb` | Once a second while audio runs. Two pairs of levels: `peakDbfs` and `rmsDbfs` are the source's own samples, before the gain of `audio.set`; `postPeakDbfs` and `postRmsDbfs` are the same after the gain, which is what the modem is given. **A level meter shows the post pair; the first pair is for warning about the source.** `clippedPct` is the share of source samples at or beyond full scale and `clipping` is true above 0.1 %; `overPct` is the share strictly above full scale. TCI audio is floating point and is not flattened by the engine, so `peakDbfs` above 0 means the source runs over full scale without flattening, and lowering `gainDb` recovers it; `peakDbfs` at exactly 0 with a high `clippedPct` means it was flattened before it reached the engine, which attenuation here cannot repair (lower the level at the radio). `postClipping` is true when more than 0.1 % of samples are at or beyond full scale after the gain: that is the warning a UI shows. |
| `rig` | `connected`, `protocol`, `device`, `frequencyHz`, `modulation`, `sideband` (`usb`, `lsb`), `filterLoHz`, `filterHiHz`, `transmitting` | Rig state as the radio reports it. |
| `tx` | `locked`, `holder` (a `clientId`, or null), `state` (`rx`, `tx`, `tune`), `queued` (bytes of text waiting), `levelDb`, `reason` (why the last transmission ended; absent before the first) | The lock, the holder or the transmit state changed. Not sent for every change of `queued`. |
| `settings` | `key`, `value` | A setting changed. |
| `image.start` | `imageId`, `width`, `height`, `format` (`rgb8`) | A modem began receiving a picture (MFSK, THOR). Its rows follow as binary frames of type 3, for clients that asked for them. |
| `image.end` | `imageId`, `rows` (rows received), `height` | The picture is complete, or was cut short. |
| `rx.cwSpeed` | `wpm` | CW: the receive speed the decoder measured. |
| `rx.rsid` | `mode`, `audioHz`, `endOfTransmission`, `switchRequested` | An RSID (a mode announcement) was heard. Only while the setting `modem.rsid` is on. `switchRequested` means fldigi would now change to that mode; the engine reports and changes nothing, the client decides. |
| `rx.sigid` | `mode`, `label`, `audioHz`, `confidence` (percent) | Signal identification named a signal in the passband. Only while `modem.sigid` is on. |

### State

The `state` event, and the reply to `state.get`, hold the latest of each:

```json
{"event":"state",
 "mode":  {"mode":"BPSK31","bandwidthHz":31.25,"sampleRate":8000},
 "rx":    {"carrierHz":1000,"afc":true,"squelch":true,"squelchLevel":5,"reverse":false},
 "audio": {"source":"tci","state":"running","detail":"192.168.16.1:50001","sampleRate":48000,"gainDb":0},
 "rig":   {"connected":true,"protocol":"ExpertSDR3,2.0","device":"SimpleHPSDR","frequencyHz":14070000,
           "modulation":"DIGU","sideband":"usb","filterLoHz":100,"filterHiHz":3000,"transmitting":false},
 "tx":    {"locked":true,"holder":null,"state":"rx","queued":0,"levelDb":-6}}
```

Received text is not in the snapshot; ask for it with `rx.history`.

## Room for what comes later

Five things the engine is meant to grow into. None is built. Each is
written down here so that it can be added under the compatibility rules
above, as new fields, events and commands, without a client written today
breaking. The commands named in this section exist now and answer
`not_implemented`.

### 1. Many decoders at once

The engine will run a decoder on every signal in the passband, of
different modes, with signal identification choosing the mode for each.

- Nothing in the protocol means "the current modem". Every `rx.*` event
  carries `decoder`; `rx.text` and `rx.frequency` carry the frequency.
  Commands that act on a decoder (`mode.set`, `rx.set`, `rx.history`,
  `rx.clear`) take `decoder`, default 0.
- Decoder 0 is the one the operator tunes by hand. It always exists, which
  is why a simple client can ignore the field.
- Decoders are made and removed with `decoder.create` (`mode`, `carrierHz`
  or `rfHz`, optional `fromTimeMs`; the reply has the new `decoder`
  number), `decoder.destroy` (`decoder`) and `decoder.list`. The engine
  will also make them itself; either way clients hear `decoder.created`
  (`decoder`, `mode`, `audioHz`, `rfHz`, `origin`: `client` or `sigid`) and
  `decoder.destroyed`. Numbers are not reused within a run.
- The `state` snapshot will gain `decoders`, a list with one entry per
  decoder holding what `mode` and `rx` hold today. `mode` and `rx` stay and
  describe decoder 0.
- `rx.channelText` and `rx.channelClear` are fldigi's own multi-signal
  scanner inside one PSK or RTTY modem. They stay for as long as that code
  is used, and are replaced by real decoders with their own `rx.text`.
- A client that wants only some decoders will say so with the per-client
  filter in point 4.

What stands in the way is not the protocol: today's unmodified modems
share global variables, so the engine can run one at a time
(`docs/INTERFACE.md`).

### 2. A rolling audio buffer and a time line

The engine will keep the last few minutes of receive audio, so that a
decoder can be started on audio from before the click, a time range can be
decoded again with another mode or other settings, and a clip can be saved
as a WAV file for the test corpus.

- Time on the wire is already the audio time line, not "now": `timeMs` on
  every `rx.*` event and on every spectrum row is the time of the audio
  concerned.
- `audio.buffer` will report what is held (`fromTimeMs`, `toTimeMs`,
  `sampleRate`). The `audio` event and state will gain the same fields.
- `decoder.create` with `fromTimeMs` (and optionally `toTimeMs`) starts a
  decoder in the past. It catches up faster than real time; its events
  carry the old `timeMs`, so a client orders text by `timeMs` and
  `decoder`, never by arrival. A decoder with `toTimeMs` ends by itself
  (`decoder.destroyed`, `reason`: `finished`).
- `audio.export` (`fromTimeMs`, `toTimeMs`, `path`, optional `rfHz` and
  `bandwidthHz` to cut one signal out) writes a WAV file on the engine's
  machine.

### 3. Wideband IQ input

TCI can deliver IQ at 48 to 192 kHz in place of 3 kHz of audio. The engine
may then watch a whole digital segment and give each decoder its own
down-converted channel.

- Frequencies come in two forms, and a field's name says which. `...Hz`
  fields named `audioHz` or `carrierHz` are offsets in the audio of a
  receiver; `rfHz` is the frequency on the air. Where an event or command
  has one, it may have the other: `rx.text`, `rx.frequency`, `rx.message`
  and `decoder.created` will gain `rfHz` when the engine knows the dial
  frequency, and `rx.set` and `decoder.create` will take `rfHz` in place
  of `carrierHz`. With an audio source, `rfHz` is the dial frequency plus
  (USB) or minus (LSB) `audioHz`. With an IQ source there is no audio
  offset and only `rfHz` is given.
- The `audio` event and state will gain `kind` (`audio` or `iq`),
  `centerRfHz` and `spanHz`. `audio.open` will take `kind`.
- The spectrum frame does not assume 0 to 4000 Hz: `startHz`, `hzPerBin`
  and `bins` describe the row, and the limits of `stream.set`'s `loHz` and
  `hiHz` will follow the source's span. For RF, a 64-bit `refRfHz` will be
  added to the spectrum header after `dbPerStep` (`headerLen` grows to 44):
  the frequency on the air of offset 0. `startHz` is then an offset from
  it, which a 32-bit float holds exactly; an RF frequency it would not.
  A row holds at most 65,535 bins, so a wide span uses wider bins.

### 4. Several clients, and clients on other machines

Already so: any number of clients (32 at most), all told of every change,
the full state on connect, and spectrum and scope chosen per client.

- **Choosing events per client.** `stream.set` will take `events`, a list
  of event names or prefixes (`["rx.text","rig"]`) and `decoders`, a list
  of decoder numbers; a client then receives only those. Without them a
  client receives everything, as now. `hello`, `state` and replies are
  always sent. A monitor that wants text and no spectrum already gets that
  today by not asking for spectrum.
- **Who may transmit** (built; see "Transmit"). The engine starts locked. `tx.unlock` unlocks it and makes the
  client that sent it the holder. Only the holder's `tx.send`, `tx.start`,
  `tx.stop`, `tx.tune` and `tx.set` are obeyed; any other client gets the error
  `not_holder`. Any client may send `tx.abort` and `tx.lock`: stopping a
  transmission must never be refused. The holder gives the right up with
  `tx.lock`; if the holder's connection ends, the engine unkeys, empties
  the queue and locks. The `tx` event and state carry `holder` (a
  `clientId`, or null).
- **Before listening on anything but loopback.** The first version has no
  authentication and no encryption, and `--bind lan` is for a network you
  trust entirely. Before that changes for the better, in this order:
  1. A token. The engine is given one (settings file or environment); a
     client presents it in the `Authorization: Bearer` header of the
     WebSocket request, or as the first command, `auth` (`token`), for
     clients that cannot set headers. Without it the engine sends `hello`
     with `"authRequired": true` and answers everything else
     `not_authorized`.
  2. Roles: a token may be marked receive-only, so a monitor on another
     machine can never become the transmit holder.
  3. Refusing browser requests whose `Origin` is not on a list, as Zeus
     does, so a web page cannot reach an engine on the same machine.
  4. TLS (`wss://`), by a reverse proxy in front of the engine or a TLS
     library in it. Without TLS the token crosses the network in clear.

### 5. Decoded text as structured data

A UI should be able to build per-station conversations and fill a log
entry from what was decoded.

- `rx.text` gives every character a stable address: `decoder`, `channel`
  and `offset`.
- An annotation event will tag a span of that text:
  `rx.annotation` with `decoder`, `channel`, `start` and `end` (offsets,
  end not included), `kind` (`callsign`, `grid`, `name`, `report`, `qth`,
  `cq`, `frequency`, ...; a client ignores kinds it does not know),
  `value` (the tidied form: `KC2RGW`, `FN30`), `confidence` (0 to 1) and
  `timeMs`. An annotation arrives after the text it points at, possibly
  much later, and a later one for the same span replaces the earlier.
- `rx.message` events from slot-based protocols carry the same facts in
  their `fields` (`call`, `grid`, `report`), so both lead to one model in
  the client.
- `rx.history` returns `offset` with its text, so annotations still fit
  text fetched later. Annotations themselves will be fetched the same way
  (`rx.history` with `annotations: true`).

Not covered: text from fldigi's in-modem scanner (`rx.channelText`) has no
offsets and will get no annotations; it is replaced by real decoders.

## Binary frames

All numbers little-endian. Every frame starts with the same 16 bytes:

| Offset | Type | Field |
|---|---|---|
| 0 | u8 | `type`: 1 spectrum row, 2 scope, 3 image row |
| 1 | u8 | `flags`: 0 for now |
| 2 | u16 | `headerLen`: bytes before the payload, counting these 16 |
| 4 | u32 | `seq`: counts up by one for each frame of this type meant for this client (after `every`); a gap means frames were dropped because the client was reading too slowly. Starts at 0 for each connection and wraps at 2^32. |
| 8 | f64 | `timeMs`: Unix time in milliseconds. For a spectrum row it is the time of the first audio sample in the row, from the engine's audio clock, not the time the row was sent. |

A client reads `headerLen` and starts the payload there, so fields can be
added to a header later without breaking it.

### Type 1: spectrum row (`headerLen` 36)

| Offset | Type | Field |
|---|---|---|
| 16 | u8 | `format`: 1 = one unsigned byte per bin |
| 17 | u8 | reserved, 0 |
| 18 | u16 | `bins`: number of bins in the payload |
| 20 | f32 | `startHz`: audio frequency of the first bin |
| 24 | f32 | `hzPerBin` |
| 28 | f32 | `refDb`: level in dBFS that byte value 255 stands for |
| 32 | f32 | `dbPerStep`: dB per byte step |

Level of a bin in dBFS = `refDb - (255 - value) * dbPerStep`. The engine
sends 1 Hz bins, `refDb` 0 and `dbPerStep` 0.5, so a byte covers 0 to
-127.5 dBFS, and a full-scale sine reads 0. A row is made every 512 samples
at 8 kHz: 15.6 rows a second, about 62 kB a second for the full 4000 bins.
This is the same spectrum the modems use for squelch and AFC.

### Type 2: scope (`headerLen` 24)

| Offset | Type | Field |
|---|---|---|
| 16 | u8 | `kind`: 1 phase, 2 trace, 3 video, 4 xy |
| 17 | u8 | `flags`: bit 0 = highlight (phase), autoscale (trace, video) |
| 18 | u16 | `count`: number of values |
| 20 | u32 | reserved, 0 |

Payload: `count` f32 values; for `xy`, `count` pairs of f32 (real,
imaginary). For `phase`, `count` is 2: phase in radians, then quality 0 to 1.

### Type 3: image row (`headerLen` 28)

| Offset | Type | Field |
|---|---|---|
| 16 | u32 | `imageId`: as in `image.start` |
| 20 | u16 | `row`, from 0 at the top |
| 22 | u16 | `width`: pixels in the row |
| 24 | u8 | `format`: 1 = RGB, 3 bytes a pixel |
| 25 | 3 bytes | reserved, 0 |

Payload: `width` pixels. Rows arrive as the modem decodes them, a few a
second, and a row may be sent again (THOR and MFSK can correct the slant of
a picture afterwards).

## A session, start to finish

```
client                                   engine
  | <------------------------------------ {"event":"hello","version":1,...}
  | <------------------------------------ {"event":"state",...}
  | {"cmd":"mode.list","id":1} --------->
  | <------------------------------------ {"reply":"mode.list","id":1,"ok":true,"modes":[...]}
  | {"cmd":"mode.set","mode":"BPSK31"} ->
  | <------------------------------------ {"reply":"mode.set","ok":true}
  | <------------------------------------ {"event":"mode","mode":"BPSK31",...}
  | {"cmd":"rx.set","carrierHz":1500} -->
  | <------------------------------------ {"reply":"rx.set","ok":true}
  | <------------------------------------ {"event":"rx","carrierHz":1500,...}
  | {"cmd":"audio.open","source":"tci","host":"127.0.0.1","port":50701} ->
  | <------------------------------------ {"event":"audio","state":"connecting",...}
  | <------------------------------------ {"event":"rig","connected":true,...}
  | <------------------------------------ {"event":"audio","state":"running",...}
  | <------------------------------------ {"event":"audio.level","peakDbfs":-9.1,...}
  | <------------------------------------ {"event":"rx.text","channel":"rx","text":"CQ CQ de "}
```

Sending text (the radio keys at `tx.start`):

```
  | {"cmd":"tx.unlock"} ---------------->
  | <------------------------------------ {"event":"tx","locked":false,"holder":3,"state":"rx",...}
  | {"cmd":"tx.send","text":"CQ CQ de KC2RGW k\n"} ->
  | <------------------------------------ {"reply":"tx.send","ok":true,"queued":18}
  | {"cmd":"tx.start"} ----------------->
  | <------------------------------------ {"event":"tx","locked":false,"holder":3,"state":"tx",...}
  | <------------------------------------ {"event":"rig","transmitting":true,...}
  | <------------------------------------ {"event":"rx.text","channel":"echo","text":"CQ CQ de "}
  | <------------------------------------ {"event":"tx","state":"rx","reason":"done",...}
  | <------------------------------------ {"event":"rig","transmitting":false,...}
  | {"cmd":"tx.lock"} ------------------>
  | <------------------------------------ {"event":"tx","locked":true,"holder":null,"state":"rx",...}
```
