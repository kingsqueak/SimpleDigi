# simpledigi-engine

The engine process: it owns the audio, the rig state, the modem and the
settings, and has no user interface. Clients connect over one WebSocket.

- `docs/INTERFACE.md`: what a modem is handed and the events it emits.
- `docs/PROTOCOL.md`: what a client sends and receives.

It receives, and since session S2b it transmits over TCI. **It starts with
transmit locked, every time**: until a client sends `tx.unlock` the TCI
client refuses to send the command that keys the radio (`tci.cxx`,
`send_text`). See "Transmit" below before connecting it to a radio.

## Run

```bash
build/engine/simpledigi-engine            # listens on ws://127.0.0.1:52701
python3 clients/sdcli.py --tci 192.168.1.20:50001 --mode BPSK31 --carrier 1500 -s
# a second decoder beside the first (modernised modes only: PSK, RTTY, SCAMP, Throb, DominoEX, MT63, NAVTEX, Olivia and Contestia so far)
python3 clients/sdcli.py --mode BPSK31 --carrier 1000 --add-decoder BPSK63@1800 -s
```

```
simpledigi-engine [--config FILE] [--port N] [--bind loopback|lan|ADDRESS]
                  [--token-file FILE] [--allow-origin ORIGIN] [--verbose]
```

`--port 0` takes any free port; the first line on stdout says which
(`simpledigi-engine 0.2.0 listening on ws://127.0.0.1:52701`), which is what
a program that starts the engine should read. The second line names the
token file (`simpledigi-engine token file: PATH`).

**The token.** Every start makes a new random token and writes it to a
file only you can read, beside the settings file (`engine.token`). A
client must present it to send any command that changes something;
without it a connection can watch, and can stop a transmission, and
nothing else. `sdcli.py` finds the file by itself on the same machine
(`--token-file` or `--token` otherwise; `--monitor` connects without).
A web page is refused unless its origin is allowed (`--allow-origin`, or
the setting `engine.allowedOrigins`). `docs/PROTOCOL.md`, "Who may
connect". `--port` and `--bind` apply to
that run only. Ctrl-C, SIGTERM or the `engine.quit` command stop it; it
saves its settings on the way out.

The settings file is JSON: `~/Library/Application Support/SimpleDigi/engine.json`
on macOS, `$XDG_CONFIG_HOME/simpledigi/engine.json` (else `~/.config/...`) on
Linux, `%APPDATA%\SimpleDigi\engine.json` on Windows. It holds the engine's
own values and only those modem settings that differ from fldigi's defaults.

Receive level: `sdcli.py --gain -12` (command `audio.set`) attenuates the
audio before the modem, for a TCI server that sends at full scale. With
`-s` the client prints a line a second with the source's level and the
level the modem is given.

`clients/sdcli.py --help` lists what the command-line client can do; `-i`
lets you type `mode RTTY`, `carrier 1500`, `afc off` and so on while it
prints decodes.

## Sound card

For a radio without TCI: its USB sound card, or an interface such as a
SignaLink. `--devices` lists what the engine sees.

```bash
python3 clients/sdcli.py --devices
python3 clients/sdcli.py --soundcard --input "USB Audio CODEC" --output "USB Audio CODEC" -s     # receive
# PTT through hamlib's rigctld (start it first, for example for a TS-590SG:
#   rigctld -m 2037 -r /dev/cu.usbserial-XXXX -s 115200), which also gives the dial frequency:
python3 clients/sdcli.py --soundcard --ptt rigctld --rigctld 127.0.0.1:4532 -s
python3 clients/sdcli.py --soundcard --ptt rts --ptt-port /dev/cu.usbserial-XXXX -s   # PTT on RTS
```

The devices, the PTT method and the rigctld address are saved in the
settings (`engine.soundInput`, `engine.pttMethod`, ...) and used the next
time the sound card is opened. VOX (`--ptt vox`, the default) keys
nothing: the radio keys itself on the audio. A card whose clock is off
slants received fax and Hell pictures: `--rx-ppm` and `--tx-ppm` correct it,
as fldigi's RX and TX correction (and the import brings fldigi's values
over). Set the transmit level (`--tx-level`, or the card's own output
level) so the radio's ALC barely moves.

## Transmit

```bash
python3 clients/sdcli.py --rig-freq 14070000 --rig-mode DIGU --no-watch     # tune the radio (keys nothing)
python3 clients/sdcli.py --mode BPSK31 --unlock --tx "CQ CQ de KC2RGW k"    # KEYS THE RADIO
python3 clients/sdcli.py --unlock --tune 5                                  # KEYS THE RADIO: 5 s of carrier
```

Before the first of those that keys: antenna or dummy load connected, and
the radio's own transmit time-out set. `--tx` and `--tune` refuse to run
without `--unlock`. With `-i`: `unlock`, `send TEXT`, `tx`, `stop`, `abort`,
`tune on|off`, `level DB`, `lock`.

What stops a transmission, apart from its end (docs/PROTOCOL.md has the
table of reasons):

- `tx.abort` or `tx.lock`, from any client;
- the client that unlocked goes away, however it goes, or stays connected
  but sends nothing for 10 s, pings unanswered (the engine unkeys, empties
  the queue and locks);
- the time limit, `engine.txMaxSeconds` (default 300 s, never more than
  1800), `engine.txTuneMaxSeconds` for tune (30 s, never more than 120);
