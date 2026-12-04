# SimpleDigi UI

The desktop client of `simpledigi-engine`, in .NET 10 and Avalonia 12, laid
out as SimpleHPSDR is. It holds no modem state: everything it shows comes
from the engine over the protocol in `docs/PROTOCOL.md` (version 2), so it
can be closed and opened again while the engine goes on decoding, and two
windows on one engine always agree.

| Directory | What |
|---|---|
| `src/SimpleDigi.Protocol` | The protocol without any UI toolkit: the WebSocket connection (subprotocol, token, replies by id), binary frames, the text store kept by address, finding and starting the engine. |
| `src/SimpleDigi.Help` | The help without any UI toolkit: the topics of `docs/help` (built in), the Markdown they are written in, the contents, the search, and the check for dead links. |
| `src/SimpleDigi` | The Avalonia application. |
| `tests/SimpleDigi.Tests` | Frame parsing, the text and message stores, and tests against the real engine decoding a corpus recording (skipped when the engine is not built). |

## Build and run

```bash
cmake --build build                    # the engine, from the repository root
cd ui && dotnet test SimpleDigi.slnx   # build the UI and run its tests
dotnet run --project src/SimpleDigi
```

At start the UI connects to `ws://127.0.0.1:52701` with the token from the
engine's token file. If nothing answers there it starts
`simpledigi-engine` itself (found through `$SIMPLEDIGI_ENGINE`, beside the
program, in a macOS bundle's `Resources/engine`, or in `build/engine` of
this repository) and stops it again when the window closes. An engine that
was already running is left running. If the token is refused, the window
connects as a monitor: it shows everything and can change nothing.

`--config FILE` points engine and UI at another settings file (the token
and `ui.json` sit beside it), and `--port N` at another port. Use both for
tests, so a test never touches the real settings or a real radio:

```bash
dotnet run --project src/SimpleDigi -- --config /tmp/sd-test/engine.json --port 52799
```

## Using it

- **Waterfall**: click to tune; the wheel moves the carrier 10 Hz (Shift: 1
  Hz). The colours follow the noise floor; Contrast sets how many dB above
  it reach the top colour. The view buttons pick the span; Zoom shows 500 Hz
  around the carrier. Hovering shows the audio frequency and, with a radio,
  the frequency on the air.
- **Heard**: signals named by signal identification (setting
  `modem.sigid`) and RSID (`modem.rsid`) are tagged on the waterfall and
  listed; a click tunes there and switches to that mode. An RSID that asks
  for a mode change is offered in a banner, never obeyed by itself.
- **Signal browser**: fldigi's multi-signal decoder for PSK and RTTY; a
  click tunes to that channel.
- **Messages** and **Picture**: FSQ, IFKP and WEFAX messages; MFSK, THOR and
  IFKP pictures, Feld Hell (as a running strip) and WEFAX, with Save as PNG.
- **Transmit**: the engine starts locked. *Unlock TX* makes this window the
  holder; *Send* (or Ctrl/Cmd+Enter) queues the text box and transmits until
  it is sent; *RX* returns to receive after the queue; *Tune* sends a
  carrier; **Escape or ABORT unkeys at once**, from any window, locked or
  not. Macros are buttons that send their text; right-click one to edit it.
  Closing the window locks the engine. The ON AIR lamp stays lit until the
  radio has confirmed it is unkeyed, and a red banner appears if the
  connection to the radio was lost while keyed.

- **Settings**: a page for this program, one for the engine and one for each
  modem that has settings, with a search over all of them. The pages are
  built from the engine's `settings.list` (its `group`, `pages` and
  `choices`), so a new modem's settings appear with no code here. A change
  is sent at once and the engine writes its settings file a moment later; a
  setting that is not at its default is marked and has a *Default* button.
  A monitor can read the settings, not change them.

## Packages

`.github/workflows/packages.yml` (run by hand) builds the DMGs, the deb, RPM
and Arch packages and the Windows installer, each with the engine inside,
and starts each on a clean machine of its kind. The scripts are in
`scripts/`, after SimpleHPSDR's:

```bash
scripts/make-dmg.sh osx-arm64     # or osx-x64: artifacts/SimpleDigi-<version>-<arch>.dmg
scripts/make-linux.sh             # dist/*.deb, and .rpm and .pkg.tar.zst with fpm
scripts/smoke-test.sh artifacts/mac/SimpleDigi.app/Contents/MacOS/SimpleDigi
```

- `scripts/build-engine.sh` builds the engine for a package (CMake option
  `SIMPLEDIGI_PACKAGE`): libsndfile and libsamplerate are compiled from
  their release sources and linked in, so the engine loads nothing but the
  system's own libraries. The script fails if it would.
- `scripts/check-mac-bundle.sh` fails a bundle that loads a library from
  Homebrew or needs a newer macOS than it says (14.0).
- `SimpleDigi --smoke --config FILE --port N` is the check a package gets:
  the window opens, the engine that came with it is started and connected
  to with its token, modes and settings are read, and the program ends
  with exit code 0, or 1 if that had not happened in 40 seconds.
- The version is `<Version>` in `Directory.Build.props`. The icon is drawn
  by `scripts/make-icon.py`.
- Nothing is signed with a certificate: macOS needs a right-click and Open
  the first time, and Windows warns.

The UI's own settings (engine address, TCI server, macros, recent modes,
waterfall view) are in `ui.json` beside the engine's `engine.json`.
