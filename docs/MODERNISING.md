# Modernising a modem

How a modem copied from fldigi is taken off fldigi's globals, so that a host
can run several of it at once. Written in session S4a (2026-12-02) from doing
it to PSK; the sessions of S4b repeat these steps for one modem each.

"Modernised" means exactly this: **the modem's code reaches the world through
the context it was made with, and through nothing else.** No `progdefaults`,
no `progStatus`, no `active_modem`, no `wf`, no `trx_state`, no UI function,
no sound card. The DSP is not rewritten, and what the modem decodes does not
change: a modernised modem gives the same text for the same audio as before,
character for character.

## The pieces

| File | What |
|---|---|
| `modems/base/context.h` | The six things a host hands a modem (`docs/INTERFACE.md` section 1) as C++ interfaces: `SettingsSource`, `Spectrum`, `EventSink`, `TxText`, `TxAudio`, `AudioClock`, plus the receive controls (`RxControls`) and the struct that holds them all, `ModemContext`. |
| `modems/base/modem_api.h` | `simpledigi::Modem`: what a host calls (`init`, `rx_process`, `tx_process`, `set_freq`, ...). fldigi's `modem` class implemented it too while it lived, so a host called both kinds the same way. |
| `modems/base/modem_base.h` | `simpledigi::ModemBase`: the base class of a modernised modem. The carrier, the metric, reverse, and members named after fldigi's hooks (`put_rx_char`, `put_status`, `set_phase`, `get_tx_char`, `ModulateXmtr`, ...) that go to the context. |
| `host/txout.h` | `simpledigi::TxOutput`: the host's end of transmit audio. The level, the limiter, the soft start, CW ID, video ID and the pretone, which fldigi's modem class did, are the host's. |
| `host/listener.h` | What RSID and SigID, which listen beside a decoder, are handed: its modem, its event sink, its transmit audio (S4f; until then `compat/bridge.h`, the context built on the shim's globals, and `simpledigi::main_modem`). |
| `modems/base/registry.h` | A mode's row has `make`, the factory that takes a context. (Until S4c a row also had fldigi's factory, and `make_modern` was the new one.) |

Three layers, then: the host talks to `Modem`; a modernised modem derives
from `ModemBase`. Until S4c the others derived from fldigi's `modem`
(`modems/base/modem.{h,cxx}`), which went when the last modem was done.

## Before you start

1. Read `compat/HOOKS.md` for the modem: it lists every hook and global the
   modem uses. That list is the work.
