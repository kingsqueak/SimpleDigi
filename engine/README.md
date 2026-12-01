# simpledigi-engine

The engine process: it owns the audio, the rig state, the modem and the
settings, and has no user interface. Clients connect over one WebSocket.

- `docs/INTERFACE.md`: what a modem is handed and the events it emits.
- `docs/PROTOCOL.md`: what a client sends and receives.

Receive only for now. It cannot key, tune or retune a radio: the TCI client
sends nothing but the audio subscription (`tci.cxx`, `ALLOWED`), and every
transmit command in the protocol answers `not_implemented`.

## Run

```bash
build/engine/simpledigi-engine            # listens on ws://127.0.0.1:52701
python3 clients/sdcli.py --tci 192.168.16.1:50001 --mode BPSK31 --carrier 1500 -s
```

```
simpledigi-engine [--config FILE] [--port N] [--bind loopback|lan|ADDRESS] [--verbose]
```

`--port 0` takes any free port; the first line on stdout says which
(`simpledigi-engine 0.1.0 listening on ws://127.0.0.1:52701`), which is what
a program that starts the engine should read. `--port` and `--bind` apply to
that run only. Ctrl-C, SIGTERM or the `engine.quit` command stop it; it
saves its settings on the way out.

The settings file is JSON: `~/Library/Application Support/SimpleDigi/engine.json`
on macOS, `$XDG_CONFIG_HOME/simpledigi/engine.json` (else `~/.config/...`) on
Linux, `%APPDATA%\SimpleDigi\engine.json` on Windows. It holds the engine's
own values and only those modem settings that differ from fldigi's defaults.

`clients/sdcli.py --help` lists what the command-line client can do; `-i`
lets you type `mode RTTY`, `carrier 1500`, `afc off` and so on while it
prints decodes.

## Files

| File | Holds |
|---|---|
| `main.cxx` | arguments, signals, start-up |
| `server.cxx` | the WebSocket server, the command handler, events to JSON and binary frames |
| `host.cxx` | the modem thread: receive loop, hook sink (fldigi UI calls to events), WAV source, level meter |
| `tci.cxx` | TCI client thread: audio and rig state in |
| `settings.cxx` | the settings file; the `modem.` keys come from fldigi's `CONFIG_LIST` |
| `modes.cxx` | the mode table (to be replaced by the registry) |
| `events.h` | the typed events and the queue between threads |
| `ws.cxx`, `net.cxx` | WebSocket framing, sockets for three systems |
| `json.h` | a small JSON value |
| `tests/e2e.py` | end-to-end tests: `engine_protocol`, `engine_wav`, `engine_tci` in `ctest` |
| `tests/tci_fake.py` | fake TCI server, copied unmodified from TCIdigi `scripts/sigid/` |

## Threads

| Thread | Does | Talks to the others through |
|---|---|---|
| network (main) | `select()` on the listening socket and the clients; parses commands; serialises events | `Host::post()`, the event queue |
| modem | runs the modem and the spectrum on each audio block; applies commands | the event queue |
| TCI or WAV | reads audio | `Host::push_audio()`, the event queue |

Modem code runs on the modem thread only and never waits for a client. The
event queue is what stands where fldigi's `REQ()` queue stood.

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
