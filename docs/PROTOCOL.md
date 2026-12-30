# The client protocol

How a client (the Avalonia UI, `clients/sdcli.py`, a script) talks to
`simpledigi-engine`. Protocol version **2**, WebSocket subprotocol
`simpledigi-v2`. Version 1 was written in sessions S2a and S2b (2026-12-01);
version 2 came out of the design review of the same day (session S2c) and
is not compatible with it. "What changed from version 1" at the end lists
the differences.

Borrowed from what is already in use here:

- From **TCI**: one WebSocket carries everything; text frames for control,
  binary frames for bulk data; the server speaks first and describes itself.
- From the **Zeus StationEngine** contract: binary frames are little-endian
  with a fixed header (type, flags, sequence, time); JSON field names are
  camelCase; the engine binds to loopback unless told otherwise.
- Unlike Zeus, commands do not go over a separate HTTP API. A second
  transport would be a second thing to implement in every client, and the
  engine has no web server.

## Transport

- One WebSocket (RFC 6455), `ws://HOST:PORT/`. Default port **52701**.
  Default bind `127.0.0.1`; `--bind lan` (or `"bind": "lan"` in the settings
  file) listens on all interfaces.
- The request must offer the subprotocol `simpledigi-v2` (see "Versions").
- No TLS and no compression. Commands need a token (see "Who may connect").
  Do not expose the port to the internet.
- **Text frames** are one JSON object each, UTF-8.
- **Binary frames** are spectrum, scope and picture data, server to client only.
  A client never sends a binary frame; the engine closes the connection
  (status 1003) if one arrives.
- Several clients may be connected at once (32 at most; see "Limits"). All
  see the same events. Commands from any of them act on the one engine.
- The engine answers WebSocket pings. It sends pings only to the client
  that holds transmit, and only while transmitting (see "The lock"); a
  client must answer them, as every WebSocket library does by itself.

### Limits

- **A message** from a client that presented the token (in the header, or
  with `auth`) may be up to 16 MiB: a picture for `tx.picture` is the
  largest thing a client sends. A monitor's may be up to 1 MiB. A message
  over the limit closes the connection with status **1009** (message too
  big), as soon as its first frame header says how long it is.
- **Places**: 32 connections that have finished the handshake. A client
  without the token may take 30 of them; the last two are kept for clients
  with the token in the header, so monitors cannot keep the operator's
  program out. Past that, the handshake is answered with HTTP 503.
- **The handshake** must be done within 5 seconds of connecting; a socket
  that has not finished it is closed then. At most 6 sockets may be in
  the middle of their handshake at once: a seventh closes the oldest.
- **Commands waiting**: 256 commands of one connection may wait for the
  engine's modem thread (most commands do; `ping`, `auth`, `state.get`,
  `rx.history`, `stream.set`, `tx.abort`, `tx.lock`, `tx.stop` and the
  others answered at once do not count). Past that a command gets `busy`
  until replies have come. `tx.abort`, `tx.lock`, `tx.stop`, `ping` and
  `auth` are never refused for this.
- **JSON**: an object may have 256 keys, and one message 100,000 values in
  all (`bad_json` past either).
- When the engine closes a connection it sends its CLOSE frame and ends
  its side of the stream, then reads and drops what the client still sends
  until the client closes too (2 seconds at most).

## Versions

The version is agreed in the WebSocket handshake, before anything else is
said. The client lists the versions it can speak in the request header
`Sec-WebSocket-Protocol` (`simpledigi-v2`; several, separated by commas, if
it speaks several). The engine answers with the one it speaks, in the same
header of its reply. If the client's list does not hold it, or the header
is missing, the engine refuses the request with HTTP 400 and a line of text
that names its version. Nobody "carries on" with a version they do not
know.

In a browser: `new WebSocket(url, ["simpledigi-v2"])`.

- The version number goes up only for a change that would break a client.
  `hello` repeats it (`version`).
- Within a version, changes are additive: see "Rules for compatibility".
- `capabilities` in `hello` lists what this build can do; a client checks it
  before offering a feature.

## Who may connect

A transmitter hangs on this port, so there are three checks. None of them
can be switched off, on loopback or on a LAN.

**1. The token.** Every time it starts, the engine makes a new random token
(64 hex digits, 256 bits) and writes it to a file that only the user can
read, beside the settings file (mode 0600 on Linux and macOS; on Windows
the engine sets no permissions itself: the file takes those of the
directory it is in, which for the default place, inside the user's
profile, other users cannot read. A `--token-file` elsewhere on Windows
is as private as its directory, no more): `engine.json` gives
`engine.token`. `--token-file PATH` puts it elsewhere. The engine prints two
lines on stdout when it is ready:

```
simpledigi-engine 0.5.0 listening on ws://127.0.0.1:52701
simpledigi-engine token file: /Users/me/Library/Application Support/SimpleDigi/engine.token
```

A program that starts the engine reads the second line; one that connects
to a running engine reads the file from its known place. The client
presents the token in the request header `Authorization: Bearer TOKEN`, or,
where it cannot set headers (a browser), as the command `auth` with
`token`. A wrong token in the header is refused with HTTP 401. Three wrong
`auth` commands on one connection close it (status 1008).

**2. Roles.** `hello` says which role the connection has:

- `control`: it presented the token. It may send every command.
- `monitor`: it did not. It receives everything, and may send only the
  commands that ask and the two that stop a transmission: `ping`, `auth`,
  `state.get`, `mode.list`, `rx.history`, `stream.set`, `settings.list`,
  `settings.get`, `decoder.list`, `audio.buffer`, `tx.abort`, `tx.lock`,
  `tx.cancel`. Anything else gets `not_authorized`.

Stopping a transmitter is never refused to anyone who can reach the port.
That is on purpose. A monitor cannot open the lock, and so cannot key.

What a monitor can do is read: decoded text, the radio's frequency, the
settings. With `--bind lan`, everyone on that network can. If that is not
wanted, do not bind to the LAN.

**3. Origins.** A browser sends an `Origin` header with every WebSocket
request, a web page cannot change it, and nothing stops a page on the
internet from connecting to `127.0.0.1`. So a request that carries an
`Origin` is refused (HTTP 403) unless that origin is on the list in the
setting `engine.allowedOrigins` (comma-separated, such as
`http://localhost:5173`) or was given with `--allow-origin`. The list is
empty by default. A program that is not a browser sends no `Origin` and is
not affected. A web UI still needs the token.

The token crosses the network in clear: there is no TLS. Over anything but
loopback or a network you trust, put a TLS proxy in front.

## Greeting

The engine sends two text frames as soon as the WebSocket opens:

```json
{"event":"hello","protocol":"simpledigi","version":2,"engine":"0.5.0",
 "sessionId":"5f0c7c2e9d1a4b7fa3c1e0b2d4f6a8c0","seq":41,"clientId":3,"role":"control",
 "capabilities":["rx","tx","rig","spectrum","scope","images","messages","rsid","sigid","audio.tci","audio.wav","audio.iq","audio.soundcard","settings","decoders","tx.picture"]}
{"event":"state", ...}
```

- `sessionId` names this run of the engine: 32 hex digits, new at every
  start. Every number the engine hands out (`clientId`, `txId`, `imageId`,
  `messageId`, `seq`, text offsets, decoder numbers) is meaningful within
  one session only. A client that reconnects and sees another `sessionId`
  throws away what it kept.
- `seq` is the number of the last event broadcast before this connection
  (see "Events").