2. Make a reference of what the modem does **now**, with the old binary, for
   every mode it has. The corpus (`tests/check.py`) covers a few modes of a
   family; a modernisation touches all of them. For PSK the reference was,
   for each of the 53 modes: a transmission (the WAV's checksum), a
   transmission with other settings, a loop decode with `-v`, a decode off
   frequency with AFC and squelch off, a decode with other settings, and
   five corpus clips with noise. 530 files. Do the same for your modem:
   `modem_decode tx` and `modem_decode rx -v` in a loop over
   `modem_decode modes`, with `-set NAME=VALUE` for the settings the modem
   reads. Run it twice and compare, so you know it repeats.
3. Keep that binary. "Unchanged" means `diff -r` of the reference against
   the new binary's output is empty, apart from differences you can name
   (for PSK: one fewer `put_freq` call, because the base class no longer
   reports the starting frequency before the host has set one).

## The steps

Do them in this order; the modem does not compile in between, and that is
expected. Change only the lines that reach outside the modem.

### 1. The class and the constructor

```cpp
#include "modem_base.h"                       // not modem.h
class psk : public simpledigi::ModemBase {    // was: public modem
public:
	psk(trx_mode mode, const simpledigi::ModemContext &context);
```

Remove from the modem's sources every include of `modem.h`, `main.h`,
`fl_digi.h`, `trx.h`, `waterfall.h`, `configuration.h`, `status.h`,
`Viewer.h`, `macros.h`, `confdialog.h`, `test_signal.h`, `debug.h`,
`qrunner.h`, `digiscope.h`, `threads.h`. `globals.h` (the mode numbers) and
the DSP headers stay. From here on the compiler finds the globals for you:
every use is an error.

### 2. Settings

Make `<modem>_settings.h` with a plain struct, one member per setting the
modem reads, and a table that declares the ones a host can set:

```cpp
struct PskSettings {
	double ACQsn = 9.0;          // the default is the member's initialiser
	int    SearchRange = 50;
	...
};
static const simpledigi::SettingDecl psk_setting_decls[] = {
	SD_SETTING(PskSettings, ACQsn, "PSK signal acquisition S/N (dB)"),
	...
};
```

- The **name** is a row of the settings store's table,
  `host/settings_table.inc` (fldigi's names, so the keys of fldigi's
  settings): it is the key in the settings file and in the protocol
  (`modem.ACQsn`). The **type and default** are the row's; `modem_decode
  --check-registry` compares each declared setting with the store and fails
  on a difference. A new setting is a new row there.
- The modem holds one (`PskSettings cfg;`), overrides `own_settings()` to
  name the table and the struct, and calls `settings_changed()` first thing
  in its constructor. The base class fills the struct then, and again each
  time the host says a setting changed. DSP code reads `cfg.ACQsn`, never
  the settings source.
- `progdefaults.X` becomes `cfg.X`. The settings every modem has are in
  `BaseSettings` already and are read as `base.X`: `LowFreqCutoff`,
  `HighFreqCutoff`, `TxOffset`, `StatusTimeout`, `StatusDim`.
- The receive controls are not settings: `progStatus.afconoff`,
  `progStatus.sqlonoff` and `progStatus.sldrSquelchValue` become
  `rx().afc`, `rx().squelch` and `rx().squelch_level`. They belong to the
  decoder, so two decoders can differ.
- fldigi's program state that has no meaning here (`mailserver`, a dialog
  being visible, the test signal window) becomes a member of the settings
  struct that is **not** in the table, fixed at the value it has in
  SimpleDigi, with a comment saying where it came from. The code that tests
  it stays, so the diff stays small.
- `tools/settings_groups.py` finds `SD_SETTING(` in a modem's directory, so
  the modem's settings stay on its page in a client.

### 3. The spectrum

`wf->` becomes `ctx.spectrum->`: `Pwr(i)` is `power(hz)`,
`powerDensity(f, bw)` is `power_density(f, bw)`, `powerDensityMaximum` is
`peak(centre, n, bands)`, `USB()` is `usb()`, `rfcarrier()` is `dial_hz()`.
`ctx.spectrum` may be null (a host with none): test it. A modem must not
assume the span or the resolution; ask `span_hz()`.

`wf->Carrier()` and `wf->Reverse()` go: the host sets the carrier with
`set_freq()` after `init()`, and the operator's reverse is `rx().reverse`,
which `ModemBase::init()` applies.

### 4. Events

`put_rx_char`, `put_echo_char`, `put_sec_char`, `put_status`, `put_Status1`,
`put_Status2`, `put_MODEstatus`, `set_phase`, `set_scope`, `set_video`,
`set_zdata`, `display_metric`, `set_metric`, `put_freq` (inside `set_freq`)
are members of `ModemBase` under those names: the calls stay as they are and
now go to `ctx.events`. Take away `REQ(...)` around them: the modem's thread
calls the sink directly. `LOG_INFO` and the rest become
`log(level, __func__, msg)`.

Anything else the modem reports (a scanner channel, a picture, a protocol
message) is a call on `ctx.events` directly: `channel_char`, `image_start`,
`message`, ... (`EventSink` in `context.h`). If the event you need is not
there, add it to `EventSink` with an empty default body. Under the shim a
modernised modem's events reach the old hooks through the bridge
(`compat/bridge.cxx`, `ShimEvents`): an event it does not forward is lost
to `modem_decode` and the engine, so forward each new kind there too. A
received picture goes into a `simpledigi::RxPicture` (`rx_picture.h`),
which sends the three picture events.

### 5. Transmit

`get_tx_char()` is a member (it asks `ctx.tx_text`). `ModulateXmtr(buf, n)`
is a member and writes **plain samples** to `ctx.tx_audio`: no level, no
limiter. The soft start is a request, `tx_soft_start()` and
`tx_soft_stop()`, where fldigi set `sig_start` and `sig_stop` true; where
it set them false, `tx_soft_start_cancel()` and `tx_soft_stop_cancel()`.
A picture to send is `send_picture(rgb, w, h, grey)` (a picture in memory;
reading a file is the host's). Remove the
calls to `videoText()`, `cwid()` and `pretone()`: the host sends those
(`host/txout.h`), before `tx_init()` and after the modem's ending.

`trx_state` goes. A modem that asked "am I transmitting?" knows it from
which of `tx_init()`/`tx_process()` and `rx_init()`/`rx_process()` it was
called through; give it a member if it needs to remember.

### 6. Statics

This is the step the compiler does not help with. Every `static` variable
inside a function, and every file-scope variable that is written, is shared
by all the modems in the process. Find them all (`grep -n 'static' *.cxx`,
then read) and make each a member, initialised where the static was. Tables
that are only read may stay. PSK had 27.

While there, look for members that are read before anything sets them.
fldigi allocated one modem of a kind for the life of the program, on a heap
that was still zeros; a host that makes and deletes modems hands a new one
the memory of an old one. Run the reference with
`MallocPreScribble=1 MallocScribble=1` (macOS): if the output changes, a
member is uninitialised. Initialise it to zero in the constructor, which is
what every decode so far began with.

### 7. The registry row

```cpp
static simpledigi::Modem *make(trx_mode m, const simpledigi::ModemContext &c) { return new psk(m, c); }
	{ MODE_PSK31, "BPSK31", ..., 31, 0, 0, make },   // old factory 0, trailing silence, the new factory
```

### 8. What else names the modem

`grep` the rest of the tree for the modem's class and headers. RSID and
SigID ask the modem in their `ListenerContext` (`host/listener.h`, decoder
0's in the engine); `active_modem` went with fldigi's modem class (S4c),
`simpledigi::main_modem` with the bridge (S4f).

## How to know it is done

All of these, and none is optional:

1. **The reference**: `diff -r` against the old binary's output is empty
   (or every difference is named and explained in the commit).
2. **`ctest`**: all of it, the full corpus included (`corpus_full`). A
   change that lowers a decode score is not finished.
3. **`modern_alone`** (`tests/modern_alone.cxx`): add the modem's sources to
   it in `tests/CMakeLists.txt`. It links the modernised modems with
   `ModemBase` and the DSP library **only**. A global used anywhere in the
   modem is a link error there. Add a few lines that run two of your modem
   on one stream of audio.
4. **`modern_guard`** (`tests/modern_guard.py`): add the modem's directory to
   `MODERNISED_DIRS`. It reads the sources for a forbidden include or name
   and says where it is.
5. **`modem_decode --check-registry`**: the declared settings match the
   store.
6. **In the engine**: add the mode to `engine/tests/e2e.py` `test_decoders`,
   or run by hand: `sdcli.py --add-decoder MODE@HZ` beside decoder 0, on a
   recording with two signals.
7. Tick the modem in `docs/ENGINE-PLAN.md` section 4. (Until S4f this step
   also removed from `compat/shim.cxx` the hooks no modem used any more.)

## What a host does with one

For the engine this is done (`engine/host.cxx`); a new host does the same.

- Build a `ModemContext` per decoder: the settings source and the spectrum
  may be shared, the receive controls, the event sink and the audio clock
  are the decoder's own. Only a decoder that transmits needs `tx_text` and
  `tx_audio`.
- Make the modem with the row's `make(mode, ctx)`. Then: `settings_changed()`, `init()`, `set_freq(carrier)`, `rx_init()`,
  and `rx_process()` per block, at the modem's own sample rate.
- When a setting changes: `settings_changed()`, `restart()`,
  `set_freq(carrier)` on every modem that is running.
- To transmit: set the `TxOutput`'s level and soft start, `begin(rate)`, the
  identifications that the settings ask for, then `tx_init()` and
  `tx_process()` until it returns a negative number.
- Several decoders are several modems, each with its own context, fed the
  same blocks one after the other from one thread. The engine's limits
  today: only decoder 0 transmits, and all decoders hear decoder 0's audio (`docs/PROTOCOL.md`,
  "Decoders").

## Where the modems stand

| Modem | Modes | Modernised |
|---|---|---|
| psk | 53 | yes (S4a, 2026-12-02) |
| rtty | 1 | yes (S4b, 2026-12-02) |
| scamp | 6 | yes (S4b, 2026-12-02) |
| throb | 6 | yes (S4b, 2026-12-02) |
| dominoex | 9 | yes (S4b, 2026-12-02) |
| mt63 | 6 | yes (S4b, 2026-12-02) |
| navtex | 2 | yes (S4b, 2026-12-02) |
| olivia | 19 | yes (S4b, 2026-12-03) |
| contestia | 20 | yes (S4b, 2026-12-03) |
| mfsk | 11 | yes (S4b, 2026-12-03) |
| thor | 15 | yes (S4b, 2026-12-03) |
| cw | 1 | yes (S4b, 2026-12-03) |
| feld (Hell) | 7 | yes (S4b, 2026-12-03) |
| fsq | 1 | yes (S4b, 2026-12-03) |
| ifkp | 1 | yes (S4b, 2026-12-03) |
| wefax | 2 | yes (S4b, 2026-12-03) |

`mode.list` says it per mode (`multiDecoder`). RSID (`modems/rsid`) is not a
mode: it listens beside decoder 0 and is the host's.

## Things PSK taught

- The reference must cover every mode, not the corpus's four. Two of the
  uninitialised members only showed in multi-carrier modes.
- Convert the helpers (PSK: `viewpsk`, `pskeval`) in the same change. They
  take what they need in their constructors: references to the modem's
  settings structs, the event sink, and a `const simpledigi::Modem *` when
  they ask the modem something.
- Settings are now read when they change, not at each use. A helper that
  must act on a change (the scanner re-making its channels) compares with
  what it last saw, as before.
- fldigi's CW ID was sent one transmit offset (`TxOffset`) below the
  transmission, by a slip in `cwid_send_symbol`. The host's is sent on the
  tone of the transmission. With `TxOffset` 0, the default, they are the
  same, sample for sample; so are the video ID and the pretone
  (`tests/id_check.py` holds the host's against a CW decode).

## Things RTTY taught

- One mode is not one case. RTTY has one mode and a hundred ways to set it
  up, so its reference (S4b, 273 files) runs every baud rate, every shift,
  5, 7 and 8 bits with each parity, each stop length, and the settings the
  modem reads (ITA2, unshift on space, CR CR LF, line length, soft start,
  LTRS, mark-only and space-only, AFC speed), each one transmitted, then
  decoded on frequency, 20 Hz off, and with squelch and AFC off; plus the
  corpus clips and a recording with two signals for the scanner.
- A scanner that fldigi built as a modem of its own (`view_rtty`, from
  `modem`) reported its bandwidth to the display through the global hook.
  Made a plain class, it reports nothing; the main modem's bandwidth is
  the one a host sees. That is two `put_Bandwidth` calls fewer in every
  reference file, and the only change besides the ones PSK named.
- A modem that writes a setting (RTTY wrote `RTTY_BW` for its scanner and
  for fldigi's settings tab) keeps the value and hands it to whoever reads
  it. Settings are read only.
- Hardware a host does not have goes, rather than becoming a fixed
  setting: the code needs functions no modern modem may call (FLRIG, a
  serial port). What a modem fed into a program-wide service (SYNOP: one
  decoder for the whole program, set up by callback) goes too, when its
  only outputs are stand-ins; say so where the settings are, since those
  settings then stop showing in a client.
- `rx()` is a name a modem may already have (RTTY's bit-level receive is
  `rx(bool)`): the base class's receive controls are then
  `ModemBase::rx()`.
- A test spectrum that is empty is not neutral. RTTY puts the noise at 100
  times the signal when it measures none, so the metric comes out small and
  a squelch holds; with no spectrum service at all, the modem leaves the
  squelch open (metric 100).
- `tools/settings_groups.py` counts `progdefaults.NAME` in comments too: a
  comment about a setting that is no longer read must not spell it that way.

## Things SCAMP taught

- Find out what runs before converting it. SCAMP carried `view_scamp`, a
  copy of RTTY's signal browser, whose pointer fldigi set to null and never
  to anything else. It held 13 of the 18 settings SCAMP read and its only
  link to RTTY (`rtty::numshifts`). It was deleted, not converted; so were
  two sleep functions nothing called. `grep` for where a helper is made
  (`new view_...`), not only where it is used.
- Settings that only transmit need a test that transmits. SCAMP's two
  (`ScampResync`, `ScampRepeat`) change the frames sent, not the decode, so
  its reference sends each mode with each, and `modern_alone` checks that
  the transmitter given them sends a longer signal than one without.
- Keep what does not work as it is. SCAMPOOK and SCFSKFST decoded nothing,
  not even their own transmission (the corpus baseline had 0 for both;
  both were removed on 2026-12-04). The reference holds that too; a fix is a change of its own, made after,
  with its own reference. The reference must say what decodes, not only
  that the output repeats: look at it before trusting the diff.
- A fault fixed in passing that the reference cannot see is named in the
  commit. `searchDown()` found a signal and stayed where it was (fldigi
  never set the frequency to what it found); `modem_decode` does not
  search, so no reference file shows the fix.

## Things Throb taught

- A small modem is quick, and the reference is still the whole of it.
  Throb read three settings and used no static besides its tone tables,
  so the change itself was small. Its reference (S4b, 164 files) is
  all six modes, each sent with `rx_lowercase`, with the sweet spot
  settings and with `TxOffset`; decoded on frequency, 3 and 10 Hz off, 4 Hz
  off with AFC and squelch off, with a lead and tail; the corpus clips of
  five channels on and 5 Hz off; and a THROB2 + THRBX2 recording.
- Settings that only chose where a modem starts (`StartAtSweetSpot`,
  `PSKsweetspot`, the carrier saved in `progStatus`, the waterfall's) are
  not read: the host sets the carrier after `init()`. They stay in the
  store for the modems that still read them.
- Members that only fed fldigi's drawing (`syncpos`, where the scope drew
  its sync marker) go with a comment; so do declared functions with no
  body (`update_syncscope`).
- What fldigi did oddly is kept: Throb sends `-` as shift and the pair of
  `I`, which its receiver reads as `=`, and a Throb (not ThrobX) signal 10 Hz
  off is not pulled in by AFC. The reference holds both.
- The idle symbol is a NUL character from `put_rx_char`. The engine's
  sink and `modem_decode` drop it; a test's own sink sees it, so compare
  with `find`, not `==`.

## Things DominoEX taught

- Look at what the decode tool can see before trusting the reference.
  `modem_decode` counts secondary-channel characters but does not print them,
  and its transmit text ends with ETX straight after the text, so DominoEX's
  secondary text was never sent at all. The reference (S4b, 482 files) was
  made with a test-only patch to `compat/shim.cxx`, applied to the old and
  the new binary alike and never committed: `SD_SECTRACE=1` prints each
  secondary character, `SD_IDLE_FIRST=N` answers "nothing waiting" N times
  before the text. Build the patched binaries in a scratch worktree, so the
  patch cannot reach the branch. `modern_alone` checks the secondary text
  too now.
- A setting the host and the modem both read is declared by the modem as
  well. DominoEX ends its soft stop by sending a tone for as long as
  `SoftStart` says, so it declares `SoftStart`; the host still shapes the
  ramp with the same setting. The page does not change: a setting read in
  more than one place stays on "All modes".
- A status line fldigi sent with a fixed time and "clear"
  (`put_Status1(msg, 15, STATUS_CLEAR)`) goes to `ctx.events->status`
  directly. `put_Status1(msg, true)` would take `StatusTimeout` and
  `StatusDim` instead, which is not what the modem did.
- A table a function built the first time it was needed (`mupsksec2pri`, a
  file static filled in `init()`) is a member: two modems made on two
  threads would otherwise fill one map at once.
- Five DominoEX modes run at 11025 Hz. The engine resamples per decoder, so
  a second decoder at another rate than decoder 0 works; `engine_decoders`
  runs DOMX16 (8 kHz) on decoder 0 and DOMX22 (11025 Hz) on decoder 1. The
  test's `reference()` reads `modem_decode`'s bytes as the engine does
  (UTF-8, else Latin-1); a noise character above 127 did not compare before.

## Things MT63 taught

- `nm` finds what `grep static` misses. A writable global that is not
  `static` (MT63's `startflag`) and function statics the compiler merges
  (`__MergedGlobals`) show in `nm -C` of the modem's object files as `B`,
  `D`, `b` or `d` symbols. Run it on each `.o` of the modem before and after:
  what is left should be tables that are only read (MT63: the symbol shape,
  the interleave patterns, the AX.25 CRC table).
- A mutex a modem held against fldigi's UI thread goes. A host calls a
  modem from one thread (`docs/INTERFACE.md`), and a file-scope mutex would
  have made every MT63 decoder wait for the others.
- Not every frequency setting is a starting place. `mt63_at500` and
  `mt63_centered` hold the modem at a fixed place in every `set_freq()`, so
  they are read; `init()` keeps its own frequency report for them, and
  their reference files keep fldigi's count of `put_freq`.
- A modem fldigi made once leaked without harm; a host makes and deletes
  them. MT63 never deleted one of its buffers (`emptyBuff`): the destructor
  does now. No reference file shows it.
- A setting that changes how characters are carried needs a text that uses
  it. `mt63_8bit` sends characters above 127 as an escape (127) and the low
  seven bits; the reference sends Latin-1 letters both ways and decodes
  each transmission with the other setting.
- A long interleaver needs silence after the audio: the engine feeds every
  decoder the longest `flush_s` of the modes running, so a second MT63
  decoder needs nothing of its own.

## Things NAVTEX taught

- Check what a search is centred on in the hosts, not in fldigi. NAVTEX's
  AFC looks for the strongest signal around the waterfall's carrier. In
  fldigi that carrier followed AFC; in `modem_decode` and the engine it
  is where the operator tuned, and AFC moves only the modem. Centred on
  the modem's own carrier, 49 of 69 reference files changed (S/N lines,
  final frequencies, one lost `ZCZC`). Centred on the carrier the host set
  with `set_freq()`, none did. AFC's own moves go through a separate
  member (`afc_set_freq`), so they do not move the centre.
- A modem that makes a whole transmission in one `tx_process()` call
  cannot see an abort through the host's loop. NAVTEX asked fldigi's
  `trx_state`; it asks `TxAudio::aborted()` now, which the engine's
  `TxOutput` answers from the abort. `modern_alone` checks that it stops.
- Reading text until NODATA takes in the ETX too. NAVTEX put it (-3) in the
  message, echoed it, and indexed its character tables with it, reading
  memory before them: nothing in a fresh process, a byte of the S/N value
  after receiving. Stop at ETX, and check the range of a character used
  as an index.
- `LOG_DEBUG` never reached the shim at fldigi's log level, and NAVTEX's
  AFC has one every few blocks. Made `log()` calls they would change the
  hook counts and fill the engine's log; they are comments. The other
  levels keep their text and their function name, so the reference
  compares log lines too (one is logged by the caller now and names
  `detect_end` itself).
- A helper class that does the work (NAVTEX's `navtex_implementation`)
  reaches the context through its modem: a `friend` declaration, and
  members of the same names as fldigi's functions that forward to the
  modem, so the call sites stay as they were.
- Settings a modem reads at construction and at each use (`ITA2`, for the
  receive and the send tables) read the struct member at each use; both
  send tables are built, and the setting chooses.

## Things Olivia taught

Olivia and Contestia share Pawel Jalocha's MFSK core and were done together
(S4b, one change). Their reference (1730 files: all 39 modes, each sent with
each setting it reads, with `TxOffset`, at 900 Hz and with Latin-1 letters;
decoded on frequency, 3 and 20 Hz off, without squelch, at squelch 30 and
80, with lead and tail, with a narrow tune margin on and 30 Hz off, with
long and short integration, with "reset FEC", 7- and 8-bit crossed; the
variable modes, OLIVIA and CONTESTIA, sent and received with five
tone/bandwidth settings and received with the defaults; the corpus clips of
five channels on and 5 Hz off; an Olivia + Contestia recording) is
`olivia_ref.sh` in the project's notes.

- **What the old host did before `set_freq()` counts too.** fldigi's
  modem class started at the waterfall's carrier (in `modem_decode`, the one
  on the command line); `ModemBase` starts at 1000 Hz until the host sets
  one. Jalocha's `Preset()` narrows the tune margin so the search window
  stays above 0 Hz, and writes the narrowed value back into `SyncMargin`;
  the next preset, for the carrier the host set, narrowed from there and
  never widened it again. So the margin was whatever fitted wherever the
  modem first stood. With the old start at the final carrier this did not
  show; with the new start at 1000 Hz 31 of the Olivia reference files changed (wide modes
  high in the band: noise characters after the text). Each preset for a new
  carrier now begins from the setting's margin (`Rx->SyncMargin = smargin`),
  and the reference is the same again. In the engine this was a real fault:
  a decoder moved from a low carrier to a high one kept the low one's
  margin. `modern_alone` checks it: a receiver that stood at 600 Hz first,
  given a signal 180 Hz off, prints what one that did not prints (without
  the fix it printed nothing).
- **A modem that wrote settings for fldigi's settings tab** (the fixed modes
  wrote their tones and bandwidth into `oliviatones`/`oliviabw`, and a hook
  then set `oliviasinteg` when "reset FEC" was on) reads instead: the fixed
  modes keep their own tones and bandwidth, only the variable mode reads the
  two settings, and with "reset FEC" on the modem uses the mode's own depth
  (`olivia_fec_depth()`) in place of the setting. RSID still writes these
  settings and calls the hook when it switches to a mode it heard; the shim
  keeps that for it.
- **A test that a fault is fixed must be one the fault fails.** The first
  check for the margin (a receiver moved from 600 Hz, decoding a signal on
  frequency) passed with and without the fix: the margin only matters to a
  signal off frequency by more than the narrowed margin. Take the fix out
  and run the test before trusting it.
- **Jalocha's helpers are templates in headers** (`jalocha/*.h`): no object
  file of their own, so `nm` on `olivia.cxx.o` covers them. The one function
  static in them (`PrintParameters`'s buffer) is in a function only
  `LOG_DEBUG` called, which is a comment now; nothing instantiates it.
  `modern_guard` reads `modems/olivia/jalocha` too.

## Things MFSK and THOR taught

MFSK and THOR both send and receive pictures, and were done together (S4b,
one change). Their references are `mfsk_ref.sh` (475 files: the eleven
modes sent with each setting they read, with `TxOffset` and at 900 Hz,
decoded on and off frequency, with and without squelch, with lead and tail;
a colour and a grey picture in each mode, sent and received, the received
picture's checksum; the corpus clips; a two-signal recording) and
`thor_ref.sh` (1068 files: the same for the fifteen THOR modes, plus the
secondary text, CW interference and soft start cases, and pictures of two
sizes), in the project's notes. Both came back the same: every transmission,
decode and received picture; the hook counts lost `put_MODEstatus`,
`set_scope_mode` and the "send picture" menu item, and `put_freq` one call
(MFSK) or two (THOR, whose constructor calls `init()` as the host does).

- **A new kind of event needs the bridge.** MFSK sends its pictures to its
  event sink, and the bridge forwarded text and status, not pictures: without
  `image_start`, `image_row` and `image_end` in `ShimEvents`, `modem_decode
  -image` and the engine get no picture (step 4).
- **Tests that name a modem as "not modernised" change with it.** The
  engine test and the UI test used MFSK16 as their example of a mode that
  has no second decoder; both failed once it had one. They use FELDHELL now.
  `grep` the tests for the modem's modes before you start.
- **A hook can have other callers.** MFSK's `REQ_FLUSH` (`qrunner::flush`)
  is also WEFAX's: taking it out of the shim broke the link. THOR's
  `AvatarDir` was also IFKP's, and stayed until IFKP's turn. Take a hook out of the shim only when
  nothing else names it.
- **Pictures come in memory.** fldigi loaded a file in its send window and
  started the transmission. `Modem::send_picture()` takes the pixels after
  `tx_init()`; the modem keeps its own copy, and a file stays the host's
  business (`modem_decode tx -image` reads it). THOR sends only its own
  sizes (fldigi scaled the file in FLTK); its avatar is `send_avatar()`.
- **Turning a soft start off is a request too.** THOR set `sig_start` and
  `sig_stop` false before a picture and at the end; those are
  `soft_start_cancel()` and `soft_stop_cancel()` on `TxAudio` (`host/txout.h`
  clears the flags). The THOR reference has a picture after a one-second soft
  start, to show it.
- **Know the inherited faults before writing a test.** The received picture
  lands in place only in some modes (MFSK16, 32, 64, 128; THOR4, 5, 8, 44,
  100, 25x4, 50x2): `modern_alone` first used THOR16 and THOR22 and failed
  with the old code as well. MFSK drops the character it was about to send
  when a picture starts; an avatar sent with `softTHOR` off is not received;
  THOR8 holds its last characters for seconds, so a mixed recording needs a
  longer tail. Run the old binary on the case before suspecting the new one.
- **A test-only patch to the shim drifts.** The trace patch the DominoEX
  reference needed (`SD_IDLE_FIRST`, `SD_SECTRACE`) no longer applied to
  `compat/shim.cxx`; `trace_patch.py` in the project's notes applies it by
  pattern. Build the patched binary in a scratch worktree and never commit it.
  Copying a branch's sources into that worktree with `rsync -a` keeps their
  older times, so ninja keeps the old objects: touch the files.

## Things CW taught

CW has one mode and the most settings, and fldigi's CW did a lot that is not
DSP: keyers, key lines and their timing tests, a QSK signal on the second
audio channel, speed keys, a multi-channel viewer. Its reference is
`cw_ref.sh` in the project's notes (175 files: sent with each setting it reads
(speed, Farnsworth, Wordsworth, dash/dot ratio, weight, edge shape and rise
times, pre and post times, QSK on, prosigns, accented letters, punctuation),
with `TxOffset`, RSID and CW ID, at five carriers and six speeds; each decoded
with the same settings; the default transmission decoded off frequency, with
and without squelch, with lead and tail, and with each receive setting; the
corpus clip of five channels on, 5 Hz off and at a wrong carrier; a
two-signal recording). Every transmission and decode came back the same, also
with the heap scribbled; the hook counts lost the scope mode, the scope's
threshold line, the viewer's clears and the keying thread's start, and
gained the filter width (`put_Bandwidth`, which fldigi sent to a waterfall
marker that reported nothing); `put_freq` is the host's one call.

- **A setting the modem writes may not be a setting.** The decoder wrote its
  thresholds into `CWupper` and `CWlower` at every sample and read them back:
  members now, and the reference decodes the same with the two set to
  anything. A setting that only made a table be built again with nothing in
  it depending on it (`CW_use_paren`) goes too.
- **A helper's static table is a global.** `cMorse` kept one table for the
  program and each `init()` rewrote it from the settings (the prosign
  characters, which letters are on), so the last CW made would have set it
  for every decoder. Each `cMorse` has its own copy now, and reads the
  settings it was given (`modern_alone`: two decoders showing SK as different
  characters; with one shared table both print the second's, which the test
  was run against to see it fail). fldigi's base class makes one for its CW
  ID, which nothing calls: a `cMorse` without settings reads the defaults.
- **A feature gated on a window that does not exist never ran.** The viewer
  (`view_cw`) ran only while fldigi's viewer window or channel list was
  shown; `progStatus` here has neither, so no reference could show what it
  did. It is deleted, as SCAMP's was, rather than converted untested. A CW
  scanner is a feature of its own if one is wanted. (One was written on
  2026-12-06, as new code: `modems/cw/view_cw`, tested by `cw_scan`.)
- **A second audio channel is hardware.** With QSK on, fldigi wrote a
  switching tone on the right channel; the left was the same signal. A host
  sends one channel, so QSK, its level and its tone frequency go; QSKshape
  and QSKrisetime stay, since they shape the keying edges and the gaps around
  each character of the one channel.
- **The pretone moves to the host for CW too.** fldigi's CW sent its own in
  `tx_init()`; the host's (`host/txout.h`) is the same sample for sample, with
  and without `TxOffset`, so the engine's exception for CW is gone.
- **A modem that waits for text returns at once.** CW slept 50 ms in
  `tx_process()` when nothing was waiting; the engine's loop notices many
  quiet calls and sleeps itself.

## Things Hell taught

Hell (`feld`, seven modes) sends pictures of characters, not codes; its
receiver's output is a raster of columns, which left through a shim hook.
Its reference is `hell_ref.sh` in the project's notes (902 files: every mode
sent with each setting it reads (column width, the four pulse shapes, idle
dots before the text, all 15 fonts for FELDHELL and HELL80, the per-mode
width settings it used to write), with `TxOffset`, at 900 Hz, with the sweet
spot settings and Latin-1 letters; each decoded with `-ocr` and `-image`
(the raster's checksum); the default transmission decoded 3, 10 and 40 Hz
off, without squelch, at squelch 30 and 80, with each column height, AGC
speed, reverse video and filter width, with lead and tail; the corpus clips
on and 5 Hz off; a FELDHELL + HELL80 recording). Every transmission, read-back
text and raster came back the same, also with the heap scribbled; the hook
counts lost the mode status, the scope mode and one `put_freq`.

- **State a shim hook kept is a global too.** fldigi's display drew the
  raster; the shim's `put_rx_data` turned the columns into picture events
  and kept the open picture's width and row number in two function statics,
  one pair for every Hell modem in the process. They are members now
  (`feld::put_rx_data`). `modern_alone` runs three decoders with column
  heights of 20 and 14; with the pair made static again, they start a
  picture at nearly every column and read back nothing (tried).
- **A test tool that asks the modem something follows it.** `modem_decode
  -ocr` reads the columns back with the modem's own font
  (`feld::get_font_data`), and found the modem through `active_modem`, which
  is null once the modem is modernised: it takes `simpledigi::main_modem`
  (a `const simpledigi::Modem *`) now, and the font comes from the modem's
  settings. `modern_alone` links `tools/hell_ocr.cxx` too.
- **A picture of another kind goes through the bridge as that kind.** The
  bridge's `ShimEvents` forwarded the colour picture events only; Hell's
  `image_start_kind(IMAGE_HELL, ...)` and `image_row_grey` would have become
  an RGB picture of height 0, which nothing keeps. It remembers the kind of
  the open picture and hands Hell's to `compat/shim_c.cxx`.
- **Settings written and never read go.** Hell wrote the filter width of
  each mode into its own setting (`HELL_BW_FH`, ...) for fldigi's settings
  tab, and nothing read them; the filter it used was the one working width,
  `HELL_BW`, at the first block after a restart, for every mode. The writes
  are gone, so those settings leave the Hell page; the filter was kept as it
  was in S4b. S4i gave each mode its own width (`HELL_BW` 0, the default,
  takes fldigi's width for the mode), which reads X5, X9 and Hell 80
  cleanly.
- **Tables that are only read can say so.** The 15 fonts were writable
  globals (`nm`: `D`); they are `const` now, so `nm` on the modem's objects
  shows nothing writable but the registry's registrar.
- **Look at a picture mode's output, not only its checksum.** On the air
  the strips were drawn and read by eye (`hell_onair_rx.py` keeps each
  decoder's columns; the client `sdcli.py` keeps none, and a client gets
  image rows only after `stream.set` `images`). That is how the FSK
  decoders' dark raster beside a strong AM signal was seen; the old modem
  draws it too.
- **The "not modernised" example moves again.** The engine and UI tests use
  WEFAX576 now; when WEFAX is done, the check that a mode is refused as a
  second decoder has no mode left to use and goes (it went with WEFAX's
  turn: `mode.list` gives `multiDecoder` true for every mode).

## Things FSQ taught

FSQ (one mode) is a protocol as much as a modem: directed messages, a heard
list, requests to answer, save files, send pictures. Its reference is
`fsq_ref.sh` in the project's notes (208 files: sent with each setting it
reads, at every speed, colour and grey pictures, scaled; decoded off
frequency, with each squelch, hits and averaging setting, with lead and
tail; every protocol trigger, plain and relayed, with the '#' and '&'
variants, an aged heard list, sequences of triggers; the corpus clips; two
stations 1 kHz apart). Every transmission, decode, message and received
picture came back the same, also with the heap scribbled.

- **A modem may not send where the carrier says.** fldigi's
  `modem::get_txfreq` returned 1500 for FSQ, so FSQ transmits there
  whatever the carrier is; the modem says so with `get_txfreq_woffset`, and
  the host's CW ID and video ID follow it. Kept, as the protocol expects it.
- **The program links fldigi's own regex.** `compat/fldigi/compat/regex.c`
  defines `regcomp` and `regexec` with another `regex_t` than the system's
  `<regex.h>`; a modernised modem that used POSIX regex with the system
  header crashed in `regexec`. Use `std::regex`.
- **A widget can hold state for the program.** The heard list lived in an
  FLTK browser, one for FSQ and IFKP together. It is a class a modem owns
  (`modems/base/heard_list.h` since IFKP, which owns one too). `modern_alone` runs two
  decoders that must not hear each other's stations in their '$' answers
  (fails with the list shared: tried).
- **Find out what a setting changes before testing it.** The receiver does
  not depend on the speed setting (it measures the symbol length); the
  setting is the transmit speed only. The test that two decoders stay apart
  therefore creates the second one part way through the recording, and
  checks the transmitters' speeds by their audio.
- **Styled text can be someone else's text.** FSQ's control and alert lines
  are received text with a style; `modem_decode -v` prints them as
  "fsq monitor" lines. The bridge sends alert-styled text there always, and
  control-styled text only while the main modem is FSQ: CW's prosigns are
  control-styled text and belong in the decode.
- **A setting the modem wrote becomes the modem's own.** '>' and '<' from
  a station changed fldigi's `fsqbaud`; they change a member now, and a
  change of the setting sets the member again.
- **Protocol state belongs to the modem, not a dialog.** The SELCAL button
  is a member that starts active, and nothing here puts it to sleep; the
  picture window's abort flag is a member never set.

## Things IFKP taught

IFKP (one mode) is FSQ's smaller sibling: plain text, "de CALL" for the heard
list, pictures and avatars. Its reference is `ifkp_ref.sh` in the project's
notes (185 files: sent at each speed, with the frequency lock off at four
carriers, with `TxOffset`, Latin-1 letters and the settings it no longer
reads; colour, grey and scaled pictures and the avatar, sent and received;
decoded on and off frequency, without squelch, at squelch 30 and 80, at each
receive speed, with lead and tail; "de CALL" with good and bad calls; every
picture header sent as text, so the receiver opens each size it knows; the
corpus clips; a two-signal recording). Every transmission, decode, heard
event and received picture came back the same, also with the heap
scribbled; a picture now ends (`image_end`), and the hook counts lost the
menu item and the constructor's `put_freq`.

- **A test of shared state must overlap in time.** The first `modern_alone`
  test sent text and a picture from each station, and passed with the call
  search's buffer made shared again: IFKP sends a picture before the text,
  so the two texts never arrived at once. It also passed with the colour
  choice shared, because the second station sent an avatar, which does not
  touch it. The test now sends both texts at once and two pictures (colour
  and grey) at once; each fault fails it (tried).
- **A setting copied into a member nothing reads is not read.** IFKP copied
  `myCall` (in lower case if asked) into `mycall` in three places and never
  used it; the settings struct leaves both out, and they leave the IFKP page.
- **Look at the settings pages after a change.** With IFKP no longer
  reading `myCall`, FSQ was its only modem reader, and
  `tools/settings_groups.py`, which did not count the engine host's reads,
  put the station's call on the FSQ page. A setting the host also reads and
  that is not named after the modem now stays on "All modes" (which put
  `TxOffset` and `sample_converter` back there too). Compare
  `build/generated/settings_groups.inc` with `main`'s.
- **A shared helper moves to the base.** The heard list FSQ's turn made is
  used by two modems now: `modems/base/heard_list.h`.
- **Mind the disk when naming reference files.** macOS's file system does
  not tell `hdr.M` from `hdr.m`; the first run of the reference wrote one
  picture header's files over the other's. Names that differ only in case
  need a suffix.

## Things WEFAX taught

WEFAX (IOC 576 and IOC 288) was the last modem. Its reference is
`wefax_ref.sh` in the project's notes (130 files: colour and grey pictures
of four sizes sent in both modes, at another carrier, with each setting it
reads at each value, an invalid shift, `TxOffset`, and with no picture;
decoded in the other mode, at another host carrier, with AFC on and off,
with each input filter and one out of range, with the correlation settings,
`WEFAX_MaxRows`, `WEFAX_AdifLog`, lead and tail; a fax 10 Hz off the
centre; a noisy one; two faxes at once on different centres). Every
transmission, decode and received picture came back the same, also with the
heap scribbled; the hook counts lost the menu item, the mode status, the
scope mode and the constructor's `put_freq`.

- **A modem may move itself.** `rx_init()` and `tx_init()` put WEFAX on
  `WEFAX_Center` whatever carrier the host set, as in fldigi. The modem's own
  moves go through a member that does not touch the carrier the host set
  (`own_set_freq`), and AFC searches around the host's carrier
  (`m_tuned_hz`), so a host that asks for 1100 Hz is not told 1900.
- **Some modems need the spectrum.** WEFAX finds its APT start and stop
  tones through the power at fixed audio frequencies (300 or 675 Hz to
  start, 450 Hz to stop), not through its own filters. `modern_alone` had
  no spectrum and saw no fax start; it now has a small FFT spectrum
  (`FftSpectrum`, the shim's arithmetic) that every decoder shares, as the
  engine's waterfall is shared.
- **Fixed tones are heard by every decoder.** Two faxes on different
  carriers both hear any APT tone: the stop tone of one ended the other.
  The two-fax tests start the second fax at the first's stop tone, and the
  engine test compares each decoder with `modem_decode` picture by
  picture, since both modes start (and end) on both faxes. Kept as fldigi
  does it; it is the protocol.
- **A setting read once at the start must be read at every change.** The
  shift (and so the FM deviation and the bandwidth) was read when the modem
  was made; it is read in `settings_changed()` now, which the constructor
  also calls.
- **An index setting needs a bound.** `wefax_lpm_576`/`_288` index a table
  of four speeds; fldigi read past it on a bad value. Out of range gives 120
  lines a minute now. The input filter setting out of range was written
  back to 0; it is clamped in a local, since a modem does not write
  settings.
- **The last modem takes the shim's leftovers with it.** `start_tx`,
  `qrunner::flush`, `logbook.h`, the `picture` widget stand-in, the
  file-based picture sending (`picture_sender`) and `Fl_Shared_Image` had
  only WEFAX left; they are gone. `grep` the shim for what the modem named
  and nothing else does.
- **A test tool's picture follows the kind.** `modem_decode` kept only the
  last picture, and for IOC 576 that is often an empty false start; the
  bridge hands fax rows to `fax_image_start`/`fax_image_row`
  (`compat/shim_c.cxx`), and the reference and engine tests compare the line
  count of every picture from `-v`, not just the last one.

## Things JTTY taught

JTTY (S6a, 2026-12-04) is the first modem that is not fldigi's: a port of
WSJT-X's Fortran (`lib/jtty/`, tag `v3.3.0-beta11`), written to this
pattern from the start (`modems/jtty/`, no hooks). What made a bit-for-bit
port work:

- **Run the original beside the port, on the same input, and diff the
  output.** WSJT-X's JTTY programs (`rjtty`, `sjtty`, `sjtty_qrm`) compile
  alone with gfortran and FFTW, without a WSJT-X build; small Fortran
  drivers fed the codec and the frame decoder the same inputs as C++
  drivers. `rjtty`'s ndebug 1 output (how every frame was found: channel,
  pass, candidate, time, S/N, sync count) is what found the receiver's
  mistakes, not the decoded text.
- **Do the arithmetic the way gfortran does.** Complex products written
  out as gfortran expands them, `nint` as `lround`, a float sum kept float
  where the Fortran keeps it real and double where it is real(8), FFTs
  scaled as `four2a`'s. A sort needs every tie broken as the original
  breaks it.
- **Keep the stateful parts in one object** (`jtty::Receiver`): the
  modem only converts audio, feeds it and turns updates into events, so
  `tools/jtty_decode` and the modem share every line of the decoder.
- **Test vectors that stay true elsewhere**: the frame decoder's are made
  from integer arithmetic and `sqrtf`, built without fused multiply-add,
  so the expected results made by the Fortran on this Mac hold on Linux
  and Windows too.
- **A protocol in beta** gets its tag in the code (`JTTY_WSJTX_TAG`), in
  the tests' output and in the corpus README, so a move to a new tag is a
  re-run, not an archaeology.