- the radio stops taking audio for 3 s, or the TCI connection ends;
- the engine stops (Ctrl-C, SIGTERM, `engine.quit`): it unkeys first;
- the engine crashes: a signal handler sends the unkey command.

If the engine is killed with SIGKILL, or the machine loses power, nothing
in it can run. Then the TCI server's handling of a lost client and the
radio's own time-out are what is left.

The limits (text queued, length of a transmission, audio waiting) are
listed with where each is enforced in docs/INTERFACE.md section 4.

`SIMPLEDIGI_TEST_FAULT=hang_tx` in the environment makes the modem thread
hang as soon as it transmits. It exists for the watchdog test, which shows
that the TCI thread unkeys without it.

## Recording what crosses TCI

`SIMPLEDIGI_DUMP=/some/folder/name` in the environment makes the TCI client
write three files next to that prefix, for finding out where a decode error
on the real radio path comes from:

- `name-rx.f32`: the receive audio exactly as it goes to the decoder (mono,
  raw float32, at the stream's rate, usually 48 kHz);
- `name-tx.f32`: the transmit audio exactly as it goes to the radio;
- `name-blocks.csv`: one line per block (microseconds since start, `rx`,
  `lineout`, `lineout-skipped` or `chrono`, rate, frames, the header's
  length and channels, and the format or, for `chrono`, the count of
  samples the modem was late with).

Turn one into a WAV with
`ffmpeg -f f32le -ar 48000 -ac 1 -i name-rx.f32 -ar 8000 -c:a pcm_s16le rx.wav`
and decode it with `modem_decode rx MODE CARRIER rx.wav`. Off unless set;
for diagnosis only (it writes ~190 kB a second each way).

## Files

| File | Holds |
|---|---|
| `main.cxx` | arguments, signals, start-up |
| `server.cxx` | the WebSocket server, the command handler, events to JSON and binary frames |
| `host.cxx` | the modem thread: receive loop, transmit loop, event sink of each decoder (a modem's, RSID's and SigID's reports to events), transmit text source and audio sink, WAV source, level meter |
| `tx.h` | transmit state shared by the three threads: the lock, the holder, abort, the text queue, the audio ring; every limit |
| `tci.cxx` | TCI client thread: audio and rig state in; frequency and mode out; PTT and transmit audio; the PTT watchdog; the crash unkey |
| `settings.cxx` | the settings file; the `modem.` keys are the rows of the host's store (`host/settings_table.inc`) |
| `events.h` | the typed events and the queue between threads |
| `ws.cxx`, `net.cxx` | WebSocket framing, sockets for three systems |
| `json.h` | a small JSON value |
| `auth.cxx` | the token, the token file, the origin list |
| `tests/e2e.py` | end-to-end tests: `engine_protocol`, `engine_protocol_v2`, `engine_wav`, `engine_tci`, `engine_image`, `engine_flow`, `engine_tx`, `engine_tx_watchdog`, `engine_tx_safety`, `engine_tx_modes_1` to `_4` in `ctest` |
| `tests/tci_fake.py` | fake TCI server, from TCIdigi `scripts/sigid/`, extended for the transmit tests (PTT log, unkey when the client goes, audio as fast as it is supplied). Listens on 127.0.0.1 only. |

## Threads

| Thread | Does | Talks to the others through |
|---|---|---|
| network (main) | `select()` on the listening socket and the clients; parses commands; checks the transmit lock and holder; serialises events | `Host::post()`, the event queue, `TxControl` |
| modem | runs the modem and the spectrum on each audio block; runs a transmission; applies commands | the event queue, `TxControl` |
| TCI or WAV | reads audio; TCI also keys the radio and feeds it transmit audio | `Host::push_audio()`, the event queue, `TxControl` |

Modem code runs on the modem thread only and never waits for a client. The
event queue is what stands where fldigi's `REQ()` queue stood. While
transmitting, the modem thread waits in the audio sink for the radio to
take audio; commands are still answered from there, and the flags that
stop a transmission are read by every thread for itself.

## Why these pieces

- **WebSocket: written here (`ws.cxx`, about 200 lines), no library.** The
  protocol needs text and binary frames, ping and close, nothing else: no
  TLS, no compression. TCIdigi's TCI client already carried its own framing
  code, and the engine needs the client side for TCI anyway, so one small
  file serves both ends. The libraries considered: libwebsockets (large,
  its own event loop and build options), uWebSockets (needs uSockets, C++20),
  IXWebSocket and websocketpp (more dependencies to package on three
  systems), Mongoose (GPL-2.0-only, which cannot be combined with this
  GPL-3.0-or-later code). Each would be one more package for the MSYS2,
  Homebrew and Debian builds. If TLS or browser clients are ever wanted,
  that is the time to take a library.
- **JSON: written here (`json.h`), no library.** nlohmann/json would do the
  same job and is the usual choice; it was not installed on the build
  machine and would be one more package in three CI jobs. `json.h` can be
  swapped for it later without touching the protocol.
- **Audio rate.** Everything is brought to 8 kHz first (libsamplerate,
  medium sinc), because the spectrum service and most modems work there,
  then to the modem's own rate where that differs, exactly as `modem_decode`
  does: decodes from a recording are byte-for-byte the same as the corpus
  baseline.