- `capabilities` lists what this build of the engine can do. `tx` means the
  `tx.*` commands work and `rig` means `rig.set` does; an engine without
  them answers `not_implemented`. Having `tx` in the list does not mean
  transmitting is allowed: the engine starts locked (see "Transmit").
  `tx` does not cover `tx.schedule` and `tx.cancel`, which no engine has
  yet; an engine that has them will list `tx.schedule`. `audio.iq` means
  `audio.open` takes `kind` `iq` (see "Wideband IQ input"). `decoders`
  means `decoder.create`, `decoder.destroy` and `decoder.list` work (see
  "Decoders"). `tx.picture` means the command of that name works (see
  "Sending a picture"). `nbems` means the engine can stand in for fldigi
  for flmsg, flamp and flarq (see "flmsg, flamp and flarq (NBEMS)").
  `spots` means calls are spotted in the received text (see "Spotted
  callsigns"); `pskreporter` means the engine can report them to PSK
  Reporter, and `spot.report` works.
- `clientId` is this connection's number. It is how the engine names the
  client that holds the right to transmit (`holder` in the `tx` event).
- `role`: see "Who may connect".
- `state` is the full snapshot described under "State". With it a client
  can attach at any moment and show the right thing at once.

## Rules for compatibility

Within version 2:

- New fields may be added to any event, reply or snapshot object. Ignore
  fields you do not know.
- New events and binary frame types may be added. Ignore the ones you do
  not know. A binary header may grow: read `headerLen`.
- New commands, and new optional fields of existing commands, may be added.
  The engine does **not** ignore what it does not know: an unknown command
  gets `unknown_command` and an unknown field `bad_request`. A client that
  wants to use something newer than version 2's first engine checks
  `capabilities` or the engine version first.
- **Lists of words are open.** Every field whose value is one of a set of
  words (`state`, `ptt`, `reason`, `style`, `kind`, `format`, `source`,
  `role`, error words, ...) may gain words. Each has a fallback for a word
  the client does not know, given where the field is described; where none
  is given, show the word as it is and take no action on it. For error
  words the fallback is `failed`; for a `tx` `state` it is "not `rx`"
  (assume the radio may be keyed).
- Fields are never renamed or given a new meaning within a version.
- Binary type numbers are never reused.

## Commands and replies

A command is `{"cmd": NAME, ...fields}`.

`"id"` (optional) is echoed in the reply so replies can be matched to
commands. It is a string of at most 128 bytes, or a whole number from 0 to
2^53 (the engine keeps numbers as 64-bit floating point). Anything else is
`bad_request`, and that reply carries no id. `"id": null` is the same as no
id. Ids need only be different among the commands of one connection that
are still waiting for their reply. New clients should use strings.

`"decoder"` (a whole number, default 0) says which decoder a command is
for. Decoder 0 always exists; the others are made with `decoder.create`
(see "Decoders"). A number that names no decoder is `out_of_range`, on any
command, also on one that has nothing to do with a decoder.

Every command gets exactly one reply, sent only to the client that asked:

```json
{"reply":"mode.set","id":"7","ok":true}
{"reply":"mode.set","id":"7","ok":false,"error":"unknown_mode","message":"no mode named BPSK32"}
```

`error` is one of a set of words (below); `message` is text for a
person. A reply may carry more fields; they are listed with each command.
A change made by a command is also announced to **all** clients as an event,
so a client updates its display from events, not from replies. The event
may arrive before or after the reply.

Error words: `bad_json`, `bad_request` (a field is missing, of the wrong
type, or not a field of this command), `unknown_command`, `unknown_mode`,
`unknown_setting`, `out_of_range`, `not_implemented`, `not_authorized`,
`tx_locked`, `not_holder`, `busy` (not while transmitting, or too many commands waiting: "Limits"), `no_radio`
(needs a connected radio), `no_picture` (`tx.start` in a mode that sends
only pictures, with none waiting), `failed` (the engine tried and could
not; see `message`). A client treats an error word it does not know as `failed`.

### What the engine checks, for every command

1. The frame is JSON and an object, else `bad_json`. Strings must be valid
   Unicode: bytes that are not UTF-8 (overlong forms and encoded surrogates
   included), a `\u` escape that is half a surrogate pair, an escape JSON
   does not have and a raw control character are all `bad_json`. A number
   too large for a 64-bit float is `bad_json`. A key given twice: the last
   one counts. An object with more than 256 keys, or a message with more
   than 100,000 values in all, is `bad_json` ("Limits").
2. `id` as above, else `bad_request`.
3. `cmd` is a string, else `bad_request`.
4. `decoder`, if given, is a whole number (`bad_request`) and names a
   decoder that exists (`out_of_range`).
5. The command exists (`unknown_command`) and the connection's role allows
   it (`not_authorized`).
6. A reserved command answers `not_implemented` here.
7. Every field is one the command has, and has the type the table below
   gives, else `bad_request`. A required field must be there. **A field
   given as `null` counts as not given.** No field is ever turned into
   `false`, zero or a default because it had the wrong type.
8. Then the command's own checks: ranges (`out_of_range`), the lock
   (`tx_locked`, `not_holder`), state (`busy`, `no_radio`).

A command that is refused changes nothing.

| Command | Field | Type | Required | Range or values |
|---|---|---|---|---|
| any | `id` | string or whole number | | 128 bytes; 0 to 2^53 |
| any | `decoder` | whole number | | a decoder that exists; default 0 |
| `decoder.create` | `mode` | string | yes | a mode whose `multiDecoder` is true (every mode) |
| | `carrierHz` | number | one of the two | 0 to 4000 |
| | `rfHz` | number | one of the two | IQ source: inside the window; audio source: 0 to 4000 Hz from the dial |
| | `fromTimeMs`, `toTimeMs` | number | | reserved: `not_implemented` |
| `auth` | `token` | string | yes | |
| `rx.history` | `kind` | string | | `text` (default), `messages` |
| | `maxChars` | whole number | | 0 or more |
| | `fromOffset` | whole number | | 0 or more |
| | `max` | whole number | | 0 or more (for `messages`) |
| | `annotations` | boolean | | `true` is `not_implemented` |
| `stream.set` | `spectrum` | object | | fields below |
| | `spectrum.enabled` | boolean | | |
| | `spectrum.loHz`, `spectrum.hiHz` | number | | 0 <= lo < hi <= 4000 |
| | `spectrum.every` | whole number | | 1 to 1000 |
| | `wideband` | object | | fields below |
| | `wideband.enabled` | boolean | | |
| | `wideband.loHz`, `wideband.hiHz` | number | | -4500 <= lo < hi <= 4500 |
| | `wideband.every` | whole number | | 1 to 1000 |
| | `scope` | object | | `enabled`: boolean |
| | `images` | object | | `enabled`: boolean |
| | `events`, `decoders` | any | | `not_implemented` |
| `audio.open` | `source` | string | yes | `tci`, `soundcard`, `wav` |
| | `kind` | string | | `audio` (default), `iq` (with `tci`; with `wav` it is `not_implemented`) |
| | `host` | string | | 1 to 253 bytes |
| | `port` | whole number | | 1 to 65535 |
| | `receiver` | whole number | | 0 to 15 |
| | `path` | string | for `wav` | |
| | `pace` | string | | `realtime` (default), `fast` |
| | `loop` | boolean | | |
| | `input`, `output` | string | | with `soundcard`: device names from `audio.devices`, 256 bytes at most; empty: the system's default |
| `audio.set` | `gainDb` | number | one of the two | -60 to 60 |
| | `iqSwap` | boolean | one of the two | an open IQ source |
| `mode.set` | `mode` | string | yes | a name from `mode.list` |
| `rx.set` | `carrierHz` | number | | 0 to 4000 |
| | `rfHz` | number | | IQ source: inside the window; audio source: 0 to 4000 Hz from the dial |
| | `afc`, `squelch`, `reverse`, `snap`, `txLock` | boolean | | `txLock`: decoder 0 only |
| | `squelchLevel` | number | | 0 to 100 |
| `rx.search` | `direction` | string | yes | `up`, `down` |
| `settings.list` | `prefix` | string | | |
| `settings.get` | `key` | string | yes | |
| `settings.set` | `key` | string | yes | |
| | `value` | the setting's type | yes | |
| `settings.import` | `path` | string | | a file named `fldigi_def.xml` |
| | `apply` | boolean | | default false |
| | `keys` | list of strings | | 1 to 1000 setting keys |
| `rig.set` | `frequencyHz` | number | one of the three | 10,000 to 25,000,000,000 |
| | `modulation` | string | one of the three | letters, digits, `-`, `_`; 16 at most |
| | `centerRfHz` | number | one of the three | an open IQ source; from `centerMinHz` to `centerMaxHz` |
| `rig.qsy` | `undo` | boolean | | default false |
| `tx.send` | `text` | string | yes | 1 to 16,000 bytes, no NUL |
| `tx.start` | `stopWhenEmpty` | boolean | | default true |
| | `rfHz` | number | | 10,000 to 25,000,000,000; IQ source: inside the window |
| | `modeId` | boolean | | default false |
| | `cwId` | boolean | | default false |
| `tx.stop` | `afterQueue` | boolean | | default false |
| `tx.tune` | `on` | boolean | yes | |
| | `rfHz` | number | | as for `tx.start` |
| `tx.set` | `levelDb` | number | yes | -60 to 0 |
| `tx.picture` | `width` | whole number | yes | 1 to 4,095 |
| | `height` | whole number | yes | 1 to 4,095; `width` x `height` at most 4,000,000 |
| | `format` | string | | `rgb8` (default) or `gray8` |
| | `data` | string | yes | base64 (standard alphabet, padded, no spaces or line breaks) of `width` x `height` pixels, rows top to bottom: 3 bytes a pixel (R, G, B) for `rgb8`, 1 for `gray8` |
| | `grey` | boolean | | send it in grey; default true for `gray8`, false for `rgb8` |
| | `estimate` | boolean | | only time it: see "Sending a picture" |
| `spot.report` | `call` | string | yes | looks like a callsign |
| | `rfHz` | number | yes | 10,000 to 25,000,000,000 (`out_of_range` past it; under 10,000: `not_reported`) |
| | `mode` | string | yes | a name from `mode.list`, or an ADIF mode name |
| | `locator`, `source` | string | | 4, 6 or 8 character locator; `log` (default) or `manual` |
| | `timeMs`, `snrDb` | number | | `timeMs` 0 to the year 2100; `snrDb` -100 to 100 |

`ping`, `state.get`, `engine.quit`, `rx.clear`, `mode.list`, `audio.close`,
`settings.save`, `tx.unlock`, `tx.lock`, `tx.abort`, `decoder.destroy` and
`decoder.list` take no fields of their own (`decoder.destroy` must be given
`decoder`).

### Engine

| Command | Fields | Reply fields | Does |
|---|---|---|---|
| `ping` | | | Nothing. For checking the link. |
| `auth` | `token` | `role` | Makes this connection a `control` connection. `not_authorized` for a wrong token. |
| `state.get` | | `state` | Returns the snapshot. |
| `engine.quit` | | | Saves settings and stops the engine. |

### Modes and receive

| Command | Fields | Does |
|---|---|---|
| `mode.list` | | Reply has `modes`: a list of `{"name","longName","bandwidthHz","signalCentreHz","adifMode","adifSubmode","multiDecoder","transmits"}`, from the engine's mode registry, plus `sampleRate` for modes the engine has already run. `multiDecoder` true: the mode can also run as a decoder beside decoder 0 (see "Decoders"). `signalCentreHz`: where the middle of the signal is above the carrier; 0 (the carrier is the middle) for every mode but JTTY, whose carrier is its lowest tone as WSJT-X gives frequencies (46.875 Hz). A waterfall draws the band around carrier + `signalCentreHz`, and a click on a signal's middle tunes to it less `signalCentreHz`. `transmits` false: the mode only receives (none does now; JTTY did until S6b); `tx.start`, `tx.tune` and `tx.wav` answer `not_implemented` while decoder 0 is in it. **Clients take the list of modes from here and do not hard-code it.** |
| `mode.set` | `mode` (name from the list, case ignored) | Starts that modem at the decoder's current carrier. Event `mode`. A decoder other than 0 takes only a mode whose `multiDecoder` is true (`not_implemented` otherwise; today every mode is). |
| `rx.set` | any of `carrierHz`, `rfHz`, `afc`, `squelch`, `squelchLevel`, `reverse` | Sets the receive controls. Event `rx`. `rfHz` tunes the decoder by its frequency on the air: with an IQ source anywhere in the window (`out_of_range` outside it, `no_radio` before the centre is known); with an audio source within 0 to 4000 Hz of the radio's dial, where it is the same as the `carrierHz` it works out to (`no_radio` without a dial frequency). Not both `carrierHz` and `rfHz` with an audio source. `snap` (S4j): the modem looks near the carrier for a signal and moves onto it as it decodes, as fldigi did after a click on the waterfall without Shift; PSK looks within `modem.SearchRange` for a signal at `modem.ACQsn` or better, and the `rx` events' `audioHz` and `decoder.list` show where it went (`carrierHz` stays as given). Other modes take it as a plain tune. `txLock` (decoder 0; others `not_implemented`): true holds the transmit frequency where it is now, so that AFC, `carrierHz`, `rfHz`, `snap` and `rx.search` move only the receiver, as fldigi's transmit lock did; given during a transmission, where that one goes out. With an IQ source it is held on the air (`no_radio` before the window's centre is known), with an audio source as the carrier (it stays when the radio's dial moves, as `carrierHz` does). true while held changes nothing; false lets go, and the next transmission goes where the decoder is. Not refused while transmitting. It is let go by itself when the source changes kind, and with an IQ source when the window's centre moves so far that the held frequency leaves the window. `tx.start` and `tx.tune` without `rfHz`, and `tx.wav` (audio source), use the held frequency. Not kept in the settings: the engine starts with it off. |
| `rx.search` | `direction`: `up` or `down` | (S4j) Moves the decoder to the next signal above or below its carrier, found in the spectrum, as fldigi's waterfall wheel in search mode and its `<SRCHUP>`/`<SRCHDN>` macros did. PSK, RTTY and SCAMP search; the other modes stay where they are. The reply has `moved`: false when nothing was found (or the mode has no search), and the carrier is unchanged. When it moved, `carrierHz` is the signal's frequency, with an `rx` event; PSK then settles onto the signal's peak as it decodes (`audioHz`). `busy` for decoder 0 while transmitting. |
| `rx.history` | see below | What the engine still holds of what that decoder received. |
| `rx.clear` | | Empties the text the engine keeps for `rx.history`, of that decoder. Event `rx.cleared`. |

All five take `decoder`; without it they are about decoder 0.

**`rx.history`** with `kind` `text` (the default) returns received text of
channel `rx`. The engine keeps the latest 64,000 bytes. All counts and
offsets are characters (Unicode code points), never bytes.

- No fields: everything held.
- `maxChars`: the latest that many characters at most.
- `fromOffset`: from that stream offset on. With `maxChars` too: the latest
  `maxChars` characters at or after `fromOffset`.
- Reply: `text`; `offset`, the stream offset of its first character;
  `next`, the offset the next received character will have (so
  `offset` + length of `text` = `next`); and `missed`, only when
  `fromOffset` is older than what is held: how many characters between
  `fromOffset` and `offset` are gone.

With `kind` `messages` it returns the latest `rx.message` events (the
engine keeps 500), oldest first, each as it was sent: reply `messages` (a
list; `max` limits it, default 100) and `last`, the latest `messageId`.

**`rx.clear`** is about the shared receive text. It empties what the engine
keeps and every client hears `rx.cleared` with the offset at which it
happened. A client that shows that shared text clears what it shows up to
that offset. Offsets do not start again: the next character has the offset
`rx.cleared` named. "Before the clear" means what the engine had sent to
clients when the command arrived: text the decoder had made but the engine
had not yet sent comes after `rx.cleared`, with an offset at or above the
one it names, and is kept. `rx.cleared` carries `timeMs` as every `rx.*`
event does: the time of the last text before it.

### Decoders

The engine can run more than one decoder at once: decoder 0, which always
exists and is the one the operator tunes by hand, and up to 31 more, each
with its own mode, carrier, receive controls and text.

| Command | Fields | Reply fields | Does |
|---|---|---|---|
| `decoder.create` | `mode`, and `carrierHz` or `rfHz` | `decoder` | Starts another decoder in that mode at that carrier. Events `decoder.created`, then `mode` and `rx` of the new decoder. |
| `decoder.destroy` | `decoder` | | Stops that decoder. Event `decoder.destroyed`. `out_of_range` for decoder 0, which cannot be removed, and for a number that names none. |
| `decoder.list` | | `decoders` | A list of `{"decoder","mode","carrierHz","audioHz","rfHz","origin"}`, one per decoder. `carrierHz` is where it was put, `audioHz` where its modem is tracking now, `rfHz` that on the air (when the dial is known). `origin`: `engine` for decoder 0, `client` for one a client made. A monitor may ask. |

- **The number.** The reply to `decoder.create` has the new decoder's
  number. Numbers count up from 1 and are not used again within a session,
  so a number a client kept never comes to mean another decoder.
- **Order.** `decoder.created` comes before any event or binary frame of
  that decoder and `decoder.destroyed` after its last. A client can make
  its own record of a decoder when it hears the first and drop it at the
  second, and needs no other rule.
- **Which modes.** Only a mode whose entry in `mode.list` has
  `multiDecoder` true: since 2026-12-03 every mode (until then a modem not
  yet modernised shared global variables and ran only as decoder 0, and
  `decoder.create` and `mode.set` answered `not_implemented` for it). A
  client still looks at the field: a mode added later may not have it.
- **What it hears.** With an audio source, the same audio as decoder 0:
  the radio's passband. `rfHz` is worked out to a carrier in that audio, so
  it must be within 0 to 4000 Hz of the dial (`out_of_range`), and needs a
  known dial frequency (`no_radio`).
  With an IQ source (since 2026-12-08), a **channel of its own**, cut out of
  the window as decoder 0's is, so it can be anywhere in the window:
  - `rfHz` anywhere in the window (`out_of_range` outside it, `no_radio`
    before the centre is known). Inside decoder 0's channel the carrier is
    where decoder 0 would hear it; elsewhere it is 2000 Hz, the middle of
    the decoder's channel. `carrierHz` is a carrier in decoder 0's channel,
    as before: the new decoder's channel starts on decoder 0's dial.
  - `rx.set` with `rfHz` moves the decoder's own channel, its carrier
    staying, as for decoder 0. When decoder 0 or the window moves, the other
    decoders stay on their frequencies on the air; one the window leaves
    behind goes to its nearest edge.
  - Its `carrierHz` and `audioHz` are offsets in its own channel; `rfHz`
    (in `rx`, `rx.frequency`, `decoder.list`) is where it is on the air.
  - The channel passes only the mode's bandwidth and 250 Hz each side,
    around where the decoder is tracking (it follows AFC): a strong station
    outside that never reaches it. Olivia, Contestia and modes wider than
    3.5 kHz keep the whole 4 kHz (Olivia's receiver searches by its own
    setting, `modem.oliviasmargin`, and gains nothing from a narrower
    channel). Measured in `tests/sweep/iq6.md`.
  Give `carrierHz` or `rfHz`, not both and not neither (`bad_request`).
- **Its receive controls** start as decoder 0's are at that moment (`afc`,
  `squelch`, `squelchLevel`, `reverse`); `rx.set` with its number then
  changes its own.
- **Its text** is its own stream: `rx.text` with its `decoder`, offsets
  from 0, its own `rx.history` and `rx.clear`. So are its status lines,
  metric, tracked frequency and messages.
- **Settings** are shared. A `settings.set` of a modem's setting reaches
  every decoder.
- **It receives only.** `tx.start` and `tx.tune` with a decoder other than
  0 answer `not_implemented`. While the engine transmits no decoder is
  fed; each starts afresh when receiving resumes.
- **Limits.** 32 decoders in all (`busy` beyond that). `fromTimeMs` and
  `toTimeMs` (start in the past, on kept audio) answer `not_implemented`.
- Other errors of `decoder.create`: `unknown_mode`.

A client that knows nothing of this keeps working: it leaves `decoder` out
of its commands, and it must ignore events whose `decoder` is not 0 (or
show them apart). A client written before decoders existed that shows
every `rx.text` it receives will mix the text of several decoders, once
some other client has made one.

### Audio

| Command | Fields | Does |
|---|---|---|
| `audio.open` | `source`: `"tci"` with `host`, `port`, `receiver` (default 0) and `kind` (`audio`, the default, or `iq`); or `"soundcard"` with `input` and `output` (device names; not given: `engine.soundInput` and `engine.soundOutput`); or `"wav"` with `path`, `pace`, `loop` | Closes any open source and opens this one. Event `audio`. A sound card: see "Sound card". A TCI source that drops is retried every 3 seconds, and is remembered with its `kind`: the engine reconnects to it the next time it starts. A recording is not remembered. `kind` `iq`: see "Wideband IQ input". |
| `audio.close` | | Event `audio` with state `closed`. |
| `audio.devices` | | Reply has `devices`: a list of `{"name","input","output","defaultInput","defaultOutput","api"}`, the sound devices PortAudio sees (`api`: Core Audio, ALSA, WASAPI and so on; a device may appear once for each). Needs the token. |
| `audio.record` | `on`; with `on` true, `path` and `overwrite` | Records the receive audio decoder 0 hears (8 kHz, after the gain; with an IQ source, its channel of the window) into a 16-bit WAV file at `path` on the engine's machine, until `audio.record` with `on` false, the engine stops, or 24 hours. The time spent transmitting is left out (nothing is received then). `path` must be a whole path ending in `.wav`; a file that is there already (also one the engine may not read) answers `busy` unless `overwrite` is true; without `overwrite` the file is made new, never written over. `busy` while recording already; `on` false with nothing recording is `bad_request`. Event `audio.record`. Capability `audio.record` (S5h). A recording plays back as a source (`audio.open` `wav`). |
| `audio.set` | `gainDb`, `iqSwap` (either or both) | `gainDb`: gain applied to receive audio before the modem: the attenuator for a TCI server that sends audio at full scale with no level control of its own. Kept in the settings file. Event `audio`; the `audio.level` events show its effect (`postPeakDbfs`, `postRmsDbfs`). `iqSwap`: see "Wideband IQ input". |

### Sound card

`audio.open` with `source` `soundcard` takes receive audio from a sound
input and sends transmit audio to a sound output (docs/ENGINE-PLAN.md
section 2b). The devices are named as `audio.devices` names them; a name
that is not there is `not_found`. The card runs at 48 kHz where it can,
else 44.1 kHz; the `audio` event gives the input's rate and, in
`detail`, both devices. The window is 0 to 4000 Hz audio, as for TCI
audio: what reaches the card is what the radio's filter passes. `kind`
`iq` is `not_implemented`.

The rest comes from the settings, read when the card is opened:

- `engine.pttMethod`: `vox` (the engine only plays audio; the radio
  keys on it), `rigctld` (hamlib's rigctld, `T 1` and `T 0`), `rts` or
  `dtr` (a line of the serial port `engine.pttPort`). A serial port that
  cannot be opened fails the `audio.open`. `engine.pttDelayMs`: from PTT
  on to the first audio.
- `engine.rigControl` `rigctld`: the VFO and mode are read twice a second
  (`rig` events with `protocol` `rigctld`, `filterLoHz` and `filterHiHz`
  0: not known) and `rig.set` goes to rigctld (`frequencyHz` as `F`,
  `modulation` as `M`, TCI's `DIGU` and `DIGL` as hamlib's `PKTUSB` and
  `PKTLSB`). PTT through rigctld does the same. Without either, `rig.set`
  is `no_radio` and the engine knows only audio Hz. `engine.rigctldHost`, `engine.rigctldPort` (4532).
- `engine.rxPpm`, `engine.txPpm`: the sample-rate correction, as fldigi's
  RX and TX correction; they apply at once when changed.
- `engine.soundGainDb` and `engine.soundTxLevelDb` (default −30 dB): the
  receive gain and transmit level while a sound card is the source, kept
  apart from `engine.gainDb` and `engine.txLevelDb` (a radio's USB input
  is often far hotter: a TS-590SG's ALC is pinned at −6 dB). `audio.set
  gainDb` and `tx.set levelDb` change those of the source in use; the
  `audio` and `tx` events give the values in force.

Transmit follows the rules of "Transmit" unchanged. With `rigctld` PTT the
radio counts as connected (`no_radio` otherwise) while rigctld answers;
nothing but `T 0` is sent to it while keyed; rigctld closing the link while
keyed ends the transmission (`reason` `radio`, `ptt` `lost`: the radio
may still be transmitting). So does rigctld not answering a PTT command
within a second: the engine sends `T 0` once more before it drops the
link. While `ptt` is `lost` the radio is not connected (`no_radio`), and
the first command on every new link is `T 0`; when rigctld confirms it,
`ptt` is `off` and transmitting works again. A card that takes no audio
for 3 s ends the transmission (`reason` `radio`). At the end of a
transmission the card plays out what it holds, for as long as that should
take and half a second more (3 s at most); PTT goes off then even if the
card has not finished (the log says so). The engine sends `T 0`, or drops
the serial line, when it stops or crashes while keyed. Opening the serial
port for `rts` or `dtr` PTT sets both lines low.

### The audio monitor

The engine can play the receive audio decoder 0 hears (as `audio.record`
records it) on a sound output, so the operator can listen to the band:
fldigi's monitor (S5h, capability `audio.monitor`). Three settings, which
work at once when changed and are kept: `engine.monitor` (on or off),
`engine.monitorOutput` (the device, named as `audio.devices` names it;
empty: the system's default) and `engine.monitorLevelDb` (−60 to 0,
default −12). The audio plays about a fifth of a second late; nothing
plays while transmitting. An output that cannot be opened leaves the
monitor off with `error` in the `audio.monitor` event; `settings.set`
itself succeeds. It is independent of the audio source: it plays a TCI
radio's, a sound card's or a recording's audio alike (a recording played
`fast` is played in pieces, at real time).

### Wideband IQ input

`audio.open` with `source` `tci` and `kind` `iq` takes the radio's IQ
stream instead of its receiver's audio (TCI `iq_samplerate`, `iq_start`;
48 kHz is asked for, but a server may send its own rate: the engine takes
any multiple of 16 kHz from 48 to 1536 kHz). The engine cuts a **9 kHz
window out of the radio's stream**, at first around the radio's DDC
centre (TCI `dds`), and:

- **The window's centre** is in the `audio` event and state as
  `centerRfHz` (null until the radio has reported it), with `spanHz` 9000
  and `kind` `iq`. The centre is not the dial: the radio's VFO
  (`rig.frequencyHz`) may sit anywhere the radio allows around it.
- **`rig.set` with `centerRfHz` moves the window inside the stream**: the
  engine mixes the stream down from another place, and **nothing is sent
  to the radio** (its DDC stays where it is, so other programs on the same
  radio are not disturbed). The window goes as far as the stream gives it
  clean: `centerMinHz` to `centerMaxHz` in the `audio` event and state
  (the DDC centre ± 0.45 × the stream's rate − 4500 Hz: ± 17,100 Hz at
  48 kHz, ± 341,100 Hz at 768 kHz). Outside that it is `out_of_range`,
  with a message naming the range; to go further the user tunes the
  radio. `no_radio` before the stream has started. Like every rig
  command it is `busy` from the moment a transmission is accepted until
  it is over. The window stays on its frequency when the radio's DDC
  moves, while the stream still reaches it; when it no longer does (the
  radio went to another band) the window goes back to the DDC centre.
  When the centre moves, the decoder keeps its frequency on the air if
  that is still in the window; otherwise it goes to the nearest edge.
- **The decoder is tuned by its frequency on the air:** `rx.set` with
  `rfHz`. It hears a 4 kHz channel cut out of the window as 8 kHz audio
  (upper sideband), so `carrierHz` and `audioHz` are still there, as
  offsets inside that channel, and `rfHz` is in `rx` (new field) and in
  every event that has it, whatever the dial does. A click on the
  window's spectrum is `rfHz` = `refRfHz` + bin frequency.
- **The window's spectrum** is binary `stream` 1, asked for with
  `stream.set` `wideband`: 1 Hz bins, `startHz` signed from the centre
  (-4500 for the whole window), `refRfHz` the centre, `rfDirection` +1
  (0 while the centre is not known). A row every 1024 samples at 16 kHz
  (15.6 a second, the rate of the audio spectrum), on the same time line
  as the audio spectrum. Its dBFS scale is lower: `refDb` -40, so a byte
  covers -40 to -167.5 dBFS (a complex sine of full-scale magnitude reads
  0 dBFS, clipped at the top; radios' IQ streams carry a noise floor far
  below -127.5 dBFS in a 1 Hz bin).
  Stream 0 (the decoder's own channel) is still sent when asked for.
- **`iqSwap`** (`audio.set`) exchanges I and Q, for a radio that sends its
  stream mirrored: with it wrong, every station shows on the other side of
  the centre, at the mirror frequency, and cannot be decoded where it
  really is. It is off by default and is not guessed: a user checks with
  a station whose frequency they know. It is remembered per TCI server
  (host, port and the device name the server reports) and applied when
  that server is opened again; switching it off forgets the server. The
  `audio` event and state carry it as `iqSwap`. `bad_request` without an
  open IQ source, `no_radio` before the server has said what it is.
- **The noise blanker** (`engine.iqBlanker`, off by default;
  `engine.iqBlankerDb`, default 15) takes clicks out of the radio's stream
  at its own rate, before the window is filtered and decimated (code
  review 2026-12-07, IQ#7; `engine/iq.h` `IqBlanker`). A click is a run of
  samples whose power stands `iqBlankerDb` or more above the stream's
  20 ms average, no longer than 300 µs; it is blanked whole, with 50 µs
  either side, faded over 10 µs. A longer run (a station keying up) is
  never blanked. Each click costs every signal in the stream about 150 µs.
  The stream is delayed by the blanker's look-ahead (about 0.5 ms at
  48 kHz). Both settings work at once (`settings.set`).
- **The filters** (the decimator's and each channel's) are Kaiser-windowed,
  about 100 dB down in their stopbands (IQ#17): what lies more than
  11.5 kHz from the window's centre in the stream, and what lies more than
  100 Hz outside a channel, is kept 100 dB down.
- Gain (`gainDb`) and the level events work as for audio.

**The receive and transmit filters.** On opening a TCI source, of either
kind, the engine asks the radio for a receive filter of 0 to
`engine.tciFilterHz` (default 9000 Hz; -9000 to 0 on LSB) with
`rx_filter_band`, once. Once the radio has answered, **the transmit filter
follows the receive filter** (`tx_filter_band_ex`, which has no receiver
number): set the same at open, and again whenever the receive filter
changes on the radio, so that what the operator sees is what can be sent.
Neither is ever sent while a transmission is starting or keyed. 0 leaves
both filters alone. `rig` carries `txFilterLoHz` and `txFilterHiHz` once
the radio has reported its transmit filter.

When the radio reports a receive filter more than 50 Hz narrower than
asked, or keeps a transmit filter other than the receive filter it was
asked to follow, `rig` carries `filterWarning`, a sentence for the user:
with an audio source the waterfall shows only what passes the filter; a
transmission can only go where it fits. The user may set the filter on
the radio; the warning goes when the radio reports one wide enough.

**A transmission must fit the filters**, with either kind of source: the
tone (an audio source: the carrier), with the width of the mode's signal,
must lie where the receive and transmit filters both pass (one alone when
only one is known; not checked when neither is). Otherwise `tx.start` and
`tx.tune` fail with `out_of_range`, the message naming the range, and the
`tx` event's `reason` is `tx_filter`; nothing is sent to the radio.

**Transmitting with an IQ source.** The radio transmits at its VFO plus
the audio tone, so the engine moves the VFO to put the signal on the
decoder's frequency on the air (`rfHz`, with what AFC has tracked), and
leaves the centre where it is:

1. `tx.start` or `tx.tune` (optionally with `rfHz`, a frequency in the
   window to send on instead of the decoder's) is accepted, `state`
   `starting`. The engine works out the VFO that puts the modem's tone at
   the setting `engine.txAudioHz` (default 1500 Hz, 200 to 3500): the VFO
   is `rfHz` - tone, in whole hertz, and the tone takes up the fraction,
   so the signal is within half a hertz of `rfHz`. A mode that cannot
   send at that tone (FSQ always sends at 1500 Hz; a carrier beyond the
   modem's own limits is moved in) is placed for the tone it does send.
   The `tx` event carries `rfHz` and the wanted `vfoHz`.
2. The engine sends the VFO to the radio (never while keyed) and **keys
   only after a `vfo` report from the radio confirms that VFO.** The TCI
   client checks this itself before it keys.
3. A start whose VFO is not confirmed within the 5 seconds a start may
   wait is cancelled with `reason` `vfo` and never keys. So are the usual
   cancels: `tx.stop`, `tx.abort`, the lock, the link going.
4. After the transmission the decoder is back where it was; the VFO stays
   where the transmission put it.

Refused before anything is sent (the `tx` event returns to `rx` with the
reason, the reply has the code):

| Why | `reason` | Reply |
|---|---|---|
| The centre or the radio's VFO is not known yet | `vfo` | `no_radio` |
| `rfHz` outside the window | `failed` | `out_of_range` |
| The tone with the signal's width would fall outside the radio's filters (where `rig.filterLoHz` to `filterHiHz` and `txFilterLoHz` to `txFilterHiHz` overlap) | `tx_filter` | `out_of_range` |
| The VFO would be further from the centre than the radio tunes without moving its DDC (TCI `if_limits`) | `vfo` | `out_of_range` |

With an audio source nothing changes: the radio sends where its dial is,
and `rfHz` on `tx.start` or `tx.tune` is `not_implemented`.

### High-rate streams

| Command | Fields | Does |
|---|---|---|
| `stream.set` | `spectrum`: `{"enabled", "loHz", "hiHz", "every"}`; `wideband`: `{"enabled", "loHz", "hiHz", "every"}`; `scope`: `{"enabled"}`; `images`: `{"enabled"}` | Per client. All are off until asked for. `loHz` and `hiHz` choose the slice (default 0 to 4000; for `wideband`, Hz from the IQ window's centre, default -4500 to 4500); `every` sends one row in N (default 1). `wideband` is the IQ window's spectrum (binary `stream` 1); rows come only while an IQ source runs. The reply repeats the settings in force. |

### Settings

| Command | Fields | Does |
|---|---|---|
| `settings.list` | `prefix` (optional) | Reply has `settings`: a list of `{"key","type","value","default","label","doc","group"}`, some with `choices`, `min`, `max`, `common` and `unit`; and `pages`: a list of `{"id","title"}`. `type` is `bool`, `int`, `double` or `string`. See "Settings pages" below. |
| `settings.get` | `key` | Reply has `value`. |
| `settings.set` | `key`, `value` | Event `settings`. The running modem is restarted so a `modem.` value takes effect; see below for the `engine.` ones. `bad_request` for a value of the wrong type; `out_of_range` for a number outside the setting's `min` and `max`, or a value that is not one of its `choices`. |
| `settings.save` | | Writes the settings file now. It is also written when the engine stops. |
| `settings.import` | `path`, `apply`, `keys` (all optional) | (S2d) The settings an operator chose in fldigi or TCIdigi, from their `fldigi_def.xml`: without `path`, `~/.tcidigi/` then `~/.fldigi/` (Windows: `%USERPROFILE%\fldigi.files\`). Only a value that differs from fldigi's own default counts as chosen; the rest keep SimpleDigi's defaults. Read: every modem setting, and TCIdigi's `TCI_HOST`, `TCI_PORT`, `TCI_RX` and `TX_TIMEOUT` (minutes, as `engine.txMaxSeconds`); never the logbook or any account. The reply has `path`; `changes`: `[{"key","label","fldigiTag","from","to"}]`; `refused`: `[{"key","label","fldigiTag","text","reason"}]` (a value the setting does not take); `notTaken`: lines naming settings whose meaning differs here (`HELL_BW0`); the counts `notChosen`, `same`, `missing`; and `applied`. With `apply` false (the default) nothing changes: a client shows the list first. With `apply` true each change is made as `settings.set` makes it (a `settings` event each) and the file is saved; `keys` limits the changes to those keys (the others are left out of the reply too). `bad_request` for a `path` not named `fldigi_def.xml` (the engine may listen on the network and reads no other file for a client); `failed` when there is no such file or it is not fldigi's; `busy` to apply while transmitting. The engine does the same from the command line: `simpledigi-engine --import-fldigi [PATH] [--dry-run]`. |

Keys are `modem.NAME` for the modems', where `NAME` is the fldigi variable
name (`modem.rtty_shift`, `modem.CWspeed`), and `engine.NAME` for the
engine's own (port, bind, allowed origins, start-up audio source, mode,
carrier). The `engine.` values are what the engine starts with: `mode.set`,
`rx.set`, `audio.set`, `tx.set`, `audio.open` and `audio.close` keep them up
to date, and each such change is a `settings` event too (S4j), so a settings
window always shows what is in force. Setting one with `settings.set` changes
the file, not the running engine, with these exceptions (S4j):
`engine.afc`, `engine.squelch`, `engine.squelchLevel` and `engine.reverse`
are decoder 0's receive controls and change at once, exactly as `rx.set`
(with its checks and its `rx` event; `busy` for `reverse` while
transmitting); `engine.gainDb` is the receive gain, as `audio.set`. The
transmit limits `engine.txMaxSeconds` and `engine.txTuneMaxSeconds` are read
each time a transmission starts.

A `settings` event can also come from the engine itself for a `modem.`
setting: when RSID hears an RTTY code it sets `modem.rtty_baud`,
`rtty_bits` and `rtty_shift` to that code's (so the switch the client makes
decodes it), for DominoEX `modem.DOMINOEX_FEC`, and with
`modem.rsid_auto_disable` it turns `modem.rsid` off. (fldigi also wrote the
heard Olivia or Contestia code's tones and bandwidth into the custom mode's
settings; every such code has a fixed mode of its own, so the engine does
not.)

#### Settings pages

A client builds its settings pages from `settings.list`, so a modem's
settings appear without the client knowing the modem.

- `group` names the page a setting goes on: `engine` for the engine's own,
  a modem's name (`rtty`, `psk`, `cw`) for a setting only that modem reads
  or that is named after it, `general` for one several modems share, and
  `unused` for a setting that no code in the engine reads. Since S4d
  (2026-12-03) the engine keeps only settings some code reads,
  so no setting is `unused`; a client still does not show one. fldigi's
  other settings (about 700, `modem.confirmExit` for one) are gone:
  `settings.set` answers `unknown_setting`, and the settings file's values
  for them are skipped when it is read.
- `pages` lists the pages in the order to show them, each with the `id`
  that `group` uses and a `title`. It is always the whole list, whatever
  the `prefix`. A page may have no settings.
- `choices`, where present, is a list of `{"value","label"}`: the setting is
  one of these values (`modem.rtty_shift` 3 is `170 Hz`). Show the labels,
  send the value. Since S4h (2026-12-03) another value is refused
  (`out_of_range`).
- `label` is a few words saying what the setting is ("Sending speed"); show
  it as the setting's name. `doc` says, in a sentence or three, what it does
  and when an operator would change it; show it under the label or as its
  tooltip. Both are written for operators, not for programmers (the note
  "Goals for the end user"). Before S4h there was no `label` and `doc` was
  fldigi's one line; a client that finds no `label` shows `doc`.
- `min` and `max`, where present, are what the engine takes: a number
  outside is refused (`out_of_range`). `common`, where present, is
  `[low, high]`: what most operators use. A value outside it is allowed; a
  client says it is unusual. `unit` ("Hz", "WPM", "ms", "s", "dB") goes
  beside the value; the label does not repeat it.
- A settings file's value that is now refused is skipped when the file is
  read, and the setting keeps its default.

The pages of the modem settings are found from the source when the engine
is built (`tools/settings_groups.py`): which modem's code reads which
setting. Nothing is listed by hand.

### Rig

| Command | Fields | Does |
|---|---|---|
| `rig.set` | either or both of `frequencyHz` and `modulation` (a name the radio knows, such as `DIGU`) | Tunes the radio and sets its mode, over TCI, on the receiver given to `audio.open`; with a sound card through rigctld (see "Sound card"). The reply says only that the request was accepted; the change arrives as a `rig` event when the radio reports it. A radio that has not reported the frequency or mode 2 s after the engine sent it (ExpertSDR3 with its VFO locked takes the command and does nothing) gets `rigWarning` in `rig`, a sentence for the user that names what was asked and what the radio reports, and for a frequency asks whether the radio's VFO is locked; it goes at the next `rig.set` or when the radio's frequency or mode changes. `no_radio` without a connected TCI server or a sound card with rigctld, `busy` from the moment a `tx.start` or `tx.tune` is accepted until the transmission is over. |
| `rig.qsy` | optional `undo` (boolean, default false) | Sound card mode only. Shifts the radio's dial via CAT and moves decoder 0's carrier so the tuned signal lands on `modem.SweetSpot` (keeping its RF frequency, respecting USB/LSB), or with `undo: true` returns to the saved pre-QSY dial and carrier. Replies with `moved`, `frequencyHz`, `carrierHz`, `canUndo`, and `txCarrierHz` (when `txLock` is active). While `txLock` is active, the held TX carrier is shifted by the matching offset to stay on the same RF frequency; if it would fall outside the passband (`LowFreqCutoff`..`HighFreqCutoff`), the QSY is refused with `out_of_range`. Refuses with `bad_request` outside sound card mode, `no_radio` without CAT, `busy` while transmitting, `out_of_range` if the dial or held TX is out of range, or `failed` when frequency is locked by mode settings (`ifkp_freqlock`, `mt63_at500`, `mt63_centered`) or when there is nothing to undo / the sideband changed since QSY. |

`rig.set` does not need the transmit lock opened: changing frequency does
not key the radio. **A rig command never reaches a keyed radio.** One that
was accepted and has not been sent when a transmission begins is dropped,
not sent late; so is one accepted on a connection to the radio that has
since been replaced.

### Transmit

| Command | Fields | Reply fields | Does |
|---|---|---|---|
| `tx.unlock` | | | Allows transmitting and makes this client the holder. `not_holder` if another client holds it. Event `tx`. |
| `tx.lock` | | | Forbids transmitting. A transmission in progress is aborted. Any client may send it. Event `tx`. |
| `tx.send` | `text` | `queued` | Appends to the transmit text queue. May be sent before `tx.start` or during a transmission. Text queued for a start that is refused or cancelled is dropped with it (see "A transmission, step by step"): send it again for the next start. `busy` while a transmission of text is ending (`state` `stopping`): its modem has had the end of the text, so this would be left over for the next one; nothing is added, send it with the next start. During a tune text is taken: it waits for the transmission after it. `out_of_range` if the queue would then hold more than 16,000 bytes; nothing is added in that case. |
| `tx.start` | `stopWhenEmpty`, `rfHz`, `modeId`, `cwId` | `txId` | Sends the queue in the current mode at the current carrier. With `stopWhenEmpty` the transmission ends by itself when the queue is empty; without it the modem idles until `tx.stop`. With an IQ source it goes out on the decoder's frequency on the air, or on `rfHz`: see "Wideband IQ input". `modeId` and `cwId` (S5b, fldigi's `<ID>` and `<CWID>` macro tags) are for this transmission only: `modeId` writes the mode's name on the waterfall before it, as `modem.sendid` does for every transmission (and, as it, not in CW, BPSK31 or RTTY); `cwId` sends " DE " and `modem.myCall` in Morse after it, as `modem.CWid` does, in any mode (nothing without a call). |
| `tx.stop` | `afterQueue` | | Ends the transmission cleanly: the modem finishes the character or frame it is in and sends its ending, then the radio is unkeyed. Text still queued is dropped, unless `afterQueue` is true: then it is sent first. A start that has not begun yet is cancelled, and its queue dropped, `afterQueue` or not: a client that wants the text sent waits for the reply to `tx.start` before it sends `tx.stop`. |
| `tx.abort` | | | Unkeys now and empties the queue. Any client may send it, in any state; it is never refused. |
| `tx.tune` | `on`, `rfHz` | `txId` | A steady carrier at the audio carrier frequency (with an IQ source: on the decoder's frequency on the air, or `rfHz`), for tuning. Ends with `on: false`, `tx.abort`, or by itself after `engine.txTuneMaxSeconds`. |
| `tx.set` | `levelDb` | | Level of the transmit audio. Kept in the settings file (`engine.txLevelDb`; with a sound card `engine.soundTxLevelDb`). Event `tx`. |
| `tx.wav` | `text`, `path`, `sampleRate`, `overwrite`, `modeId`, `cwId` | `path`, `sampleRate`, `samples`, `seconds` | Writes `text` as decoder 0's mode would transmit it into a 16-bit WAV file at `path` on the engine's machine, **instead of the radio**: the transmit level in force, the soft start, the IDs and RSID as the settings say (and `modeId`, `cwId` as for `tx.start`). Made faster than real time; the reply comes when the file is written, and receive pauses meanwhile (a long Olivia or MT63 text takes a few seconds). Nothing is keyed, so neither the lock nor a radio is needed (it is a `control` command all the same). `sampleRate` 8000 to 192000; left out: the modem's own (8000 for most modes). `path` as for `audio.record`. `busy` while a transmission is starting or running; `not_implemented` in WEFAX (pictures only); `out_of_range` past 16,000 bytes of text or 1800 seconds of audio. Capability `tx.wav` (S5h). |
| `tx.picture` | `width`, `height`, `format`, `data`, `grey`, `estimate` | `seconds` | A picture for the modem to send, waiting like the text queue: at the start of the next transmission, or during one at the modem's next chance. See "Sending a picture". Event `tx` (`picture`). |

`tx.send`, `tx.picture` (but not with `estimate`), `tx.start`, `tx.stop`, `tx.tune` and `tx.set` are obeyed only
from the holder: `tx_locked` while the engine is locked, `not_holder` from
any other client. `tx.start` and `tx.tune` also answer `no_radio` when no
TCI server is connected and `busy` when a transmission or tune is starting
or running. `tx.start` answers `no_picture` in a mode that sends only
pictures (WEFAX) when no picture is waiting, and `out_of_range` when the
picture waiting cannot be sent in the mode (it was given in another).

The lock and the holder belong to the engine and its one radio, not to a
decoder. `decoder` on a `tx.*` command names the decoder whose modem makes
the audio; the `tx` event says which it is. Today only decoder 0
transmits: `tx.start` and `tx.tune` with another decoder answer
`not_implemented` (after the checks of the lock, so a locked engine says
`tx_locked` first).

While the engine transmits it does not receive (the decoder is not fed),
and `mode.set`, `rx.set` with `carrierHz`, `rfHz` or `reverse`, `settings.set` of a
`modem.` key, `audio.open` with a recording and `rig.set` answer `busy`.
`audio.open` with a TCI source and `audio.close` are obeyed: they abort the
transmission first.

Transmitted text comes back, as the modem sends it, in `rx.text` events
with `channel` `echo`.

#### A transmission, step by step

Every `tx.start` or `tx.tune` that is accepted gets a number, `txId`, new
for each one. It is in the reply and in every `tx` event from then on.

1. The command arrives. In the same step the engine checks the lock, the
   holder, the radio and that nothing else is transmitting, gives the
   transmission its `txId` and sets `state` to **`starting`** (event `tx`).
   Nothing is keyed yet.
2. The modem thread takes the transmission up and `state` becomes **`tx`**
   or **`tune`**. Only now may the radio be keyed, and it is keyed once
   an eighth of a second of audio is waiting. With an IQ source the modem
   thread first has the radio's VFO moved and waits, still in `starting`,
   for the radio to confirm it ("Wideband IQ input").
3. When the transmission has been told to end (`tx.stop`, `tx.abort`, a
   lock, a limit) or has sent all its text, `state` is **`stopping`**: the
   modem's ending and the last audio are on their way.
4. `state` is **`rx`** again, with `reason`.

The reply to `tx.start` or `tx.tune` comes at step 2 (`ok`) or when the
start is cancelled (`failed`, "cancelled before it began").

**A start that has not begun is cancelled, and a cancelled start never
keys.** Whatever happens between step 1 and step 2 ends it: `tx.stop`,
`tx.abort`, `tx.lock`, the holder going away, the audio source being closed
or changed, the connection to the radio being lost (also if a new one is
up again before step 2), or five seconds passing. The `tx` event that
returns to `rx` gives the `reason`.

**The text queue and the picture waiting go with a start that does not
happen.** When a start is cancelled, or the holder's `tx.start` or
`tx.tune` is refused with `no_radio`, the queue is emptied and the picture
dropped (the `tx` event shows `queued` 0), so they are never sent unasked at
the head of a later transmission. A client puts the text back in front of
the operator and sends it again with the next start. Not for `busy`: the
queue then belongs to the transmission that is starting or running, and
what was added goes out with it. (`tx_locked` needs no rule: closing the
lock empties the queue.) A transmission belongs to the radio
connection it was asked for on, and the engine's TCI client keys only for
that one.

`ptt` in the `tx` event says how far the radio has followed. `state` is
what the engine is doing; `ptt` is what is known of the radio:

| `ptt` | Means |
|---|---|
| `off` | Not keyed by this engine: the radio said so, or it was never keyed. |
| `key_sent` | The key command is on its way; the radio has not confirmed. |
| `on` | The radio reports that it transmits. |
| `unkey_sent` | The unkey command has been handed to the network; the radio has not confirmed. |
| `lost` | The connection to the radio went while `ptt` was not `off`. What the radio is doing is not known. It becomes `off` when a radio is connected again and reports that it does not transmit. |

So `state` `rx` with `ptt` `unkey_sent` means: the engine is done and has
asked; the radio has not yet said it stopped. A UI shows "transmitting"
until `ptt` is `off`, and an alarm for `lost`. A client that does not know
a `ptt` word treats it as "may be keyed".

`rig.transmitting` is the radio's own report and also covers keying the
engine did not do (a foot switch). Events `tx` and `rig` are made by
different threads: **a client must not read anything into the order in
which the last `tx` and `rig` events of a transmission arrive.**

#### Sending a picture

MFSK, THOR, IFKP and FSQ send pictures as well as text; WEFAX sends
pictures only. The client sends the pixels with `tx.picture` (the engine
reads no image files), and the picture waits beside the text queue until a
transmission takes it. One picture waits at a time: a second `tx.picture`
takes the place of one still waiting. The `tx` event's `picture` says what
is waiting (null when nothing is).

| Mode | Sizes | Sent |
|---|---|---|
| MFSK16, MFSK32, MFSK64, MFSK128 | any, up to 4,095 x 4,095 | before the text, then the text; colour, or grey with `grey` |
| THOR11, 16, 22, 25, 32, 44, 56 | 59x74, 120x150, 240x300, 160x120, 320x240, 640x480 only | before the text |
| IFKP | 59x74 goes as this station's avatar; any other size is scaled to 160x120 | before the text |
| FSQ | any; scaled to 160x120 (colour) or 120x150 (grey) | after the text, which must be the picture's header: `allcall% S` (colour) or `allcall% m` (grey), or a call in place of `allcall` |
| WEFAX576, WEFAX288 | any; each row is stretched over one fax line (1809 or 904 pixels), 120 lines a minute, in grey | the whole transmission: start tone, phasing, the lines, stop tone |

- `tx.picture` answers `not_implemented` in a mode that sends no pictures
  (the other MFSK and THOR modes among them: fldigi gave them none) and
  `out_of_range` for a size the mode does not take. What the receiving
  end makes of it is fldigi's receive code: in THOR a received picture
  can land shifted sideways (where it lands depends on where the signal
  falls in the receiver's blocks; fldigi had a manual phase control for
  it), and FSQ's lands poorly without fldigi's phase and slant controls. The mode is checked
  again at `tx.start`: a picture given in MFSK and still waiting when the
  mode is THOR answers `out_of_range` there, and nothing is keyed.
- At the start, the picture is handed to the modem after the identifications
  and the opening RSID. During a transmission (`stopWhenEmpty` false, the
  modem idling) it goes at the modem's next chance. One that arrives after
  the transmission's text has ended (`state` `stopping`) waits for the next
  transmission.
- With `stopWhenEmpty` (the default) a transmission ends when the picture
  and the text are both sent, so `tx.picture` then `tx.start` with no text
  sends the picture alone.
- `tx.start` in WEFAX with no picture waiting answers `no_picture`.
- `tx.abort`, `tx.lock`, `tx.stop` (without `afterQueue`) and the holder
  going away drop a picture waiting, as they drop the text. `tx.stop` and
  `tx.abort` during a picture end it at once, in the middle.
- A picture counts against `engine.txMaxSeconds` like any audio. WEFAX at
  120 lines a minute: a 600-line fax takes five minutes and some seconds
  more than the default limit of 300; raise the setting (at most 1,800)
  before sending one that long.
- The JSON message carries the pixels in base64, so it is large: a
  640x480 colour picture is about 1.2 MB. A message from a client with the
  token may be up to 16 MiB ("Limits"), which is why a picture has
  4,000,000 pixels at most.
- The reply has `seconds`: how long the modem takes to send the picture
  alone in the current mode, with its settings, worked out by sending it
  into nothing (no identifications, no RSID, no text after it; FSQ's
  header included). The engine does not work it out during a
  transmission: there the reply has no `seconds`. A picture that would
  take longer than the longest transmission (1,800 s) is refused,
  `out_of_range`.
- `estimate: true` only times the picture: the reply has `seconds` and
  nothing is kept (a picture waiting stays). It needs neither the lock
  open nor the holder, as it keys nothing; it is a `control` command all
  the same. `busy` during a transmission. A client compares `seconds`
  with `engine.txMaxSeconds` before it sends.

```
-> {"cmd":"tx.picture","id":7,"width":160,"height":120,"format":"rgb8","data":"/9j4..."}
<- {"reply":"tx.picture","id":7,"ok":true,"seconds":58.9}
<- {"event":"tx", ..., "picture":{"width":160,"height":120,"grey":false}, ...}
-> {"cmd":"tx.start","id":8}
```

#### The lock

- The engine **starts locked, every time**. The lock is not in the settings
  file and no option opens it at start-up.
- `tx.unlock` opens it for one client, the holder. Nothing is keyed by
  unlocking. Only a `control` connection can.
- It closes again on `tx.lock` from any client, when the holder's
  connection ends for any reason, and when the engine stops. Closing it
  aborts a transmission and empties the text queue.
- While it transmits, the engine sends the holder a WebSocket ping every 2
  seconds. If nothing at all arrives from the holder for 10 seconds, the
  engine takes it as gone: a client on another machine that loses power or
  network cannot leave the transmitter on. A client that transmits must
  therefore keep reading its connection. The 10 seconds count from the
  start of the transmission at the earliest (the first ping goes at once),
  so a holder that was quiet before flmsg or flarq started one is not
  dropped for that.
- While it is closed the engine's TCI client refuses to send the command
  that keys the radio, whatever the rest of the engine asks of it.

#### What stops a transmission

Every transmission ends in a `tx` event with `state` `rx` and a `reason`:

| `reason` | Why |
|---|---|
| `done` | The queue was sent (`stopWhenEmpty`), or the modem ended by itself. |
| `stopped` | `tx.stop`, or `tx.tune` with `on: false`. |
| `aborted` | `tx.abort`. |
| `locked` | `tx.lock`. |
| `client_gone` | The holder's connection ended, or nothing came from the holder for 10 seconds. The engine unkeys, empties the queue and locks. |
| `timeout` | The transmission reached `engine.txMaxSeconds` (default 300; the engine never allows more than 1,800), or a tune reached `engine.txTuneMaxSeconds` (default 30, at most 120). Also: a start that the modem thread did not take up within 5 seconds. |
| `radio` | The TCI connection was lost or closed, the audio source was closed or changed, the radio asked for no audio for 3 seconds while keyed, took nothing the engine sent for 1 second while keyed, or asked at a sample rate the transmission was not made for. |
| `failed` | The transmission could not begin (no modem, a mode that sends only pictures and no picture waiting, a picture waiting that the mode cannot send, `rfHz` outside the IQ window). |
| `vfo` | IQ source: the radio did not confirm the VFO the transmission needs within 5 seconds, or that VFO could not be worked out (centre or VFO not known, beyond the radio's `if_limits`). Nothing was keyed. |
| `tx_filter` | The tone (an audio source: the carrier) would fall outside the radio's receive or transmit filter. Nothing was sent to the radio. |
| `engine_exit` | The engine is stopping. |

A client that does not know a `reason` shows it as it is.

These limits are hard and no command lifts them:

| What | Limit |
|---|---|
| Text waiting to be sent | 16,000 bytes |
| A start waiting for the modem thread | 5 seconds |
| One transmission | `engine.txMaxSeconds`, at most 1,800 s, counted both as audio produced and on the clock |
| One tune | `engine.txTuneMaxSeconds`, at most 120 s |
| Transmit audio waiting for the radio | about a quarter of a second in normal running, never more than 2 seconds |
| Radio keyed with no audio being asked for | 3 seconds |
| Radio keyed and taking nothing the engine sends | 1 second |

#### How fast the radio is unkeyed, and what is not promised

The radio is unkeyed by the engine's TCI client, on its own thread. It
looks at the lock, the abort flag and the transmit state on every turn of
its loop, and a turn takes 10 ms at most. It does not wait for the modem.

What the engine can bound is the time until the unkey command has left
the engine, and it does:

- Nothing the TCI client sends can block it. Everything goes through a
  queue and a socket that never blocks. To unkey, the audio frames still
  waiting are thrown away and the unkey command goes to the front.
- If the operating system has not taken the unkey command within **100 ms**
  (the radio's side is not reading), the engine resets the TCP connection.
  A TCI server stops transmitting for a client that is gone.
- So from the moment a stop is decided, the unkey command or the reset is
  out within about **120 ms** (measured by the test `engine_tx_safety`:
  121 ms against a radio that reads nothing).
- If a radio that had confirmed the key does not confirm the unkey within
  **2 seconds**, the engine resets the connection as well, and `ptt` shows
  `lost`.

What the engine cannot bound is what happens after that: the network, and
the radio's own reaction to the command or to the lost connection.
Version 1 of this document promised "within 20 ms". That was not true and
is withdrawn.

When the engine stops (also on SIGINT and SIGTERM) it unkeys before
closing the connection. If the engine crashes, or code in it calls
`exit()`, a handler sends the unkey command and closes the TCI connection
before the process dies (best effort, within 300 ms). If the
engine is killed outright (SIGKILL, power loss) nothing in it can run: then
only the TCI server's own handling of a lost client, and the radio's own
transmit time-out, stop the transmitter. **Set the radio's transmit
time-out.**

#### flmsg, flamp and flarq (NBEMS)

(S5d) The engine can stand in for fldigi for the NBEMS programs: flmsg,
flamp and flarq. It listens where fldigi does, on the **ARQ socket** (TCP
7322) and on the part of fldigi's **XML-RPC** interface (HTTP, TCP 7362)
those three programs call, and answers as fldigi 4.2.13 does. This is not
a client protocol: those programs speak it, and a SimpleDigi client only
turns it on and reads the `nbems` event.

- Off by default. The settings `engine.nbems` (on/off),
  `engine.nbemsArqPort` and `engine.nbemsXmlrpcPort` turn it on and move
  the ports; a change takes effect at once. It listens on 127.0.0.1 only
  (XML-RPC has no password, and the ARQ socket keys the transmitter), so
  the programs run on the engine's machine. If a port is taken (fldigi is
  still running, most often) the `nbems` event has `error` and the engine
  tries again every 10 seconds.
- **Transmitting goes through the lock.** The programs transmit on behalf
  of the client that holds transmit, as that client's own `tx.start`
  would, under every rule of "A transmission, step by step" and "What
  stops a transmission" (time limit, watchdogs, the holder going away).
  While transmit is locked nothing they send goes out, and their text is
  dropped, not kept for later; the `nbems` event says so (`note`,
  `noteIsProblem`). Text that waits 10 seconds with nothing starting or
  running for it (`text.add_tx` and no `main.tx`) is dropped too, and so is
  text still waiting when a client sends `tx.stop`: it never goes out with
  some later transmission.
- **Web pages are refused.** A page in a browser on the same machine can
  send requests to 127.0.0.1. An XML-RPC request with an `Origin` header,
  or with a `Content-Type` that is not XML, is answered 403 and the
  connection closed; a connection to the ARQ port that begins with an HTTP
  request line is closed. The programs send `text/xml` and no `Origin`.
  Turning `engine.nbems` off closes the programs' connections as well as
  the ports.
- Text from the ARQ socket starts a transmission that ends when the text
  has gone, then the ARQ client is sent ASCII ACK (6), as fldigi does.
  `<cmd><mode>NAME</mode></cmd>` changes decoder 0's mode (fldigi's mode
  names and PSKmail's), `<cmd>abort</cmd>` aborts; `<cmd><rsid>`
  turns `modem.rsid` on or off. Every byte decoder 0 receives is sent to
  the ARQ clients.
- XML-RPC: `fldigi.version`, `io.enable_arq`, `io.enable_kiss`,
  `io.in_use`, `main.abort`, `main.flmsg_available`, `main.flmsg_online`,
  `main.flmsg_squelch`, `main.flmsg_transfer`, `main.get_char_rates`,
  `main.get_char_timing`, `main.get_rsid`, `main.get_trx_state`,
  `main.get_tx_timing`, `main.get_txid`, `main.rx`, `main.set_rsid`,
  `main.set_txid`, `main.tune`, `main.tx`, `modem.get_io_names`,
  `modem.get_name`, `modem.get_names`, `modem.set_by_name`, `rx.get_data`,
  `text.add_tx`, `text.add_tx_queu`, `text.clear_rx` (does nothing),
  `text.clear_tx`, `system.listMethods`. Any other method is an XML-RPC
  fault. In text to send, `^r` ends the transmission there, as in fldigi.
- A wrapped flmsg message received by decoder 0 (`[WRAP:beg]` to
  `[WRAP:end]`) goes to flmsg if it is running (it has called within 5
  seconds), else it is saved as fldigi saves it, in
  `~/.nbems/WRAP/recv/extract-YYYYMMDD-HHMMSS.wrap` (Windows:
  `%USERPROFILE%\NBEMS.files\WRAP\recv`); a second message in the same
  second gets `-2` before `.wrap`, and so on, and none is written over.
  Messages waiting for flmsg are kept up to 16 MB; past that the ones not
  collected are dropped, with a notice.
- Not done: KISS, the PSKmail timed tune, and starting flmsg for a
  received message (fldigi's "open flmsg" option).

The `nbems` event, and `nbems` in the snapshot: `enabled`, `listening`,
`arqPort`, `xmlrpcPort`, `error` (only while the ports cannot be opened),
`arqClients`, `xmlrpcClients`, `flmsgOnline`, and, once there is one,
`note` (the latest thing it has to say), `noteTimeMs` (when) and
`noteIsProblem` (true: something asked for did not happen). Sent when any
of these change. The capability `nbems` means the engine has all this.

## Events

An event is `{"event": NAME, "seq": N, ...fields}`, sent to every client.

`seq` counts every event the engine broadcasts, by one, across all event
names, from 1 in each session. `hello` and `state` are sent to one client
and are not counted; they carry the `seq` of the last event before them.
Replies carry none. So after `state` with `seq` 41 the next event a client
sees has `seq` 42. A WebSocket loses nothing, so a gap in `seq` on one
connection does not happen; `seq` is for the reconnect check below, for
putting replies fetched later (`rx.history` with `messages`) in order, and
for finding faults.

Every `rx.*` and `image.*` event also carries:

- `decoder`: which decoder it came from. `mode`, `rx`, `decoder.created`
  and `decoder.destroyed` carry it too.
- `timeMs`: the time, on the engine's audio time line (Unix milliseconds,
  a whole number), of the audio the event is about. See "Time".

| Event | Fields | When |
|---|---|---|
| `hello` | see Greeting | Once, first. |
| `state` | see State | Once after `hello`, and after every `resync`. |
| `resync` | `reason` (`overflow`), `lost`, sometimes `repliesLost` | The engine had to leave events out. A `state` follows. See "When events are lost". |
| `mode` | `decoder`, `mode`, `bandwidthHz`, `signalCentreHz`, `sampleRate`, `rev` | The decoder's mode changed. `signalCentreHz` as in `mode.list`. |
| `rx` | `decoder`, `carrierHz`, `rfHz`, `afc`, `squelch`, `squelchLevel`, `reverse`, `txLock`, `txCarrierHz`, `txRfHz`, `rev` | A receive control changed. `rfHz` is the carrier's frequency on the air, when known; with an IQ source it is how the decoder is tuned. `txLock` (decoder 0 only): the transmit frequency is held (see `rx.set`); while it is, `txCarrierHz` is where, as a carrier (with an IQ source counted from decoder 0's channel, so it may be outside 0 to 4000), and `txRfHz` on the air when known. |
| `decoder.created` | `decoder`, `mode`, `audioHz`, `rfHz`, `origin` (`client`; `sigid` later), `rev` | A decoder was made. Before any other event of it. |
| `decoder.destroyed` | `decoder`, `reason` (`client`), `rev` | A decoder was removed. After its last event. |
| `rx.text` | `channel` (`rx`, `echo`, `secondary`), `offset`, `audioHz`, `rfHz`, `text`, `style` (`recv`, `xmit`, `ctrl`, `skip`, `altr`; unknown: as `recv`) | Decoded text. `offset` is the position of the first character of `text` in that decoder's stream for that channel, counted in characters (Unicode code points) from when the engine started; it never goes back, also not after `rx.clear`. All the text of one event was decoded from the same block of audio at the same frequency: `timeMs`, `audioHz` and `rfHz` are true for every character of it. |
| `rx.cleared` | `decoder`, `timeMs`, `channel`, `offset` | `rx.clear` was obeyed. See the command. |
| `rx.message` | see "Messages" | One whole message from a protocol that has messages. |
| `rx.slot` | see "Messages" | Every message of a time slot has been sent. |
| `rx.status` | `slot` (`main`, `s1`, `s2`, `mode`), `text`, `timeoutS`, `dim` | A status line changed. `mode` is the mode label as the modem words it; no modem sends it yet. |
| `rx.metric` | `value` (0 to 100), `squelchOpen` | Signal quality, at most 5 a second. |
| `rx.frequency` | `audioHz`, `bandwidthHz`, `rfHz` | The modem's tracked carrier or width changed (AFC), at most 5 a second; also when the radio's dial moved. |
| `rx.channelText` | `channel`, `audioHz`, `rfHz`, `text` | Text from the multi-signal scanner (PSK, RTTY, CW, JTTY). `channel` only names the row. With an IQ source the whole window is scanned, by scanners at fixed places in it and not by decoder 0's own: their rows have `channel` 1000 and up, `audioHz` is still counted from decoder 0's channel (so it may be below 0 or above 4000, and is stale once the decoder is tuned elsewhere), and `rfHz` is the one to show and to tune by. All rows are cleared when the window's centre, the mode or the scanned range changes. How strong a signal must be to get a row: settings `modem.VIEWER_psksquelch` and `modem.VIEWER_rttysquelch` (dB); changing them clears nothing. |
| `rx.channelClear` | `channel` | That scanner channel went quiet. Sent only for a channel that has shown text since it was last cleared. |
| `audio` | `source` (`none`, `tci`, `soundcard`, `wav`), `state` (`closed`, `connecting`, `running`, `ended`, `error`), `detail`, `sampleRate`, `gainDb`, `kind` (`audio`, `iq`), `rev`; with `kind` `iq` also `centerRfHz` (null until known), `centerMinHz` and `centerMaxHz` (once the stream has started), `spanHz`, `iqSwap` | The audio source changed state, or (IQ) its centre or swap changed. `ended` means a file was played to its end and the decoder has been flushed. |
| `audio.timeline` | `discontinuity`, `sample`, `sampleRate`, `timeMs`, `reason` (`source`, `gap`, `periodic`) | Ties sample numbers to time. See "Time". |
| `audio.level` | `peakDbfs`, `rmsDbfs`, `clippedPct`, `clipping`, `overPct`, `postPeakDbfs`, `postRmsDbfs`, `postClipping`, `gainDb` | Once a second while audio runs. Two pairs of levels: `peakDbfs` and `rmsDbfs` are the source's own samples, before the gain of `audio.set`; `postPeakDbfs` and `postRmsDbfs` are the same after the gain, which is what the modem is given. **A level meter shows the post pair; the first pair is for warning about the source.** `clippedPct` is the share of source samples at or beyond full scale and `clipping` is true above 0.1 %; `overPct` is the share strictly above full scale. TCI audio is floating point and is not flattened by the engine, so `peakDbfs` above 0 means the source runs over full scale without flattening, and lowering `gainDb` recovers it; `peakDbfs` at exactly 0 with a high `clippedPct` means it was flattened before it reached the engine, which attenuation here cannot repair (lower the level at the radio). `postClipping` is true when more than 0.1 % of samples are at or beyond full scale after the gain: that is the warning a UI shows. |
| `rig` | `connected`, `protocol`, `device`, `frequencyHz`, `modulation`, `sideband` (`usb`, `lsb`), `filterLoHz`, `filterHiHz`, `transmitting`, `rev`; `txFilterLoHz`, `txFilterHiHz` once the radio has reported its transmit filter; `filterWarning` when the radio kept a filter other than the engine asked for; `rigWarning` when the radio did not follow the last `rig.set` | Rig state as the radio reports it. |
| `tx` | `locked`, `holder` (a `clientId`, or null), `state` (`rx`, `starting`, `tx`, `tune`, `stopping`), `ptt` (`off`, `key_sent`, `on`, `unkey_sent`, `lost`), `decoder`, `txId` (null before the first), `queued` (bytes of text waiting), `picture` (the picture waiting for the modem: `width`, `height`, `grey`; null when none), `levelDb`, `reason` (why the last transmission ended; absent before the first), `rfHz` (the frequency on the air the transmission starting, running or last goes out on, when known), `vfoHz` (IQ source: the VFO it was placed with), `rev` | The lock, the holder, the transmit state or the radio's PTT changed. Not sent for every change of `queued`. See "A transmission, step by step". |
| `audio.record` | `recording`, `path`, `sampleRate` (8000), `seconds`; `reason` when it stopped (`stopped`, `limit`, `error`, `engine_exit`) | A recording (`audio.record`) started or stopped. |
| `audio.monitor` | `on` (the setting `engine.monitor`), `playing`, `output` (the device playing, or the one set), `levelDb`, `error` (why it is not playing when it should) | The audio monitor was turned on or off, or its output or level changed. See "The audio monitor". |
| `pskreporter` | `enabled`, `ready`, `problem`, `server`, `queued`, `sent`, `lastSendMs`, `error`, `browser` | Reporting to PSK Reporter changed. See "Spotted callsigns". |
| `nbems` | `enabled`, `listening`, `arqPort`, `xmlrpcPort`, `error`, `arqClients`, `xmlrpcClients`, `flmsgOnline`, `note`, `noteTimeMs`, `noteIsProblem` | The NBEMS listener for flmsg, flamp and flarq changed, or has something to say. See "flmsg, flamp and flarq (NBEMS)". |
| `settings` | `key`, `value` | A setting changed: by a `settings.set`, by a command that keeps an `engine.` setting up to date, or by the engine itself (RSID; see "Settings"). |
| `image.start` | `imageId`, `width`, `height`, `format` (`rgb8`, `gray8`), `kind` (`picture`, `hell`, `fax`) | A modem began receiving a picture. See "Pictures". |
| `image.end` | `imageId`, `rows` (rows received), `height` | The picture is complete, or was cut short. |
| `rx.cwSpeed` | `wpm` | CW: the receive speed the decoder measured. |
| `rx.inverted` | `inverted` | RTTY: the signal on the decoder's frequency is upside down (mark and space exchanged, as on the other sideband), or no longer is. Sent when that changes: `true` after about twenty characters whose stop bits fit only when the bits are inverted, `false` when the signal goes, turns the right way up, the operator sets `reverse`, or receive starts anew. The engine changes nothing itself. |
| `rx.rsid` | `mode`, `audioHz`, `rfHz`, `endOfTransmission`, `switchRequested`, `keepFrequency` | An RSID (a mode announcement) was heard. Only while the setting `modem.rsid` is on. `switchRequested` means fldigi would now change to that mode; the engine reports and changes nothing, the client decides. `keepFrequency` (only when true) means the operator's setting asks for the mode alone: stay on the carrier. `audioHz` is where it was heard. With an IQ source and `modem.rsidWideSearch` on, the whole window is searched, not only decoder 0's channel: `audioHz` is then still counted from that channel's dial and may be below 0 or above 4000; use `rfHz`. An RSID away from decoder 0's frequency (further than half of `modem.rsid_min_bw`, at least 25 Hz) also starts a decoder in its mode there while `modem.rsid_decoders` is on (the default): see `rx.rsidText`. |
| `rx.rsidText` | `station`, `mode`, `audioHz`, `rfHz`, `text` | The text of a station whose RSID was heard away from decoder 0 (`rx.rsid`, `modem.rsid_decoders`): the engine starts a decoder in the announced mode at the RSID's frequency (with an IQ source on a channel of its own, anywhere in the window) and sends what it reads here as it grows, about once a second, printable characters and newlines only; the client changes nothing to read it. As `rx.sigidText` otherwise: `station` numbers that decoder, from the same count as SigID's stations, never used again while the engine runs; `audioHz` and `rfHz` are where it listens now, counted as in `rx.rsid`. None starts for an RSID on decoder 0's frequency (the client switches there), for one in a mode a client's decoder already receives there, or for a fax. The same RSID heard again keeps the decoder; another mode's RSID there replaces it. At most 4 at once: a fifth replaces the one quiet longest if that has been quiet 15 s, else it is not started. These decoders are not the client's: they are not in `state.get`, take no commands and send no other events. |
| `rx.rsidTextEnd` | `station`, `reason` | That station's decoder stopped. `reason`: `quiet` (no text for 45 s of audio), `noise` (45 s of text that reads as no words: the squelch let noise through), `end` (its end-of-transmission RSID, reported only with `modem.rsid_eot_squelch` on), `tuned` (decoder 0 or a client's decoder now receives that station in that mode: the client took the offer), `replaced`, `window` (the IQ window moved away from it), `source` (the source changed), `off` (`modem.rsid_decoders` turned off). Sent once, only for a station that sent text. |
| `rx.sigid` | `mode`, `label`, `audioHz`, `rfHz`, `confidence` (percent) | Signal identification named a signal in the passband. Only while `modem.sigid` is on. With an IQ source the whole window is searched, by detectors at fixed places in it and not by the one beside decoder 0: `audioHz` is the signal's frequency in decoder 0's channel as it lies then and may be below 0 or above 4000; a client goes by `rfHz`. A signal is named once. A look-alike (`label` "MFSK16 or Cont-16/250") that SigID then tells apart by decoding it (`modem.sigid_trials`, on by default) is named again with the one mode, and the engine's log says how it was decided. |
| `rx.sigidText` | `station`, `mode`, `audioHz`, `rfHz`, `text` | The text of a station SigID told from its look-alikes by decoding it (`modem.sigid_trials`): the decoder that won keeps decoding that station for as long as SigID still sees it, and its text comes here as it grows, a few characters each time (about once a second), printable characters and newlines only. `station` numbers that decoder, never again used while the engine runs; a client keeps the pieces of one `station` together, on the line of the `rx.sigid` that names the same signal. `audioHz` and `rfHz` are where the decoder listens now, counted as in `rx.sigid`. The text usually starts a moment before `rx.sigid` names the signal with the one mode, and holds what the decoder made of the signal from its start (up to 15 s before the trials began). At most 4 stations are decoded at once in the engine. These decoders are not the client's: they are not in `state.get` and take no commands. |
| `rx.sigidTextEnd` | `station` | That station's decoder stopped: SigID lost the signal for 20 s, `modem.sigid` or `modem.sigid_trials` was turned off, or SigID started again (with an IQ source, when the window moves or the source changes). Sent once, only for a station that sent text. |

`rfHz` is there only when the engine knows the radio's dial frequency (see
"Frequencies").

### Time

Every time on the wire is a time on the engine's **audio time line**: the
time of the audio concerned, not the time something was decoded or sent.
For live audio that is close to now; for a recording it is the recording's
own time line, which starts when the file is opened and runs at the
file's speed, also when it is played fast.

- The engine decodes in blocks of 512 samples at 8 kHz (64 ms). An event a
  modem produces while it is given a block carries the time of **that
  block's first sample**, rounded to a whole millisecond. It is stamped
  when it is made, so a spectrum row and the text decoded from the same
  block carry the same time.
- A modem's own delay (its filters, its interleaver) is not taken out:
  `timeMs` is when the engine saw the result, on the audio time line, not
  when the first symbol was on the air. A protocol that knows the true
  time of its message says so itself (`slot` and `dtS` in `rx.message`).
- Text of the `echo` channel, and everything else made while the engine
  transmits, carries the time of day: no audio is being decoded then.
- The clock follows the time stamps of the source. Audio that is converted
  to 8 kHz first passes through a resampler; that resampler adds no delay
  but holds a few milliseconds back, and the clock allows for it, so a
  time is the time of the original sample.
- **`audio.timeline`** makes this exact for a client that counts samples
  (a slot protocol's display, the audio buffer to come). The time line is
  a row of unbroken stretches; `discontinuity` numbers them, going up by
  one each time a new source starts (`reason` `source`) or audio was lost
  (a jump of more than a quarter of a second: `gap`). Within one stretch,
  `sample` counts the 8 kHz samples decoded. The event says: sample
  `sample` of stretch `discontinuity` has the time `timeMs` (not rounded).
  It is sent at the start of each stretch and every ten seconds of audio
  (`periodic`), because the engine follows a live source's clock slowly
  and the pairing drifts with it. Between two events a client
  interpolates. The latest one is in the snapshot (`timeline`), and every
  binary frame carries the `discontinuity` its time belongs to.

### Frequencies

Three kinds, and a field's name says which:

| Name | Is |
|---|---|
| `audioHz`, `carrierHz`, `loHz`, `hiHz`, `startHz` (audio stream) | An offset in the audio a decoder hears: 0 to 4000 Hz today. Every decoder has this, also one fed from a channel cut out of a wideband source, where it is the offset inside that channel. |
| `rfHz`, `frequencyHz`, `refRfHz` | A frequency on the air, in Hz. |
| `startHz` (stream 1), `loHz`/`hiHz` of `stream.set` `wideband`; `sourceHz` (reserved) | A signed offset from the centre of an IQ source's window. |
| `centerRfHz` | The IQ window's centre on the air (inside the radio's stream; the DDC centre until moved). |
| `centerMinHz`, `centerMaxHz` | How far the IQ window's centre may go: as far as the radio's stream reaches. |

- `rfHz` is given beside `audioHz` wherever the engine knows the dial
  frequency (a connected radio that has reported it): `rfHz` =
  `frequencyHz` + `audioHz` on USB, `frequencyHz` - `audioHz` on LSB. With
  a recording, or no radio, `rfHz` is absent. **`audioHz` is always
  there**; a client's code for it does not depend on the source.
- `rfHz` and `frequencyHz` are JSON numbers holding whole hertz below 2^53.
  In a binary header `refRfHz` is an f64 holding a whole number of hertz;
  0 means not known.
- With an IQ source `rfHz` is always there once the centre is known, and
  is independent of the radio's dial: `rfHz` = the channel's dial +
  `audioHz`, where the channel's dial is where the engine cut the
  decoder's channel out of the window (always upper sideband).
  `frequencyHz` in `rig` is still the radio's VFO. `sourceHz` (the
  decoder's offset from the centre) is not sent yet: it is `rfHz` -
  `centerRfHz`.

### Messages

Some protocols deliver whole messages rather than a stream of characters:
FSQ's directed messages and heard list, a fax that was saved, a NAVTEX
bulletin, and, when they are added, the slot protocols (FT8, JS8). Each is one `rx.message`:

```json
{"event":"rx.message","seq":812,"decoder":0,"timeMs":1764547215000,"messageId":57,
 "protocol":"ft8","kind":"text","mode":"FT8",
 "slot":{"id":117636481,"startMs":1764547215000,"periodMs":15000},
 "audioHz":1234.5,"rfHz":14075234,"snrDb":-12,"dtS":0.3,
 "text":"CQ KC2RGW FN30","fields":{"from":"KC2RGW","to":"CQ","grid":"FN30"}}
```

| Field | Type | Always there | Meaning |
|---|---|---|---|
| `messageId` | whole number | yes | Counts the messages of this decoder from 1 in this session. Never used twice. The stable name of the message. |
| `protocol` | string | yes | Lower case name of the message protocol: `fsq`, `ifkp`, `wefax`, `navtex`, `ft8`, ... Not always the mode's name. |
| `kind` | string | yes | What sort of message, within the protocol: `text` for a decoded message; FSQ also has `rx`, `reply`, `alert`, `file`, `fileRequest`, `imageSend`, `heard`, `heardClear`, `heardAged`; WEFAX `image` and `log`; NAVTEX `bulletin`. A client ignores a `kind` it does not know. |
| `mode` | string | yes | The decoder's mode, as in `mode.list`. |
| `text` | string | yes | The message as text; may be empty. |
| `fields` | object | yes | What the protocol took the message apart into. Keys are camelCase names; values are strings, numbers or booleans, never objects or lists. Today's producers give strings only. Names in use: `from`, `to`, `call`, `grid`, `report`, `time`, `snr`, `name`. May be empty. |
| `audioHz` | number | yes | Where in the decoder's audio. |
| `rfHz` | number | | As everywhere. |
| `timeMs` | whole number | yes | As for every event: when it was decoded, on the audio time line. For a slot protocol the slot says when it was sent. |
| `slot` | object | slot protocols | `startMs`: the start of the time slot (Unix ms, on the audio time line); `periodMs`: its length; `id`: `startMs` / `periodMs` rounded down, the same number for every engine that hears the slot. |
| `dtS` | number | slot protocols | Seconds by which the signal began **later** than `slot.startMs` (negative: earlier). Within plus or minus half a period. |
| `snrDb` | number | | Signal to noise ratio in dB, noise measured in **2500 Hz**. Typically -30 to +30. |
| `replaces` | whole number | | The `messageId` of an earlier message of this decoder that this one corrects (a better decode of the same frame) or continues (JTTY: the same message, a frame longer). The client removes the earlier one. |

- A message is never sent twice. A better decode of something already sent,
  or (JTTY) a message that has grown, is a new message with `replaces`.
- `rx.slot` says a slot is finished: `protocol`, `slot` (as above),
  `complete` (true) and `lastMessageId`, the highest `messageId` sent so
  far. After it, no message for that slot follows, except one with
  `replaces`. A client that waits for "all of this slot's decodes" waits
  for this.
- Messages are kept (the latest 500) and can be fetched with `rx.history`
  `kind: "messages"`; the snapshot gives the latest `messageId`
  (`decoders[].messages.last`).
- **A message may ask for something to be sent** (FSQ `reply`: "answer this
  station", with `fields.to` and `fields.delayS`). The engine never
  transmits by itself. Such a message is a request to the client that
  holds transmit; if it agrees it sends the text with `tx.send` and
  `tx.start` like any other, under the same lock and the same limits.

No slot protocol is built yet; FSQ, IFKP, WEFAX, NAVTEX and JTTY messages
are sent today.

**NAVTEX bulletins** (`protocol` `navtex`, `kind` `bulletin`, mode
`NAVTEX`). A NAVTEX bulletin runs from its header `ZCZC B1B2B3B4` to its
trailer `NNNN`. The characters also arrive as `rx.text` as they are
decoded, header and trailer included. When a bulletin ends, the decoder
sends it once more as one `rx.message`:

```json
{"event":"rx.message","decoder":0,"messageId":3,"protocol":"navtex","kind":"bulletin","mode":"NAVTEX",
 "audioHz":1004,"text":"BOSTON RADIO\nNAVAREA IV 123/26 ...",
 "fields":{"id":"FA07","origin":"F","subject":"A","subjectText":"Navigational warning","number":"07",
           "lostHeader":"0","lostTrailer":"0","timedOut":"0"}, ...}
```

- `text` is the bulletin between header and trailer, tidied up: no
  leading or trailing blanks, a run of spaces is one space, and every line
  break, however many, is one `\n`. Neither the header nor the trailer
  is part of it.
- `lostHeader`, `lostTrailer`, `timedOut` (`"1"` or `"0"`, always there)
  say how the bulletin ended. Normally the trailer was read. With
  `lostTrailer` a new header came before the trailer, so the text may
  stop part way. With `timedOut`, 600 seconds passed with no trailer and
  no new header. With `lostHeader` the decoder came in after the header,
  so it holds only what was received since.
- `id`, `origin` (B1, the station), `subject` (B2, the kind of message),
  `subjectText` (B2 in words, as fldigi words it: "Navigational warning",
  "Meteorological forecast", ...; "Invalid navtex subject" for a letter
  NAVTEX does not use) and `number` (B3B4, two digits) are there only
  when the header was read. A receiver keeps a list of the `id`s it has
  and skips a bulletin it already has: a station repeats a bulletin at
  later broadcasts.
- `audioHz` is where the decoder is when the bulletin ends. NAVTEX's AFC
  moves within the 170 Hz shift, so this can be some tens of Hz off the
  carrier.
- A bulletin shorter than the setting `NVTX_MinSizLoggedMsg` (characters;
  default 0) is not sent, and neither is one with
  no text left after tidying, such as the time-out of a decoder that has
  received nothing.
- **SITOR-B sends no bulletins.** SITOR-B (mode `SITORB`) is the same
  signal with no header and no trailer, so nothing marks where a message
  starts or ends: its text arrives only as `rx.text`.

**JTTY messages** (`protocol` `jtty`, `kind` `text`, mode `JTTY`; since
S6a). JTTY is WSJT-X 3.3's keyboard mode: text is sent a frame (1.888 s,
a word or a callsign or a report) at a time, with no time slots. A JTTY
decoder decodes every signal from `jtty_low_hz` to `jtty_high_hz` (200 to
2800 Hz unless set), as WSJT-X does, and follows WSJT-X's decoder exactly
(the tag in `modems/jtty/jtty_codec.h`). Each time a message grows by a
frame it is sent again, whole, as a new `rx.message` that **replaces** the
last one of the same message:

```json
{"event":"rx.message","decoder":0,"messageId":41,"protocol":"jtty","kind":"text","mode":"JTTY",
 "audioHz":1791.5,"snrDb":-8,"replaces":38,"text":"GLAD TO BE 1ST JTTY NAME",
 "fields":{"state":"growing"}, ...}
```

- `fields.state`: `growing` (more may follow), `complete` (the sender
  marked its end), `expired` (nothing more came for three frames) or
  `ended` (the decoder started afresh, as when JTTY is chosen again).
  After a message that is not `growing`, nothing replaces it. A decoder
  moved to another mode sends no more JTTY messages: what was growing
  stays as it was last sent.
- A client that shows a list of messages shows each message once, as its
  latest text: WSJT-X's "All decodes". Two signals interleaved on one
  frequency are two messages.
- The same text arrives in the **signal browser** (`rx.channelText`), a
  row per signal; a new message near the frequency of a row whose
  message has ended continues that row after two spaces, and two
  messages going on at once get a row each. A row quiet for 5 minutes is
  cleared.
- The messages within `jtty_ftol_hz` (default 50 Hz) of the decoder's
  carrier are also its receive text (`rx.text`, channel `rx`), a line
  each, written as they grow: WSJT-X's "QSO frequency". A message that
  starts while another is still growing there starts a new line, and is
  written from its start again if the first one goes on.
- `snrDb` is WSJT-X's S/N (2500 Hz). `audioHz` is the signal's, not the
  carrier's.
- Diddle (`<<<<<`, what a JTTY transmitter sends while it has no text) is
  hidden, as WSJT-X hides it: each run of it is a space, and a message
  that so far holds nothing else is not sent.

**Transmitting JTTY** (S6b). The carrier (`rx.set` `carrierHz`) is the
lowest of the four tones, as WSJT-X's Tx frequency is. A transmission is
WSJT-X's JTTY window with PTT on: frames back to back, with no gap, for as
long as it lasts.

- Each time the frames queued run out, the modem takes the text that has
  come since (`tx.send`): of it the complete words go now (a word is
  complete when a space or a line break follows it), a word still being
  typed goes after 1.5 s with nothing more, and everything goes at the end
  of the text, whose last frame then marks the end of the message.
- The end of the text is `tx.start` with `stopWhenEmpty` (the default:
  send what is queued, then stop) or `tx.stop` with `afterQueue`. Without
  `stopWhenEmpty` the radio stays keyed: with nothing to send it sends
  diddle frames, as WSJT-X does with PTT on (fldigi's `<TX>` and `<RX>`
  macro tags give its F9). After 32 diddle frames in a row (a minute) the
  transmission ends by itself. `tx.stop` without `afterQueue` ends after
  the frame going out; what is not sent is dropped.
- A line break ends a message; the next line is a new one.
- A receiver keeps the first 80 columns of a message and drops the rest
  (WSJT-X too). The engine therefore ends a message at a word boundary
  before it passes 80 columns, and goes on in a new one, so long text
  arrives whole, a line per message. A message left open (more may follow)
  keeps 21 columns free; diddle ends it rather than fill it.
- Text sent in two pieces would run together at the receiver when the first
  ends in five letters packed as text ("HELLO" then "WORLD" reads
  "HELLOWORLD"; WSJT-X's own window does this). The engine puts a diddle
  frame between them, which receivers show as a space.
- Text is upper-cased; characters JTTY cannot send become `#`. The setting
  `jtty_exchange` (none, ARRL Field Day, ARRL RTTY Roundup) is WSJT-X's
  exchange profile: how reports, serials, states and Field Day classes are
  packed.
- The echo (`rx.text`, channel `echo`) is what a receiver will show, a
  frame at a time as each goes out, a line per message; diddle is not
  echoed.
- `tx.wav` writes the frames at the modem's 12 kHz.
- Followed: WSJT-X's transmit (the frames and the waveform, sample for
  sample, of the tag in `modems/jtty/jtty_codec.h`). Not done: WSJT-X's
  native atoms for its function keys (WSJT-X's own window sends its macros
  as text too, at the same number of frames; only its N1MM link uses them).

### Spotted callsigns

(S5e, capability `spots`) Every decoder looks for calls in its received
text (channel `rx`) as fldigi's spotter does, and sends each one it finds
as an `rx.message` with `protocol` `spot` and `kind` `callsign`, just after
the `rx.text` that completed it:

```json
{"event":"rx.message","decoder":0,"messageId":12,"protocol":"spot","kind":"callsign","mode":"BPSK31",
 "audioHz":1000,"rfHz":14071000,"text":"K1ABC",
 "fields":{"call":"K1ABC","after":"de","confirmed":"1","start":"15","end":"20","snr":"24","imd":"-28"}, ...}
```

- A call is a word that looks like an amateur callsign (letters and
  digits, a digit not at the end, an optional `/` prefix or suffix: K1ABC,
  9A1AA, PA/K2ABC, W1AW/P), not `599` or `TNX`.
- **Introduced**: the call comes right after `DE`, `CQ` or `QRZ` (any
  case) on the same line. A spot with `confirmed` `"0"`.
- **Confirmed**: the same call again within 32 characters of that keyword
  (`DE K1ABC K1ABC`, `DE K1ABC PSE K1ABC`). A second spot, `confirmed`
  `"1"`, pointing at the repeat. This is fldigi's rule for PSK Reporter;
  a call is confirmed once.
- `start` and `end` are the call's character offsets in the decoder's
  `rx` stream (end not included), as `offset` in `rx.text`: a client can
  mark both appearances. `after` is the keyword, in lower case.
- `snr` and `imd` (dB) are what the modem's status lines showed then (its
  "S/N" and PSK's "IMD"), when they show a number. They are the modem's own
  measure, not the 2500 Hz SNR of `snrDb`.
- `text` is the call. Spots are kept with the other messages
  (`rx.history` `kind` `messages`). Text from fldigi's in-modem scanner
  (`rx.channelText`) makes no spot messages; with
  `engine.pskReporterBrowser` on, its calls go to PSK Reporter (below).

**PSK Reporter** (capability `pskreporter`; `engine/pskreporter.h`). With
the setting `engine.pskReporter` on, the engine sends the confirmed spots
of every decoder whose RF frequency is known, and the contacts a client
gives with `spot.report`, to pskreporter.info, as fldigi does, keeping on
with no client connected.

- Needs `modem.myCall` and `engine.locator` (4, 6 or 8 characters); sends
  `engine.antenna` and `engine.rig` too, the engine's name and version, and
  a random identifier made once and kept in `pskreporter-id` beside the
  settings file. `engine.pskReporterServer` (`host:port`) is where the
  datagrams go: `report.pskreporter.info:4739`.
- For each station: the call, the RF frequency (Hz, 5 bytes), the mode
  as ADIF names it (SUBMODE, else MODE: `PSK31`, `RTTY`, `OLIVIA 8/500`),
  `snr` and `imd` when the spot has them (IMD only when it is above the
  noise: PSK's reading of minus the S/N means it measured nothing), the
  locator when known (from the log), where the report came from (1
  automatic, 2 log, 3 manual) and when it was heard.
- Each call is reported once a band in 30 minutes, unless the newer report
  adds the locator or comes from the log; your own call is never
  reported. Reports are sent every 5 minutes from when reporting was
  turned on (not lined up with the clock), from one UDP port, and what is
  waiting is sent when the engine stops. The record formats go in the
  first three datagrams and every 30 minutes.

With `engine.pskReporterBrowser` on as well (off by default; works at
once), the rows of the signal browser (`rx.channelText`, of any decoder
and of the scanners across an IQ window) are read by the same rule, each
row on its own (`engine/browser_spots.h`): a call a row confirms is
reported on the row's `rfHz`, in its decoder's mode, without `snr`. No
`rx.message` is made for it. A row starts anew at its `rx.channelClear`
and when its decoder's mode changes. A client lets the operator turn it
off when noise fills the rows.

`spot.report` (control) gives the engine a station to report: `call`,
`rfHz`, `mode` (a mode name of `mode.list`, or an ADIF name) required;
`locator`, `timeMs`, `snrDb`, `source` (`log`, the default, or `manual`)
optional. Answered `not_reported` (with `message` saying why) when
reporting is off or not ready, the frequency is missing, or the call was
reported on that band in the last 30 minutes.

The `pskreporter` event, and `pskReporter` in the snapshot: `enabled`,
`ready` (on, with what it needs), `problem` (why not ready), `server`,
`queued` (waiting for the next send), `sent` (stations sent since the
engine started), `lastSendMs`, `error` (the last send's error, empty when
it went), `browser` (`engine.pskReporterBrowser`). Sent when any of these
change.

### Pictures

`image.start` opens a picture and `image.end` closes it. Between the two,
its rows arrive as binary frames of type 3, for clients that asked
(`stream.set` `images`). One picture is open at a time for a decoder.

| `kind` | From | `format` | `height` in `image.start` |
|---|---|---|---|
| `picture` | MFSK, THOR, IFKP pictures | `rgb8` | The picture's height. |
| `hell` | Feld Hell | `gray8` | 0: open ended. A row is one received **column** of the Hell raster, so the picture is drawn turned: row number runs along the paper strip, and the **first byte of a row is the foot of the column** (a Hell column is sent from the bottom up), so a display draws byte 0 lowest. Nothing in the signal says where a column begins, so a display draws the strip twice, one copy above the other; one line of text is then always whole. |
| `fax` | WEFAX | `gray8` | 0 until the fax ends; a row is one fax line. |

- `height` 0 means the engine does not know how many rows will come: the
  client takes rows until `image.end`, which carries the count.
- An open-ended picture is cut after 60,000 rows: `image.end`, then a new
  `image.start` with a new `imageId` whose row 0 follows on. No client is
  asked to hold a picture without end.
- A row is never left out for a slow client (see "A client that is slow").
- Changing mode ends an open picture.
- A client that connects in the middle finds the open picture in the
  snapshot (`decoders[].image`, with the rows sent so far); it draws the
  rows that come from then on.

### State

The `state` event, and the reply to `state.get` (under `state`), hold
everything needed to draw the whole display without having seen an event:

```json
{"event":"state","sessionId":"5f0c7c2e9d1a4b7fa3c1e0b2d4f6a8c0","seq":41,"rev":17,
 "audio": {"source":"tci","state":"running","detail":"192.168.1.20:50001","sampleRate":48000,"gainDb":0},
 "timeline": {"discontinuity":1,"sample":1248000,"sampleRate":8000,"timeMs":1764547215000.25,"reason":"periodic"},
 "rig":   {"connected":true,"protocol":"ExpertSDR3,2.0","device":"SimpleHPSDR","frequencyHz":14070000,
           "modulation":"DIGU","sideband":"usb","filterLoHz":100,"filterHiHz":3000,"transmitting":false},
 "tx":    {"locked":true,"holder":null,"state":"rx","ptt":"off","decoder":0,"txId":null,"queued":0,"picture":null,"levelDb":-6},
 "decoders": [
  {"decoder":0,
   "mode": {"mode":"BPSK31","bandwidthHz":31.25,"sampleRate":8000},
   "rx":   {"carrierHz":1000,"afc":true,"squelch":true,"squelchLevel":5,"reverse":false},
   "frequency": {"audioHz":1001.3,"bandwidthHz":31.25,"rfHz":14071001},
   "metric": {"value":41.5,"squelchOpen":true},
   "status": {"main":{"text":"","timeoutS":0,"dim":false,"timeMs":0},
              "s1":{"text":"s/n 12 dB","timeoutS":0,"dim":false,"timeMs":1764547214936},
              "s2":{"text":"imd -25 dB","timeoutS":0,"dim":false,"timeMs":1764547214936},
              "mode":{"text":"","timeoutS":0,"dim":false,"timeMs":0}},
   "text": {"rx":{"next":1532},"echo":{"next":210},"secondary":{"next":0}},
   "messages": {"last":0},
   "image": null}]}
```

- `seq`: the snapshot is the state after the event with that number.
- `rev` counts the changes to `audio`, `rig`, `tx`, the decoders' `mode`
  and `rx`, and the making and removing of a decoder; each of those events
  carries the `rev` it made. Two snapshots
  with the same `rev` are equal in those parts.
- `decoders` has one entry per decoder, decoder 0 first, then by number.
  A client finds a decoder by its `decoder` field, not by its place in the
  list. `mode` and `rx` hold what the
  events of those names hold. `frequency` and `metric` are the latest
  `rx.frequency` and `rx.metric`, or null before the first. `status` has
  the four status lines as last sent, with their times (a line with a
  `timeoutS` is shown until `timeMs` + `timeoutS`). `text` gives, per
  channel, `next`: the offset the next character will have.
  `messages.last` is the latest `messageId`. `image` is the picture being
  received, or null.
- Received text itself is not in the snapshot; ask for it with
  `rx.history`.
- `nbems` (an engine with that capability) is what the `nbems` event
  last held.
- `record` and `monitor` (capabilities `audio.record`, `audio.monitor`)
  are what the `audio.record` and `audio.monitor` events last held.
- `pskReporter` (capability `pskreporter`) is what the `pskreporter` event
  last held.

### Reconnecting, and joining late

A client that connects, for the first time or again:

1. Reads `hello`. If `sessionId` is not the one it knew, the engine was
   restarted: forget everything.
2. Reads `state` and draws from it.
3. Same session, and `state.seq` equals the `seq` of the last event it had
   seen: it missed nothing.
4. Otherwise it fills in the text it missed: `rx.history` with
   `fromOffset` set to the offset it has reached (or without, for the
   latest text). Messages: `rx.history` with `kind` `messages`, keeping
   those with a `messageId` above the last it has.

Events go on arriving while it does this, and the `rx.history` reply may
hold text that also arrives, or already arrived, as `rx.text`. **Every
piece of text has an address (`decoder`, `channel`, `offset`), and the
client keeps text by address**: a character whose offset it already has is
dropped, whichever way it came. With that rule the order of reply and
events does not matter. Messages are kept by `messageId` in the same way.

The engine keeps no log of past events to replay. What a client missed
while away it gets from the snapshot (the state), `rx.history` (text and
messages) and nothing else: metric values, scope frames and spectrum rows
from that time are gone.

### When events are lost

Events are of two classes.

**Reliable**: state events, text, messages, status, picture starts, rows
and ends, replies. The engine never leaves one out without saying so.

**Bulk**: spectrum rows and scope frames. A newer one makes an older one
worthless, so under pressure the oldest are dropped. Every drop shows as a
gap in the frame's `seq` (which counts per client and per type), wherever
in the engine it happened.

Two things can go wrong, and each has its own answer:

- **The engine's own queue overflows** (it holds 20,000 events or about
  32 MB between the decoder and the network; this means the engine is far
  behind). The engine keeps the latest of each state event and the
  replies, drops the decoded data in the queue, and broadcasts
  **`resync`** (`reason` `overflow`, `lost`: how many events went),
  followed by a fresh `state` to every client. That `state` is the state
  exactly after the last event sent before it: nothing in it is ahead of
  the events. Only if replies alone are more than half the queue (10,000
  waiting, which no working engine reaches) do replies go too; `resync`
  then has `repliesLost` (how many, over all clients: the engine does
  not say whose), and every client that is waiting for a reply then
  treats the outcome of each command it has not had an answer to as
  unknown and reads it from the `state`. This is the one exception to "every command gets one reply". Text offsets and
  `messageId`s are counted where the data is made, so they stay true
  across the hole: the client sees the next `rx.text` start at a higher
  offset than it expected and can show a gap. The lost text cannot be
  fetched. `rx.history` holds only text after the hole.
- **A client that is slow**: next section.

### A client that is slow

What waits to be sent to a client is kept per client, in three classes,
and a lower class always goes first:

| Class | Holds | Limit | Over the limit |
|---|---|---|---|
| 0 | Events and replies | 4 MB | The client is closed with status **4001** |
| 1 | Picture rows | 8 MB | The client is closed with status **4001** |
| 2 | Spectrum and scope | 1 MB | The oldest frames are dropped (`seq` shows it) |

- The limits count whole frames that wait. One frame that is partly sent,
  the closing frame and the few hundred bytes of the opening handshake
  (or of its refusal) are outside them, so a little more than the sum
  can be held for one client (the largest frame is one picture row or one
  `state`).
- A waterfall therefore never stands between a client and a `tx` event.
- A client that cannot keep up with the events themselves is not left with
  holes it cannot see. The engine drops what waits for it and closes the
  WebSocket with status 4001 and the reason `too slow`. The client
  connects again and starts from the snapshot ("Reconnecting").
- A slow client costs the others nothing.
- A client that is being closed and does not take its last frames is
  dropped after 2 seconds.

## Room for what comes later

Things the engine is meant to grow into. None is built. Each is written
down here so that it can be added under the compatibility rules above,
without a client written today breaking. The commands named in this
section exist now and answer `not_implemented`; so do the options
(`stream.set` `events` and `decoders`, `rx.history` `annotations`). An
option that is not built never looks as if it had been obeyed. Point 1
(many decoders) is built for the modes that have been modernised, made by
a client: see "Decoders". Point 3 (wideband IQ) is built for one channel:
see "Wideband IQ input".

### 1. Many decoders at once

The engine will run a decoder on every signal in the passband, of
different modes, with signal identification choosing the mode for each.
The first part is built (see "Decoders"): a client makes decoders, for the
modes that have been modernised. What is still to come: the remaining
modes, decoders the engine makes itself (`origin` `sigid`), decoders on
different channels of a wideband source, a start in the past
(`fromTimeMs`), transmitting from a decoder other than 0, and the
per-client filter.

- Nothing in the protocol means "the current modem". Every event that
  comes from a decoder carries `decoder` (`rx.*`, `image.*`, `mode`, `rx`),
  every binary frame carries it in its header, and the snapshot is a list
  of decoders. Commands that act on a decoder (`mode.set`, `rx.set`, `rx.search`,
  `rx.history`, `rx.clear`, `tx.start`, `tx.tune`) take `decoder`,
  default 0.
- Decoder 0 is the one the operator tunes by hand. It always exists, which
  is why a simple client can leave the field out of its commands.
- Decoders are made and removed with `decoder.create` (`mode`, `carrierHz`
  or `rfHz`, optional `fromTimeMs`; the reply has the new `decoder`
  number), `decoder.destroy` (`decoder`) and `decoder.list`. The engine
  will also make them itself; either way clients hear `decoder.created`
  (`decoder`, `mode`, `audioHz`, `rfHz`, `origin`: `client` or `sigid`) and
  `decoder.destroyed`. **`decoder.created` comes before any event or binary
  frame of that decoder, and `decoder.destroyed` after its last.** Numbers
  are not reused within a session.
- The radio is one, however many decoders there are. The lock, the holder
  and the rule that one transmission runs at a time are the engine's.
  `decoder` on `tx.start` says whose modem and carrier are used; `tx.send`
  fills the one queue, which the transmission that is started then takes.
- A binary frame's `stream` says what its data is a picture of: 0, the
  audio that the frame's `decoder` hears. Numbers from 1 are for the
  spectrum of a whole wideband source, which belongs to no decoder.
- `rx.channelText` and `rx.channelClear` are the multi-signal scanner
  inside one PSK, RTTY or CW modem (fldigi's own for PSK and RTTY). They stay for as long as that code
  is used, and are replaced by real decoders with their own `rx.text`.
- A client that wants only some decoders will say so with the per-client
  filter in point 4.

What stood in the way was not the protocol: a modem that had not been
modernised shared global variables with the others, so the engine could
run one of those at a time, as decoder 0. Every modem is modernised since
2026-12-03 (`docs/INTERFACE.md`, `docs/MODERNISING.md`).

### 2. A rolling audio buffer

The engine will keep the last few minutes of receive audio, so that a
decoder can be started on audio from before the click, a time range can be
decoded again with another mode or other settings, and a clip can be saved
as a WAV file for the test corpus.

- Time on the wire is already the audio time line ("Time"), with
  `audio.timeline` for sample-exact work.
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

Built for one decoder (version 2, additive): see "Wideband IQ input". What
is left for later:

- A window wider than 9 kHz (TCI gives 48 to 1536 kHz): the decimator,
  `spanHz` and the `wideband` slice already allow for it; a row holds at
  most 65,535 bins, so a wide span would use wider bins.
- A decoder per signal in the window (point 1), each with its own channel
  and `sourceHz`; `decoder.create` takes `rfHz`.
- `audio.open` `kind` `iq` from a recording (`not_implemented` now).

### 4. Several clients, and clients on other machines

Built: any number of clients (32 at most), all told of every change, the
full state on connect, spectrum and scope chosen per client, the token,
roles and the origin check ("Who may connect"), the transmit lock and its
holder.

- **Choosing events per client.** `stream.set` will take `events`, a list
  of event names or prefixes (`["rx.text","rig"]`) and `decoders`, a list
  of decoder numbers; a client then receives only those. Without them a
  client receives everything, as now. `hello`, `state`, `resync` and
  replies are always sent. Until this is built both answer
  `not_implemented`.
- **More than one token**, so that a token can be given to one remote
  client and taken away again, and a token that is receive-only by itself.
- **TLS** (`wss://`), by a reverse proxy in front of the engine or a TLS
  library in it.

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
- `rx.message` carries the same facts in its `fields`, so both lead to one
  model in the client.
- Annotations will be fetched like text (`rx.history` with
  `annotations: true`; `not_implemented` today).

Not covered: text from fldigi's in-modem scanner (`rx.channelText`) has no
offsets and will get no annotations; it is replaced by real decoders.

### 6. Transmitting in a time slot

`tx.start` sends text as soon as it can and for as long as the text lasts.
That is right for keyboard modes and cannot express a slot protocol: FT8
must begin at a given second, lasts a fixed time, and a start that comes
too late must not happen at all. Receiving such a protocol needs nothing
new (`rx.message`, `rx.slot`); transmitting needs this. Designed, not
built; the two commands answer `not_implemented`.

**`tx.schedule`** asks for one transmission in one slot:

| Field | Type | Meaning |
|---|---|---|
| `decoder` | whole number | Whose modem makes the audio. |
| `message` | string | The text of the frame, in the protocol's own form (`CQ KC2RGW FN30`). |
| `audioHz` or `rfHz` | number | Where to transmit. |
| `slotStartMs` | whole number | The slot's start (Unix ms): the moment the frame's audio is due on the air. |
| `periodMs` | whole number | The slot's length; the frame is cut off at `slotStartMs` + `periodMs` whatever happens. |
| `latestStartMs` | whole number | After this the engine does not start it any more. Default: `slotStartMs` plus what the protocol allows (FT8: 1.5 s, with the start of the frame left out). |
| `leadMs` | whole number | How long before the audio the radio is keyed. Default from the settings. |
| `repeat` | object | Optional: `{"everySlots": 2, "count": 10}` for the same frame in every second slot. Each one is a transmission of its own with its own `txId`. |

- The reply comes at once: `ok` with `txId` and `state` `scheduled`, or an
  error. Refused with `out_of_range` if `latestStartMs` has passed or the
  slot is more than two periods away, `busy` if it overlaps a transmission
  that is scheduled or running, and by everything that refuses `tx.start`
  (`tx_locked`, `not_holder`, `no_radio`).
- Only the holder may schedule. A scheduled transmission is the holder's:
  it is cancelled by everything that cancels a start that has not begun
  (`tx.lock`, `tx.abort`, the holder going, the source or the radio
  connection changing).
- The `tx` event gains the state `scheduled` (before `starting`), with
  `txId` and `slotStartMs`. From there the transmission goes through
  `starting`, `tx`, `stopping`, `rx` like any other, with these `reason`s
  added: `late` (it could not begin by `latestStartMs`), `cancelled`
  (`tx.cancel`).
- **`tx.cancel`** (`txId`) cancels one scheduled transmission, or stops it
  if it runs. Like `tx.abort` it is never refused to anyone; unlike it, it
  touches nothing else.
- The engine keys from its audio clock (`audio.timeline`), not from the
  moment a command arrives; a client schedules a slot ahead.
- **Automatic replies go the same way.** A protocol that wants an answer
  sent (FSQ's `reply`, an FT8 sequencer) hands the request to the client
  as `rx.message`; the client that holds transmit decides and sends it
  with `tx.send` + `tx.start` or `tx.schedule`. No modem and no part of
  the engine keys the radio except through the lock, the holder and this
  one scheduler.

## Binary frames

All numbers little-endian. Every frame starts with the same 24 bytes:

| Offset | Type | Field |
|---|---|---|
| 0 | u8 | `type`: 1 spectrum row, 2 scope, 3 image row |
| 1 | u8 | `flags`: bit 0 (spectrum rows): the row shows the transmitted signal, not what is received (see below). Other bits 0. |
| 2 | u16 | `headerLen`: bytes before the payload, counting these 24 |
| 4 | u32 | `seq`: counts up by one for each frame of this type meant for this client (for spectrum: after `every`). A gap means frames were left out, by this client's queue or earlier in the engine. Starts at 0 for each connection and wraps at 2^32. Not the `seq` of JSON events. |
| 8 | f64 | `timeMs`: time on the audio time line of the audio the frame shows (see "Time"). For a spectrum row, exactly the first sample of its block. |
| 16 | u16 | `decoder`: which decoder the frame belongs to |
| 18 | u8 | `stream`: 0 = the audio that decoder hears; 1 = the IQ window of a wideband source (spectrum rows only, `decoder` 0). Others reserved. A client ignores frames of a stream it does not know. |
| 19 | u8 | reserved, 0 |
| 20 | u32 | `discontinuity`: the stretch of the time line `timeMs` belongs to (`audio.timeline`) |

A client reads `headerLen` and starts the payload there, so fields can be
added to a header later without breaking it.

### Type 1: spectrum row (`headerLen` 52)

| Offset | Type | Field |
|---|---|---|
| 24 | u8 | `format`: 1 = one unsigned byte per bin |
| 25 | i8 | `rfDirection`: +1, the bins' frequencies add to `refRfHz` (USB); -1, they subtract (LSB); 0, `refRfHz` is not known |
| 26 | u16 | `bins`: number of bins in the payload |
| 28 | f32 | `startHz`: frequency of the first bin, in the stream's own terms (audio offset for stream 0, offset from the window's centre for stream 1). Signed. |
| 32 | f32 | `hzPerBin` |
| 36 | f32 | `refDb`: level in dBFS that byte value 255 stands for |
| 40 | f32 | `dbPerStep`: dB per byte step |
| 44 | f64 | `refRfHz`: the frequency on the air of 0 Hz in this row (the dial frequency when the row was made, not when it was sent; for stream 1 the window's centre), a whole number of hertz; 0 = not known |

Frequency on the air of bin `i` = `refRfHz` + `rfDirection` * (`startHz` +
`i` * `hzPerBin`).

Level of a bin in dBFS = `refDb - (255 - value) * dbPerStep`. The engine
sends 1 Hz bins, `refDb` 0 and `dbPerStep` 0.5, so a byte covers 0 to
-127.5 dBFS, and a full-scale sine reads 0 (stream 1: `refDb` -40). A row is made every 512 samples
at 8 kHz: 15.6 rows a second, about 62 kB a second for the full 4000 bins.
This is the same spectrum the modems use for squelch and AFC. Stream 1
rows are described in "Wideband IQ input": 9000 bins for the whole window,
about 140 kB a second.

While transmitting nothing is received, and the rows show the signal sent
to the radio in its place (as fldigi's "view transmit signal"), while the
setting `modem.viewXmtSignal` is on (the default): the transmit audio, drawn
`modem.TxMonitorDb` (-20) dB down. Stream 0 rows then have the radio's VFO
as `refRfHz`; stream 1 rows are empty but for that signal, which is put
where it is in the window, a further 20 dB down. With the setting off no
rows are sent while transmitting. These rows have bit 0 of `flags` set: a
client that follows the noise floor to choose its colours leaves them out
of that (they are empty but for the signal), and colours them from their
own strongest bin down (the strongest of the transmission so far, not of
each row). The first of these rows comes about 0.75 s after the audio
starts: until then the transform's window is mostly empty, and what it
would show is a smear, not the signal.

### Type 2: scope (`headerLen` 32)

| Offset | Type | Field |
|---|---|---|
| 24 | u8 | `kind`: 1 phase, 2 trace, 3 video, 4 xy |
| 25 | u8 | `flags`: bit 0 = highlight (phase), autoscale (trace, video) |
| 26 | u16 | `count`: number of values |
| 28 | u32 | reserved, 0 |

Payload: `count` f32 values; for `xy`, `count` pairs of f32 (real,
imaginary). For `phase`, `count` is 2: phase in radians, then quality 0 to 1.

### Type 3: image row (`headerLen` 36)

| Offset | Type | Field |
|---|---|---|
| 24 | u32 | `imageId`: as in `image.start` |
| 28 | u16 | `row`, from 0 |
| 30 | u16 | `width`: pixels in the row |
| 32 | u8 | `format`: 1 = `rgb8`, 3 bytes a pixel; 2 = `gray8`, 1 byte a pixel |
| 33 | 3 bytes | reserved, 0 |

Payload: `width` pixels. Rows arrive as the modem decodes them, and a row
may be sent again (THOR and MFSK can correct the slant of a picture
afterwards). A client ignores a row whose `format` it does not know.

## A session, start to finish

```
client                                   engine
  | GET / ... Sec-WebSocket-Protocol: simpledigi-v2, Authorization: Bearer ... ->
  | <------------------------------------ 101 ... Sec-WebSocket-Protocol: simpledigi-v2
  | <------------------------------------ {"event":"hello","version":2,"sessionId":"5f0c...","role":"control",...}
  | <------------------------------------ {"event":"state","seq":0,...}
  | {"cmd":"mode.list","id":"1"} ------->
  | <------------------------------------ {"reply":"mode.list","id":"1","ok":true,"modes":[...]}
  | {"cmd":"mode.set","mode":"BPSK31"} ->
  | <------------------------------------ {"reply":"mode.set","ok":true}
  | <------------------------------------ {"event":"mode","seq":1,"decoder":0,"mode":"BPSK31",...}
  | {"cmd":"rx.set","carrierHz":1500} -->
  | <------------------------------------ {"reply":"rx.set","ok":true}
  | <------------------------------------ {"event":"rx","seq":2,"decoder":0,"carrierHz":1500,...}
  | {"cmd":"audio.open","source":"tci","host":"127.0.0.1","port":50701} ->
  | <------------------------------------ {"event":"audio","state":"connecting",...}
  | <------------------------------------ {"event":"rig","connected":true,...}
  | <------------------------------------ {"event":"audio","state":"running",...}
  | <------------------------------------ {"event":"audio.timeline","discontinuity":1,"sample":0,...}
  | <------------------------------------ {"event":"rx.text","channel":"rx","offset":0,"text":"CQ CQ de ",...}
```

Sending text:

```
  | {"cmd":"tx.unlock"} ---------------->
  | <------------------------------------ {"event":"tx","locked":false,"holder":3,"state":"rx","ptt":"off",...}
  | {"cmd":"tx.send","text":"CQ CQ de KC2RGW k\n"} ->
  | <------------------------------------ {"reply":"tx.send","ok":true,"queued":18}
  | {"cmd":"tx.start","id":"t1"} ------->
  | <------------------------------------ {"event":"tx","state":"starting","txId":1,"ptt":"off",...}
  | <------------------------------------ {"event":"tx","state":"tx","txId":1,"ptt":"off",...}
  | <------------------------------------ {"reply":"tx.start","id":"t1","ok":true,"txId":1}
  | <------------------------------------ {"event":"tx","state":"tx","txId":1,"ptt":"key_sent",...}
  | <------------------------------------ {"event":"tx","state":"tx","txId":1,"ptt":"on",...}
  | <------------------------------------ {"event":"rx.text","channel":"echo","text":"CQ CQ de "}
  | <------------------------------------ {"event":"tx","state":"stopping","txId":1,"ptt":"on",...}
  | <------------------------------------ {"event":"tx","state":"rx","txId":1,"ptt":"on","reason":"done",...}
  | <------------------------------------ {"event":"tx","state":"rx","txId":1,"ptt":"unkey_sent","reason":"done",...}
  | <------------------------------------ {"event":"tx","state":"rx","txId":1,"ptt":"off","reason":"done",...}
  | {"cmd":"tx.lock"} ------------------>
  | <------------------------------------ {"event":"tx","locked":true,"holder":null,"state":"rx",...}
```

## What changed from version 1

For someone who wrote a client against version 1. Every item is a break
unless it says "new".

**Connecting**

- The WebSocket request must offer the subprotocol `simpledigi-v2`.
- Commands that change anything need the token (`Authorization: Bearer`,
  or `auth`). Without it the connection is a `monitor`.
- A request with an `Origin` header is refused unless the origin is on the
  list.
- `hello` has `sessionId`, `seq`, `role`; `version` is 2.

**Commands**

- A field the command does not have, or of the wrong type, is
  `bad_request`. Before, both were ignored or read as `false`.
- `id` must be a string or a whole number from 0 to 2^53.
- JSON with strings that are not valid Unicode is `bad_json`.
- `rx.history`: counts characters, not bytes; has `fromOffset`, `kind`,
  `max`; the reply has `next` and `missed`.
- `rx.clear` is announced (`rx.cleared`).
- `stream.set` `decoders` and `rx.history` `annotations: true` answer
  `not_implemented` instead of being ignored (so did `audio.open`
  `kind: "iq"` until it was built).
- `tx.start` and `tx.tune` reply with `txId`.
- New, reserved: `tx.schedule`, `tx.cancel`.
- New (added within version 2, S4g): `tx.picture`, the capability of the
  same name, the error word `no_picture` and the `tx` event's `picture`.

**Events**

- Every broadcast event has `seq`.
- New: `resync`, `rx.cleared`, `rx.slot`, `audio.timeline`.
- `mode` and `rx` carry `decoder`; state events carry `rev`.
- `tx`: `state` has `starting` and `stopping`; new fields `txId`, `ptt`,
  `decoder`; more `reason`s.
- `rx.text`, `rx.frequency`, `rx.channelText`, `rx.rsid`, `rx.sigid` carry
  `rfHz` when the dial frequency is known.
- `timeMs` is the start of the block the event was decoded from. Before,
  it was the time the batch of events was handed over, up to several
  seconds later when a file was played fast.
- `rx.message` is defined and in use (FSQ, IFKP, WEFAX). `freqHz` is now
  `audioHz`; new `messageId`, `protocol`, `kind`, `mode`, `slot`,
  `replaces`.
- `image.start` has `kind` and may have `height` 0 and `format` `gray8`.
  Hell and WEFAX pictures arrive (they did not).

**The snapshot**

- `mode` and `rx` moved from the top into `decoders[0]`, which also has
  `frequency`, `metric`, `status`, `text`, `messages`, `image`.
- New at the top: `sessionId`, `seq`, `rev`, `timeline`.

**Binary frames**

- The common header is 24 bytes, not 16: `decoder`, `stream`,
  `discontinuity` added. Type headers moved accordingly: spectrum 52
  bytes (with `rfDirection` and `refRfHz`), scope 32, image row 36.
- Scope frames carry audio time, not the time they were sent.
- Image rows have `format` 2 (`gray8`).

**Behaviour**

- A client that reads too slowly is closed with status 4001 instead of
  being dropped without a word at 8 MB, and loses spectrum first.
- Events are no longer left out silently when the engine falls behind:
  `resync`.
- The unkey promise is "about 120 ms until the command or a connection
  reset has left the engine", not "20 ms".

**Added later in version 2** (new fields and words only; nothing a
version 2 client relied on changed)

- Wideband IQ input: `audio.open` `kind` `iq`, capability `audio.iq`;
  `audio` gains `kind`, `centerRfHz`, `spanHz`, `iqSwap`; `audio.set`
  `iqSwap` (and `gainDb` is no longer required); `rig.set` `centerRfHz`;
  `rx.set` `rfHz` and `rx` `rfHz`; `stream.set` `wideband` and binary
  `stream` 1; `tx.start` and `tx.tune` `rfHz`; `tx` `rfHz` and `vfoHz`;
  `reason`s `vfo` and `tx_filter`; the setting `engine.txAudioHz`.
  The window is a part of the radio's stream (`rig.set` `centerRfHz`
  sends the radio nothing), `audio` `centerMinHz` and `centerMaxHz`;
  stream 1 `refDb` -40; the receive filter request and the transmit
  filter following it, `rig` `txFilterLoHz`, `txFilterHiHz` and
  `filterWarning`, the `tx_filter` check for audio sources too, and the
  setting `engine.tciFilterHz`.
- Settings for operators (S4h, 2026-12-03): `settings.list` entries gain
  `label`, `min`, `max`, `common` and `unit`, and `doc` is rewritten as
  help; more settings have `choices`; `settings.set` answers
  `out_of_range` for a value outside `min`/`max` or not one of the
  `choices` (it was accepted).
- Many decoders: `decoder.create`, `decoder.destroy` and `decoder.list`
  work (they answered `not_implemented`), capability `decoders`; events
  `decoder.created` and `decoder.destroyed`; `mode.list` entries gain
  `multiDecoder`; a `decoder` other than 0 is accepted on every command
  when that decoder exists; the snapshot's `decoders` may hold more than
  one entry. A client that showed every `rx.text` without looking at
  `decoder` must now look.
- flmsg, flamp and flarq (S5d, 2026-12-04): capability `nbems`, the
  `nbems` event and snapshot field, the settings `engine.nbems`,
  `engine.nbemsArqPort` and `engine.nbemsXmlrpcPort`. See "flmsg, flamp
  and flarq (NBEMS)".
- Spotted calls and PSK Reporter (S5e, 2026-12-04): capabilities `spots`
  and `pskreporter`, `rx.message` protocol `spot`, the command
  `spot.report`, the `pskreporter` event and snapshot field, the settings
  `engine.pskReporter`, `engine.pskReporterServer`, `engine.locator`,
  `engine.antenna` and `engine.rig`. See "Spotted callsigns".
- The signal browser's calls to PSK Reporter (2026-12-07): the setting
  `engine.pskReporterBrowser` and `browser` in the `pskreporter` event and
  snapshot field. See "Spotted callsigns".
- Receive and transmit extras (S5h, 2026-12-04): capabilities
  `audio.record`, `audio.monitor` and `tx.wav`; the commands
  `audio.record` and `tx.wav`; the events `audio.record` and
  `audio.monitor` and the snapshot's `record` and `monitor`; the settings
  `engine.monitor`, `engine.monitorOutput` and `engine.monitorLevelDb`.
- Holding the transmit frequency (2026-12-15, new): `rx.set` `txLock`;
  the `rx` event of decoder 0 gains `txLock`, `txCarrierHz` and `txRfHz`.
  No capability: a client knows the engine has it when the `rx` event
  carries `txLock`.
- Timing a picture (2026-12-15, new): `tx.picture` answers `seconds`,
  and takes `estimate` to time a picture without keeping it.
